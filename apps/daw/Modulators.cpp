#include "Modulators.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "InstrumentControls.h"
#include "Mixer.h"
#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/ControllerNode.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/ValueNodes.h"

namespace modular::daw {
namespace {

using nodes::ConstFloatNode;
using nodes::ControllerNode;
using nodes::EnvelopeFollowerNode;
using nodes::EventMergeNode;
using nodes::GainNode;
using nodes::LfoNode;
using nodes::ProductNode;
using nodes::SumNode;

constexpr double kHighestFloat = std::numeric_limits<float>::max();

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

const ControlKind kRate{"rate", "per length", LfoNode::kSlowest, LfoNode::kFastest,
                        1.0, false, UnitNode::None, nullptr};

// A musician's lengths in beats, straight: each is also dotted and triplet.
constexpr std::array<std::pair<double, const char*>, 8> kStraightLengths{{
    {0.125, "1/8"}, {0.25, "1/4"}, {0.5, "1/2"}, {1.0, "1"},
    {2.0, "2"}, {4.0, "4"}, {8.0, "8"}, {16.0, "16"}}};

// The beats a straight length lasts dotted, "." after it, or as a triplet,
// "t", or straight, nothing.
double feltLength(double straight, char mark) {
  if (mark == '.') return straight * 1.5;
  if (mark == 't') return straight * 2.0 / 3.0;
  return straight;
}

// A depth row for every units a control may have: each row of the table's
// (a flag's as a plain number) and the rate's. Made once; never changed.
const std::vector<ControlKind>& depthKinds() {
  static const std::vector<ControlKind> kinds = [] {
    std::vector<ControlKind> made;
    const auto add = [&](const char* units) {
      for (const auto& kind : made)
        if (std::string_view(kind.units) == units) return;
      made.push_back({"depth", units, -kHighestFloat, kHighestFloat, 0.0, false,
                      UnitNode::None, nullptr});
    };
    for (const auto& kind : controlTable()) add(kind.flag ? "" : kind.units);
    add(kRate.units);
    return made;
  }();
  return kinds;
}

// The one wire into an input, if exactly one comes in.
std::optional<Connection> wireInto(const Graph& graph, NodeId node, PortId port) {
  std::optional<Connection> found;
  for (const auto& wire : graph.connectionsOf(node, port)) {
    if (wire.dstNode != node || wire.dstPort != port) continue;
    if (found) return std::nullopt;
    found = wire;
  }
  return found;
}

// The wire from a controller node's output into a product's `in`, if that is
// what feeds it: a controller modulation.
std::optional<Connection> controllerWireInto(const Graph& graph, NodeId product) {
  const auto wire = wireInto(graph, product, nodeAs<ProductNode>(graph, product).in());
  if (!wire || typeid(graph.node(wire->srcNode)) != typeid(ControllerNode))
    return std::nullopt;
  return wire;
}

// The modulator kind of a node, if it is one.
std::optional<ModulatorKind> kindOf(const Graph& graph, NodeId id) {
  const auto& node = graph.node(id);
  if (typeid(node) == typeid(LfoNode)) return ModulatorKind::Lfo;
  if (typeid(node) == typeid(EnvelopeFollowerNode)) return ModulatorKind::Follower;
  if (typeid(node) == typeid(ProductNode) && controllerWireInto(graph, id))
    return ModulatorKind::Controller;
  return std::nullopt;
}

// The output of a node of a modulator kind.
PortId outOf(const Graph& graph, NodeId node) {
  const auto kind = kindOf(graph, node);
  if (!kind) throw std::logic_error("mod: the node is no modulator");
  if (*kind == ModulatorKind::Lfo) return nodeAs<LfoNode>(graph, node).out();
  if (*kind == ModulatorKind::Controller) return nodeAs<ProductNode>(graph, node).out();
  return nodeAs<EnvelopeFollowerNode>(graph, node).out();
}

// The nodes of type T in the graph.
template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

// The graph's MIDI merges: what the track's clips feed.
std::vector<NodeId> midiMergesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : nodesOf<EventMergeNode>(graph))
    if (nodeAs<EventMergeNode>(graph, id).eventSubtype() == nodes::subtype::Midi)
      found.push_back(id);
  return found;
}

