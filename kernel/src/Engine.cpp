#include "modular/Engine.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

#include "Delays.h"
#include "Flatten.h"
#include "modular/Supernode.h"

namespace modular {

namespace {

// Port id -> position in one node's port list: the compaction the compile
// does. Sorted by id rather than indexed by it, because ids are sparse — a
// node whose ports have churned ten thousand times has a high-water mark far
// above its live count, and a table indexed by raw id would be sized by that
// history instead of by what is alive. Sorting is also what keeps this
// independent of the node's display order, which is free to change.
//
// The cost this adds to the block loop is one lookup per port per accessor
// call — once per block, not per sample.
struct PortLookup {
  std::vector<PortId> ids;       // ascending
  std::vector<std::uint32_t> at; // parallel: position in the node's list

  void build(std::span<const PortSpec> ports) {
    std::vector<std::pair<PortId, std::uint32_t>> pairs;
    pairs.reserve(ports.size());
    for (std::size_t i = 0; i < ports.size(); ++i)
      pairs.push_back({ports[i].id, static_cast<std::uint32_t>(i)});
    std::sort(pairs.begin(), pairs.end());

    ids.clear();
    at.clear();
    ids.reserve(pairs.size());
    at.reserve(pairs.size());
    for (const auto& [id, position] : pairs) {
      ids.push_back(id);
      at.push_back(position);
    }
  }

  // Process path: assert only, never throw. A node can only get here with an
  // id it minted itself, and a port that a wire named cannot have been deleted
  // (RESTRICT), so a miss means the node named a port it had already dropped.
  std::size_t find(PortId id) const {
    const auto p = std::lower_bound(ids.begin(), ids.end(), id);
    assert(p != ids.end() && *p == id && "process(): no such port id on this node");
    return at[static_cast<std::size_t>(p - ids.begin())];
  }
};

// One port as a running node last saw it: what Node::portsChanged() compares.
// A name is display only, so it is not part of this.
struct PortKey {
  PortId id = kNoPort;
  PortType type;
  friend bool operator==(const PortKey& a, const PortKey& b) {
    return a.id == b.id && a.type == b.type;
  }
};

// The longest path latency a compile accepts, in seconds at the rate. Every
// delay is at most this long, so it bounds what one delayed input allocates:
// about 1.9 MB a channel at 48 kHz.
constexpr std::uint32_t kMaxPathLatencySeconds = 10;

std::uint64_t maxPathLatency(double sampleRate) {
  if (!(sampleRate > 0.0)) return 0;
  // Every whole number of frames below 2^53 is exact in a double. No device
  // rate comes near it, and it keeps the conversion defined at any rate.
  constexpr double kExactFrames = 9007199254740992.0;
  const double frames = std::ceil(kMaxPathLatencySeconds * sampleRate);
  return static_cast<std::uint64_t>(std::min(frames, kExactFrames));
}

// How a compile error names a node: by its id in its own graph, then by each
// supernode around it, innermost first. Empty if the graph holds no such node.
std::string nameOf(Graph& graph, const Node& node) {
  for (const NodeId id : graph.nodeIds()) {
    Node& candidate = graph.node(id);
    if (&candidate == &node) return "node " + std::to_string(id);
    if (auto* super = dynamic_cast<Supernode*>(&candidate)) {
      const std::string inside = nameOf(super->inner(), node);
      if (!inside.empty()) return inside + " in supernode " + std::to_string(id);
    }
  }
  return {};
}

// A node's inputs, an empty key, then its outputs, in declared order.
std::vector<PortKey> portsOf(const Node& node) {
  std::vector<PortKey> ports;
  const auto ins = node.inputs();
  const auto outs = node.outputs();
  ports.reserve(ins.size() + 1 + outs.size());
  for (const PortSpec& p : ins) ports.push_back({p.id, p.type});
  ports.push_back({});
  for (const PortSpec& p : outs) ports.push_back({p.id, p.type});
  return ports;
}

// A node in its running life: prepared, not yet released. Whichever Engine
// holds this entry owes the node its release.
struct Running {
  std::shared_ptr<Node> node;
  std::vector<PortKey> ports; // as of prepare() or the last portsChanged()
};

} // namespace

// Per-node wiring tables the ProcessContext reads through. Parallel to the
// node's port lists; exactly one entry per port is non-null, per its domain.
// The two lookups above turn the id a node asks with into that position.
struct ProcessContext::Wiring {
  Node* node = nullptr;
  PortLookup inLookup;
  PortLookup outLookup;

