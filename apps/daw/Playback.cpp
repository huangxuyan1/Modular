#include "Playback.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "GraphShape.h"
#include "Project.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {

using nodes::ClipNode;
using nodes::EventMergeNode;
using nodes::LiveEventNode;
using nodes::LoopNode;
using nodes::MainOutputNode;
using nodes::MidiMsg;
using nodes::TimerNode;

namespace {

// Below this a sample is quiet: -80 dBFS, the bounce's ring-out threshold.
constexpr float kQuietLevel = 1e-4f;

// The timer and the main output a project plays through, and the loop node
// beside the timer, or none for a bare timer.
struct Ends {
  TimerNode* timer;
  LoopNode* loop;
  const MainOutputNode* output;
};

Ends endsOf(Workspace& project, const char* command) {
  const auto transport = transportNodes(project);
  const auto output = mainOutputOf(project);
  if (!transport || !output)
    throw std::invalid_argument(
        std::string(command) +
        ": the project needs exactly one timer and one main output");
  return {transport->timer, transport->loop,
          &static_cast<const MainOutputNode&>(project.graph().node(*output))};
}

// A clip, or a track's live notes, and the MIDI merge it feeds. Should the
// source leave the graph while it holds notes, the merge is where they are
// released.
struct Feed {
  const ClipNode* clip;
  EventMergeNode* merge;
};
struct LiveFeed {
  LiveEventNode* notes;
  EventMergeNode* merge;
};

EventMergeNode* midiMerge(Graph& graph, NodeId source, PortId out) {
  for (const auto& wire : graph.connectionsOf(source, out))
    if (auto* merge = dynamic_cast<EventMergeNode*>(&graph.node(wire.dstNode));
        merge && merge->eventSubtype() == nodes::subtype::Midi)
      return merge;
  return nullptr;
}

void feedsOf(Graph& graph, std::vector<Feed>& feeds, std::vector<LiveFeed>& live) {
  for (const auto id : graph.nodeIds()) {
    auto& node = graph.node(id);
    if (auto* supernode = dynamic_cast<Supernode*>(&node)) {
      feedsOf(supernode->inner(), feeds, live);
    } else if (const auto* clip = dynamic_cast<const ClipNode*>(&node)) {
      for (const auto& wire : graph.connectionsOf(id, clip->midi()))
        if (auto* merge = dynamic_cast<EventMergeNode*>(&graph.node(wire.dstNode));
            merge && merge->eventSubtype() == nodes::subtype::Midi)
          feeds.push_back({clip, merge});
    } else if (auto* notes = dynamic_cast<LiveEventNode*>(&node);
               notes && notes->eventSubtype() == nodes::subtype::Midi) {
      if (auto* merge = midiMerge(graph, id, notes->out()))
        live.push_back({notes, merge});
    }
  }
}

} // namespace

// The project's Engine and what the play loop reads of the project through
// it: the timer, the loop node and the main output.
struct Playback::Run {
  Run(Workspace& project, Ends ends, std::uint32_t blockFrames)
      : timer(ends.timer), loop(ends.loop), output(ends.output),
        engine(std::make_unique<Engine>(project.graph(), kPlayRate, blockFrames)),
        blockFrames(blockFrames) {
    compiledFor(project);
  }

  // One block through the project, metered while the song plays. On a
  // failure it keeps the message and marks the run done.
  bool turn(bool meter) {
    engine->process(blockFrames);
    // A node reports a failure rather than throwing while it processes.
    auto message = engine->errorMessage();
    if (message.empty()) {
      if (meter && afterBlock) afterBlock();
      return true;
    }
    fail(std::move(message));
    return false;
  }

  void fail(std::string message) {
    failure = std::move(message);
    done.store(true, std::memory_order_release);
  }

  // Notes what the Engine now runs.
  void compiledFor(Workspace& project) {
    shape.emplace(project.graph());
    feeds.clear();
    live.clear();
    feedsOf(project.graph(), feeds, live);
  }

  // The beat that is made: the loop node's where there is one.
  double made() const { return loop ? loop->position() : timer->position(); }