// The one input boundary of the track's transport in the graph, or kNoNode.
NodeId transportInOf(const Graph& graph) {
  NodeId found = kNoNode;
  for (const auto id : graph.nodeIds()) {
    const auto* boundary = dynamic_cast<const BoundaryNode*>(&graph.node(id));
    if (!boundary || boundary->direction() != BoundaryDirection::Input ||
        boundary->exposed().type != PortType::event(nodes::subtype::Transport))
      continue;
    if (found != kNoNode) return kNoNode;
    found = id;
  }
  return found;
}

// What a follower on the track hears: the output feeding the strip's volume
// gain, the instrument's before the strip.
struct Heard {
  NodeId node = kNoNode;
  PortId port = kNoPort;
  std::uint32_t channels = 0;
};
std::optional<Heard> heardBy(const Workspace& project, NodeId track) {
  const auto strip = stripOf(project, track);
  if (!strip) return std::nullopt;
  const auto& graph = project.graphAt({track});
  const auto wire =
      wireInto(graph, strip->volume, nodeAs<GainNode>(graph, strip->volume).in());
  if (!wire) return std::nullopt;
  for (const auto& port : graph.node(wire->srcNode).outputs())
    if (port.id == wire->srcPort)
      return Heard{wire->srcNode, wire->srcPort, port.type.channels};
  return std::nullopt;
}

const Modulator& numbered(const Workspace& project, NodeId track, const Control& control,
                          const std::vector<Modulator>& modulators, std::size_t number) {
  if (number < 1 || number > modulators.size())
    throw std::invalid_argument("mod: " + nameOf(project, {}, track) + ' ' +
                                control.name + " has no modulator " +
                                std::to_string(number));
  return modulators[number - 1];
}

// The LFO numbered so among the control's modulators, refusing any other
// kind as having no `what`.
const Modulator& lfoNumbered(const Workspace& project, NodeId track,
                             const Control& control,
                             const std::vector<Modulator>& modulators,
                             std::size_t number, const char* what) {
  const auto& modulator = numbered(project, track, control, modulators, number);
  if (modulator.kind != ModulatorKind::Lfo)
    throw std::invalid_argument("mod: " + nameOf(project, {}, track) + ' ' +
                                modulatorName(control, number) + " is a " +
                                modulatorKindName(modulator.kind) + ", which has no " +
                                what);
  return modulator;
}

} // namespace

std::string modulatorName(const Control& control, std::size_t number) {
  return control.name + ".mod" + std::to_string(number);
}

const char* modulatorKindName(ModulatorKind kind) {
  switch (kind) {
  case ModulatorKind::Lfo: return "lfo";
  case ModulatorKind::Follower: return "follower";
  case ModulatorKind::Controller: return "controller";
  }
  return "lfo";
}

std::optional<ModulatorKind> modulatorKindNamed(std::string_view word) {
  if (word == "lfo") return ModulatorKind::Lfo;
  if (word == "follower") return ModulatorKind::Follower;
  if (word == "controller") return ModulatorKind::Controller;
  return std::nullopt;
}

const ControlKind& depthKindOf(const ControlKind& modulated) {
  const std::string_view units = modulated.flag ? "" : modulated.units;
  for (const auto& kind : depthKinds())
    if (kind.units == units) return kind;
  throw std::logic_error("mod: no depth for a control in " + std::string(units));
}

const ControlKind& rateKind() { return kRate; }

bool modulatorsReadable(const Graph& graph, const Control& control) {
  const auto& sum = nodeAs<SumNode>(graph, control.sum);
  for (std::uint32_t i = 0; i < sum.inputCount(); ++i) {
    const auto wires = graph.connectionsOf(control.sum, sum.in(i));
    if (wires.empty()) continue;
    const auto wire = wireInto(graph, control.sum, sum.in(i));
    if (!wire) return false;
    if (wire->srcNode == control.select) continue;
    if (!kindOf(graph, wire->srcNode)) return false;
    if (graph.connectionsOf(wire->srcNode, outOf(graph, wire->srcNode)).size() != 1)
      return false;
  }
  return true;
}

