#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>

#include "modular/Workspace.h"

// Play: the project's own Engine run in step with a sound device, block by
// block from the main output, as Bounce runs it into a file. The project
// graph gains no device node; the device is the app's own, and on Windows it
// is a private graph holding the Windows audio output node (DefaultDevice.cpp).
//
// The project may be edited while it plays (ADR-0011). The play loop and
// whoever edits share one lock: the loop holds it for each block, and an edit
// is made under hold(), so it falls between two blocks. follow() then builds
// the next Engine from the edited graph and the running one, when the edit
// changed the graph's shape, and not otherwise.
namespace modular::daw {

// The rate Play runs the project at, and opens the device at.
inline constexpr double kPlayRate = 48000.0;

// Where Play sends the main output's blocks.
class SoundDevice {
public:
  virtual ~SoundDevice() = default;
  // Plays one stereo block, waiting while the device's queue is full, which
  // sets Play's pace. Returns a failure message, or nothing when it played.
  virtual std::string write(std::span<const float> left,
                            std::span<const float> right) = 0;
  // Called once after the last block when Play is stopped: lets what the
  // device still queued finish, so what was heard ends at the beat the timer
  // reached. It does not wait for more than that queue.
  virtual void finish() {}
};

// Opens a device for blocks of at most `maxBlockFrames` at `sampleRate`;
// throws when it cannot. Empty where there is no sound device.
using OpenDevice = std::function<std::unique_ptr<SoundDevice>(
    double sampleRate, std::uint32_t maxBlockFrames)>;

// The default sound device: the Windows default output on Windows, and
// nothing elsewhere.
OpenDevice defaultDevice();

// The play loop. Each turn runs the project's Engine for one block and hands
// the main output's block to the device. It runs on a worker thread, or, when
// stepped by hand, only when step() is called. Every call below is made from
// one thread, the one that edits the project; only the loop's turns run on
// the worker.
class Playback {
public:
  Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand);
  ~Playback();
  Playback(const Playback&) = delete;
  Playback& operator=(const Playback&) = delete;

  // Whether a play loop is running, or has stopped by itself and not yet
  // been reaped.
  bool playing() const { return loop_ != nullptr; }

  // Starts Play from the timer's position and returns that beat. Throws,
  // starting nothing, without exactly one timer (transportNodes, Transport.h)
  // and one main output, without a sound device, when the device or the
  // Engine cannot be made, or when no thread can be started to play on. From
  // here until stop() the project changes only under hold(), each change
  // followed by follow(). `afterBlock`, when given, runs after each block on
  // the loop's thread, between blocks, as a meter is read.
  double start(Workspace& project, std::function<void()> afterBlock = {});
  // Ends Play: the device plays out what it queued and closes, and the timer
  // stops at the beat its last block reached, or, where the transport has a
  // loop node, is set to the beat the loop node last made heard, so the next
  // Play continues from what was heard.
  void stop();
  // Ends a play loop that stopped by itself on a failure, as stop() does,
  // and returns its message once. Returns nothing otherwise.
  std::string reap();
  // When stepped by hand: runs one turn. Returns whether it still plays.
  bool step();

  // Keeps the play loop between two blocks for as long as the result lives:
  // the lock the loop holds for each block. Whoever changes the project, or
  // a node in it, while it may be playing does so under this. The loop yields
  // to a waiting caller after the block it is in, so the wait is one block at
  // most. Every other call here but step(), which takes the lock itself, may
  // be made while holding it, stop() included.
  [[nodiscard]] std::unique_lock<std::mutex> hold();

  // Makes the play loop follow a change to the project, made under hold().
  // Stopped, or when the graph's shape is as the Engine was compiled for (a
  // value change), it does nothing. After a structural edit it recompiles:
  // the next Engine takes over from the running one, so nodes in both keep
  // their state and the stream clock counts on. It then
  // - asks the timer to say its place again, for the nodes that joined;
  // - releases, through the merge it fed, every note held by a clip the
  //   edit took away; and
  // - finds the timer and the main output again. A timer that was replaced
  //   starts playing from where the old one was.
  // Throws, with the running Engine whole, when the edited graph cannot run:
  // no single timer or main output, a cycle, or a new node that will not
  // prepare. The caller then takes the edit back and calls settle().
  void follow(Workspace& project);
  // After an edit follow() refused was taken back: follows again, as it must
  // before the next block. A project that still cannot run stops the loop,
  // which reap() then reports with the reason.
  void settle(Workspace& project) noexcept;

  // How many Engines Play has built: one at each start(), one at each
  // structural edit followed. A value change builds none.
  std::uint64_t enginesBuilt() const { return built_; }

private:
  struct Loop;
  void work(Loop& loop);

  OpenDevice open_;
  std::uint32_t blockFrames_;
  bool stepByHand_;
  std::mutex block_;             // held for each block, and by hold()
  std::atomic<int> waiting_{0};  // callers of hold() the loop must let in
  std::uint64_t built_ = 0;
  std::unique_ptr<Loop> loop_;
};

} // namespace modular::daw
