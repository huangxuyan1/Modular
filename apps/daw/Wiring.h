#pragma once

#include <optional>
#include <typeinfo>
#include <utility>

#include "modular/Graph.h"
#include "modular/Workspace.h"

// What the DAW's small-node shapes, a track's mixer strip (Mixer.h) and an
// instrument's level stage (Project.h), share: they are found by their chains
// of wires alone, and built either in a graph not yet in the project or
// through the workspace's edit calls.
namespace modular::daw {

// The node feeding the input, if exactly one wire comes in and its node is a T.
template <class T>
std::optional<NodeId> feeder(const Graph& graph, NodeId node, PortId port) {
  const auto wires = graph.connectionsOf(node, port);
  std::optional<NodeId> found;
  for (const auto& wire : wires) {
    if (wire.dstNode != node || wire.dstPort != port) continue;
    if (found || typeid(graph.node(wire.srcNode)) != typeid(T)) return std::nullopt;
    found = wire.srcNode;
  }
  return found;
}

// Nodes and wires made in a plain graph, for contents not yet in the project.
struct PlainEdit {
  Graph& target;
  const Graph& graph() const { return target; }
  template <class T, class... Args>
  NodeId add(Args&&... args) {
    return target.addNode<T>(std::forward<Args>(args)...);
  }
  void connect(NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
    target.connect(src, srcPort, dst, dstPort);
  }
};

// The same made through the workspace's edit calls, in the graph at `path`.
struct JournalEdit {
  Workspace& project;
  GraphPath path;
  const Graph& graph() const { return project.graphAt(path); }
  template <class T, class... Args>
  NodeId add(Args&&... args) {
    return project.addNode<T>(path, std::forward<Args>(args)...);
  }
  void connect(NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
    project.connect(path, src, srcPort, dst, dstPort);
  }
};

} // namespace modular::daw