  // inputs: pointers to upstream storage or engine defaults
  std::vector<const AudioStorage*> audioIns;
  std::vector<const EventBuffer*> eventIns;
  std::vector<const ValueSlot*> valueIns;
  // per audio input: channel count to present (silence has no inherent count)
  std::vector<std::uint32_t> audioInChannels;

  // outputs: owned storage
  std::vector<std::unique_ptr<AudioStorage>> audioOuts;
  std::vector<std::unique_ptr<EventBuffer>> eventOuts;
  std::vector<std::unique_ptr<ValueSlot>> valueOuts;

  // The delays on this node's inputs, run just before it. A delayed input
  // reads its delay's output instead of the storage that feeds the delay.
  struct DelayedInput {
    // What a recompile matches a delay by, with its length: the input, and the
    // output that feeds it.
    PortId port = kNoPort;
    PortType type;
    const Node* source = nullptr;
    PortId sourcePort = kNoPort;
    std::unique_ptr<Delay> delay;
  };
  std::vector<DelayedInput> delays;
};

ConstAudioView ProcessContext::audioIn(PortId port) const {
  const std::size_t p = wiring_->inLookup.find(port);
  assert(wiring_->node->inputs()[p].type.domain == Domain::Audio);
  const AudioStorage* s = wiring_->audioIns[p];
  assert(s != nullptr);
  return {s->ptrs.data(), wiring_->audioInChannels[p], numFrames_};
}

AudioView ProcessContext::audioOut(PortId port) const {
  const std::size_t p = wiring_->outLookup.find(port);
  assert(wiring_->node->outputs()[p].type.domain == Domain::Audio);
  AudioStorage* s = wiring_->audioOuts[p].get();
  assert(s != nullptr);
  return {s->ptrs.data(), static_cast<std::uint32_t>(s->ptrs.size()), numFrames_};
}

const EventBuffer& ProcessContext::eventsIn(PortId port) const {
  const std::size_t p = wiring_->inLookup.find(port);
  assert(wiring_->node->inputs()[p].type.domain == Domain::Event);
  return *wiring_->eventIns[p];
}

EventBuffer& ProcessContext::eventsOut(PortId port) {
  const std::size_t p = wiring_->outLookup.find(port);
  assert(wiring_->node->outputs()[p].type.domain == Domain::Event);
  return *wiring_->eventOuts[p];
}

ValueView ProcessContext::valueIn(PortId port) const {
  const std::size_t p = wiring_->inLookup.find(port);
  assert(wiring_->node->inputs()[p].type.domain == Domain::Value);
  return ValueView{wiring_->valueIns[p], numFrames_};
}

ValueSlot& ProcessContext::valueOut(PortId port) {
  const std::size_t p = wiring_->outLookup.find(port);
  assert(wiring_->node->outputs()[p].type.domain == Domain::Value);
  return *wiring_->valueOuts[p];
}

struct Engine::Impl {
  ~Impl() {
    while (!running.empty()) {
      running.back().node->release();
      running.pop_back();
    }
  }
  void compile(Graph& authored);
  // Where a node sits in `nodes`; throws for one this Engine does not run.
  std::size_t positionOf(const Node& node) const;

  PrepareInfo info;
  const Graph* graph = nullptr; // identity only: which graph this was compiled from
  bool spent = false;           // a recompile took this Engine's nodes over
  // Every node this Engine must release, in the order they were prepared. It
  // equals `nodes` except while a constructor runs and once a recompile has
  // taken this Engine's nodes over, which leaves it empty.
  std::vector<Running> running;

  // The executed graph: primitives only, supernodes already erased. Both
  // vectors below are indexed by position in `nodes`, not by NodeId — a
  // NodeId is only meaningful relative to one Graph, and the executed graph
  // is drawn from a whole hierarchy of them.
  std::vector<ResolvedNode> nodes;
  std::vector<std::size_t> order; // topological
  std::vector<ProcessContext::Wiring> wiring;
  // The latency of the longest path into each node: the sum of what the nodes
  // on it reported at compile. Every input of the node is heard this late.
  std::vector<std::uint64_t> pathLatency;

