#include "Playback.h"

#include <algorithm>
#include <atomic>
#include <chrono>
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
using nodes::LoopNode;
using nodes::MainOutputNode;
using nodes::MidiMsg;
using nodes::TimerNode;

namespace {

// The timer and the main output a project plays through, and the loop node
// beside the timer, or none for a bare timer.
struct Ends {
  TimerNode* timer;
  LoopNode* loop;
  const MainOutputNode* output;
};

Ends endsOf(Workspace& project) {
  const auto transport = transportNodes(project);
  const auto output = mainOutputOf(project);
  if (!transport || !output)
    throw std::invalid_argument(
        "play: the project needs exactly one timer and one main output");
  return {transport->timer, transport->loop,
          &static_cast<const MainOutputNode&>(project.graph().node(*output))};
}

// A clip and the MIDI merge it feeds. Should the clip leave the graph while
// it holds notes, the merge is where they are released.
struct Feed {
  const ClipNode* clip;
  EventMergeNode* merge;
};

void feedsOf(Graph& graph, std::vector<Feed>& feeds) {
  for (const auto id : graph.nodeIds()) {
    auto& node = graph.node(id);
    if (auto* supernode = dynamic_cast<Supernode*>(&node)) {
      feedsOf(supernode->inner(), feeds);
    } else if (const auto* clip = dynamic_cast<const ClipNode*>(&node)) {
      for (const auto& wire : graph.connectionsOf(id, clip->midi()))
        if (auto* merge = dynamic_cast<EventMergeNode*>(&graph.node(wire.dstNode));
            merge && merge->eventSubtype() == nodes::subtype::Midi)
          feeds.push_back({clip, merge});
    }
  }
}

} // namespace

struct Playback::Loop {
  Loop(Workspace& project, Ends ends, std::uint32_t blockFrames,
       std::function<void()> afterBlock)
      : timer(ends.timer), loop(ends.loop), output(ends.output),
        engine(std::make_unique<Engine>(project.graph(), kPlayRate, blockFrames)),
        blockFrames(blockFrames), afterBlock(std::move(afterBlock)) {
    compiledFor(project);
  }

  // One block through the project. On a failure it keeps the message and
  // marks the loop done.
  bool turn() {
    engine->process(blockFrames);
    // A node reports a failure rather than throwing while it processes.
    auto message = engine->errorMessage();
    if (message.empty()) {
      if (afterBlock) afterBlock();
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
    feedsOf(project.graph(), feeds);
  }

  // The beat that is made: the loop node's where there is one.
  double made() const { return loop ? loop->position() : timer->position(); }

  // Set at start and by follow(), between blocks.
  TimerNode* timer;
  LoopNode* loop; // the transport's, or none for a bare timer
  const MainOutputNode* output;
  std::unique_ptr<Engine> engine;
  std::uint32_t blockFrames;
  // The shape the Engine was compiled for; none after a recompile that
  // failed, when the next follow() must recompile whatever the shape.
  std::optional<GraphShape> shape;
  std::vector<Feed> feeds;
  std::function<void()> afterBlock;
  bool started = false; // the song's first block has gone to the device
  std::atomic<bool> done{false};
  std::string failure; // written by the loop before `done`
};

Playback::Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand)
    : open_(std::move(open)), blockFrames_(blockFrames), stepByHand_(stepByHand),
      left_(blockFrames), right_(blockFrames),
      kept_(kKept * 2 * static_cast<std::size_t>(blockFrames)) {}

Playback::~Playback() {
  stop();
  close();
}

double Playback::start(Workspace& project, std::function<void()> afterBlock) {
  if (loop_) throw std::logic_error("play: already playing");
  const auto ends = endsOf(project);
  if (!open_) throw std::invalid_argument("play: there is no sound device");
  if (blockFrames_ == 0) throw std::invalid_argument("play: block size must be positive");

  const auto held = hold();
  ensureOpen();

  auto loop = std::make_unique<Loop>(project, ends, blockFrames_, std::move(afterBlock));
  auto& timer = *ends.timer;
  const double from = timer.position();
  // What is heard until the first block runs.
  if (ends.loop) ends.loop->setPosition(from);
  timer.play();
  songFrom_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
  loop_ = std::move(loop);
  ++built_;
  return from;
}

