#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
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

// One step of a setting change: given the graph that holds the node, and the
// node's id. See Workspace::changeSetting().
using SettingStep = std::function<void(Graph& graph, NodeId node)>;

// Owns an authored graph and, beside it, the annotations apps keep on its nodes
// and ports (ADR-0005), and the journal of what each batch of edits changed
// (ADR-0010). Topology is always read from Graph; an annotation is tied to its
// node or port by identity only, and never changes what an Engine does. Undo,
// redo and a rollback are structural edits like any other: an Engine built
// before one never processes again (see Engine.h).
//
// Every call below names a node, or a node and one of its ports, and throws
// std::invalid_argument when the graph holds no such node or port. A node
// inside a supernode is named by its graph path and its id; the calls without
// a path name a node of the top graph. So an entry whose node or port has gone
// can be neither read, listed nor saved, whichever call removed it. The edit
// calls that remove a node or a port take its entries with it, and a
// supernode's take those of every node inside it.
//
// Edit calls and the journal. The edit calls below are the way an app changes
// a project: between beginBatch() and commitBatch() each one is recorded, and
// the batch then commits whole or rolls back whole, and can be undone and
// redone. Every edit call either makes its whole change or throws having made
// none, so a batch can always be rolled back after one threw. The exception is
// std::logic_error, which marks a step of the caller's that broke its rule:
// what that step did stays done and is not recorded. An edit call
// made with no batch open is applied and not recorded, and it empties the
// journal, which would otherwise describe a project that no longer exists.
// An edit made on graph() or on a node directly is never recorded: the journal
// cannot see it, and an undo or redo across it may be refused part-way, in
// which case the project is put back as it stood and the call throws. Do not
// replace graph(), or restore a removed id into it, on a workspace that holds
// annotations or a journal.
class Workspace {
public:
  Workspace();
  ~Workspace();
  Workspace(Workspace&&);
  // Replaces everything, the journal included: the one the target held is gone.
  Workspace& operator=(Workspace&&);

  Graph& graph() { return graph_; }
  const Graph& graph() const { return graph_; }

  // The graph a path leads to: the top graph for an empty path. Throws
  // std::invalid_argument if the path leads through anything but supernodes.
  Graph& graphAt(const GraphPath& path);
  const Graph& graphAt(const GraphPath& path) const;

  // --- Batches, undo and redo ------------------------------------------------
  //
  // A batch is one step of undo. Its label is opaque text the caller reads
  // back from undo() and redo(). Its merge key, when not empty, joins it to
  // the batch committed just before it if that one has the same key, as one
  // step under the later label: a run of batches from one gesture. Nothing
  // joins a step once undo or redo has walked it, and nothing else ends a
  // run, so each gesture needs a key of its own.
  //
  // One batch at a time: beginBatch() with one open, commitBatch() and
  // rollbackBatch() with none, and undo(), redo() and clearJournal() with one
  // open all throw std::logic_error and change nothing.
  void beginBatch(std::string label = {}, std::string mergeKey = {});
  // Keeps the batch as the newest undo step and drops whatever could have
  // been redone. A batch that recorded nothing is no step and drops nothing.
  void commitBatch();
  // Plays the open batch backwards and forgets it: the project is as it was
  // at beginBatch(), each graph's id counter included.
  void rollbackBatch();
  bool batchOpen() const;

  // Plays the newest committed batch backwards, or the newest undone one
  // forwards, and returns its label; nullopt when there is none. A node a
  // batch removed or added is kept alive here, so it returns as the same
  // object with its id, its ports' ids, its content and its annotations; a
  // graph's id counter returns to what it was, so the saved project is the
  // same bytes. Ids a batch minted are therefore minted again once it is
  // undone and then dropped, or rolled back: keep no id from such a batch.
  std::optional<std::string> undo();
  std::optional<std::string> redo();
  bool canUndo() const;
  bool canRedo() const;
  // Forgets every step. The journal is never saved, and a workspace that Open
  // built starts with none.
  void clearJournal();

  // --- Edit calls: nodes, wires, ports and settings --------------------------

  // Adds one node to the graph at `path`: T's constructor takes that graph
  // first, then the arguments. Undo takes the node out and redo puts the same
  // object back.
  template <class T, class... Args>
  NodeId addNode(const GraphPath& path, Args&&... args) {
    return addNode(path, [&](Graph& graph) {
      return graph.addNode<T>(std::forward<Args>(args)...);
    });
  }
  // The same for a node built some other way: `build` adds exactly one node to
  // the graph it is given and returns its id, and changes nothing else in the
  // project. A supernode may be filled inside it. If it throws after adding
  // its node, the node is recorded all the same, so a rollback removes it, and
  // the throw is passed on. Throws std::logic_error if it added no node and
  // returned, or added more than one.
  NodeId addNode(const GraphPath& path, const std::function<NodeId(Graph&)>& build);

