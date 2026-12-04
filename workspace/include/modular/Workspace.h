#pragma once

#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "modular/Graph.h"

namespace modular {

// The supernodes that lead from the workspace's top graph to the graph holding
// a node, outermost first, each by its id in the graph that holds it. Empty for
// a node of the top graph. The node's own id belongs to the innermost graph.
using GraphPath = std::vector<NodeId>;

// One entry an app keeps on a node, or on one of that node's ports. The key
// starts with the app's own prefix and a dot, such as "graph-editor.position".
// The value is opaque text: the workspace stores it and never reads it.
struct Annotation {
  PortId port = kNoPort; // kNoPort: the entry is on the node itself
  std::string key;
  std::string value;
  friend bool operator==(const Annotation&, const Annotation&) = default;
};

// Owns an authored graph and, beside it, the annotations apps keep on its nodes
// and ports (ADR-0005). Topology is always read from Graph; an annotation is
// tied to its node or port by identity only, and never changes what an Engine
// does. Clients must release any Engine borrowing graph() before structural
// edits.
//
// Every call below names a node, or a node and one of its ports, and throws
// std::invalid_argument when the graph holds no such node or port. A node
// inside a supernode is named by its graph path and its id; the calls without
// a path name a node of the top graph. So an entry
// whose node or port has gone can be neither read, listed nor saved, whichever
// call removed it. deleteNodeWithConnections() erases a node's entries at once,
// and a supernode's take those of every node inside it with them.
// An entry orphaned by a removal made directly on graph() stays out of reach
// because an id is not minted twice; do not replace graph(), or restore a
// removed id into it, on a workspace that already holds annotations. The same
// holds for a supernode's inner graph: no call here deletes a node inside one
// yet, so a node removed from it directly leaves its entries out of reach.
class Workspace {
public:
  Graph& graph() { return graph_; }
  const Graph& graph() const { return graph_; }

  // Adds the entry, or replaces the value of the entry with the same key.
  // Throws on a key without a prefix: "app.key" with both sides non-empty.
  void setAnnotation(NodeId node, const std::string& key, std::string value);
  void setAnnotation(NodeId node, PortId port, const std::string& key, std::string value);
  void setAnnotation(const GraphPath& path, NodeId node, PortId port,
                     const std::string& key, std::string value);

  std::optional<std::string> annotation(NodeId node, const std::string& key) const;
  std::optional<std::string> annotation(NodeId node, PortId port,
                                        const std::string& key) const;
  std::optional<std::string> annotation(const GraphPath& path, NodeId node, PortId port,
                                        const std::string& key) const;

  // Returns whether there was such an entry.
  bool removeAnnotation(NodeId node, const std::string& key);
  bool removeAnnotation(NodeId node, PortId port, const std::string& key);
  bool removeAnnotation(const GraphPath& path, NodeId node, PortId port,
                        const std::string& key);

  // The node's own entries, then those of its ports in ascending port id, each
  // group ordered by key. Save writes them in this order.
  std::vector<Annotation> annotations(NodeId node) const;
  std::vector<Annotation> annotations(const GraphPath& path, NodeId node) const;

  // Explicitly opted into by a client. Primitive Graph removal stays RESTRICT.
  // The node's annotations and those of its ports go in the same edit, and
  // for a supernode those of everything inside it, to any depth.
  void deleteNodeWithConnections(NodeId node);

private:
  using Target = std::tuple<GraphPath, NodeId, PortId, std::string>;
  const Node& requireTarget(const GraphPath& path, NodeId node, PortId port) const;

  Graph graph_;
  std::map<Target, std::string> annotations_;
};

} // namespace modular