// Under hold(): an open device is not opened again. A closed one, or one
// playing out its queue to close, opens: at once when stepped by hand, or on
// its thread while this waits, since opening does not take the lock held
// here. Throws why it cannot.
void Playback::ensureOpen() {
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
  startThread();
  std::unique_lock<std::mutex> state(state_);
  if (device_ && !closing_) return;
  wantOpen_ = true;
  failure_.clear();
  changed_.notify_all();
  changed_.wait(state, [this] { return (device_ && !closing_) || !wantOpen_; });
  if (!device_ || closing_) throw std::invalid_argument(failure_);
}

void Playback::sound(std::vector<float> left, std::vector<float> right) {
  if (!open_) throw std::invalid_argument("audition: there is no sound device");
  if (blockFrames_ == 0)
    throw std::invalid_argument("audition: block size must be positive");
  {
    const auto held = hold();
    ensureOpen();
    soundLeft_ = std::move(left);
    soundRight_ = std::move(right);
    soundRight_.resize(soundLeft_.size());
    soundAt_ = 0;
  }
  if (stepByHand_ && !loop_) playOut();
}

// Stepped by hand and stopped, nobody steps: the sound plays out at once, and
// a device that is off then closes. A device that does not run yet takes one
// block of silence, and the sound waits for the next call.
void Playback::playOut() {
  while (device_) {
    Block block;
    {
      const auto held = hold();
      if (soundAt_ >= soundLeft_.size()) {
        if (!alwaysOn()) write(Block::None);
        return;
      }
      const bool runs = device_->running();
      block = make();
      if (!runs) {
        write(block);
        return;
      }
    }
    write(block);
  }
}

// Under block_: no sound is left to add.
void Playback::silenceSound() {
  soundLeft_ = {};
  soundRight_ = {};
  soundAt_ = 0;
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

void Playback::startThread() {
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
    throw std::invalid_argument("play: cannot start a thread to play on");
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

// Under block_: the next block for the device, into left_ and right_. The
// song's, once the device runs; silence while stopped, or while the device
// is starting; none when the device should close, being off and stopped. A
// Stop's cut comes first: no block, but the device drops what it queued.
Playback::Block Playback::make() {
  if (std::exchange(cut_, false)) return Block::Cut;
  const auto number = written_.load(std::memory_order_relaxed);
  auto* loop = loop_.get();
  if (loop && loop->done.load(std::memory_order_acquire)) loop = nullptr;
  const bool sounding = soundAt_ < soundLeft_.size();
  if (!loop && !alwaysOn() && !sounding) {
    const std::lock_guard<std::mutex> state(state_);
    wantOpen_ = false;
    closing_ = true;
    return Block::None;
  }
  auto silence = [&] {
    std::fill(left_.begin(), left_.end(), 0.0f);
    std::fill(right_.begin(), right_.end(), 0.0f);
  };
  auto block = Block::Silence;
  if (loop) {
    beats_[number % kBeats].store(loop->made(), std::memory_order_relaxed);
    if (!loop->started) loop->started = device_->running();
    if (loop->started && loop->turn()) {
      std::copy_n(loop->output->left().data(), blockFrames_, left_.data());
      std::copy_n(loop->output->right().data(), blockFrames_, right_.data());
      block = Block::Song;
    }
  }
  if (block == Block::Silence) silence();
  // A sound, such as an auditioned key, is added at the device, once it runs:
  // what the song makes is the same with it or without.
  if (sounding && device_->running()) {
    const auto frames = std::min<std::size_t>(blockFrames_, soundLeft_.size() - soundAt_);
    for (std::size_t i = 0; i < frames; ++i) {
      left_[i] += soundLeft_[soundAt_ + i];
      right_[i] += soundRight_[soundAt_ + i];
    }
    soundAt_ += frames;
    if (soundAt_ == soundLeft_.size()) silenceSound();
  }
  const auto kept = kept_.begin() + static_cast<std::ptrdiff_t>(
                                        (number % kKept) * 2 * blockFrames_);
  std::copy(left_.begin(), left_.end(), kept);
  std::copy(right_.begin(), right_.end(), kept + blockFrames_);
  written_.store(number + 1, std::memory_order_release);
  return block;
}

// Under block_, on the thread that writes, after the device dropped the last
// `dropped` blocks written: the sound added from the next block is their first
// kFadeFrames, fading to nothing, so the song does not end on a click. A key
// auditioned since the Stop sounds on with the fade added. Blocks no longer
// kept, from a deeper queue, end at once.
void Playback::fadeOut(std::uint64_t dropped) {
  const auto written = written_.load(std::memory_order_relaxed);
  if (dropped == 0 || dropped > std::min<std::uint64_t>(written, kKept)) return;
  const auto first = written - dropped;
  const auto frames = static_cast<std::size_t>(
      std::min<std::uint64_t>(kFadeFrames, dropped * blockFrames_));
  const auto from = static_cast<std::ptrdiff_t>(soundAt_);
  std::vector<float> left(soundLeft_.begin() + from, soundLeft_.end());
  std::vector<float> right(soundRight_.begin() + from, soundRight_.end());
  left.resize(std::max(left.size(), frames));
  right.resize(left.size());
  for (std::size_t i = 0; i < frames; ++i) {
    const auto at = ((first + i / blockFrames_) % kKept) * 2 * blockFrames_ +
                    i % blockFrames_;
    const auto gain = static_cast<float>(frames - i) / static_cast<float>(frames);
    left[i] += kept_[at] * gain;
    right[i] += kept_[at + blockFrames_] * gain;
  }
  soundLeft_ = std::move(left);
  soundRight_ = std::move(right);
  soundAt_ = 0;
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
      if (loop_) loop_->fail(error.what());
    }
  }
}

