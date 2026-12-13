#include "Transport.h"

#include <algorithm>
#include <stdexcept>
#include <typeinfo>
#include <utility>

#include "Project.h"

namespace modular::daw {
namespace {

using nodes::LoopNode;
using nodes::TimerNode;
namespace subtype = nodes::subtype;

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

bool isTransportPort(const PortSpec& port) {
  return port.type == PortType::event(subtype::Transport);
}

bool wired(const Graph& graph, NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
  const auto wires = graph.connections();
  return std::any_of(wires.begin(), wires.end(), [&](const Connection& wire) {
    return wire.srcNode == src && wire.srcPort == srcPort && wire.dstNode == dst &&
           wire.dstPort == dstPort;
  });
}

const Supernode* asTransport(const Workspace& project, NodeId node) {
  const auto* supernode = dynamic_cast<const Supernode*>(&project.graph().node(node));
  if (!supernode || project.annotation(node, kRoleKey) != kTransportRole) return nullptr;
  return supernode;
}

} // namespace

NodeId addTransport(Graph& graph, double tempo, double position,
                    std::vector<nodes::TimeSignature> signatures) {
  // Built apart from `graph`, so a refused tempo, position or list adds nothing.
  Graph inner;
  const auto timer = inner.addNode<TimerNode>(tempo);
  auto& timerNode = static_cast<TimerNode&>(inner.node(timer));
  timerNode.setPosition(position);
  timerNode.setSignatures(std::move(signatures));
  const auto loop = inner.addNode<LoopNode>(kNewLoopStart, kNewLoopEnd, false);
  const auto& loopNode = static_cast<const LoopNode&>(inner.node(loop));
  const auto out = inner.addNode<BoundaryNode>(
      BoundaryDirection::Output, PortType::event(subtype::Transport), "transport");
  inner.connect(timer, timerNode.transport(), loop, loopNode.transportIn());
  inner.connect(loop, loopNode.transportOut(), out,
                static_cast<const BoundaryNode&>(inner.node(out)).port());
  const auto id = graph.addNode<Supernode>();
  static_cast<Supernode&>(graph.node(id)).inner() = std::move(inner);
  return id;
}

std::vector<NodeId> transports(const Workspace& project) {
  std::vector<NodeId> found;
  const auto& graph = project.graph();
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(TimerNode) || asTransport(project, id))
      found.push_back(id);
  return found;
}

std::vector<std::string> transportProblems(const Supernode& transport) {
  std::vector<std::string> found;
  const auto counted = [&](std::size_t count, const char* what) {
    if (count != 1)
      found.push_back(std::string("transport: needs exactly one ") + what + ", has " +
                      std::to_string(count));
  };
  const auto outputs = transport.outputs();
  counted(static_cast<std::size_t>(
              std::count_if(outputs.begin(), outputs.end(), isTransportPort)),
          "transport output");
  const auto& inner = transport.inner();
  const auto timers = nodesOf<TimerNode>(inner);
  const auto loops = nodesOf<LoopNode>(inner);
  counted(timers.size(), "timer");
  counted(loops.size(), "loop node");
  if (!found.empty()) return found;

  const auto out = std::find_if(outputs.begin(), outputs.end(), isTransportPort)->id;
  const auto& timer = static_cast<const TimerNode&>(inner.node(timers[0]));
  const auto& loop = static_cast<const LoopNode&>(inner.node(loops[0]));
  if (!wired(inner, timers[0], timer.transport(), loops[0], loop.transportIn()))
    found.push_back("transport: its timer does not feed its loop node");
  if (!wired(inner, loops[0], loop.transportOut(), transport.boundaryFor(out),
             static_cast<const BoundaryNode&>(inner.node(transport.boundaryFor(out)))
                 .port()))
    found.push_back("transport: its loop node does not feed its output");
  return found;
}