std::vector<Modulator> modulatorsOf(const Workspace& project, const Control& control) {
  std::vector<Modulator> found;
  if (control.shape != Control::Shape::Chained) return found;
  const auto& graph = project.graphAt(control.input.path);
  const auto& sum = nodeAs<SumNode>(graph, control.sum);
  for (std::uint32_t i = 0; i < sum.inputCount(); ++i) {
    const auto wire = wireInto(graph, control.sum, sum.in(i));
    if (!wire || wire->srcNode == control.select) continue;
    const auto kind = kindOf(graph, wire->srcNode);
    if (!kind) continue;
    Modulator modulator;
    modulator.kind = *kind;
    modulator.number = found.size() + 1;
    modulator.node = wire->srcNode;
    modulator.sumInput = sum.in(i);
    if (*kind == ModulatorKind::Lfo) {
      const auto& lfo = nodeAs<LfoNode>(graph, wire->srcNode);
      modulator.wave = lfo.wave();
      modulator.length = lfo.length();
      modulator.phase = lfo.phase();
    } else if (*kind == ModulatorKind::Controller) {
      const auto from = controllerWireInto(graph, wire->srcNode);
      modulator.controller =
          *nodeAs<ControllerNode>(graph, from->srcNode).controllerOf(from->srcPort);
    } else {
      const auto& follower = nodeAs<EnvelopeFollowerNode>(graph, wire->srcNode);
      modulator.attack = follower.attack();
      modulator.release = follower.release();
    }
    found.push_back(modulator);
  }
  return found;
}

std::vector<Control> modulatorControls(const Workspace& project, NodeId track,
                                       const Control& control,
                                       const Modulator& modulator) {
  const auto& path = control.input.path;
  const auto& graph = project.graphAt(path);
  const auto name = modulatorName(control, modulator.number);
  const auto& depth = depthKindOf(*control.kind);
  std::vector<Control> controls;
  if (modulator.kind == ModulatorKind::Lfo) {
    const auto& lfo = nodeAs<LfoNode>(graph, modulator.node);
    controls.push_back(controlAt(project, track, depth, name + ".depth",
                                 {path, modulator.node, lfo.depth()}));
    controls.push_back(controlAt(project, track, kRate, name + ".rate",
                                 {path, modulator.node, lfo.rate()}));
  } else if (modulator.kind == ModulatorKind::Controller) {
    const auto& product = nodeAs<ProductNode>(graph, modulator.node);
    controls.push_back(controlAt(project, track, depth, name + ".depth",
                                 {path, modulator.node, product.by()}));
  } else {
    const auto& follower = nodeAs<EnvelopeFollowerNode>(graph, modulator.node);
    controls.push_back(controlAt(project, track, depth, name + ".depth",
                                 {path, modulator.node, follower.depth()}));
  }
  return controls;
}

void appendModulatorControls(const Workspace& project, NodeId track,
                             const Control& control, std::vector<Control>& out) {
  for (const auto& modulator : modulatorsOf(project, control))
    for (auto& own : modulatorControls(project, track, control, modulator)) {
      out.push_back(own);
      appendModulatorControls(project, track, own, out);
    }
}

bool leadsIntoInstrument(const Workspace& project, NodeId track, const Control& control) {
  // Found by wires, as its controls are, so a project stripped of its
  // annotations refuses alike; by the role only where no clips play one.
  auto instrument = controlledInstrument(project, track);
  if (!instrument) instrument = instrumentOf(project, track);
  if (!instrument) return false;
  const auto& path = control.input.path;
  if (path.size() > 1 && path[0] == track && path[1] == *instrument) return true;
  if (path != GraphPath{track}) return false;
  const auto& graph = project.graphAt(path);
  std::vector<NodeId> next{control.input.node};
  std::set<NodeId> seen;
  while (!next.empty()) {
    const auto node = next.back();
    next.pop_back();
    if (node == *instrument) return true;
    if (!seen.insert(node).second) continue;
    for (const auto& wire : graph.connectionsOf(node))
      if (wire.srcNode == node) next.push_back(wire.dstNode);
  }
  return false;
}