  // Set when built and by follow(), between blocks.
  TimerNode* timer;
  LoopNode* loop; // the transport's, or none for a bare timer
  const MainOutputNode* output;
  std::unique_ptr<Engine> engine;
  std::uint32_t blockFrames;
  // The shape the Engine was compiled for; none after a recompile that
  // failed, when the next follow() must recompile whatever the shape.
  std::optional<GraphShape> shape;
  std::vector<Feed> feeds;
  std::vector<LiveFeed> live;
  std::function<void()> afterBlock; // while the song plays
  std::atomic<bool> done{false};
  std::string failure; // written by the loop before `done`
};

Playback::Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand)
    : open_(std::move(open)), blockFrames_(blockFrames), stepByHand_(stepByHand),
      history_(std::max<std::size_t>(
          1024, blockFrames == 0 ? 0
                                 : static_cast<std::size_t>(std::ceil(
                                       kHistorySeconds * kPlayRate / blockFrames)))),
      starts_(std::make_unique<std::atomic<double>[]>(history_)),
      ends_(std::make_unique<std::atomic<double>[]>(history_)), left_(blockFrames),
      right_(blockFrames) {}

Playback::~Playback() { close(); }

void Playback::wake(Workspace& project, const char* command) {
  // Checked first, so a project that cannot run opens no device.
  endsOf(project, command);
  if (!open_)
    throw std::invalid_argument(std::string(command) + ": there is no sound device");
  if (blockFrames_ == 0)
    throw std::invalid_argument(std::string(command) + ": block size must be positive");
  const auto held = hold();
  ensureOpen(command);
  build(project, command);
  // A reason to sound: a device that is off stays open until it is quiet.
  awake_ = true;
  quiet_ = 0;
  ringing_ = 0;
}

// Under hold(): builds the Engine when there is none. An Engine that failed
// goes first; reap() still reports it.
void Playback::build(Workspace& project, const char* command) {
  if (run_ && run_->done.load(std::memory_order_acquire)) halt();
  if (run_) return;
  run_ = std::make_unique<Run>(project, endsOf(project, command), blockFrames_);
  ++built_;
  latency_.store(run_->engine->pathLatency(*run_->output), std::memory_order_release);
}

void Playback::runIfOpen(Workspace& project) noexcept {
  if (run_ || !device().open) return;
  try {
    const auto held = hold();
    build(project, "play");
  } catch (...) {
    // A project the Engine cannot run: Play says why when asked.
  }
}

double Playback::start(Workspace& project, std::function<void()> afterBlock) {
  if (playing_) throw std::logic_error("play: already playing");
  wake(project, "play");
  const auto held = hold();
  run_->afterBlock = std::move(afterBlock);
  auto& timer = *run_->timer;
  const double from = timer.position();
  // What is heard until the first block runs.
  if (run_->loop) run_->loop->setPosition(from);
  timer.play();
  songFrom_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
  // Play's first block is heard whole, a Stop's fade-in or not.
  fadeAt_ = kStopFadeFrames;
  playing_ = true;
  return from;
}

// Under hold(): an open device is not opened again. A closed one, or one
// playing out its queue to close, opens: at once when stepped by hand, or on
// its thread while this waits, since opening does not take the lock held
// here. Throws why it cannot.
void Playback::ensureOpen(const char* command) {
  if (stepByHand_) {
    if (device_) return;
    std::string failure;
    auto device = openNow(failure);
    if (!device) throw std::invalid_argument(failure);
    const std::lock_guard<std::mutex> state(state_);
    device_ = std::move(device);
    failure_.clear();
    return;
  }
  startThread(command);
  std::unique_lock<std::mutex> state(state_);
  if (device_ && !closing_) return;
  wantOpen_ = true;
  failure_.clear();
  changed_.notify_all();
  changed_.wait(state, [this] { return (device_ && !closing_) || !wantOpen_; });
  if (!device_ || closing_) throw std::invalid_argument(failure_);
}

// Opens the device, or says why it cannot.
std::unique_ptr<SoundDevice> Playback::openNow(std::string& failure) const {
  try {
    auto device = open_(kPlayRate, blockFrames_);
    if (!device) failure = "play: there is no sound device";
    return device;
  } catch (const std::exception& error) {
    failure = error.what();
    return nullptr;
  }
}

