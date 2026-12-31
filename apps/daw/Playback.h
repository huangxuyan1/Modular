#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "modular/Workspace.h"

// The project's own Engine run in step with a sound device, block by block
// from the main output, as Bounce runs it into a file. The project graph gains
// no device node; the device is the app's own, and on Windows it is a private
// graph holding the Windows audio output node (DefaultDevice.cpp).
//
// The device has a thread of its own and, by default, stays on: once open it
// plays the project whether or not the song plays (docs/daw.md, "The sound
// device"). The Engine runs whenever the device is open, so a key auditioned
// sounds through its track's own instrument (Audition.h), stopped or playing.
// Play starts the timeline. Stop cuts the song at once, as a by-hand try asked
// (daw-gui ticket 24), dropping what the device queued, and the Engine runs
// on, so every note's release and every effect's tail ring after it, as the
// user asked of a running engine. Each turn the thread takes one block of the
// Engine, or silence while there is none, and writes it to the device, which
// sets the pace. A seek while playing drops the blocks the device still
// queues, so the beat sought is heard next.
//
// The project may be edited while the Engine runs, playing or not (ADR-0011).
// The device's thread and whoever edits share one lock: the thread holds it
// while it makes each block, never while the device waits, and an edit is made
// under hold(), so it falls between two blocks. follow() then builds the next
// Engine from the edited graph and the running one, when the edit changed the
// graph's shape, and not otherwise.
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
  // Called once after the last block, before the device closes: lets what
  // it still queued finish. It does not wait for more than that queue.
  virtual void finish() {}
  // How many of the blocks written the device has not played yet; called on
  // the thread that writes. The beat heard is that many blocks behind the
  // beat made. A device that plays a block as it takes it has none queued.
  virtual std::size_t queued() const { return 0; }
  // Drops the blocks written that it has not played yet, at once; called on
  // the thread that writes, at a seek while playing, so the beat sought is
  // heard next. It goes on with the next block written. A device that plays a
  // block as it takes it has none to drop.
  virtual void drop() {}
  // Whether the device plays what it is given yet: one just opened may take
  // a while to start, and the Engine waits for it, so the song's first note
  // and a key's first sample are heard.
  virtual bool running() const { return true; }
};

// Opens a device for blocks of at most `maxBlockFrames` at `sampleRate`;
// throws when it cannot. Empty where there is no sound device.
using OpenDevice = std::function<std::unique_ptr<SoundDevice>(
    double sampleRate, std::uint32_t maxBlockFrames)>;

// The default sound device: the Windows default output on Windows, and
// nothing elsewhere.
OpenDevice defaultDevice();

