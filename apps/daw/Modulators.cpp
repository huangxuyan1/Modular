#include "Modulators.h"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <typeinfo>

#include "Mixer.h"
#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/ValueNodes.h"

namespace modular::daw {
namespace {

using nodes::ConstFloatNode;
using nodes::EnvelopeFollowerNode;
using nodes::GainNode;
using nodes::LfoNode;
using nodes::SumNode;

constexpr double kHighestFloat = std::numeric_limits<float>::max();

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

const ControlKind kRate{"rate", "per beat", LfoNode::kSlowest, LfoNode::kFastest, 1.0,
                        false, UnitNode::None, nullptr};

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

// The modulator kind of a node, if it is one.
std::optional<ModulatorKind> kindOf(const Node& node) {
  if (typeid(node) == typeid(LfoNode)) return ModulatorKind::Lfo;
  if (typeid(node) == typeid(EnvelopeFollowerNode)) return ModulatorKind::Follower;
  return std::nullopt;
}

// The output of a node of a modulator kind.
PortId outOf(const Graph& graph, NodeId node) {
  const auto kind = kindOf(graph.node(node));
  if (!kind) throw std::logic_error("mod: the node is no modulator");
  if (*kind == ModulatorKind::Lfo) return nodeAs<LfoNode>(graph, node).out();
  return nodeAs<EnvelopeFollowerNode>(graph, node).out();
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

} // namespace

std::string modulatorName(const Control& control, std::size_t number) {
  return control.name + ".mod" + std::to_string(number);
}

const char* modulatorKindName(ModulatorKind kind) {
  return kind == ModulatorKind::Lfo ? "lfo" : "follower";
}

std::optional<ModulatorKind> modulatorKindNamed(std::string_view word) {
  if (word == "lfo") return ModulatorKind::Lfo;
  if (word == "follower") return ModulatorKind::Follower;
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
    if (!kindOf(graph.node(wire->srcNode))) return false;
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
    const auto kind = kindOf(graph.node(wire->srcNode));
    if (!kind) continue;
    Modulator modulator;
    modulator.kind = *kind;
    modulator.number = found.size() + 1;
    modulator.node = wire->srcNode;
    modulator.sumInput = sum.in(i);
    if (*kind == ModulatorKind::Lfo) {
      modulator.wave = nodeAs<LfoNode>(graph, wire->srcNode).wave();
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
  const auto instrument = instrumentOf(project, track);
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
  for (const auto node : going) project.deleteNodeWithConnections(path, node);
  for (const auto input : inputs) project.removePort(path, control.sum, input);
}

bool setWave(Workspace& project, NodeId track, const Control& control,
             std::size_t number, LfoNode::Wave wave) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator = numbered(project, track, control, modulators, number);
  if (modulator.kind != ModulatorKind::Lfo)
    throw std::invalid_argument("mod: " + nameOf(project, {}, track) + ' ' +
                                modulatorName(control, number) +
                                " is a follower, which has no wave");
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

const char* followerTimeName(FollowerTime time) {
  return time == FollowerTime::Attack ? "attack" : "release";
}

bool setFollowerTime(Workspace& project, NodeId track, const Control& control,
                     std::size_t number, FollowerTime time, double milliseconds) {
  const auto modulators = modulatorsOf(project, control);
  const auto& modulator = numbered(project, track, control, modulators, number);
  const std::string what = followerTimeName(time);
  if (modulator.kind != ModulatorKind::Follower)
    throw std::invalid_argument("mod: " + nameOf(project, {}, track) + ' ' +
                                modulatorName(control, number) +
                                " is an lfo, which has no " + what);
  if (!EnvelopeFollowerNode::validTime(milliseconds))
    throw std::invalid_argument(
        "mod: " + what + " is from 0 to " +
        std::to_string(static_cast<int>(EnvelopeFollowerNode::kLongest)) + " ms");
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