void Playback::startThread(const char* command) {
  if (thread_.joinable()) return;
  {
    const std::lock_guard<std::mutex> state(state_);
    quit_ = false;
  }
  ending_.store(false, std::memory_order_release);
  try {
    thread_ = std::thread([this] { serve(); });
  } catch (const std::system_error&) {
    // A build without threads, such as the web one: nothing has played.
    throw std::invalid_argument(std::string(command) +
                                ": cannot start a thread to play on");
  }
}

void Playback::stopThread() {
  if (!thread_.joinable()) return;
  {
    const std::lock_guard<std::mutex> state(state_);
    quit_ = true;
  }
  ending_.store(true, std::memory_order_release);
  changed_.notify_all();
  thread_.join();
}

// Under block_: whether a device that is off closes now, the song stopped:
// at once unless a Stop's tails or an audition may still sound, and then once
// quiet. The quiet waits the path latency more: a sound on a delayed path
// is still on its way.
bool Playback::closeDue() const {
  const bool sounding = awake_ && run_ && !run_->done.load(std::memory_order_acquire);
  const auto latency = latency_.load(std::memory_order_acquire);
  return !sounding || quiet_ >= kQuietToClose + latency || ringing_ >= kLongestRing;
}

// Under block_: the device is to close, once it has played out its queue.
Playback::Block Playback::closeNow() {
  const std::lock_guard<std::mutex> state(state_);
  wantOpen_ = false;
  closing_ = true;
  return Block::None;
}

// Under block_: the next block for the device, into left_ and right_. The
// Engine's once the device runs, the song's while it plays; silence while
// there is no Engine, or while the device is starting; none when the device
// should close, being off, stopped and quiet. A seek's drop comes first: no
// block, but the device drops what it queued.
Playback::Block Playback::make() {
  if (std::exchange(cut_, false)) return Block::Cut;
  if (!playing_ && !alwaysOn() && closeDue()) return closeNow();
  const auto number = written_.load(std::memory_order_relaxed);
  auto* run = run_.get();
  if (run && run->done.load(std::memory_order_acquire)) run = nullptr;
  const double from = run ? run->made() : 0.0;
  bool sounded = false;
  if (run && device_->running() && run->turn(playing_)) {
    std::copy_n(run->output->left().data(), blockFrames_, left_.data());
    std::copy_n(run->output->right().data(), blockFrames_, right_.data());
    sounded = true;
  } else {
    std::fill(left_.begin(), left_.end(), 0.0f);
    std::fill(right_.begin(), right_.end(), 0.0f);
  }
  // After a Stop's drop, what rings comes in from where the Engine has got to,
  // past what was dropped: it fades in, so the jump is not a click.
  for (std::uint32_t i = 0; i < blockFrames_ && fadeAt_ < kStopFadeFrames; ++i) {
    const float gain =
        static_cast<float>(fadeAt_ + 1) / static_cast<float>(kStopFadeFrames);
    left_[i] *= gain;
    right_[i] *= gain;
    ++fadeAt_;
  }
  starts_[number % history_].store(from, std::memory_order_relaxed);
  ends_[number % history_].store(run ? run->made() : from, std::memory_order_relaxed);
  written_.store(number + 1, std::memory_order_release);

  if (playing_) {
    quiet_ = 0;
    // A song that waits for the device to run is paced as a stopped one.
    return sounded ? Block::Song : Block::Stopped;
  }
  // Stopped: how long the main output has been quiet, and how long it rang.
  const auto loud = [](float sample) { return !(std::abs(sample) < kQuietLevel); };
  const bool quiet = std::none_of(left_.begin(), left_.end(), loud) &&
                     std::none_of(right_.begin(), right_.end(), loud);
  quiet_ = quiet ? quiet_ + blockFrames_ : 0;
  ringing_ += blockFrames_;
  return Block::Stopped;
}

// make(), under the lock, after any caller of hold() that is waiting: the
// thread never waits for the lock, so a caller holding it is let in first.
// Nothing when the thread is told to end meanwhile, as by close() called
// while holding the lock.
std::optional<Playback::Block> Playback::makeHeld() {
  for (;;) {
    if (ending_.load(std::memory_order_acquire)) return std::nullopt;
    std::unique_lock<std::recursive_mutex> block(block_, std::defer_lock);
    if (waiting_.load(std::memory_order_acquire) > 0 || !block.try_lock()) {
      std::this_thread::yield();
      continue;
    }
    // A failure is noted under the lock, as settle() notes one.
    try {
      return make();
    } catch (const std::exception& error) {
      if (run_) run_->fail(error.what());
    }
  }
}