// The play loop and the sound device it plays on. Each turn makes one block,
// the project's Engine run for it or silence, and hands it to the device. The
// turns run on the device's own thread, or, when stepped by hand, only when
// step() is called. Every call below is made from one thread, the one that
// edits the project, which builds and releases every Engine; only the turns
// run on the device's thread.
class Playback {
public:
  Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand);
  ~Playback();
  Playback(const Playback&) = delete;
  Playback& operator=(const Playback&) = delete;

  // Whether the timeline runs: from start() until stop(), or until a failure
  // is reaped.
  bool playing() const { return playing_; }

  // Opens the device, when it is closed, and builds the project's Engine,
  // when there is none, so that it runs from the next block: what an
  // audition does first. A device that is open is not opened again; a closed
  // one is opened, and this waits for that. Throws, building nothing, without
  // exactly one timer (transportNodes, Transport.h) and one main output,
  // without a sound device, when the device or the Engine cannot be made, or
  // when no thread can be started to play on; `command` begins the message.
  // From here until halt() the project changes only under hold(), each change
  // followed by follow().
  void wake(Workspace& project, const char* command);
  // Builds the project's Engine when the device is open and there is none, so
  // that it runs whenever the device is open: the session asks after each
  // command, since the device opens on its own thread and new, open and bounce
  // release the Engine. A project the Engine cannot run is left without one;
  // Play says why.
  void runIfOpen(Workspace& project) noexcept;
  // Starts Play from the timer's position, as wake() first does, and returns
  // that beat. The song's first block goes to the device once it runs.
  // Throws, starting nothing, as wake() does. `afterBlock`, when given, runs
  // after each block of the song on the device's thread, between blocks, as a
  // meter is read; never after Stop.
  double start(Workspace& project, std::function<void()> afterBlock = {});
  // Ends Play at the beat heard: the timer is set to what heard() gives at the
  // call, the playhead the views last drew, on the loop's lap where there is a
  // loop node, so the next Play continues from what was heard and nothing
  // dropped is skipped; a failed Engine keeps the beat it made. The song's
  // blocks the device still queues are dropped, so the song ends within about
  // a block: the device's thread drops them at its next turn, or at once when
  // stepped by hand. The Engine runs on: every note gets its note-off on the
  // next block's first frame, the clips' at the timer's stop and a key still
  // held through its live notes, and the releases and tails they leave ring
  // out. They come in from where the Engine has got to, past what was dropped,
  // so the first kStopFadeFrames after the drop fade in. A device that is off
  // closes once they are quiet (setAlwaysOn).
  void stop();
  // Stops the timeline, as stop() does, and releases the project's Engine:
  // every instrument and effect falls silent from the next block. new, open
  // and bounce do it first, as they replace or render the nodes the Engine
  // runs. The next start() or wake() builds it again.
  void halt();
  // Ends an Engine that stopped running on a failure, as halt() does, and
  // returns its message once; also the message of one that halt() or wake()
  // ended before it was reaped. Returns nothing otherwise.
  std::string reap();
  // When stepped by hand: runs one turn, one block, when the device is open,
  // playing or stopped. Returns whether the song still plays.
  bool step();

  // The device's setting. Always on, the default, it stays open from when it
  // first opens until close(), the Engine running in it. Off, Play and an
  // audition open it, and once stopped it closes as soon as what rings after
  // Stop or an audition is quiet: the main output below -80 dBFS for
  // kQuietToClose frames, or kLongestRing frames at most. The quiet waits the
  // main output's path latency more, so a delayed sound is not cut.
  bool alwaysOn() const { return alwaysOn_.load(std::memory_order_acquire); }
  void setAlwaysOn(bool on);
  // Opens the device now, when it is always on and closed, without waiting:
  // on the device's thread, or at once when stepped by hand. A program calls
  // it as it starts. A failure is kept for device(); the next Play tries again.
  void openDevice();
  struct DeviceState {
    bool open = false;
    std::string failure; // why it last failed to open or play, if it did
  };
  DeviceState device() const;
  // Halts, as halt() does, Stop dropping the song's queue, then plays out what
  // the device still queued and closes it. The next Play, or openDevice(), opens
  // it again. It may wait for the device.
  void close();

  // While playing, the beat the device plays now: the beat of the timeline at
  // the frame heard, which is the frame made less what the device still queues
  // less the main output's path latency (Engine::pathLatency), in beats at the
  // tempo played there. Nothing when stopped, when the timer's position is the
  // beat heard. Only blocks made since start() or the last afterSeek() count:
  // until the device plays the first of them, it is that block's beat, or
  // nothing before it is made.
  std::optional<double> heard() const;
  // After a seek while playing, made under hold(): the song's blocks the device
  // still queues from before the seek are dropped, as at stop(), at the device
  // thread's next turn (stepped by hand, at once), so the beat sought is heard
  // next. The beat heard starts again at the next block, the first made from
  // the beat sought, as it does at start(): the views show the beat sought from
  // the seek on, and Stop before that block is heard stops there. Stopped, it
  // does nothing.
  void afterSeek();

  // Keeps the play loop between two blocks for as long as the result lives:
  // the lock the device's thread holds while it makes each block. Whoever
  // changes the project, or a node in it, while the Engine runs does so under
  // this. The thread yields to a waiting caller after the block it is
  // making, so the wait is one block's processing at most, never a device's
  // write. Every other call here but step(), which takes the lock itself, may
  // be made while holding it, stop() included.
  [[nodiscard]] std::unique_lock<std::recursive_mutex> hold();

  // Makes the Engine follow a change to the project, made under hold().
  // With no Engine, or when the graph's shape is as the Engine was compiled
  // for (a value change), it does nothing. After a structural edit it
  // recompiles, playing or stopped: the next Engine takes over from the
  // running one, so nodes in both keep their state and the stream clock
  // counts on. It then
  // - asks the timer to say its place again, for the nodes that joined;
  // - releases, through the merge it fed, every note held by a clip the
  //   edit took away; and
  // - finds the timer and the main output again. While playing, a timer that
  //   was replaced starts playing from where the old one was.
  // Throws, with the running Engine whole, when the edited graph cannot run:
  // no single timer or main output, a cycle, or a new node that will not
  // prepare. The caller then takes the edit back and calls settle().
  void follow(Workspace& project);
  // After an edit follow() refused was taken back: follows again, as it must
  // before the next block. A project that still cannot run stops the Engine,
  // which reap() then reports with the reason.
  void settle(Workspace& project) noexcept;

  // How many Engines have been built: one each time the Engine starts (a
  // start() or wake() with none built), and one at each structural edit
  // followed. A value change builds none.
  std::uint64_t enginesBuilt() const { return built_; }

  // After Stop or an audition, how long the main output stays quiet before a
  // device that is off closes, and the longest it rings before it closes
  // anyway.
  static constexpr std::uint64_t kQuietToClose =
      static_cast<std::uint64_t>(kPlayRate / 10);
  static constexpr std::uint64_t kLongestRing =
      static_cast<std::uint64_t>(kPlayRate * 30);
  // How long what rings after a Stop's drop fades in: 10 ms, long enough that
  // the jump into it is no click, short enough that a tail is heard whole.
  static constexpr std::uint64_t kStopFadeFrames =
      static_cast<std::uint64_t>(kPlayRate / 100);

