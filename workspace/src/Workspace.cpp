#include "modular/Workspace.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <stdexcept>
#include <utility>

#include "modular/Supernode.h"

namespace modular {
namespace {

// A node's own entries sort before its ports' because no port id is lower.
static_assert(kNoPort == 0);

bool hasPort(const Node& node, PortId port) {
  const auto named = [port](const PortSpec& spec) { return spec.id == port; };
  return std::ranges::any_of(node.inputs(), named) ||
         std::ranges::any_of(node.outputs(), named);
}

void requirePrefixed(const std::string& key) {
  const auto dot = key.find('.');
  if (dot == std::string::npos || dot == 0 || dot + 1 == key.size())
    throw std::invalid_argument("annotation: key needs an app prefix");
}

std::vector<PortId> idsOf(std::span<const PortSpec> ports) {
  std::vector<PortId> ids;
  for (const PortSpec& port : ports) ids.push_back(port.id);
  return ids;
}

bool startsWith(const GraphPath& path, const GraphPath& prefix) {
  return path.size() >= prefix.size() &&
         std::equal(prefix.begin(), prefix.end(), path.begin());
}

// The port a boundary node exposes on its supernode, or kNoPort for any other
// node. Its wires are in the graph that holds the supernode.
PortId exposedBy(const Node& node) {
  const auto* boundary = dynamic_cast<const BoundaryNode*>(&node);
  return boundary ? boundary->port() : kNoPort;
}

} // namespace

// What the journal keeps. A step is one edit call's change, with what playing
// it backwards needs; a batch is the steps between a begin and a commit.
struct Workspace::Journal {
  enum class Kind {
    AddNode, RemoveNode, Connect, Disconnect, AddPort, RemovePort, Setting, Annotation
  };
  using Entry = std::pair<Target, std::string>;

  struct Step {
    Kind kind;
    GraphPath path;       // the graph the change is in
    NodeId node = kNoNode;
    // The graph's id counter on either side of the step. They differ only for
    // a step that minted, and those set the counter when they are replayed.
    std::uint64_t nextBefore = 0;
    std::uint64_t nextAfter = 0;
    std::shared_ptr<Node> held; // the node, while it is out of the graph
    std::vector<Entry> entries; // the annotations out with a node or a port
    Connection wire{};
    std::size_t position = 0; // the wire's place among the graph's wires
    RemovedPort port;
    SettingStep apply;
    SettingStep revert;
    Target target; // an annotation, and its value on either side
    std::optional<std::string> before;
    std::optional<std::string> after;
  };

  struct Batch {
    std::string label;
    std::string key;
    std::vector<Step> steps;
  };

  std::optional<Batch> open;
  std::vector<Batch> done;   // committed, oldest first: undo takes the last
  std::vector<Batch> undone; // undone, oldest first: redo takes the last
  bool joinable = false;     // whether the newest done batch may still be joined

  void clear() {
    done.clear();
    undone.clear();
    joinable = false;
  }

  // Moves out every entry from `from` on while `belongs` holds.
  template <class Belongs>
  static void takeEntries(Workspace& workspace, const Target& from, Belongs belongs,
                          std::vector<Entry>& into) {
    auto& all = workspace.annotations_;
    auto at = all.lower_bound(from);
    while (at != all.end() && belongs(at->first)) {
      into.emplace_back(at->first, std::move(at->second));
      at = all.erase(at);
    }
  }

  static void putEntries(Workspace& workspace, std::vector<Entry>& entries) {
    for (auto& entry : entries) workspace.annotations_.insert(std::move(entry));
    entries.clear();
  }

  // The node leaves its graph and stays alive in the step, with its entries,
  // its ports' and those of everything inside a supernode.
  static void takeNode(Workspace& workspace, Step& step) {
    step.held = workspace.graphAt(step.path).removeNode(step.node); // RESTRICT
    takeEntries(workspace, Target{step.path, step.node, kNoPort, {}},
                [&](const Target& target) {
                  return std::get<0>(target) == step.path &&
                         std::get<1>(target) == step.node;
                },
                step.entries);
    GraphPath inside = step.path;
    inside.push_back(step.node);
    takeEntries(workspace, Target{inside, kNoNode, kNoPort, {}},
                [&](const Target& target) {
                  return startsWith(std::get<0>(target), inside);
                },
                step.entries);
  }