// Hands the block made to the device, outside the lock: whoever edits does
// not wait for the device. A device that fails closes, and stops Play. No
// block means the device closes, once it has played out its queue. A cut
// drops what the device queued: the next block written is the next heard.
void Playback::write(Block block) {
  if (block == Block::Cut) {
    device_->drop();
    played_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
    return;
  }
  if (block == Block::None) {
    device_->finish();
    const std::lock_guard<std::mutex> state(state_);
    device_.reset();
    closing_ = false;
    changed_.notify_all();
    return;
  }
  auto message = device_->write(left_, right_);
  const auto written = written_.load(std::memory_order_acquire);
  played_.store(written - std::min<std::uint64_t>(written, device_->queued()),
                std::memory_order_release);
  if (!message.empty()) failDevice(std::move(message));
}

// A device that fails while the song plays stops it, as a node's failure
// does; stopped, the Engine waits for the device to open again.
void Playback::failDevice(std::string message) {
  {
    const auto held = hold();
    if (playing_ && run_ && !run_->done.load(std::memory_order_acquire))
      run_->fail(message);
  }
  const std::lock_guard<std::mutex> state(state_);
  device_.reset(); // a failed device has nothing worth playing out
  wantOpen_ = false;
  failure_ = std::move(message);
  changed_.notify_all();
}

// The device's thread: opens the device when asked, then writes block after
// block to it, the device setting the pace, until it closes or the thread
// is told to end. A stopped block never runs ahead of the clock, so a device
// that takes blocks at once is not flooded with them, nor fills the device's
// queue.
void Playback::serve() {
  using Clock = std::chrono::steady_clock;
  const auto period = std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(blockFrames_ / kPlayRate));
  auto stoppedDue = Clock::now();
  bool stopped = false; // the last block written was made stopped
  std::unique_lock<std::mutex> state(state_);
  for (;;) {
    changed_.wait(state, [this] { return quit_ || device_ || wantOpen_; });
    if (quit_) return;
    if (!device_) {
      state.unlock();
      std::string message;
      auto device = openNow(message);
      state.lock();
      if (device) {
        device_ = std::move(device);
        failure_.clear();
      } else {
        wantOpen_ = false;
        failure_ = std::move(message);
      }
      changed_.notify_all();
      continue;
    }
    state.unlock();
    if (stopped) {
      // While the song is stopped, the next block is made as late as the
      // device allows, so a key auditioned is heard soon: never more than
      // kQuietBlocks ahead of the clock, nor queued.
      const auto now = Clock::now();
      stoppedDue = std::max(stoppedDue, now) + period;
      if (stoppedDue - now > kQuietBlocks * period)
        std::this_thread::sleep_until(stoppedDue - kQuietBlocks * period);
      // A device that stops taking blocks is written to all the same, after a
      // few blocks' time, so its write times out and says so.
      const auto patience = Clock::now() + kQuietBlocks * period;
      while (device_->queued() >= kQuietBlocks && Clock::now() < patience &&
             !ending_.load(std::memory_order_acquire))
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    const auto made = makeHeld();
    if (!made) {
      state.lock();
      continue;
    }
    const auto block = *made;
    stopped = block == Block::Stopped;
    if (!stopped) stoppedDue = Clock::now();
    write(block);
    state.lock();
  }
}

void Playback::stop() {
  if (!playing_) return;
  const auto held = hold();
  // The beat heard, read now, where the views last drew the playhead: the
  // next Play goes on from there, so nothing the device drops is skipped. A
  // failed Engine made no beats after its failure, and the beat it made
  // stands; its failure is kept for reap().
  const bool failed = run_->done.load(std::memory_order_acquire);
  if (failed) unreported_ = run_->failure;
  const auto written = written_.load(std::memory_order_acquire);
  const auto last = (written + history_ - 1) % history_;
  const double made = written > songFrom_.load(std::memory_order_acquire)
                          ? ends_[last].load(std::memory_order_relaxed)
                          : run_->made();
  const double beat = failed ? run_->made() : heard().value_or(made);
  playing_ = false;
  auto& timer = *run_->timer;
  timer.stop();
  timer.setPosition(beat);
  run_->afterBlock = {};
  if (failed) {
    releaseEngine();
  } else {
    // The Engine runs on. Every note gets its note-off on the next block's
    // first frame, the clips' at the timer's stop and a key still held through
    // its live notes, and what they fed rings out: releases and effects' tails.
    for (const LiveFeed& feed : run_->live) feed.notes->flush();
    // A reason to sound: a device that is off stays open until it is quiet.
    awake_ = true;
    quiet_ = 0;
    ringing_ = 0;
  }
  // The device drops what it queued, so the song ends at the press: at the
  // device thread's next turn, or now when stepped by hand. What rings after
  // it comes in from where the Engine has got to, so it fades in.
  fadeAt_ = 0;
  if (!stepByHand_) cut_ = true;
  else if (device_) write(Block::Cut);
}

