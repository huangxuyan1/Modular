#pragma once

#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "modular/Graph.h"

namespace modular {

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
// std::invalid_argument when the graph holds no such node or port. So an entry
// whose node or port has gone can be neither read, listed nor saved, whichever
// call removed it. deleteNodeWithConnections() erases a node's entries at once.
// An entry orphaned by a removal made directly on graph() stays out of reach
// because an id is not minted twice; do not replace graph(), or restore a
// removed id into it, on a workspace that already holds annotations.
class Workspace {
public:
  Graph& graph() { return graph_; }
  const Graph& graph() const { return graph_; }

  // Adds the entry, or replaces the value of the entry with the same key.
  // Throws on a key without a prefix: "app.key" with both sides non-empty.
  void setAnnotation(NodeId node, const std::string& key, std::string value);
  void setAnnotation(NodeId node, PortId port, const std::string& key, std::string value);

  std::optional<std::string> annotation(NodeId node, const std::string& key) const;
  std::optional<std::string> annotation(NodeId node, PortId port,
                                        const std::string& key) const;

  // Returns whether there was such an entry.
  bool removeAnnotation(NodeId node, const std::string& key);
  bool removeAnnotation(NodeId node, PortId port, const std::string& key);

  // The node's own entries, then those of its ports in ascending port id, each
  // group ordered by key. Save writes them in this order.
  std::vector<Annotation> annotations(NodeId node) const;

  // Explicitly opted into by a client. Primitive Graph removal stays RESTRICT.
  // The node's annotations and those of its ports go in the same edit.
  void deleteNodeWithConnections(NodeId node);

private:
  using Target = std::tuple<NodeId, PortId, std::string>;
  void requireTarget(NodeId node, PortId port) const;

  Graph graph_;
  std::map<Target, std::string> annotations_;
};

} // namespace modular
