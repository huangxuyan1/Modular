#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "modular/Workspace.h"

// Play: the project's own Engine run in step with a sound device, block by
// block from the main output, as Bounce runs it into a file. The project
// graph gains no device node; the device is the app's own, and on Windows it
// is a private graph holding the Windows audio output node (DefaultDevice.cpp).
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
// stepped by hand, only when step() is called.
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
  // Engine cannot be made, or when no thread can be started to play on. The
  // graph must not change shape until stop(). `afterBlock`, when given, runs
  // after each block on the loop's thread, between blocks, as a meter is read.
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

private:
  struct Loop;
  OpenDevice open_;
  std::uint32_t blockFrames_;
  bool stepByHand_;
  std::unique_ptr<Loop> loop_;
};

} // namespace modular::daw