// Hands the block made to the device, outside the lock: whoever edits does
// not wait for the device. A device that fails closes, and stops Play. No
// block means the device closes, once it has played out its queue. A cut
// drops what the device queued, and its fade is added from the next block.
void Playback::write(Block block) {
  if (block == Block::Cut) {
    const auto dropped = device_->drop();
    played_.store(written_.load(std::memory_order_acquire), std::memory_order_release);
    const auto held = hold();
    fadeOut(dropped);
    return;
  }
  if (block == Block::None) {
    device_->finish();
    {
      // What a device that closes did not sound is not kept for the next.
      const auto held = hold();
      silenceSound();
    }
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

void Playback::failDevice(std::string message) {
  {
    const auto held = hold();
    if (loop_ && !loop_->done.load(std::memory_order_acquire)) loop_->fail(message);
    silenceSound();
  }
  const std::lock_guard<std::mutex> state(state_);
  device_.reset(); // a failed device has nothing worth playing out
  wantOpen_ = false;
  failure_ = std::move(message);
  changed_.notify_all();
}

// The device's thread: opens the device when asked, then writes block after
// block to it, the device setting the pace, until it closes or the thread
// is told to end. Silence never runs ahead of the clock, so a device that
// takes blocks at once is not flooded with it, nor fills the device's queue.
void Playback::serve() {
  using Clock = std::chrono::steady_clock;
  const auto period = std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(blockFrames_ / kPlayRate));
  auto silenceDue = Clock::now();
  bool quiet = false; // the last block written was silence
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
    if (quiet) {
      // While only silence goes out, the next block is made as late as the
      // device allows, so a sound added to it, an auditioned key, is heard
      // soon: never more than kQuietBlocks ahead of the clock, nor queued.
      const auto now = Clock::now();
      silenceDue = std::max(silenceDue, now) + period;
      if (silenceDue - now > kQuietBlocks * period)
        std::this_thread::sleep_until(silenceDue - kQuietBlocks * period);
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
    quiet = block == Block::Silence;
    if (!quiet) silenceDue = Clock::now();
    write(block);
    state.lock();
  }
}

void Playback::stop() {
  if (!loop_) return;
  const auto held = hold();
  // The beat heard, read now: the beat each block began at is the loop
  // node's where there is one, so on its lap. A loop that failed made no
  // beats after the failure, and the beat it made stands.
  const auto beat = loop_->done.load(std::memory_order_acquire)
                        ? loop_->made()
                        : heard().value_or(loop_->made());
  // The Engine goes first; then the timer keeps the beat heard.
  auto& timer = *loop_->timer;
  loop_.reset();
  timer.stop();
  timer.setPosition(beat);
  // A key still sounding is cut with the song, and the device drops what it
  // queued at its next turn. Stepped by hand there is no thread: it drops
  // them now, the fade plays out and a device that is off closes.
  silenceSound();
  if (!stepByHand_) {
    cut_ = true;
  } else if (device_) {
    write(Block::Cut);
    playOut();
  }
}

std::string Playback::reap() {
  if (!loop_ || !loop_->done.load(std::memory_order_acquire)) return {};
  auto message = loop_->failure;
  stop();
  return message;
}

bool Playback::step() {
  if (!stepByHand_) throw std::logic_error("play: not stepped by hand");
  if (!loop_ || loop_->done.load(std::memory_order_acquire) || !device_) return false;
  Block block;
  {
    const auto held = hold();
    block = make();
  }
  write(block);
  return loop_ && !loop_->done.load(std::memory_order_acquire);
}

void Playback::setAlwaysOn(bool on) {
  alwaysOn_.store(on, std::memory_order_release);
  if (on) {
    openDevice();
  } else if (stepByHand_ && !loop_ && device_) {
    write(Block::None);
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
    startThread();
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
  stop();
  stopThread();
  // The thread has ended, so nothing else uses the device. A Stop it had not
  // carried out yet is carried out here: what it queued is dropped, and only
  // the fade plays out.
  if (device_ && !closing_) {
    const auto held = hold();
    if (std::exchange(cut_, false)) {
      write(Block::Cut);
      while (device_ && device_->running() && soundAt_ < soundLeft_.size())
        write(make());
    }
  }
  cut_ = false;
  silenceSound();
  if (device_ && !closing_) device_->finish();
  const std::lock_guard<std::mutex> state(state_);
  device_.reset();
  wantOpen_ = false;
  closing_ = false;
}

std::optional<double> Playback::heard() const {
  if (!loop_) return std::nullopt;
  const auto written = written_.load(std::memory_order_acquire);
  auto played = played_.load(std::memory_order_acquire);
  const auto from = songFrom_.load(std::memory_order_acquire);
  if (played >= written) return std::nullopt;
  const auto oldest = written - std::min<std::uint64_t>(written, kBeats - 1);
  played = std::max({played, from, oldest});
  if (played >= written) return std::nullopt;
  return beats_[played % kBeats].load(std::memory_order_relaxed);
}

std::unique_lock<std::recursive_mutex> Playback::hold() {
  waiting_.fetch_add(1, std::memory_order_acq_rel);
  std::unique_lock<std::recursive_mutex> held(block_);
  waiting_.fetch_sub(1, std::memory_order_acq_rel);
  return held;
}

void Playback::follow(Workspace& project) {
  if (!loop_ || loop_->done.load(std::memory_order_acquire)) return;
  auto& loop = *loop_;
  const GraphShape shape(project.graph());
  if (loop.shape == shape) return; // a value change: the Engine runs on

  const auto ends = endsOf(project);
  // What the clips this edit took away still hold. They are read now: the
  // recompile releases those clips, and nothing may keep them after it.
  std::vector<std::pair<EventMergeNode*, MidiMsg>> releases;
  for (const Feed& feed : loop.feeds)
    if (!shape.holds(feed.clip) && shape.holds(feed.merge))
      for (const MidiMsg& message : feed.clip->releases())
        releases.emplace_back(feed.merge, message);

  // A timer the edit replaced hands over now, while the Engine still keeps
  // it alive: the recompile releases it, and the journal may not hold it. The
  // new one goes on from the beat that is heard, which a loop node that left
  // with the old timer knew.
  const bool replaced = ends.timer != loop.timer;
  const double place = loop.made();
  if (replaced) loop.timer->stop();

  // If this throws, the running Engine is whole but may not run the edited
  // graph, and carried nodes may have been told of ports the caller now takes
  // back: whatever the shape then is, the next follow() recompiles.
  loop.shape.reset();
  try {
    auto next = std::make_unique<Engine>(project.graph(), std::move(*loop.engine));
    loop.engine = std::move(next);
  } catch (...) {
    if (replaced) loop.timer->play();
    throw;
  }
  ++built_;
  loop.compiledFor(project);

  for (const auto& [merge, message] : releases) merge->sendNext(message);
  if (replaced) {
    ends.timer->setPosition(place);
    if (ends.loop) ends.loop->setPosition(place);
    ends.timer->play();
  }
  loop.timer = ends.timer;
  loop.loop = ends.loop;
  loop.output = ends.output;
  // A new timer's first block sends a play-from, which says as much.
  loop.timer->announce();
}

void Playback::settle(Workspace& project) noexcept {
  try {
    follow(project);
  } catch (const std::exception& error) {
    loop_->fail(error.what());
  } catch (...) {
    loop_->fail("play: the project cannot run");
  }
}

} // namespace modular::daw
