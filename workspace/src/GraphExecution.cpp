#include "modular/GraphExecution.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace modular {

GraphExecution::~GraphExecution() {
  if (worker_.joinable()) {
    worker_.request_stop();
    worker_.join();
  }
  engine_.reset();
}

bool GraphExecution::active() const {
  const auto current = state();
  return current == State::Running || current == State::Stopping;
}

std::string GraphExecution::errorMessage() const {
  std::lock_guard lock(error_mutex_);
  return error_;
}

void GraphExecution::requireClient(const char* message) const {
  if (std::this_thread::get_id() != client_) throw std::invalid_argument(message);
}

void GraphExecution::start(Graph& graph, double sampleRate, std::uint32_t block) {
  if (active()) throw std::invalid_argument("execution: already active");
  if (!std::isfinite(sampleRate) || sampleRate <= 0 || block == 0)
    throw std::invalid_argument("execution: invalid rate or block size");
  {
    std::lock_guard lock(error_mutex_);
    error_.clear();
    failed_ = false;
  }
  graph_ = &graph;
  client_ = std::this_thread::get_id();
  try {
    engine_ = std::make_unique<Engine>(graph, sampleRate, block);
  } catch (const std::exception& error) {
    // The Engine released every node it prepared before it threw.
    {
      std::lock_guard lock(error_mutex_);
      error_ = error.what();
    }
    state_.store(State::Failed);
    return;
  }
  {
    std::lock_guard lock(hold_mutex_);
    hold_ = Hold::None;
    ended_ = false;
  }
  state_.store(State::Running);
  const auto period = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
      std::chrono::duration<double>(block / sampleRate));
  try {
    worker_ = std::jthread(
        [this, block, period](std::stop_token stop) { work(stop, block, period); });
  } catch (...) {
    engine_.reset();
    state_.store(State::Idle);
    throw;
  }
}

void GraphExecution::work(std::stop_token stop, std::uint32_t block,
                          std::chrono::steady_clock::duration period) {
  try {
    auto next = std::chrono::steady_clock::now();
    std::mutex waitMutex;
    std::condition_variable_any wake;
    while (!stop.stop_requested()) {
      {
        std::unique_lock lock(hold_mutex_);
        if (hold_ == Hold::Wanted) {
          hold_ = Hold::Held;
          hold_changed_.notify_all();
          hold_changed_.wait(lock, stop, [this] { return hold_ != Hold::Held; });
          if (stop.stop_requested()) break;
          next = std::chrono::steady_clock::now();
        }
      }
      engine_->process(block);
      if (const auto error = engine_->errorMessage(); !error.empty())
        throw std::runtime_error(error);
      next = std::max(next + period, std::chrono::steady_clock::now());
      std::unique_lock lock(waitMutex);
      wake.wait_until(lock, stop, next, [] { return false; });
    }
  } catch (const std::exception& error) {
    std::lock_guard lock(error_mutex_);
    error_ = error.what();
    failed_ = true;
  }
  auto running = State::Running;
  state_.compare_exchange_strong(running, State::Stopping);
  {
    std::lock_guard lock(hold_mutex_);
    ended_ = true;
  }
  hold_changed_.notify_all();
}

void GraphExecution::stop() {
  if (!active()) return;
  worker_.request_stop();
  auto running = State::Running;
  state_.compare_exchange_strong(running, State::Stopping);
}

GraphExecution::State GraphExecution::poll() {
  if (!active()) return state();
  requireClient("execution: release a run on the thread that started it");
  {
    std::lock_guard lock(hold_mutex_);
    if (!ended_) return state();
  }
  worker_.join();
  engine_.reset(); // releases every node here
  bool failed = false;
  {
    std::lock_guard lock(error_mutex_);
    failed = failed_;
  }
  state_.store(failed ? State::Failed : State::Idle);
  return state();
}

bool GraphExecution::recompile(const std::function<void()>& edit) {
  if (!active()) throw std::invalid_argument("execution: no run to recompile");
  requireClient("execution: recompile a run on the thread that started it");
  if (state() != State::Running) return false;
  std::unique_lock lock(hold_mutex_);
  hold_ = Hold::Wanted;
  hold_changed_.wait(lock, [this] { return hold_ == Hold::Held || ended_; });
  // The worker waits for this to change, whatever the edit or the compile does.
  struct Resume {
    GraphExecution& run;
    ~Resume() {
      run.hold_ = Hold::None;
      run.hold_changed_.notify_all();
    }
  } resume{*this};
  if (hold_ != Hold::Held) return false; // it ended first: poll() releases it
  edit();
  auto next = std::make_unique<Engine>(*graph_, std::move(*engine_));
  engine_ = std::move(next);
  return true;
}

} // namespace modular
