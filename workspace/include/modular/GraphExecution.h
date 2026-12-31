#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>

#include "modular/Engine.h"

namespace modular {

// One client's control of a run: a worker that processes a graph in real time
// while the client goes on with its own work. Every node is prepared and
// released on the client's thread, the one that calls start(); the worker
// calls nothing but process() and reads the Engine's errors between blocks.
// So a node whose set-up and teardown belong to the thread that made it runs
// here as anywhere else.
//
//   start()      compiles the graph and prepares its nodes here, then hands
//                the Engine to the worker: Running, or Failed when the compile
//                or a prepare throws.
//   stop()       asks the worker to end, without waiting for it: Stopping.
//   poll()       the client's, often (on a timer, say): once the worker has
//                ended, by stop() or by a failure, releases the Engine and
//                every node here, then publishes Idle or Failed.
//   recompile()  between two blocks, runs an edit here and compiles the graph
//                again, carrying the running nodes over (ADR-0011).
//
// Only Idle and Failed permit authored edits, beside those recompile() runs:
// both are published after the Engine and every node it ran are released.
// The layout and node-declared thread-safe runtime inputs may change at any
// time. The graph must outlive the run. The client destroys this on its own
// thread, which stops and releases a run still going.
class GraphExecution {
public:
  enum class State { Idle, Running, Stopping, Failed };

  GraphExecution() = default;
  ~GraphExecution();
  GraphExecution(const GraphExecution&) = delete;
  GraphExecution& operator=(const GraphExecution&) = delete;

  State state() const { return state_.load(); }
  // Running or Stopping: a worker holds the graph, or its Engine waits for
  // the client's next poll() to be released.
  bool active() const;
  std::string errorMessage() const;

  // Throws std::invalid_argument while active and for a rate that is not a
  // positive finite number or a block of no frames; a compile or a prepare
  // that throws leaves it Failed instead, with the error, every node prepared
  // released already.
  void start(Graph& graph, double sampleRate = 48000, std::uint32_t block = 512);
  // Nonblocking: the client stays responsive while a bounded node wait ends.
  void stop();
  // Releases a run whose worker has ended and returns the state. Throws
  // std::invalid_argument when that release would happen on another thread
  // than the one that started the run.
  State poll();
  // Holds the worker between two blocks, runs `edit` on this thread, then
  // compiles the edited graph from the running Engine, which prepares new
  // nodes and releases removed ones here, and lets the worker go on with it.
  // False, with nothing run, once the worker has ended or been asked to:
  // poll() releases it. Throws std::invalid_argument when nothing runs, or on
  // another thread than the run's. If `edit` or the compile throws, the
  // worker goes on with the Engine it had and the exception reaches the
  // caller, who takes back what the edit did. `edit` runs while the worker
  // waits for it, so it must not call poll() or recompile().
  bool recompile(const std::function<void()>& edit);

private:
  enum class Hold { None, Wanted, Held };

  void requireClient(const char* message) const;
  void work(std::stop_token stop, std::uint32_t block,
            std::chrono::steady_clock::duration period);

  std::atomic<State> state_{State::Idle};
  mutable std::mutex error_mutex_;
  std::string error_;
  bool failed_ = false; // guarded by error_mutex_: the worker ended on an error
  Graph* graph_ = nullptr;
  std::thread::id client_;
  std::unique_ptr<Engine> engine_; // the client's, lent to the worker while it runs
  // The worker's hold between blocks for recompile(), and its end.
  std::mutex hold_mutex_;
  std::condition_variable_any hold_changed_;
  Hold hold_ = Hold::None; // guarded by hold_mutex_
  bool ended_ = false;     // guarded by hold_mutex_
  std::jthread worker_;
};

} // namespace modular