  static void putNode(Workspace& workspace, Step& step) {
    workspace.graphAt(step.path).reinsertNode(step.node, std::move(step.held));
    putEntries(workspace, step.entries);
  }

  static void takePort(Workspace& workspace, Step& step) {
    const PortId port = step.port.spec.id;
    step.port = workspace.graphAt(step.path).removePort(step.node, port); // RESTRICT
    takeEntries(workspace, Target{step.path, step.node, port, {}},
                [&](const Target& target) {
                  return std::get<0>(target) == step.path &&
                         std::get<1>(target) == step.node &&
                         std::get<2>(target) == port;
                },
                step.entries);
  }

  static void putPort(Workspace& workspace, Step& step) {
    workspace.graphAt(step.path).reinsertPort(step.node, step.port);
    putEntries(workspace, step.entries);
  }

  static void write(Workspace& workspace, const Target& target,
                    const std::optional<std::string>& value) {
    if (value) workspace.annotations_[target] = *value;
    else workspace.annotations_.erase(target);
  }

  // The step's change, made again or taken back, without the id counter.
  static void act(Workspace& workspace, Step& step, bool forwards) {
    Graph& graph = workspace.graphAt(step.path);
    const Connection& wire = step.wire;
    switch (step.kind) {
    case Kind::AddNode:
      forwards ? putNode(workspace, step) : takeNode(workspace, step);
      break;
    case Kind::RemoveNode:
      forwards ? takeNode(workspace, step) : putNode(workspace, step);
      break;
    case Kind::Connect:
    case Kind::Disconnect:
      if (forwards == (step.kind == Kind::Connect))
        graph.connect(wire.srcNode, wire.srcPort, wire.dstNode, wire.dstPort,
                      step.position);
      else
        step.position = graph.disconnect(wire.dstNode, wire.dstPort);
      break;
    case Kind::AddPort:
      forwards ? putPort(workspace, step) : takePort(workspace, step);
      break;
    case Kind::RemovePort:
      forwards ? takePort(workspace, step) : putPort(workspace, step);
      break;
    case Kind::Setting:
      graph.node(step.node); // the steps are promised a node that is there
      (forwards ? step.apply : step.revert)(graph, step.node);
      break;
    case Kind::Annotation:
      write(workspace, step.target, forwards ? step.after : step.before);
      break;
    }
  }

  // One step either way, whole or not at all. A step that minted ids moves
  // the counter: forwards before its objects go back, because their ids must
  // count as minted; backwards after they have left, because the counter may
  // not sink below an id the graph holds.
  static void play(Workspace& workspace, Step& step, bool forwards) {
    const bool minted = step.nextAfter != step.nextBefore;
    Graph& graph = workspace.graphAt(step.path);
    if (!minted) return act(workspace, step, forwards);
    if (forwards) {
      const auto stood = graph.nextIdentity();
      graph.setNextIdentity(step.nextAfter);
      try {
        act(workspace, step, true);
      } catch (...) {
        graph.setNextIdentity(stood);
        throw;
      }
    } else {
      act(workspace, step, false);
      try {
        graph.setNextIdentity(step.nextBefore);
      } catch (...) {
        act(workspace, step, true);
        throw;
      }
    }
  }

  // Every step of a batch, in order forwards or in reverse backwards. If one
  // refuses, which takes an edit the journal never saw, those already played
  // are played back, so the project stands as it stood, and the refusal is
  // passed on.
  static void play(Workspace& workspace, std::vector<Step>& steps, bool forwards) {
    const auto count = steps.size();
    const auto at = [&](std::size_t played) -> Step& {
      return forwards ? steps[played] : steps[count - 1 - played];
    };
    std::size_t played = 0;
    try {
      for (; played < count; ++played) play(workspace, at(played), forwards);
    } catch (...) {
      try {
        while (played > 0) play(workspace, at(--played), !forwards);
      } catch (...) {
        // Nothing more can be done here; the first refusal is the one to report.
      }
      throw;
    }
  }