std::optional<TransportPlace> transportOf(const Workspace& project) {
  const auto all = transports(project);
  if (all.size() != 1) return std::nullopt;
  const auto node = all[0];
  const auto& graph = project.graph();
  if (typeid(graph.node(node)) == typeid(TimerNode))
    return TransportPlace{
        node, static_cast<const TimerNode&>(graph.node(node)).transport(), {}, node,
        kNoNode};
  const auto& transport = *asTransport(project, node);
  if (!transportProblems(transport).empty()) return std::nullopt;
  const auto outputs = transport.outputs();
  const auto out = std::find_if(outputs.begin(), outputs.end(), isTransportPort)->id;
  return TransportPlace{node, out, {node}, nodesOf<TimerNode>(transport.inner())[0],
                        nodesOf<LoopNode>(transport.inner())[0]};
}

const TimerNode& timerAt(const Workspace& project, const TransportPlace& place) {
  return static_cast<const TimerNode&>(project.graphAt(place.path).node(place.timer));
}

TimerNode& timerAt(Workspace& project, const TransportPlace& place) {
  return static_cast<TimerNode&>(project.graphAt(place.path).node(place.timer));
}

const LoopNode* loopAt(const Workspace& project, const TransportPlace& place) {
  if (place.loop == kNoNode) return nullptr;
  return &static_cast<const LoopNode&>(project.graphAt(place.path).node(place.loop));
}

LoopNode* loopAt(Workspace& project, const TransportPlace& place) {
  if (place.loop == kNoNode) return nullptr;
  return &static_cast<LoopNode&>(project.graphAt(place.path).node(place.loop));
}

std::optional<TransportNodes> transportNodes(Workspace& project) {
  auto& graph = project.graph();
  std::vector<TransportNodes> found;
  for (const auto id : graph.nodeIds()) {
    auto& node = graph.node(id);
    if (typeid(node) == typeid(TimerNode)) {
      found.push_back({&static_cast<TimerNode&>(node), nullptr});
    } else if (auto* supernode = dynamic_cast<Supernode*>(&node)) {
      auto& inner = supernode->inner();
      const auto loops = nodesOf<LoopNode>(inner);
      for (const auto timer : nodesOf<TimerNode>(inner))
        found.push_back({&static_cast<TimerNode&>(inner.node(timer)),
                         loops.size() == 1
                             ? &static_cast<LoopNode&>(inner.node(loops[0]))
                             : nullptr});
    }
  }
  if (found.size() != 1) return std::nullopt;
  return found[0];
}

double heardPosition(const Workspace& project, const TransportPlace& place,
                     bool playing) {
  if (const auto* loop = loopAt(project, place); playing && loop) return loop->position();
  return timerAt(project, place).position();
}

TransportPlace upgradeTransport(Workspace& project) {
  const auto place = transportOf(project);
  if (!place)
    throw std::invalid_argument("loop: the project needs exactly one transport");
  if (place->loop != kNoNode) return *place;

  // What the supernode takes over, read before the timer goes.
  const auto& timer = timerAt(project, *place);
  const double tempo = timer.tempo();
  const double position = timer.position();
  const auto signatures = timer.signatures();
  std::vector<Connection> fed;
  for (const auto& wire : project.graph().connectionsOf(place->timer))
    if (wire.srcNode == place->timer) fed.push_back(wire);

  for (const auto& wire : fed) project.disconnect({}, wire.dstNode, wire.dstPort);
  project.removeNode({}, place->timer); // kept by the journal for undo
  const auto node = project.addNode(
      {}, [&](Graph& top) { return addTransport(top, tempo, position, signatures); });
  project.setAnnotation(node, kRoleKey, kTransportRole);
  const auto upgraded = transportOf(project);
  if (!upgraded) throw std::logic_error("loop: the new transport is not one");
  for (const auto& wire : fed)
    project.connect({}, node, upgraded->out, wire.dstNode, wire.dstPort);
  return *upgraded;
}

} // namespace modular::daw