private:
  struct Run;
  // What make() made: a block of the song, a block while stopped (the
  // Engine's, or silence), no block as the device closes, or the drop a seek
  // asks for.
  enum class Block { Song, Stopped, None, Cut };
  Block make();
  std::optional<Block> makeHeld();
  std::unique_ptr<SoundDevice> openNow(std::string& failure) const;
  void write(Block block);
  void serve();
  void startThread(const char* command);
  void ensureOpen(const char* command);
  bool closeDue() const;
  Block closeNow();
  void build(Workspace& project, const char* command);
  void releaseEngine();
  void stopThread();
  void failDevice(std::string message);

  OpenDevice open_;
  std::uint32_t blockFrames_;
  bool stepByHand_;
  std::atomic<bool> alwaysOn_{true};
  std::recursive_mutex block_;   // held while a block is made, and by hold()
  std::atomic<int> waiting_{0};  // callers of hold() the thread must let in
  std::uint64_t built_ = 0;
  // The Engine, built and released on the editing thread under block_.
  std::unique_ptr<Run> run_;
  // The failure of an Engine released before reap() reported it.
  std::string unreported_;
  // A Play, a Stop or an audition since the Engine was built: a device that
  // is off waits for what they sound before it closes.
  bool awake_ = false;
  // Frames of a Stop's fade-in made so far; kStopFadeFrames when none runs.
  // Under block_.
  std::uint64_t fadeAt_ = kStopFadeFrames;
  bool playing_ = false; // the timeline runs; changed only under block_

  // The device, its thread and what they are asked. `device_` is set and
  // reset under `state_`, and used only by the thread that writes.
  mutable std::mutex state_;
  std::condition_variable changed_;
  std::unique_ptr<SoundDevice> device_;
  bool wantOpen_ = false; // open it, or keep it open
  bool closing_ = false;  // playing out its queue before it closes
  bool quit_ = false;     // the thread ends
  std::atomic<bool> ending_{false}; // as quit_, read while it waits for the lock
  std::string failure_;
  std::thread thread_;
  std::vector<float> left_, right_; // the block being written
  // A seek while playing asks the device to drop the song; changed under
  // block_, or once the thread has ended.
  bool cut_ = false;
  // Once stopped: frames the main output has been quiet, and frames since
  // the Engine last had a reason to sound (a Stop, a wake). Under block_.
  std::uint64_t quiet_ = 0;
  std::uint64_t ringing_ = 0;

  // The beat of the timeline at the start and at the end of each block
  // written, by its number modulo `history_`, so the beat heard is found from
  // how many the device still queues and how far the main output lags. Read
  // on the editing thread while the device's thread writes them: each is
  // atomic. They hold kHistorySeconds of blocks, at least 1024: more than the
  // ten seconds a path latency may reach (Engine.h) and a device's queue.
  static constexpr double kHistorySeconds = 11.0;
  std::size_t history_;
  std::unique_ptr<std::atomic<double>[]> starts_;
  std::unique_ptr<std::atomic<double>[]> ends_;
  // How many blocks may be ahead of what is heard, stopped.
  static constexpr int kQuietBlocks = 3;
  std::atomic<std::uint64_t> written_{0}; // blocks handed to the device
  std::atomic<std::uint64_t> played_{0};  // blocks it no longer queues
  // The first block of this Play, or since the last seek while playing.
  std::atomic<std::uint64_t> songFrom_{0};
  // The main output's path latency in the Engine, in frames: set on the
  // editing thread, read on both.
  std::atomic<std::uint64_t> latency_{0};
};

} // namespace modular::daw