  // An edit call's change, already made. With no batch open it is not kept,
  // and neither is anything else: see the class comment.
  static void record(Workspace& workspace, Step step) {
    Journal* journal = workspace.journal_.get();
    if (journal && journal->open) journal->open->steps.push_back(std::move(step));
    else if (journal) journal->clear();
  }
};

Workspace::Workspace() = default;
Workspace::~Workspace() = default;
Workspace::Workspace(Workspace&&) = default;
Workspace& Workspace::operator=(Workspace&&) = default;

Graph& Workspace::graphAt(const GraphPath& path) {
  return const_cast<Graph&>(static_cast<const Workspace*>(this)->graphAt(path));
}

const Graph& Workspace::graphAt(const GraphPath& path) const {
  const Graph* graph = &graph_;
  for (const auto supernode : path) {
    const auto* holder = dynamic_cast<const Supernode*>(&graph->node(supernode));
    if (!holder) throw std::invalid_argument("path: leads through no supernode");
    graph = &holder->inner();
  }
  return *graph;
}

// --- batches, undo and redo -------------------------------------------------------

void Workspace::beginBatch(std::string label, std::string mergeKey) {
  if (batchOpen()) throw std::logic_error("batch: one is already open");
  if (!journal_) journal_ = std::make_unique<Journal>();
  journal_->open = Journal::Batch{std::move(label), std::move(mergeKey), {}};
}

void Workspace::commitBatch() {
  if (!batchOpen()) throw std::logic_error("batch: none is open");
  auto batch = std::move(*journal_->open);
  journal_->open.reset();
  if (batch.steps.empty()) return;
  journal_->undone.clear();
  auto& done = journal_->done;
  if (journal_->joinable && !batch.key.empty() && !done.empty() &&
      done.back().key == batch.key) {
    auto& joined = done.back();
    joined.label = std::move(batch.label);
    for (auto& step : batch.steps) joined.steps.push_back(std::move(step));
  } else {
    done.push_back(std::move(batch));
  }
  journal_->joinable = true;
}

void Workspace::rollbackBatch() {
  if (!batchOpen()) throw std::logic_error("batch: none is open");
  Journal::play(*this, journal_->open->steps, false);
  journal_->open.reset();
}

bool Workspace::batchOpen() const { return journal_ && journal_->open; }
bool Workspace::canUndo() const { return journal_ && !journal_->done.empty(); }
bool Workspace::canRedo() const { return journal_ && !journal_->undone.empty(); }

std::optional<std::string> Workspace::undo() {
  if (batchOpen()) throw std::logic_error("undo: a batch is open");
  if (!canUndo()) return std::nullopt;
  Journal::play(*this, journal_->done.back().steps, false);
  journal_->undone.push_back(std::move(journal_->done.back()));
  journal_->done.pop_back();
  journal_->joinable = false;
  return journal_->undone.back().label;
}

std::optional<std::string> Workspace::redo() {
  if (batchOpen()) throw std::logic_error("redo: a batch is open");
  if (!canRedo()) return std::nullopt;
  Journal::play(*this, journal_->undone.back().steps, true);
  journal_->done.push_back(std::move(journal_->undone.back()));
  journal_->undone.pop_back();
  journal_->joinable = false;
  return journal_->done.back().label;
}

void Workspace::clearJournal() {
  if (batchOpen()) throw std::logic_error("journal: a batch is open");
  if (journal_) journal_->clear();
}

// --- edit calls: nodes, wires, ports and settings ---------------------------------

NodeId Workspace::addNode(const GraphPath& path,
                          const std::function<NodeId(Graph&)>& build) {
  Graph& graph = graphAt(path);
  const auto before = graph.nextIdentity();
  const auto count = graph.nodeCount();
  NodeId id = kNoNode;
  std::exception_ptr refused;
  try {
    id = build(graph);
  } catch (...) {
    refused = std::current_exception();
    if (graph.nodeCount() == count) {
      // A constructor that threw may have minted port ids on its way.
      try {
        graph.setNextIdentity(before);
      } catch (...) {
        // The step left more behind than a node; its own throw is the report.
      }
      std::rethrow_exception(refused);
    }
    // The node is in, and the step threw later, filling a supernode perhaps.
    // It is recorded like any other, so a rollback takes it out again.
    id = graph.nodeIds().back();
  }
  if (graph.nodeCount() != count + 1 || graph.nodeIds().back() != id)
    throw std::logic_error("addNode: the build step must add one node and return its id");
  Journal::Step step{Journal::Kind::AddNode, path, id};
  step.nextBefore = before;
  step.nextAfter = graph.nextIdentity();
  Journal::record(*this, std::move(step));
  if (refused) std::rethrow_exception(refused);
  return id;
}

std::vector<Connection> Workspace::removeNode(const GraphPath& path, NodeId node) {
  Graph& graph = graphAt(path);
  // Asked first, so a refusal comes before any wire outside has been cut.
  if (!graph.connectionsOf(node).empty())
    throw std::invalid_argument("removeNode: node is still wired; disconnect first");
  std::vector<Connection> outside;
  const PortId exposed = exposedBy(graph.node(node));
  if (exposed != kNoPort && !path.empty()) {
    const GraphPath holder(path.begin(), path.end() - 1);
    outside = graphAt(holder).connectionsOf(path.back(), exposed);
    for (const auto& wire : outside) disconnect(holder, wire.dstNode, wire.dstPort);
  }
  Journal::Step step{Journal::Kind::RemoveNode, path, node};
  Journal::takeNode(*this, step);
  Journal::record(*this, std::move(step));
  return outside;
}

void Workspace::connect(const GraphPath& path, NodeId srcNode, PortId srcPort,
                        NodeId dstNode, PortId dstPort) {
  Graph& graph = graphAt(path);
  graph.connect(srcNode, srcPort, dstNode, dstPort);
  Journal::Step step{Journal::Kind::Connect, path};
  step.wire = {srcNode, srcPort, dstNode, dstPort};
  step.position = graph.connections().size() - 1;
  Journal::record(*this, std::move(step));
}

void Workspace::disconnect(const GraphPath& path, NodeId dstNode, PortId dstPort) {
  Graph& graph = graphAt(path);
  Journal::Step step{Journal::Kind::Disconnect, path};
  for (const Connection& wire : graph.connections())
    if (wire.dstNode == dstNode && wire.dstPort == dstPort) step.wire = wire;
  step.position = graph.disconnect(dstNode, dstPort); // throws if there is none
  Journal::record(*this, std::move(step));
}

std::vector<PortId> Workspace::addPorts(const GraphPath& path, NodeId node,
                                        const SettingStep& add) {
  Graph& graph = graphAt(path);
  const Node& target = graph.node(node);
  if (dynamic_cast<const Supernode*>(&target))
    throw std::invalid_argument(
        "addPorts: a supernode's ports are its boundary nodes; add one inside it");
  const auto before = graph.nextIdentity();
  const std::vector<PortId> had[] = {idsOf(target.inputs()), idsOf(target.outputs())};
  // A step that throws part-way has still added the ports before the throw.
  // They are recorded like any others, so a rollback takes them out again.
  std::exception_ptr refused;
  try {
    add(graph, node);
  } catch (...) {
    refused = std::current_exception();
  }
  std::vector<Journal::Step> steps;
  for (const bool input : {true, false}) {
    const auto now = input ? target.inputs() : target.outputs();
    const auto& old = had[input ? 0 : 1];
    std::size_t kept = 0;
    for (std::size_t position = 0; position < now.size(); ++position) {
      if (std::find(old.begin(), old.end(), now[position].id) != old.end()) {
        ++kept;
        continue;
      }
      Journal::Step step{Journal::Kind::AddPort, path, node};
      step.nextBefore = step.nextAfter = graph.nextIdentity();
      step.port = {now[position], input, position};
      steps.push_back(std::move(step));
    }
    if (kept != old.size())
      throw std::logic_error("addPorts: the step removed a port");
  }
  std::vector<PortId> added;
  // The first step carries the counter for them all: it is the last one undone
  // and the first one redone.
  if (!steps.empty()) steps.front().nextBefore = before;
  else if (refused) {
    try {
      graph.setNextIdentity(before); // ids minted for nothing
    } catch (...) {
      // The step left more behind than ports; its own throw is the report.
    }
  }
  for (auto& step : steps) {
    added.push_back(step.port.spec.id);
    Journal::record(*this, std::move(step));
  }
  if (refused) std::rethrow_exception(refused);
  return added;
}

void Workspace::removePort(const GraphPath& path, NodeId node, PortId port) {
  Journal::Step step{Journal::Kind::RemovePort, path, node};
  step.port.spec.id = port;
  Journal::takePort(*this, step);
  Journal::record(*this, std::move(step));
}

void Workspace::changeSetting(const GraphPath& path, NodeId node, SettingStep apply,
                              SettingStep revert) {
  if (!apply || !revert)
    throw std::invalid_argument("changeSetting: needs a step each way");
  Graph& graph = graphAt(path);
  const Node& target = graph.node(node);
  const auto before = graph.nextIdentity();
  const std::vector<PortId> had[] = {idsOf(target.inputs()), idsOf(target.outputs())};
  apply(graph, node);
  if (graph.nextIdentity() != before || idsOf(target.inputs()) != had[0] ||
      idsOf(target.outputs()) != had[1])
    throw std::logic_error("changeSetting: a setting step may not add or remove a port");
  Journal::Step step{Journal::Kind::Setting, path, node};
  step.apply = std::move(apply);
  step.revert = std::move(revert);
  Journal::record(*this, std::move(step));
}

void Workspace::deleteNodeWithConnections(NodeId node) {
  deleteNodeWithConnections({}, node);
}

void Workspace::deleteNodeWithConnections(const GraphPath& path, NodeId node) {
  Graph& graph = graphAt(path);
  const auto wires = graph.connectionsOf(node);
  for (const auto& wire : wires) disconnect(path, wire.dstNode, wire.dstPort);
  removeNode(path, node);
}

// --- annotations --------------------------------------------------------------------

const Node& Workspace::requireTarget(const GraphPath& path, NodeId node,
                                     PortId port) const {
  const auto& owner = graphAt(path).node(node);
  if (port != kNoPort && !hasPort(owner, port))
    throw std::invalid_argument("annotation: unknown port");
  return owner;
}
void Workspace::setAnnotation(NodeId node, const std::string& key, std::string value) {
  setAnnotation({}, node, kNoPort, key, std::move(value));
}

void Workspace::setAnnotation(NodeId node, PortId port, const std::string& key,
                              std::string value) {
  setAnnotation({}, node, port, key, std::move(value));
}

void Workspace::setAnnotation(const GraphPath& path, NodeId node, PortId port,
                              const std::string& key, std::string value) {
  requireTarget(path, node, port);
  requirePrefixed(key);
  Journal::Step step{Journal::Kind::Annotation, path, node};
  step.target = Target{path, node, port, key};
  if (const auto at = annotations_.find(step.target); at != annotations_.end())
    step.before = at->second;
  if (step.before == value) return; // nothing changes, so there is nothing to undo
  step.after = value;
  annotations_[step.target] = std::move(value);
  Journal::record(*this, std::move(step));
}

std::optional<std::string> Workspace::annotation(NodeId node,
                                                 const std::string& key) const {
  return annotation({}, node, kNoPort, key);
}

std::optional<std::string> Workspace::annotation(NodeId node, PortId port,
                                                 const std::string& key) const {
  return annotation({}, node, port, key);
}

std::optional<std::string> Workspace::annotation(const GraphPath& path, NodeId node,
                                                 PortId port,
                                                 const std::string& key) const {
  requireTarget(path, node, port);
  const auto at = annotations_.find(Target{path, node, port, key});
  if (at == annotations_.end()) return std::nullopt;
  return at->second;
}

bool Workspace::removeAnnotation(NodeId node, const std::string& key) {
  return removeAnnotation({}, node, kNoPort, key);
}

bool Workspace::removeAnnotation(NodeId node, PortId port, const std::string& key) {
  return removeAnnotation({}, node, port, key);
}

bool Workspace::removeAnnotation(const GraphPath& path, NodeId node, PortId port,
                                 const std::string& key) {
  requireTarget(path, node, port);
  Journal::Step step{Journal::Kind::Annotation, path, node};
  step.target = Target{path, node, port, key};
  const auto at = annotations_.find(step.target);
  if (at == annotations_.end()) return false;
  step.before = std::move(at->second);
  annotations_.erase(at);
  Journal::record(*this, std::move(step));
  return true;
}

std::vector<Annotation> Workspace::annotations(NodeId node) const {
  return annotations({}, node);
}

std::vector<Annotation> Workspace::annotations(const GraphPath& path, NodeId node) const {
  const auto& owner = requireTarget(path, node, kNoPort);
  std::vector<Annotation> entries;
  for (auto at = annotations_.lower_bound(Target{path, node, kNoPort, {}});
       at != annotations_.end() && std::get<0>(at->first) == path &&
       std::get<1>(at->first) == node;
       ++at) {
    const auto port = std::get<2>(at->first);
    // A port the node has since dropped keeps nothing a caller can reach.
    if (port != kNoPort && !hasPort(owner, port)) continue;
    entries.push_back({port, std::get<3>(at->first), at->second});
  }
  return entries;
}

} // namespace modular