  // RESTRICT, as Graph::removeNode(): throws if a wire in the node's own graph
  // still names it. The node's annotations, its ports' and those of everything
  // inside a supernode go with it and return with it.
  //
  // Removing a boundary node takes a port off its supernode's face, and the
  // inner graph cannot see the wires on that port in the graph holding the
  // supernode. They are cut in the same edit and returned, so one undo brings
  // back the port and its wires (ADR-0004, 2026-11-15). For any other node the
  // result is empty.
  std::vector<Connection> removeNode(const GraphPath& path, NodeId node);

  // Graph::connect() and Graph::disconnect() in the graph at `path`. An
  // undone cut puts the wire back at its place among the graph's wires.
  void connect(const GraphPath& path, NodeId srcNode, PortId srcPort, NodeId dstNode,
               PortId dstPort);
  void disconnect(const GraphPath& path, NodeId dstNode, PortId dstPort);

  // Adds ports to a node. A node adds its own ports, each kind in its own way,
  // so the caller supplies the step that does it; it must only add ports.
  // Returns the new ids, inputs first. Undo removes them and redo puts the
  // same ids back, each time telling the node (Node::portRemoved,
  // Node::portRestored). If the step throws, the ports it had added by then
  // are recorded all the same, so a rollback removes them, and the throw is
  // passed on. Throws std::logic_error if the step removed a port.
  std::vector<PortId> addPorts(const GraphPath& path, NodeId node,
                               const SettingStep& add);

  // RESTRICT, as Graph::removePort(). The port's annotations go with it. Undo
  // puts the port back with its id where it was and tells the node
  // (Node::portRestored); what the node kept about the port is the node's to
  // keep.
  void removePort(const GraphPath& path, NodeId node, PortId port);

  // Changes something a node holds that is neither a port nor a wire. The
  // workspace does not know what: it runs `apply` now and on redo, and
  // `revert` on undo and rollback, each with the graph that holds the node and
  // the node's id. `apply` either makes its whole change or throws having made
  // none; a throw is passed on and nothing is recorded. Neither step may add
  // or remove a port (std::logic_error): use addPorts() and removePort().
  void changeSetting(const GraphPath& path, NodeId node, SettingStep apply,
                     SettingStep revert);

  // Unwires the node in its own graph, then removes it with removeNode(): the
  // opt-in a client asks for by name, while removeNode() stays RESTRICT.
  void deleteNodeWithConnections(NodeId node);
  void deleteNodeWithConnections(const GraphPath& path, NodeId node);

  // --- Edit calls: annotations ------------------------------------------------

  // Adds the entry, or replaces the value of the entry with the same key.
  // Writing the value an entry already has changes nothing and records nothing.
  // Throws on a key without a prefix: "app.key" with both sides non-empty.
  void setAnnotation(NodeId node, const std::string& key, std::string value);
  void setAnnotation(NodeId node, PortId port, const std::string& key, std::string value);
  void setAnnotation(const GraphPath& path, NodeId node, PortId port,
                     const std::string& key, std::string value);

  // Returns whether there was such an entry.
  bool removeAnnotation(NodeId node, const std::string& key);
  bool removeAnnotation(NodeId node, PortId port, const std::string& key);
  bool removeAnnotation(const GraphPath& path, NodeId node, PortId port,
                        const std::string& key);

  // --- Reading annotations ----------------------------------------------------

  std::optional<std::string> annotation(NodeId node, const std::string& key) const;
  std::optional<std::string> annotation(NodeId node, PortId port,
                                        const std::string& key) const;
  std::optional<std::string> annotation(const GraphPath& path, NodeId node, PortId port,
                                        const std::string& key) const;

  // The node's own entries, then those of its ports in ascending port id, each
  // group ordered by key. Save writes them in this order.
  std::vector<Annotation> annotations(NodeId node) const;
  std::vector<Annotation> annotations(const GraphPath& path, NodeId node) const;

private:
  using Target = std::tuple<GraphPath, NodeId, PortId, std::string>;
  struct Journal; // the batches and their steps: Workspace.cpp
  const Node& requireTarget(const GraphPath& path, NodeId node, PortId port) const;

  Graph graph_;
  std::map<Target, std::string> annotations_;
  std::unique_ptr<Journal> journal_; // null until the first batch
};

} // namespace modular
