#pragma once

// PROTOTYPE — throwaway. A probe-only copy of kernel/include/modular/Engine.h,
// used by the ticket-08 probe's *control* build only (run.ps1 puts this
// directory ahead of kernel/include). It is not a proposal for the API: it
// exists to measure what a mid-stream swap sounds like once the three
// Engine-lifecycle effects the shipped Engine has are removed. Every change
// from the shipped header is marked PROTOTYPE.

#include <cstdint>
#include <memory>
#include <vector>

#include "modular/Graph.h" // the shipped one: this copy lives elsewhere

namespace modular {

class Engine {
public:
  Engine(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames);

  // PROTOTYPE: compile a successor on the editing thread while `predecessor`
  // keeps processing on the audio thread. Nodes the predecessor already runs
  // are not prepared again, and the predecessor will not release them when it
  // is destroyed: the successor owns their release from now on.
  Engine(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames,
         Engine& predecessor);
  ~Engine();

  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  void process(std::uint32_t numFrames);

  std::uint64_t streamTime() const { return streamTime_; }
  std::string errorMessage() const;

  // PROTOTYPE: called on the audio thread at the swap, between two blocks, so
  // the stream clock carries on instead of starting again at zero.
  void continueStreamTimeFrom(const Engine& predecessor) {
    streamTime_ = predecessor.streamTime_;
  }

private:
  void compile(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames,
               Engine* predecessor);
  struct Impl;
  std::unique_ptr<Impl> impl_;
  std::uint64_t streamTime_ = 0;
  std::uint32_t maxBlockFrames_ = 0;
};

} // namespace modular