void Playback::halt() {
  const auto held = hold();
  if (run_ && run_->done.load(std::memory_order_acquire)) {
    // Kept for reap(), which may not have seen it yet.
    unreported_ = run_->failure;
    if (playing_) {
      // A failed Engine made no beats after the failure: the timer keeps the
      // beat it made.
      playing_ = false;
      run_->timer->stop();
      run_->timer->setPosition(run_->made());
    }
  }
  stop();
  releaseEngine();
}

// Under block_: the Engine goes, released on this thread, with what it would
// have sounded.
void Playback::releaseEngine() {
  run_.reset();
  awake_ = false;
  latency_.store(0, std::memory_order_release);
}

std::string Playback::reap() {
  if (run_ && run_->done.load(std::memory_order_acquire)) halt();
  return std::exchange(unreported_, {});
}

bool Playback::step() {
  if (!stepByHand_) throw std::logic_error("play: not stepped by hand");
  if (!device_) return false;
  Block block;
  {
    const auto held = hold();
    block = make();
  }
  write(block);
  return playing_ && run_ && !run_->done.load(std::memory_order_acquire);
}

void Playback::setAlwaysOn(bool on) {
  alwaysOn_.store(on, std::memory_order_release);
  if (on) {
    openDevice();
  } else if (stepByHand_ && device_) {
    // Off while stopped and quiet, it closes at once; otherwise once quiet,
    // as the next steps find.
    bool close = false;
    {
      const auto held = hold();
      close = !playing_ && closeDue();
      if (close) closeNow();
    }
    if (close) write(Block::None);
  }
}

void Playback::openDevice() {
  if (!open_ || !alwaysOn() || blockFrames_ == 0) return;
  if (stepByHand_) {
    if (device_) return;
    std::string message;
    auto device = openNow(message);
    const std::lock_guard<std::mutex> state(state_);
    if (device) device_ = std::move(device);
    failure_ = device_ ? std::string() : message;
    return;
  }
  try {
    startThread("play");
  } catch (const std::invalid_argument&) {
    return; // no threads: Play says so when asked
  }
  // One playing out its queue to close opens again once it has closed.
  const std::lock_guard<std::mutex> state(state_);
  if ((!device_ || closing_) && !wantOpen_) {
    wantOpen_ = true;
    changed_.notify_all();
  }
}

Playback::DeviceState Playback::device() const {
  const std::lock_guard<std::mutex> state(state_);
  return {device_ != nullptr && !closing_, failure_};
}

void Playback::close() {
  halt();
  stopThread();
  // The thread has ended, so nothing else uses the device. A drop it had not
  // carried out yet, a Stop's or a seek's, is carried out here.
  if (std::exchange(cut_, false) && device_ && !closing_) write(Block::Cut);
  if (device_ && !closing_) device_->finish();
  const std::lock_guard<std::mutex> state(state_);
  device_.reset();
  wantOpen_ = false;
  closing_ = false;
}

void Playback::afterSeek() {
  if (!playing_) return;
  songFrom_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
  if (!stepByHand_) cut_ = true;
  else if (device_) write(Block::Cut);
}