std::size_t addModulator(Workspace& project, NodeId track, const Control& control,
                         ModulatorKind kind) {
  if (kind == ModulatorKind::Controller)
    throw std::logic_error("mod: a controller modulation names its controller");
  if (control.shape == Control::Shape::Absent || control.shape == Control::Shape::Unknown)
    throw std::invalid_argument(control.refusal);
  const auto trackName = nameOf(project, {}, track);
  const auto& path = control.input.path;
  std::optional<Heard> heard;
  if (kind == ModulatorKind::Follower) {
    if (leadsIntoInstrument(project, track, control))
      throw std::invalid_argument("mod: a follower hears " + trackName +
                                  "'s instrument, which " + control.name + " feeds");
    heard = heardBy(project, track);
    if (!heard || path != GraphPath{track})
      throw std::invalid_argument("mod: " + trackName +
                                  " has no instrument output beside " + control.name +
                                  " for a follower to hear");
  }
  const auto transport = transportInOf(project.graphAt(path));
  if (transport == kNoNode)
    throw std::invalid_argument("mod: " + trackName +
                                " needs exactly one transport input beside " +
                                control.name);

  buildChain(project, track, control);
  const auto chained = controlNamed(project, track, control.name);
  if (!chained || chained->shape != Control::Shape::Chained)
    throw std::logic_error("mod: " + control.name + " has no chain after building one");
  const auto& graph = project.graphAt(path);
  const auto transportPort = nodeAs<BoundaryNode>(graph, transport).port();
  const auto depth = project.addNode<ConstFloatNode>(path, 0.0f);
  const auto depthOut = nodeAs<ConstFloatNode>(graph, depth).value();
  NodeId node = kNoNode;
  PortId out = kNoPort;
  if (kind == ModulatorKind::Lfo) {
    node = project.addNode<LfoNode>(path, LfoNode::Wave::Sine);
    const auto rate =
        project.addNode<ConstFloatNode>(path, static_cast<float>(kRate.resting));
    const auto& lfo = nodeAs<LfoNode>(graph, node);
    project.connect(path, transport, transportPort, node, lfo.transport());
    project.connect(path, rate, nodeAs<ConstFloatNode>(graph, rate).value(), node,
                    lfo.rate());
    project.connect(path, depth, depthOut, node, lfo.depth());
    out = lfo.out();
  } else {
    node = project.addNode<EnvelopeFollowerNode>(path, heard->channels);
    const auto& follower = nodeAs<EnvelopeFollowerNode>(graph, node);
    project.connect(path, transport, transportPort, node, follower.transport());
    project.connect(path, heard->node, heard->port, node, follower.in());
    project.connect(path, depth, depthOut, node, follower.depth());
    out = follower.out();
  }
  const auto input = project.addPorts(path, chained->sum, [](Graph& inner, NodeId sum) {
    static_cast<SumNode&>(inner.node(sum)).appendInput();
  }).at(0);
  project.connect(path, node, out, chained->sum, input);
  return modulatorsOf(project, *controlNamed(project, track, control.name)).size();
}

bool canFollowControllers(const Workspace& project, NodeId track) {
  const auto& graph = project.graphAt({track});
  if (transportInOf(graph) == kNoNode) return false;
  const auto controllers = nodesOf<ControllerNode>(graph).size();
  return controllers == 1 || (controllers == 0 && midiMergesOf(graph).size() == 1);
}

std::size_t addControllerModulator(Workspace& project, NodeId track,
                                   const Control& control,
                                   ControllerNode::Controller controller, float depth) {
  if (control.shape == Control::Shape::Absent || control.shape == Control::Shape::Unknown)
    throw std::invalid_argument(control.refusal);
  if (!ControllerNode::valid(controller))
    throw std::logic_error("mod: no controller " + std::to_string(controller));
  const auto trackName = nameOf(project, {}, track);
  const auto& path = control.input.path;
  if (path != GraphPath{track} || !canFollowControllers(project, track))
    throw std::invalid_argument("mod: " + trackName +
                                " needs one transport input and one MIDI merge beside " +
                                control.name + " for a controller to follow");

  buildChain(project, track, control);
  const auto chained = controlNamed(project, track, control.name);
  if (!chained || chained->shape != Control::Shape::Chained)
    throw std::logic_error("mod: " + control.name + " has no chain after building one");
  const auto& graph = project.graphAt(path);
  // The track's one controller node, made where it has none.
  NodeId follower = kNoNode;
  if (const auto found = nodesOf<ControllerNode>(graph); !found.empty()) {
    follower = found[0];
  } else {
    const auto transport = transportInOf(graph);
    const auto merge = midiMergesOf(graph).at(0);
    follower = project.addNode<ControllerNode>(path);
    const auto& made = nodeAs<ControllerNode>(graph, follower);
    project.connect(path, transport, nodeAs<BoundaryNode>(graph, transport).port(),
                    follower, made.transport());
    project.connect(path, merge, nodeAs<EventMergeNode>(graph, merge).out(), follower,
                    made.midi());
  }
  if (!nodeAs<ControllerNode>(graph, follower).follows(controller))
    project.addPorts(path, follower, [controller](Graph& inner, NodeId node) {
      static_cast<ControllerNode&>(inner.node(node)).follow(controller);
    });
  const auto source = project.addNode<ConstFloatNode>(path, depth);
  const auto product = project.addNode<ProductNode>(path);
  const auto& productNode = nodeAs<ProductNode>(graph, product);
  project.connect(path, follower, nodeAs<ControllerNode>(graph, follower).out(controller),
                  product, productNode.in());
  project.connect(path, source, nodeAs<ConstFloatNode>(graph, source).value(), product,
                  productNode.by());
  const auto input = project.addPorts(path, chained->sum, [](Graph& inner, NodeId sum) {
    static_cast<SumNode&>(inner.node(sum)).appendInput();
  }).at(0);
  project.connect(path, product, productNode.out(), chained->sum, input);
  return modulatorsOf(project, *controlNamed(project, track, control.name)).size();
}

