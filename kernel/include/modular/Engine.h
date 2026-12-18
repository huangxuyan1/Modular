#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Graph.h"

namespace modular {

// v1 engine: single-threaded, compiles the graph in the constructor
// (topological order, delay compensation, buffer allocation), then processes
// block by block. Every node hears its inputs lined up: an input whose paths
// are shorter than the longest into its node, as the nodes on them report
// latencySamples(), reads through a delay of the difference, in any domain.
// Cycles are not broken by a delay yet, so a cyclic graph throws
// std::invalid_argument at compile time.
//
// The engine's only clock is stream time: a monotonic count of frames
// dispatched. It knows nothing about timelines, transport, or tempo.
//
// A graph is edited while it runs by recompiling (ADR-0011). Between two
// blocks, whoever runs the block loop edits the graph and builds the next
// Engine from it and the running one; nothing here depends on which thread
// that is. The running Engine never processes again after the edit: it is
// handed to the next Engine or destroyed.
class Engine {
public:
  // Compiles the graph with no running Engine: prepares every node with
  // `info`, and the stream clock starts at zero. The graph must outlive the
  // engine. Teardown releases every node this Engine still runs. A path whose
  // latency passes ten seconds at the rate is refused: this throws
  // std::invalid_argument naming the node that takes it there.
  Engine(Graph& graph, const PrepareInfo& info);
  // The same, for a run that is not offline.
  Engine(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames);

  // Recompiles: compiles the edited graph and takes over from `running`,
  // which must have been built on the same graph and not yet taken over;
  // otherwise this throws std::invalid_argument and touches nothing.
  //
  //   in both           carried over: no prepare, no release, state kept
  //   only in the graph prepared once, before its first block
  //   only in `running` released once; its last block is behind it
  //   the stream clock  goes on from running.streamTime()
  //
  // A carried node whose own ports changed gets Node::portsChanged(). The
  // whole PrepareInfo is the running Engine's, offline as its client set it:
  // a node is told it once per running life, so changing the rate, the
  // largest block or whether the run is offline means stopping and building
  // afresh. Storage an Engine owns (wire buffers, held values, events) starts
  // empty here, so a node driving a value wire writes it every block. The
  // delays are the exception: one on the same input of a carried node, fed by
  // the same output, with the same type and length, goes on with what it
  // holds, so an edit that changed no latency interrupts no path. One whose
  // length changed, with the latency of a node before it, or whose input is
  // fed from elsewhere, starts empty.
  //
  // New nodes are prepared before removed ones are released, so that a
  // failure can still leave `running` whole; a new node cannot count on a
  // resource a removed one still holds.
  //
  // On success `running` is spent: it runs no node, releases none at
  // teardown, and only waits to be destroyed. If this throws (a cycle, a
  // wire to a vanished port, a prepare() or portsChanged() that fails),
  // every node it prepared has been released and `running` still holds its
  // nodes exactly as before: take the edit back and recompile again, or
  // destroy it, which releases them.
  Engine(Graph& graph, Engine&& running);
  ~Engine();

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Process the next numFrames of stream time (numFrames <= maxBlockFrames).
  // Block size may vary call to call — results must not depend on it.
  void process(std::uint32_t numFrames);

  std::uint64_t streamTime() const { return streamTime_; }
  std::string errorMessage() const; // same thread as process(), between blocks

  // The latency of the longest path into this node, in frames: the sum of what
  // the nodes on it reported at compile, so how far every input of the node
  // lags behind its sources. A client asks it of the node it hears, to know
  // what that lags behind the stream. Throws std::invalid_argument for a node
  // this Engine does not run, a supernode or boundary node among them.
  std::uint64_t pathLatency(const Node& node) const;

  // The longest sum of tails along a path into this node, in frames: how long
  // what it hears can go on after its sources fall silent. A node's own tail
  // is not into it. Tails are read now, so asked between blocks on the thread
  // that runs them, as errorMessage() is. Throws as pathLatency() does.
  std::uint64_t pathTail(const Node& node) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::uint64_t streamTime_ = 0;
  std::uint32_t maxBlockFrames_ = 0;
};

} // namespace modular
