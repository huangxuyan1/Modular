#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Graph.h"

namespace modular {

// v1 engine: single-threaded, compiles the graph in the constructor
// (topological order + buffer allocation), then processes block by block.
// No delay compensation yet, therefore no cycles: a cyclic graph throws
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
  // Compiles the graph with no running Engine: prepares every node, and the
  // stream clock starts at zero. The graph must outlive the engine. Teardown
  // releases every node this Engine still runs.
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
  // sample rate and the largest block are the running Engine's: a node is
  // told them once per running life, so changing either means stopping and
  // building afresh. Storage an Engine owns (wire buffers, held values,
  // events) starts empty here, so a node driving a value wire writes it
  // every block.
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

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::uint64_t streamTime_ = 0;
  std::uint32_t maxBlockFrames_ = 0;
};

} // namespace modular