void removeModulators(Workspace& project, NodeId track, const Control& control,
                      const std::vector<std::size_t>& numbers) {
  const auto modulators = modulatorsOf(project, control);
  const auto& path = control.input.path;
  const auto& graph = project.graphAt(path);
  // What goes: each modulator, and every node that feeds only what goes, but
  // a boundary or a supernode (the track's transport input, its instrument).
  std::set<NodeId> going;
  std::vector<PortId> inputs;
  for (const auto number : numbers) {
    const auto& modulator = numbered(project, track, control, modulators, number);
    going.insert(modulator.node);
    inputs.push_back(modulator.sumInput);
  }
  for (bool grew = true; grew;) {
    grew = false;
    for (const auto node : std::vector<NodeId>(going.begin(), going.end()))
      for (const auto& wire : graph.connectionsOf(node)) {
        const auto from = wire.srcNode;
        if (wire.dstNode != node || going.count(from)) continue;
        const auto& source = graph.node(from);
        if (dynamic_cast<const BoundaryNode*>(&source) ||
            dynamic_cast<const Supernode*>(&source))
          continue;
        const auto feeds = graph.connectionsOf(from);
        if (std::all_of(feeds.begin(), feeds.end(), [&](const Connection& each) {
              return each.srcNode != from || going.count(each.dstNode);
            })) {
          going.insert(from);
          grew = true;
        }
      }
  }
  // A controller node that stays stops following a controller whose output
  // feeds only what goes.
  std::vector<std::pair<NodeId, PortId>> unfollowed;
  for (const auto id : nodesOf<ControllerNode>(graph)) {
    if (going.count(id)) continue;
    const auto& node = nodeAs<ControllerNode>(graph, id);
    for (const auto controller : node.followed()) {
      const auto out = node.out(controller);
      bool fedGoing = false, fedOther = false;
      for (const auto& wire : graph.connectionsOf(id, out))
        if (wire.srcNode == id && wire.srcPort == out)
          (going.count(wire.dstNode) ? fedGoing : fedOther) = true;
      if (fedGoing && !fedOther) unfollowed.emplace_back(id, out);
    }
  }
  for (const auto node : going) project.deleteNodeWithConnections(path, node);
  for (const auto& [node, out] : unfollowed) project.removePort(path, node, out);
  for (const auto input : inputs) project.removePort(path, control.sum, input);
}

bool setWave(Workspace& project, NodeId track, const Control& control,
             std::size_t number, LfoNode::Wave wave) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator =
      lfoNumbered(project, track, control, modulators, number, "wave");
  if (modulator.wave == wave) return false;
  const auto step = [](LfoNode::Wave to) {
    return [to](Graph& graph, NodeId node) {
      static_cast<LfoNode&>(graph.node(node)).setWave(to);
    };
  };
  project.changeSetting(control.input.path, modulator.node, step(wave),
                        step(modulator.wave));
  return true;
}

