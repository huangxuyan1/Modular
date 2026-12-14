#include "Controls.h"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <typeinfo>

#include "InstrumentControls.h"
#include "Lanes.h"
#include "Mixer.h"
#include "Modulators.h"
#include "Project.h"
#include "Wiring.h"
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
constexpr double kHighestFloat = std::numeric_limits<float>::max();

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

// --- the table's rows: a track's strip (Mixer.h) ---------------------------------

// The input a row of the strip names: `port` of the strip's node `which`.
template <class T, NodeId StripPlace::*which, PortId (T::*port)() const>
std::optional<ControlInput> stripInput(const Workspace& project, NodeId track,
                                       std::string& absent) {
  const auto place = stripOf(project, track);
  if (!place) {
    absent = kNoStrip;
    return std::nullopt;
  }
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  const auto node = (*place).*which;
  return ControlInput{{track}, node, (nodeAs<T>(inner, node).*port)()};
}

// --- the table's rows: a soundfont instrument's controls (InstrumentControls.h) ---

// The input on the instrument's face named as the soundfont node's control `I`.
template <std::size_t I>
std::optional<ControlInput> instrumentRow(const Workspace& project, NodeId track,
                                          std::string& absent) {
  return instrumentInput(project, track, kInstrumentPorts[I], absent);
}

// The table. Solo is not a control: the DAW keeps it out of automation as a
// listening switch. The instrument's rest at General MIDI's power-on values,
// the ones a soundfont node without control inputs holds.
const ControlKind kTable[] = {
    {"volume", "dB", kMinusInfinity, kLoudestVolume, 0.0, false, UnitNode::DecibelsToGain,
     stripInput<GainNode, &StripPlace::volume, &GainNode::gain>},
    {"pan", "", -1.0, 1.0, 0.0, false, UnitNode::None,
     stripInput<PanNode, &StripPlace::pan, &PanNode::pan>},
    {"mute", "flag", 0.0, 1.0, 0.0, true, UnitNode::None,
     stripInput<MuteSoloGateNode, &StripPlace::gate, &MuteSoloGateNode::mute>},
    {"instrument.sustain", "flag", 0.0, 1.0, 0.0, true, UnitNode::None, instrumentRow<0>,
     false},
    {"instrument.mod-wheel", "", 0.0, 127.0, 0.0, false, UnitNode::None, instrumentRow<1>,
     false},
    {"instrument.volume", "", 0.0, 127.0, 100.0, false, UnitNode::None, instrumentRow<2>,
     false},
    {"instrument.pan", "", 0.0, 127.0, 64.0, false, UnitNode::None, instrumentRow<3>,
     false},
    {"instrument.expression", "", 0.0, 127.0, 127.0, false, UnitNode::None,
     instrumentRow<4>, false},
    {"instrument.pitch-bend", "", -8192.0, 8191.0, 0.0, false, UnitNode::None,
     instrumentRow<5>, false},
    {"instrument.pressure", "", 0.0, 127.0, 0.0, false, UnitNode::None, instrumentRow<6>,
     false},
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
  if (kind.unitNode == UnitNode::DecibelsToGain &&
      DecibelsToGainNode::gainOf(stored) == 0.0f)
    return kMinusInfinity;
  return stored;
}

// What a value source feeding the input straight holds for a value: what the
// unit node would make of it, where the row names one.
float directOf(const ControlKind& kind, double value) {
  const float stored = storedOf(kind, value);
  if (kind.unitNode == UnitNode::DecibelsToGain)
    return DecibelsToGainNode::gainOf(stored);
  return stored;
}

double directValueOf(const ControlKind& kind, float held) {
  if (kind.unitNode == UnitNode::DecibelsToGain) return decibelsOfFactor(held);
  return valueOf(kind, held);
}

// --- reading the wire into a control ---------------------------------------------

std::string unreadable(const Workspace& project, NodeId track, const std::string& name) {
  return "control: " + nameOf(project, {}, track) + ' ' + name +
         " is wired in a way the DAW cannot read";
}