  // defaults for unconnected inputs
  AudioStorage silence;      // zeros, never written; ptrs repeat one channel
  EventBuffer noEvents;      // always empty
  ValueSlot zeroValue;       // zeroed blob
};

// Builds the executed graph: flatten, order, delay compensation, wiring. It
// calls no node hook but latencySamples(), so a throw from here has changed
// nothing outside this Impl.
void Engine::Impl::compile(Graph& authored) {
  graph = &authored;
  const std::uint32_t maxBlockFrames = info.maxBlockFrames;
  nodes = flatten(authored);
  const std::size_t n = nodes.size();

  // --- topological order (Kahn) ---
  // Edges come from the resolved sources, not the authored connections: a
  // connection that lands on a boundary node is not a dependency between two
  // things that run, it is a step on the way to one.
  std::vector<std::uint32_t> indegree(n, 0);
  std::vector<std::vector<std::size_t>> successors(n);
  for (std::size_t i = 0; i < n; ++i) {
    for (const auto& src : nodes[i].inputs) {
      if (!src) continue;
      ++indegree[i];
      successors[src->node].push_back(i);
    }
  }
  std::vector<std::size_t> ready;
  for (std::size_t i = 0; i < n; ++i)
    if (indegree[i] == 0) ready.push_back(i);
  while (!ready.empty()) {
    const std::size_t id = ready.back();
    ready.pop_back();
    order.push_back(id);
    for (std::size_t s : successors[id])
      if (--indegree[s] == 0) ready.push_back(s);
  }
  if (order.size() != n)
    throw std::invalid_argument(
        "engine: graph has a cycle (breaking one with a delay is not built)");

  // --- delay compensation ---
  // A path's latency is the sum of what the primitives on it report, read once
  // here. A node hears every input as late as its longest path: an input whose
  // source comes out earlier is delayed by the difference below.
  // A path past the bound is refused at the node whose own latency takes it
  // there, before any delay is allocated.
  std::vector<std::uint64_t> latencyOut(n, 0); // into the node, plus its own
  pathLatency.assign(n, 0);
  const std::uint64_t bound = maxPathLatency(info.sampleRate);
  for (const std::size_t i : order) {
    for (const auto& src : nodes[i].inputs)
      if (src) pathLatency[i] = std::max(pathLatency[i], latencyOut[src->node]);
    latencyOut[i] = pathLatency[i] + nodes[i].node->latencySamples();
    if (latencyOut[i] > bound)
      throw std::invalid_argument(
          "engine: " + nameOf(authored, *nodes[i].node) + " makes a path latency of " +
          std::to_string(latencyOut[i]) + " frames, past the " + std::to_string(bound) +
          " (" + std::to_string(kMaxPathLatencySeconds) + " s) allowed at this rate");
  }

  // --- allocate wiring ---
  // Silence buffer: one zeroed channel, pointer repeated up to the widest
  // audio input in the graph so any channel count can view it.
  std::uint32_t maxInChannels = 1;
  for (const ResolvedNode& r : nodes)
    for (const PortSpec& p : r.node->inputs())
      if (p.type.domain == Domain::Audio)
        maxInChannels = std::max(maxInChannels, p.type.channels);
  silence.data.assign(1, std::vector<float>(maxBlockFrames, 0.0f));
  silence.ptrs.assign(maxInChannels, silence.data[0].data());

  wiring.resize(n);
  for (std::size_t i = 0; i < n; ++i) {
    Node& node = *nodes[i].node;
    auto& w = wiring[i];
    w.node = &node;

    const auto ins = node.inputs();
    w.inLookup.build(ins);
    w.audioIns.assign(ins.size(), nullptr);
    w.eventIns.assign(ins.size(), nullptr);
    w.valueIns.assign(ins.size(), nullptr);
    w.audioInChannels.assign(ins.size(), 0);

    const auto outs = node.outputs();
    w.outLookup.build(outs);
    w.audioOuts.resize(outs.size());
    w.eventOuts.resize(outs.size());
    w.valueOuts.resize(outs.size());
    for (std::size_t p = 0; p < outs.size(); ++p) {
      switch (outs[p].type.domain) {
        case Domain::Audio:
          w.audioOuts[p] = std::make_unique<AudioStorage>();
          w.audioOuts[p]->allocate(outs[p].type.channels, maxBlockFrames);
          break;
        case Domain::Event:
          w.eventOuts[p] = std::make_unique<EventBuffer>();
          break;
        case Domain::Value:
          w.valueOuts[p] = std::make_unique<ValueSlot>();
          break;
      }
    }
  }

  // Point each input at the storage that feeds it, or at this domain's
  // default when nothing does. Every output's storage exists by now.
  // The input port's own type decides the domain: resolution preserves type
  // equality end to end, since every hop it traced was itself type-checked.
  // An input whose source comes out earlier than the node's longest path
  // reads a delay of the difference instead; an unfed input needs none, since
  // a default delayed is the same default.
  for (std::size_t i = 0; i < n; ++i) {
    auto& w = wiring[i];
    const auto ins = nodes[i].node->inputs();
    for (std::size_t p = 0; p < ins.size(); ++p) {
      const std::optional<SourcePort>& src = nodes[i].inputs[p];
      const std::uint64_t late = src ? pathLatency[i] - latencyOut[src->node] : 0;
      // The node keeps the delay; the input reads what comes out of it.
      const auto delayed = [&](auto delay) {
        const Node& from = *nodes[src->node].node;
        const PortId fromPort = from.outputs()[src->port].id;
        const auto* out = &delay->out();
        w.delays.push_back({ins[p].id, ins[p].type, &from, fromPort, std::move(delay)});
        return out;
      };
      switch (ins[p].type.domain) {
        case Domain::Audio: {
          const std::uint32_t channels = ins[p].type.channels;
          const AudioStorage* fed =
              src ? wiring[src->node].audioOuts[src->port].get() : &silence;
          w.audioIns[p] = late == 0 ? fed
                                    : delayed(std::make_unique<AudioDelay>(
                                          *fed, late, channels, maxBlockFrames));
          w.audioInChannels[p] = channels;
          break;
        }
        case Domain::Event: {
          const EventBuffer* fed =
              src ? wiring[src->node].eventOuts[src->port].get() : &noEvents;
          w.eventIns[p] =
              late == 0 ? fed : delayed(std::make_unique<EventDelay>(*fed, late));
          break;
        }
        case Domain::Value: {
          const ValueSlot* fed =
              src ? wiring[src->node].valueOuts[src->port].get() : &zeroValue;
          w.valueIns[p] =
              late == 0 ? fed : delayed(std::make_unique<ValueDelay>(*fed, late));
          break;
        }
      }
    }
  }
}

Engine::Engine(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames)
    : Engine(graph, PrepareInfo{sampleRate, maxBlockFrames}) {}

Engine::Engine(Graph& graph, const PrepareInfo& info)
    : impl_(std::make_unique<Impl>()), maxBlockFrames_(info.maxBlockFrames) {
  if (info.maxBlockFrames == 0)
    throw std::invalid_argument("engine: maxBlockFrames == 0");
  impl_->info = info;
  impl_->compile(graph);

  // A node joins `running` before its prepare is attempted, so a prepare that
  // throws is still paired with a release when the Impl unwinds.
  impl_->running.reserve(impl_->nodes.size());
  for (const ResolvedNode& r : impl_->nodes) {
    impl_->running.push_back({r.node, portsOf(*r.node)});
    r.node->prepare(impl_->info);
  }
}

Engine::Engine(Graph& graph, Engine&& running)
    : impl_(std::make_unique<Impl>()),
      streamTime_(running.streamTime_),
      maxBlockFrames_(running.maxBlockFrames_) {
  Impl& old = *running.impl_;
  // Either mistake would find no node to carry over and prepare every running
  // node a second time, so both are refused before anything is touched.
  if (old.spent)
    throw std::invalid_argument(
        "engine: recompile from an Engine that was already taken over");
  if (old.graph != &graph)
    throw std::invalid_argument(
        "engine: recompile from an Engine built on another graph");
  impl_->info = old.info;
  impl_->compile(graph);
  const std::size_t n = impl_->nodes.size();

  // Identity is the node object. The running Engine shares every node it
  // holds, so none of them can have been destroyed and its address reused.
  std::unordered_map<const Node*, std::size_t> was; // position in old.running
  was.reserve(old.running.size());
  for (std::size_t i = 0; i < old.running.size(); ++i)
    was.emplace(old.running[i].node.get(), i);

  // Everything that allocates for the handover is done before any node hears
  // of it, so the handover itself cannot fail.
  std::vector<Running> next;
  next.reserve(n);
  for (const ResolvedNode& r : impl_->nodes) next.push_back({r.node, portsOf(*r.node)});
  std::vector<char> carried(old.running.size(), 0);
  impl_->running.reserve(n);

  // A delay is the same in both Engines when it is on the same input of a
  // carried node, fed by the same output, with the same type and length; its
  // content is taken over at the handover. One whose length or source changed
  // starts empty, as a wire does. The running Engine's wiring is parallel to
  // its `running`, so a carried node's position there is where its old delays
  // are.
  std::vector<std::pair<Delay*, Delay*>> sameDelays; // (this Engine's, running's)
  for (std::size_t i = 0; i < n; ++i) {
    const auto at = was.find(impl_->nodes[i].node.get());
    if (at == was.end()) continue;
    for (const auto& fresh : impl_->wiring[i].delays)
      for (const auto& running : old.wiring[at->second].delays)
        if (running.port == fresh.port && running.type == fresh.type &&
            running.source == fresh.source && running.sourcePort == fresh.sourcePort &&
            running.delay->frames() == fresh.delay->frames())
          sameDelays.emplace_back(fresh.delay.get(), running.delay.get());
  }

  // New nodes first. Until the handover this Engine owes a release only to
  // these, so a throw below releases them and leaves `running` as it was.
  for (const ResolvedNode& r : impl_->nodes) {
    if (was.contains(r.node.get())) continue;
    impl_->running.push_back({r.node, {}});
    r.node->prepare(impl_->info);
  }

  // Then the carried nodes whose ports changed. What each was told is
  // recorded on the running Engine as it is told, so that after a throw, and
  // the edit taken back, the next recompile tells those nodes once more.
  for (std::size_t i = 0; i < n; ++i) {
    const auto at = was.find(impl_->nodes[i].node.get());
    if (at == was.end()) continue;
    carried[at->second] = 1;
    Running& known = old.running[at->second];
    if (known.ports == next[i].ports) continue;
    std::vector<PortKey> told = next[i].ports;
    known.node->portsChanged(impl_->info);
    known.ports = std::move(told);
  }

  // The handover: nothing below throws. Nodes the edit removed are released,
  // last prepared first, and the running Engine is left with nothing to run
  // or release. Dropping its share is what finally destroys a removed node.
  for (std::size_t i = old.running.size(); i-- > 0;)
    if (!carried[i]) old.running[i].node->release();
  for (const auto& [fresh, running] : sameDelays) fresh->takeOver(*running);
  old.running.clear();
  old.wiring.clear();
  old.order.clear();
  old.nodes.clear();
  old.spent = true;
  impl_->running = std::move(next);
}

Engine::~Engine() = default;

std::size_t Engine::Impl::positionOf(const Node& node) const {
  for (std::size_t i = 0; i < nodes.size(); ++i)
    if (nodes[i].node.get() == &node) return i;
  throw std::invalid_argument("engine: that node does not run in this engine");
}

std::uint64_t Engine::pathLatency(const Node& node) const {
  return impl_->pathLatency[impl_->positionOf(node)];
}

std::uint64_t Engine::pathTail(const Node& node) const {
  const std::size_t target = impl_->positionOf(node);
  // In topological order every source's sum is known before its consumers'.
  std::vector<std::uint64_t> tailInto(impl_->nodes.size(), 0);
  for (const std::size_t i : impl_->order) {
    for (const auto& src : impl_->nodes[i].inputs) {
      if (!src) continue;
      const std::uint64_t own = impl_->nodes[src->node].node->tailSamples();
      tailInto[i] = std::max(tailInto[i], tailInto[src->node] + own);
    }
    if (i == target) break;
  }
  return tailInto[target];
}

std::string Engine::errorMessage() const {
  for (const auto& resolved : impl_->nodes) {
    auto error = resolved.node->errorMessage();
    if (!error.empty()) return error;
  }
  return {};
}

void Engine::process(std::uint32_t numFrames) {
  assert(numFrames <= maxBlockFrames_);
  assert(!impl_->spent && "process(): this Engine was taken over by a recompile");
  // Events are per-block. A value persists across blocks; its steps do not.
  for (auto& w : impl_->wiring) {
    for (auto& e : w.eventOuts)
      if (e) e->clear();
    for (auto& v : w.valueOuts)
      if (v) v->beginBlock(numFrames);
  }

  for (std::size_t id : impl_->order) {
    // Every source of this node has run, so its delays can take this block.
    for (const auto& input : impl_->wiring[id].delays)
      input.delay->run(streamTime_, numFrames);
    ProcessContext ctx;
    ctx.wiring_ = &impl_->wiring[id];
    ctx.numFrames_ = numFrames;
    ctx.blockStart_ = streamTime_;
    impl_->wiring[id].node->process(ctx);
  }
  streamTime_ += numFrames;
}

} // namespace modular
