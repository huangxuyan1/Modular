#include "Controls.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <typeinfo>

#include "Mixer.h"
#include "Project.h"
#include "Views.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/ValueNodes.h"

namespace modular::daw {
namespace {

using nodes::ConstFloatNode;
using nodes::DecibelsToGainNode;
using nodes::GainNode;
using nodes::MuteSoloGateNode;
using nodes::PanNode;
using nodes::SelectNode;
using nodes::SumNode;

constexpr double kMinusInfinity = -std::numeric_limits<double>::infinity();

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

// --- the table's rows: a track's strip (Mixer.h) ---------------------------------

constexpr char kNoStrip[] = "track: it has no mixer strip";

std::optional<ControlInput> volumeInput(const Workspace& project, NodeId track,
                                        std::string& absent) {
  const auto place = stripOf(project, track);
  if (!place) {
    absent = kNoStrip;
    return std::nullopt;
  }
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  return ControlInput{{track}, place->volume,
                      nodeAs<GainNode>(inner, place->volume).gain()};
}

std::optional<ControlInput> panInput(const Workspace& project, NodeId track,
                                     std::string& absent) {
  const auto place = stripOf(project, track);
  if (!place) {
    absent = kNoStrip;
    return std::nullopt;
  }
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  return ControlInput{{track}, place->pan, nodeAs<PanNode>(inner, place->pan).pan()};
}

std::optional<ControlInput> muteInput(const Workspace& project, NodeId track,
                                      std::string& absent) {
  const auto place = stripOf(project, track);
  if (!place) {
    absent = kNoStrip;
    return std::nullopt;
  }
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  return ControlInput{{track}, place->gate,
                      nodeAs<MuteSoloGateNode>(inner, place->gate).mute()};
}

// The table. Solo is not a control: the DAW keeps it out of automation as a
// listening switch.
const ControlKind kTable[] = {
    {"volume", "dB", kMinusInfinity, kLoudestVolume, 0.0, false,
     UnitNode::DecibelsToGain, volumeInput},
    {"pan", "", -1.0, 1.0, 0.0, false, UnitNode::None, panInput},
    {"mute", "flag", 0.0, 1.0, 0.0, true, UnitNode::None, muteInput},
};

// --- values: what a value source holds -------------------------------------------

// The float a value source holds for a value in the control's units: 1 or 0 for
// a flag, and for minus infinity the lowest float, since a value source holds
// finite values only.
float storedOf(const ControlKind& kind, double value) {
  if (kind.flag) return value >= 0.5 ? 1.0f : 0.0f;
  if (std::isinf(value) && value < 0) return std::numeric_limits<float>::lowest();
  return static_cast<float>(value);
}

// The value in the control's units of what its chain's value source holds.
double valueOf(const ControlKind& kind, float stored) {
  if (kind.flag) return nodes::flagIsSet(stored) ? 1.0 : 0.0;
  if (kind.unit == UnitNode::DecibelsToGain &&
      DecibelsToGainNode::gainOf(stored) == 0.0f)
    return kMinusInfinity;
  return stored;
}

// What a value source feeding the input straight holds for a value: what the
// unit node would make of it, where the row names one.
float directOf(const ControlKind& kind, double value) {
  const float stored = storedOf(kind, value);
  if (kind.unit == UnitNode::DecibelsToGain) return DecibelsToGainNode::gainOf(stored);
  return stored;
}

double directValueOf(const ControlKind& kind, float held) {
  if (kind.unit == UnitNode::DecibelsToGain) return decibelsOfFactor(held);
  return valueOf(kind, held);
}

// --- reading the wire into a control ---------------------------------------------

// The one wire into the input, if exactly one comes in.
std::optional<Connection> wireInto(const Graph& graph, NodeId node, PortId port) {
  std::optional<Connection> found;
  for (const auto& wire : graph.connectionsOf(node, port)) {
    if (wire.dstNode != node || wire.dstPort != port) continue;
    if (found) return std::nullopt;
    found = wire;
  }
  return found;
}

template <class T>
bool is(const Graph& graph, NodeId node) {
  return typeid(graph.node(node)) == typeid(T);
}

std::string unreadable(const Workspace& project, NodeId track, const ControlKind& kind) {
  return "control: " + nameOf(project, {}, track) + ' ' + kind.name +
         " is wired in a way the DAW cannot read";
}

// Reads the chain upstream from the wire into the input; false for any other
// shape.
bool readChain(const Graph& graph, Connection wire, const ControlKind& kind,
               Control& control) {
  if (kind.unit == UnitNode::DecibelsToGain) {
    if (!is<DecibelsToGainNode>(graph, wire.srcNode)) return false;
    const auto& unit = nodeAs<DecibelsToGainNode>(graph, wire.srcNode);
    if (wire.srcPort != unit.gain()) return false;
    const auto into = wireInto(graph, wire.srcNode, unit.decibels());
    if (!into) return false;
    control.unit = wire.srcNode;
    wire = *into;
  }
  if (!is<SumNode>(graph, wire.srcNode)) return false;
  const auto& sum = nodeAs<SumNode>(graph, wire.srcNode);
  if (wire.srcPort != sum.out()) return false;
  // The base is the input a select feeds; modulators feed the others.
  std::optional<NodeId> select;
  for (std::uint32_t i = 0; i < sum.inputCount(); ++i) {
    const auto into = wireInto(graph, wire.srcNode, sum.in(i));
    if (!into || !is<SelectNode>(graph, into->srcNode)) continue;
    if (select) return false;
    select = into->srcNode;
  }
  if (!select) return false;
  const auto& selectNode = nodeAs<SelectNode>(graph, *select);
  const auto base = wireInto(graph, *select, selectNode.first());
  if (!base || !is<ConstFloatNode>(graph, base->srcNode)) return false;
  control.sum = wire.srcNode;
  control.select = *select;
  control.source = base->srcNode;
  control.value = valueOf(kind, nodeAs<ConstFloatNode>(graph, base->srcNode).constant());
  return true;
}

Control readControl(const Workspace& project, NodeId track, const ControlKind& kind) {
  Control control;
  control.kind = &kind;
  std::string absent;
  const auto input = kind.find(project, track, absent);
  if (!input) {
    control.shape = Control::Shape::Absent;
    control.value = kind.resting;
    control.refusal = absent;
    return control;
  }
  control.input = *input;
  const auto& graph = project.graphAt(input->path);
  const auto wire = wireInto(graph, input->node, input->port);
  if (wire && is<ConstFloatNode>(graph, wire->srcNode)) {
    control.shape = Control::Shape::Direct;
    control.source = wire->srcNode;
    control.value =
        directValueOf(kind, nodeAs<ConstFloatNode>(graph, wire->srcNode).constant());
    return control;
  }
  if (wire && readChain(graph, *wire, kind, control)) {
    control.shape = Control::Shape::Chained;
    return control;
  }
  Control unknown;
  unknown.kind = &kind;
  unknown.shape = Control::Shape::Unknown;
  unknown.input = *input;
  unknown.refusal = unreadable(project, track, kind);
  return unknown;
}

// A number in the text and nothing else: digits first, or a minus and digits,
// so no "nan", "inf" or "+1".
std::optional<double> decimal(const std::string& text) {
  const auto digits = text.size() > 1 && text[0] == '-' ? 1u : 0u;
  if (text.size() <= digits || text[digits] < '0' || text[digits] > '9')
    return std::nullopt;
  double value = 0;
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

// The step that sets a select's switch, for the journal.
SettingStep pickStep(SelectNode::Pick pick) {
  return [pick](Graph& graph, NodeId node) {
    static_cast<SelectNode&>(graph.node(node)).setPick(pick);
  };
}

// How many characters the float's shortest exact form takes.
std::size_t shortestLength(float value) {
  char text[32];
  return static_cast<std::size_t>(std::to_chars(text, text + sizeof text, value).ptr -
                                  text);
}

} // namespace

std::span<const ControlKind> controlTable() { return kTable; }

const ControlKind* controlKindNamed(std::string_view name) {
  for (const auto& kind : kTable)
    if (name == kind.name) return &kind;
  return nullptr;
}

Control controlOf(const Workspace& project, NodeId track, const ControlKind& kind) {
  return readControl(project, track, kind);
}

std::vector<Control> controlsOf(const Workspace& project, NodeId track) {
  std::vector<Control> controls;
  for (const auto& kind : kTable) controls.push_back(readControl(project, track, kind));
  return controls;
}

double parseControlValue(const ControlKind& kind, const std::string& text) {
  const std::string name = kind.name;
  if (kind.flag) {
    if (text == "on") return 1.0;
    if (text == "off") return 0.0;
    throw std::invalid_argument(name + ": must be on or off: " + text);
  }
  const bool silence = std::isinf(kind.low);
  if (silence && text == "-inf") return kMinusInfinity;
  const auto value = decimal(text);
  if (value && *value <= kind.high && (silence || *value >= kind.low)) return *value;
  if (silence)
    throw std::invalid_argument(name + ": must be " + (*kind.units ? "decibels" : "") +
                                " up to " + formatNumber(kind.high) + ", or -inf: " +
                                text);
  throw std::invalid_argument(name + ": must be from " + formatNumber(kind.low) +
                              " to " + formatNumber(kind.high) + ": " + text);
}

std::string controlValueText(const ControlKind& kind, std::optional<double> value) {
  if (!value) return "unknown";
  if (kind.flag) return *value >= 0.5 ? "on" : "off";
  if (std::string(kind.units) == "dB") return volumeText(*value);
  const auto number = formatNumber(*value);
  return *kind.units ? number + ' ' + kind.units : number;
}

void setControl(Workspace& project, NodeId track, const ControlKind& kind, double value) {
  const auto control = readControl(project, track, kind);
  if (control.shape == Control::Shape::Absent || control.shape == Control::Shape::Unknown)
    throw std::invalid_argument(control.refusal);
  const auto& path = control.input.path;
  if (control.shape == Control::Shape::Direct) {
    setValueSource(project, path, control.source, directOf(kind, value));
    return;
  }
  setValueSource(project, path, control.source, storedOf(kind, value));
  const auto pick = nodeAs<SelectNode>(project.graphAt(path), control.select).pick();
  if (pick != SelectNode::Pick::First)
    project.changeSetting(path, control.select, pickStep(SelectNode::Pick::First),
                          pickStep(pick));
}

void buildChain(Workspace& project, NodeId track, const ControlKind& kind) {
  const auto control = readControl(project, track, kind);
  if (control.shape == Control::Shape::Chained) return;
  if (control.shape != Control::Shape::Direct)
    throw std::invalid_argument(control.refusal);
  const auto& path = control.input.path;
  const auto& graph = project.graphAt(path);
  const auto& source = nodeAs<ConstFloatNode>(graph, control.source);
  const auto sourceOut = source.value();
  if (kind.unit != UnitNode::None) {
    // Its value changes units, so nothing else may read it.
    if (graph.connectionsOf(control.source, sourceOut).size() != 1)
      throw std::invalid_argument("control: " + nameOf(project, {}, track) + ' ' +
                                  kind.name + "'s value source feeds more than it");
    setValueSource(project, path, control.source, storedOf(kind, *control.value));
  }
  const auto& input = control.input;
  project.disconnect(path, input.node, input.port);
  const auto select = project.addNode<SelectNode>(path, SelectNode::Pick::First);
  const auto sum = project.addNode<SumNode>(path, 1u);
  const auto& selectNode = nodeAs<SelectNode>(graph, select);
  const auto& sumNode = nodeAs<SumNode>(graph, sum);
  project.connect(path, control.source, sourceOut, select, selectNode.first());
  project.connect(path, select, selectNode.out(), sum, sumNode.in(0));
  if (kind.unit == UnitNode::DecibelsToGain) {
    const auto unit = project.addNode<DecibelsToGainNode>(path);
    const auto& unitNode = nodeAs<DecibelsToGainNode>(graph, unit);
    project.connect(path, sum, sumNode.out(), unit, unitNode.decibels());
    project.connect(path, unit, unitNode.gain(), input.node, input.port);
  } else {
    project.connect(path, sum, sumNode.out(), input.node, input.port);
  }
}

double decibelsOfFactor(float factor) {
  if (!(factor > 0.0f)) return kMinusInfinity;
  const double exact = 20.0 * std::log10(static_cast<double>(factor));
  // Louder than the unit node passes: no number of decibels makes it.
  const auto loudest =
      DecibelsToGainNode::gainOf(static_cast<float>(DecibelsToGainNode::kMostDecibels));
  if (factor > loudest) return exact;
  // The floats near the exact level, outwards from the nearest. A factor is
  // one of many a number of decibels may round to, so several may make it:
  // the shortest wins, as a typed level is short, and then the nearest.
  constexpr int kReach = 256;
  std::optional<float> made;
  std::size_t madeLength = 0;
  float nearest = static_cast<float>(exact);
  float nearestError = std::numeric_limits<float>::infinity();
  const auto consider = [&](float decibels) {
    const float gain = DecibelsToGainNode::gainOf(decibels);
    const auto distance = [&](float x) {
      return std::abs(static_cast<double>(x) - exact);
    };
    if (gain == factor) {
      const auto length = shortestLength(decibels);
      if (!made || length < madeLength ||
          (length == madeLength && distance(decibels) < distance(*made))) {
        made = decibels;
        madeLength = length;
      }
      return;
    }
    const float error = std::abs(gain - factor);
    if (error < nearestError ||
        (error == nearestError && distance(decibels) < distance(nearest))) {
      nearest = decibels;
      nearestError = error;
    }
  };
  float below = static_cast<float>(exact), above = below;
  consider(below);
  for (int i = 0; i < kReach; ++i) {
    below = std::nextafter(below, -std::numeric_limits<float>::infinity());
    above = std::nextafter(above, std::numeric_limits<float>::infinity());
    consider(below);
    consider(above);
  }
  return made ? *made : nearest;
}

} // namespace modular::daw