// Reads the chain upstream from the input, each node fed by exactly one wire
// from the one before; false for any other shape.
bool readChain(const Graph& graph, const ControlInput& input, const ControlKind& kind,
               Control& control) {
  auto into = input.node;
  auto port = input.port;
  if (kind.unitNode == UnitNode::DecibelsToGain) {
    const auto unit = feeder<DecibelsToGainNode>(graph, into, port);
    if (!unit) return false;
    control.unit = *unit;
    into = *unit;
    port = nodeAs<DecibelsToGainNode>(graph, *unit).decibels();
  }
  const auto sum = feeder<SumNode>(graph, into, port);
  if (!sum) return false;
  // The base is the input a select feeds; modulators feed the others.
  const auto& sumNode = nodeAs<SumNode>(graph, *sum);
  std::optional<NodeId> select;
  for (std::uint32_t i = 0; i < sumNode.inputCount(); ++i) {
    const auto found = feeder<SelectNode>(graph, *sum, sumNode.in(i));
    if (!found) continue;
    if (select) return false;
    select = found;
  }
  if (!select) return false;
  const auto source =
      feeder<ConstFloatNode>(graph, *select, nodeAs<SelectNode>(graph, *select).first());
  if (!source) return false;
  // The select's second input is the lane's.
  if (!readLane(graph, *select, control)) return false;
  control.sum = *sum;
  control.select = *select;
  control.source = *source;
  control.value = valueOf(kind, nodeAs<ConstFloatNode>(graph, *source).constant());
  return true;
}