std::optional<LfoNode::Length> lfoLengthNamed(std::string_view word) {
  for (const auto& [beats, name] : kStraightLengths)
    for (const char mark : {'\0', '.', 't'}) {
      std::string spelled = name;
      if (mark) spelled += mark;
      if (word == spelled) return LfoNode::Length::beats(feltLength(beats, mark));
    }
  // Milliseconds: a plain decimal, digits first and no exponent, then "ms".
  if (word.size() < 3 || !word.ends_with("ms") || word[0] < '0' || word[0] > '9')
    return std::nullopt;
  const auto number = word.substr(0, word.size() - 2);
  double milliseconds = 0;
  const auto end = number.data() + number.size();
  const auto read =
      std::from_chars(number.data(), end, milliseconds, std::chars_format::fixed);
  const auto length = LfoNode::Length::milliseconds(milliseconds);
  if (read.ec != std::errc{} || read.ptr != end || !LfoNode::validLength(length))
    return std::nullopt;
  return length;
}

std::string lfoLengthWord(const LfoNode::Length& length) {
  if (length.unit == LfoNode::Length::Unit::Milliseconds)
    return formatNumber(length.amount) + "ms";
  for (const auto& [beats, name] : kStraightLengths)
    for (const char mark : {'\0', '.', 't'})
      if (feltLength(beats, mark) == length.amount)
        return mark ? std::string(name) + mark : std::string(name);
  return formatNumber(length.amount);
}

std::string lfoLengthText(const LfoNode::Length& length) {
  if (length.unit == LfoNode::Length::Unit::Milliseconds)
    return formatNumber(length.amount) + " ms";
  return lfoLengthWord(length) + (length.amount > 1.0 ? " beats" : " beat");
}

bool setLfoLength(Workspace& project, NodeId track, const Control& control,
                  std::size_t number, const LfoNode::Length& length) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator =
      lfoNumbered(project, track, control, modulators, number, "length");
  if (!LfoNode::validLength(length))
    throw std::invalid_argument("mod: " + std::string(kLfoLengths) + ": " +
                                lfoLengthWord(length));
  if (modulator.length == length) return false;
  const auto step = [](LfoNode::Length to) {
    return [to](Graph& graph, NodeId node) {
      static_cast<LfoNode&>(graph.node(node)).setLength(to);
    };
  };
  project.changeSetting(control.input.path, modulator.node, step(length),
                        step(modulator.length));
  return true;
}

bool setLfoPhase(Workspace& project, NodeId track, const Control& control,
                 std::size_t number, double degrees) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator =
      lfoNumbered(project, track, control, modulators, number, "phase");
  if (!LfoNode::validPhase(degrees))
    throw std::invalid_argument("mod: a phase is from 0 to 360 degrees");
  if (modulator.phase == degrees) return false;
  const auto step = [](double to) {
    return [to](Graph& graph, NodeId node) {
      static_cast<LfoNode&>(graph.node(node)).setPhase(to);
    };
  };
  project.changeSetting(control.input.path, modulator.node, step(degrees),
                        step(modulator.phase));
  return true;
}

const char* followerTimeName(FollowerTime time) {
  return time == FollowerTime::Attack ? "attack" : "release";
}

bool setFollowerTime(Workspace& project, NodeId track, const Control& control,
                     std::size_t number, FollowerTime time, double milliseconds) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator = numbered(project, track, control, modulators, number);
  const std::string what = followerTimeName(time);
  if (modulator.kind != ModulatorKind::Follower)
    throw std::invalid_argument(
        "mod: " + nameOf(project, {}, track) + ' ' + modulatorName(control, number) +
        (modulator.kind == ModulatorKind::Lfo ? " is an lfo" : " is a controller") +
        ", which has no " + what);
  if (!EnvelopeFollowerNode::validTime(milliseconds))
    throw std::invalid_argument("mod: " + what + " is from 0 to " +
                                formatNumber(EnvelopeFollowerNode::kLongest) + " ms");
  const double held =
      time == FollowerTime::Attack ? modulator.attack : modulator.release;
  if (held == milliseconds) return false;
  const auto step = [time](double to) {
    return [time, to](Graph& graph, NodeId node) {
      auto& follower = static_cast<EnvelopeFollowerNode&>(graph.node(node));
      if (time == FollowerTime::Attack) follower.setAttack(to);
      else follower.setRelease(to);
    };
  };
  project.changeSetting(control.input.path, modulator.node, step(milliseconds),
                        step(held));
  return true;
}

} // namespace modular::daw