std::optional<double> Playback::heard() const {
  if (!playing_) return std::nullopt;
  const auto written = written_.load(std::memory_order_acquire);
  const auto played = std::min(played_.load(std::memory_order_acquire), written);
  const auto from = songFrom_.load(std::memory_order_acquire);
  // No block made since Play or the seek: the beat it set is the beat heard.
  if (from >= written) return std::nullopt;
  const auto frames = std::uint64_t{blockFrames_};
  // The frame heard now, counted from the first block written: the device
  // plays the oldest block it still queues, and the main output lags the
  // timeline by its path latency.
  const auto made = played * frames;
  const auto latency = latency_.load(std::memory_order_acquire);
  // Before the first block of this Play, or since the seek: its beat.
  if (made < latency || made - latency < from * frames)
    return starts_[from % history_].load(std::memory_order_relaxed);
  const auto frame = made - latency;
  auto block = frame / frames;
  auto offset = frame % frames;
  if (block >= written)
    return ends_[(written - 1) % history_].load(std::memory_order_relaxed);
  const auto oldest = written - std::min<std::uint64_t>(written, history_ - 1);
  if (block < oldest) {
    block = oldest;
    offset = 0;
  }
  const double start = starts_[block % history_].load(std::memory_order_relaxed);
  const double end = ends_[block % history_].load(std::memory_order_relaxed);
  // Within a block the beat moves on evenly; a block that wrapped or jumped
  // back is its first beat throughout.
  if (end < start) return start;
  return start +
         (end - start) * static_cast<double>(offset) / static_cast<double>(frames);
}

std::unique_lock<std::recursive_mutex> Playback::hold() {
  waiting_.fetch_add(1, std::memory_order_acq_rel);
  std::unique_lock<std::recursive_mutex> held(block_);
  waiting_.fetch_sub(1, std::memory_order_acq_rel);
  return held;
}

void Playback::follow(Workspace& project) {
  if (!run_ || run_->done.load(std::memory_order_acquire)) return;
  auto& run = *run_;
  const GraphShape shape(project.graph());
  if (run.shape == shape) return; // a value change: the Engine runs on

  const auto ends = endsOf(project, "play");
  // What the clips this edit took away still hold. They are read now: the
  // recompile releases those clips, and nothing may keep them after it.
  std::vector<std::pair<EventMergeNode*, MidiMsg>> releases;
  for (const Feed& feed : run.feeds)
    if (!shape.holds(feed.clip) && shape.holds(feed.merge))
      for (const MidiMsg& message : feed.clip->releases())
        releases.emplace_back(feed.merge, message);
  // Live notes taken away keep a key held by an audition: its note-off still
  // waits in them, and goes through the merge instead. A key not yet begun is
  // not begun.
  for (const LiveFeed& feed : run.live)
    if (!shape.holds(feed.notes) && shape.holds(feed.merge))
      for (const Event& event : feed.notes->pending())
        if (const auto message = event.as<MidiMsg>(); message.isNoteOff())
          releases.emplace_back(feed.merge, message);

  // While playing, a timer the edit replaced hands over now, while the Engine
  // still keeps it alive: the recompile releases it, and the journal may not
  // hold it. The new one goes on from the beat that is heard, which a loop
  // node that left with the old timer knew. Stopped, the edit that replaced
  // it gave the new one its place.
  const bool handOver = playing_ && ends.timer != run.timer;
  const double place = run.made();
  if (handOver) run.timer->stop();

  // If this throws, the running Engine is whole but may not run the edited
  // graph, and carried nodes may have been told of ports the caller now takes
  // back: whatever the shape then is, the next follow() recompiles.
  run.shape.reset();
  try {
    auto next = std::make_unique<Engine>(project.graph(), std::move(*run.engine));
    run.engine = std::move(next);
  } catch (...) {
    if (handOver) run.timer->play();
    throw;
  }
  ++built_;
  run.compiledFor(project);

  for (const auto& [merge, message] : releases) merge->sendNext(message);
  if (handOver) {
    ends.timer->setPosition(place);
    if (ends.loop) ends.loop->setPosition(place);
    ends.timer->play();
  }
  run.timer = ends.timer;
  run.loop = ends.loop;
  run.output = ends.output;
  latency_.store(run.engine->pathLatency(*run.output), std::memory_order_release);
  // A new timer's first block sends a play-from, which says as much.
  run.timer->announce();
}

void Playback::settle(Workspace& project) noexcept {
  try {
    follow(project);
  } catch (const std::exception& error) {
    if (run_) run_->fail(error.what());
  } catch (...) {
    if (run_) run_->fail("play: the project cannot run");
  }
}

} // namespace modular::daw