// A number in the text and nothing else: digits first, or a minus and digits,
// so no "nan", "inf" or "+1".
std::optional<double> decimal(const std::string& text) {
  const auto first = text.size() > 1 && text[0] == '-' ? 1u : 0u;
  if (text.size() <= first || text[first] < '0' || text[first] > '9')
    return std::nullopt;
  double value = 0;
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

// Whether a row takes any finite number, its range being every float's, as a
// modulator's depth's is (Modulators.h).
bool takesAnyFinite(const ControlKind& kind) {
  return kind.low == -kHighestFloat && kind.high == kHighestFloat;
}

// An end of a range as a refusal says it: exactly, in the fewest digits,
// "-1", "0.015625".
std::string boundText(double value) {
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

// The step that sets a select's switch, for the journal.
SettingStep pickStep(SelectNode::Pick pick) {
  return [pick](Graph& graph, NodeId node) {
    static_cast<SelectNode&>(graph.node(node)).setPick(pick);
  };
}

} // namespace

std::span<const ControlKind> controlTable() { return kTable; }

const ControlKind* controlKindNamed(std::string_view name) {
  for (const auto& kind : kTable)
    if (name == kind.name) return &kind;
  return nullptr;
}

Control controlOf(const Workspace& project, NodeId track, const ControlKind& kind) {
  if (!kind.find)
    throw std::logic_error(std::string("control: ") + kind.name +
                           " is found through its modulator");
  std::string absent;
  const auto input = kind.find(project, track, absent);
  if (input) return controlAt(project, track, kind, kind.name, *input);
  Control control;
  control.kind = &kind;
  control.name = kind.name;
  control.shape = Control::Shape::Absent;
  control.value = kind.resting;
  control.refusal = absent;
  return control;
}

Control controlAt(const Workspace& project, NodeId track, const ControlKind& kind,
                  std::string name, const ControlInput& input) {
  Control control;
  control.kind = &kind;
  control.name = std::move(name);
  control.input = input;
  const auto& graph = project.graphAt(input.path);
  if (const auto source = feeder<ConstFloatNode>(graph, input.node, input.port)) {
    control.shape = Control::Shape::Direct;
    control.source = *source;
    control.value =
        directValueOf(kind, nodeAs<ConstFloatNode>(graph, *source).constant());
    return control;
  }
  // A chain whose sum is fed by something other than its base and its
  // modulators cannot be read either.
  if (readChain(graph, input, kind, control) && modulatorsReadable(graph, control)) {
    control.shape = Control::Shape::Chained;
    return control;
  }
  Control unknown;
  unknown.kind = &kind;
  unknown.name = control.name;
  unknown.shape = Control::Shape::Unknown;
  unknown.input = input;
  unknown.refusal = unreadable(project, track, unknown.name);
  return unknown;
}

std::vector<Control> controlsOf(const Workspace& project, NodeId track) {
  std::vector<Control> controls;
  for (const auto& kind : kTable) {
    auto control = controlOf(project, track, kind);
    if (control.shape == Control::Shape::Absent && !kind.listedWhenAbsent) continue;
    controls.push_back(std::move(control));
    appendModulatorControls(project, track, Control(controls.back()), controls);
  }
  return controls;
}

std::optional<Control> controlNamed(const Workspace& project, NodeId track,
                                    std::string_view name) {
  for (auto& control : controlsOf(project, track))
    if (control.name == name) return std::move(control);
  return std::nullopt;
}

double parseControlValue(const ControlKind& kind, const std::string& text) {
  return parseControlValue(kind, kind.name, text);
}

double parseControlValue(const ControlKind& kind, const std::string& name,
                         const std::string& text) {
  if (kind.flag) {
    if (text == "on") return 1.0;
    if (text == "off") return 0.0;
    throw std::invalid_argument(name + ": must be on or off: " + text);
  }
  const bool silence = std::isinf(kind.low);
  if (silence && text == "-inf") return kMinusInfinity;
  const auto value = decimal(text);
  if (value && *value <= kind.high && (silence || *value >= kind.low)) return *value;
  if (takesAnyFinite(kind))
    throw std::invalid_argument(name + ": must be a number a float holds: " + text);
  if (silence) {
    const std::string what = kind.unitNode == UnitNode::DecibelsToGain ? "decibels " : "";
    throw std::invalid_argument(name + ": must be " + what + "up to " +
                                formatNumber(kind.high) + ", or -inf: " + text);
  }
  throw std::invalid_argument(name + ": must be from " + boundText(kind.low) + " to " +
                              boundText(kind.high) + ": " + text);
}

void setControl(Workspace& project, NodeId track, const ControlKind& kind, double value) {
  setControl(project, track, controlOf(project, track, kind), value);
}

void setControl(Workspace& project, NodeId, const Control& control, double value) {
  if (control.shape == Control::Shape::Absent || control.shape == Control::Shape::Unknown)
    throw std::invalid_argument(control.refusal);
  const auto& kind = *control.kind;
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
  buildChain(project, track, controlOf(project, track, kind));
}

void buildChain(Workspace& project, NodeId track, const Control& control) {
  if (control.shape == Control::Shape::Chained) return;
  const auto& kind = *control.kind;
  if (control.shape != Control::Shape::Direct)
    throw std::invalid_argument(control.refusal);
  const auto& path = control.input.path;
  const auto& graph = project.graphAt(path);
  const auto& source = nodeAs<ConstFloatNode>(graph, control.source);
  const auto sourceOut = source.value();
  if (kind.unitNode != UnitNode::None) {
    // Its value changes units, so nothing else may read it.
    if (graph.connectionsOf(control.source, sourceOut).size() != 1)
      throw std::invalid_argument("control: " + nameOf(project, {}, track) + ' ' +
                                  control.name + "'s value source feeds more than it");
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
  if (kind.unitNode == UnitNode::DecibelsToGain) {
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
  const auto gain = [](float decibels) { return DecibelsToGainNode::gainOf(decibels); };
  // Louder than the unit node passes: no number of decibels makes it.
  const auto loudest = static_cast<float>(DecibelsToGainNode::kMostDecibels);
  if (factor > gain(loudest)) return exact;
  // Every float in order, as an unsigned key, so the factors the floats make
  // rise with the key: the lowest float makes 0, and +6 dB at least `factor`.
  const auto keyOf = [](float value) {
    const auto bits = std::bit_cast<std::uint32_t>(value);
    return bits & 0x80000000u ? ~bits : bits | 0x80000000u;
  };
  const auto floatOf = [](std::uint32_t key) {
    return std::bit_cast<float>(key & 0x80000000u ? key & 0x7fffffffu : ~key);
  };
  // The first key in [low, high] whose float makes at least, or more than,
  // `factor`: high when none does.
  const auto firstFrom = [&](std::uint32_t low, std::uint32_t high, bool past) {
    while (low < high) {
      const auto middle = low + (high - low) / 2;
      const auto made = gain(floatOf(middle));
      if (past ? made > factor : made >= factor) high = middle;
      else low = middle + 1;
    }
    return low;
  };
  const auto lowest = keyOf(std::numeric_limits<float>::lowest());
  const auto top = keyOf(loudest);
  const auto first = firstFrom(lowest, top, false);
  if (gain(floatOf(first)) != factor) {
    // No float makes it: the nearer of the two either side.
    const float above = floatOf(first), below = floatOf(first - 1);
    return std::abs(gain(below) - factor) <= std::abs(gain(above) - factor) ? below
                                                                           : above;
  }
  const auto after = firstFrom(first, top + 1, true);
  // A factor is one that many numbers of decibels round to. Of the decimals
  // whose float is in the run that makes it, between the half-way points to
  // the floats either side, the one with the fewest decimal places wins, as a
  // typed level is short, and of those the one nearest the exact level.
  const auto halfway = [&](std::uint32_t below) {
    return (static_cast<double>(floatOf(below)) + floatOf(below + 1)) / 2;
  };
  const double low = halfway(first - 1), high = halfway(after - 1);
  for (int place = 3; place > -46; --place) {
    const double step = std::pow(10.0, place);
    const double least = std::ceil(low / step), most = std::floor(high / step);
    if (least > most) continue;
    const auto decibels =
        static_cast<float>(std::clamp(std::round(exact / step), least, most) * step);
    if (gain(decibels) == factor) return decibels;
  }
  return floatOf(first);
}

} // namespace modular::daw
