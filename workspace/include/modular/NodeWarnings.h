#pragma once

#include <string>
#include <utility>
#include <vector>

#include "modular/Graph.h"
#include "modular/Supernode.h"

namespace modular {

// One thing a node says about itself (Node::warnings()), and where that node
// is. The graph path names the supernodes that enclose it, outermost first,
// each by its id in the graph holding it; it is empty for a node of the graph
// that was asked. The node's id belongs to the innermost of those graphs.
struct NodeWarning {
  std::vector<NodeId> path;
  NodeId node = kNoNode;
  std::string text;
};

// Every warning of every node in a graph, the inner graphs of its supernodes
// included, to any depth. Nodes come in graph order, an inner graph's where its
// supernode stands, and one node's warnings in the order it gave them. Derived
// on every call and never saved. Call it on the authoring thread; it may run
// while an Engine processes the graph, as Node::warnings() allows.
inline std::vector<NodeWarning> nodeWarnings(const Graph& graph) {
  std::vector<NodeWarning> found;
  std::vector<NodeId> path;
  const auto visit = [&](const auto& self, const Graph& current) -> void {
    for (const auto id : current.nodeIds()) {
      const auto& node = current.node(id);
      for (auto& text : node.warnings()) found.push_back({path, id, std::move(text)});
      if (const auto* supernode = dynamic_cast<const Supernode*>(&node)) {
        path.push_back(id);
        self(self, supernode->inner());
        path.pop_back();
      }
    }
  };
  visit(visit, graph);
  return found;
}

} // namespace modular
