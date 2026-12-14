#pragma once

#include <array>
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

// Play: the project's own Engine run in step with a sound device, block by
// block from the main output, as Bounce runs it into a file. The project
// graph gains no device node; the device is the app's own, and on Windows and
// macOS it is a private graph holding the audio output node (DefaultDevice.cpp).
//
// The device has a thread of its own and, by default, stays on: once open it
// plays silence while stopped, and Play only hands it the song (docs/daw.md,
// "The sound device"). Each turn the thread takes one block, the song's or
// silence, and writes it to the device, which sets the pace. Stop drops the
// song's blocks the device still queues, so the sound ends at the press, and
// a seek while playing drops them too, so the beat sought is heard next.
//
// The project may be edited while it plays (ADR-0011). The device's thread
// and whoever edits share one lock: the thread holds it while it makes each
// block, never while the device waits, and an edit is made under hold(), so it
// falls between two blocks. follow() then builds the next Engine from the
// edited graph and the running one, when the edit changed the graph's shape,
// and not otherwise.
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
  // the thread that writes, when Play stops, so the song ends where it is
  // heard, and at a seek while playing, so the beat sought is heard next. It
  // goes on with the next block written. A device that plays a block as it
  // takes it has none to drop.
  virtual void drop() {}
  // Whether the device plays what it is given yet: one just opened may take
  // a while to start, and the song waits for it, so its first note is heard.
  virtual bool running() const { return true; }
};

// Opens a device for blocks of at most `maxBlockFrames` at `sampleRate`;
// throws when it cannot. Empty where there is no sound device.
using OpenDevice = std::function<std::unique_ptr<SoundDevice>(
    double sampleRate, std::uint32_t maxBlockFrames)>;

// The default sound device: the system's default output on Windows and macOS,
// and nothing elsewhere.
OpenDevice defaultDevice();

// The play loop and the sound device it plays on. Each turn makes one block,
// the project's Engine run for it or silence, and hands it to the device. The
// turns run on the device's own thread, or, when stepped by hand, only when
// step() is called. Every call below is made from one thread, the one that
// edits the project; only the turns run on the device's thread.
class Playback {
public:
  Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand);
  ~Playback();
  Playback(const Playback&) = delete;
  Playback& operator=(const Playback&) = delete;

  // Whether a play loop is running, or has stopped by itself and not yet
  // been reaped.
  bool playing() const { return loop_ != nullptr; }

  // Starts Play from the timer's position and returns that beat. A device
  // that is open is not opened again; a closed one is opened first, and Play
  // waits for that. The song's first block goes to the device once it runs.
  // Throws, starting nothing, without exactly one timer (transportNodes,
  // Transport.h) and one main output, without a sound device, when the device
  // or the Engine cannot be made, or when no thread can be started to play
  // on. From here until stop() the project changes only under hold(), each
  // change followed by follow(). `afterBlock`, when given, runs after each
  // block on the device's thread, between blocks, as a meter is read.
  double start(Workspace& project, std::function<void()> afterBlock = {});
  // Ends Play at the beat heard: the timer is set to what heard() gives at
  // the call, the playhead the views last drew to within a block, on the
  // loop's lap where there is a loop node, so the next Play continues from
  // what was heard and nothing dropped is skipped. With nothing queued the
  // beat made is the beat heard; a loop that failed keeps the beat it made,
  // as it noted no beats after the failure. The song's blocks the
  // device still queues are dropped, so the sound ends within about a block;
  // a sound being added, an auditioned key, is cut with them. The device's
  // thread drops them at its next turn, and a device that is off then closes.
  // It does not wait for the device; stepped by hand, it drops them and, off,
  // closes the device at once.
  void stop();
  // Ends a play loop that stopped by itself on a failure, as stop() does,
  // and returns its message once. Returns nothing otherwise.
  std::string reap();
  // When stepped by hand: runs one turn. Returns whether it still plays.
  bool step();

  // The device's setting. Always on, the default, it stays open from when it
  // first opens until close(), playing silence while stopped. Off, Play opens
  // it and it closes after Stop, which drops the song it queued.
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
  // Stops Play, as stop() does, then plays out what the device queued, none
  // of the song's, and closes it. The next Play, or openDevice(), opens it
  // again. It may wait for the device.
  void close();

  // Sounds the samples once on the device, added to whatever it plays, the
  // song's blocks or silence, from its next block: an auditioned key. A new
  // sound cuts the one still sounding. The song and what Play makes of it are
  // unchanged. Opens a closed device first, as start() does, and, when it is
  // off and nothing plays, the device closes once the sound has played out.
  // Stepped by hand and stopped, it plays out at once. Throws, sounding
  // nothing, as start() does for the device.
  void sound(std::vector<float> left, std::vector<float> right);

  // While playing, the beat the device plays now: the beat made, less what
  // the device still has queued. Nothing when stopped, or when the device
  // has nothing queued, when the beat made is the beat heard. Only blocks made
  // since start() or the last afterSeek() count: until the device plays the
  // first of them, it is that block's beat, or nothing before it is made.
  std::optional<double> heard() const;
  // After a seek while playing, made under hold(): the song's blocks the
  // device still queues from before the seek are dropped, as at stop(), at
  // the device thread's next turn (stepped by hand, at once), so the beat
  // sought is heard next. The beat heard starts again at the next block, the
  // first made from the beat sought, as it does at start(): the views show
  // the beat sought from the seek on, also before the device's next turn, and
  // Stop before that block is heard stops there. A key auditioned and still
  // sounding is cut, as at Stop.
  void afterSeek();

  // Keeps the play loop between two blocks for as long as the result lives:
  // the lock the device's thread holds while it makes each block. Whoever
  // changes the project, or a node in it, while it may be playing does so
  // under this. The thread yields to a waiting caller after the block it is
  // making, so the wait is one block's processing at most, never a device's
  // write. Every other call here but step(), which takes the lock itself, may
  // be made while holding it, stop() included.
  [[nodiscard]] std::unique_lock<std::recursive_mutex> hold();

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
  // What make() made: a block of the song or silence in left_ and right_, no
  // block as the device closes, or the cut a Stop asks for.
  enum class Block { Song, Silence, None, Cut };
  Block make();
  std::optional<Block> makeHeld();
  std::unique_ptr<SoundDevice> openNow(std::string& failure) const;
  void write(Block block);
  void serve();
  void startThread();
  void ensureOpen();
  void playOut();
  void silenceSound();
  void stopThread();
  void failDevice(std::string message);

  OpenDevice open_;
  std::uint32_t blockFrames_;
  bool stepByHand_;
  std::atomic<bool> alwaysOn_{true};
  std::recursive_mutex block_;   // held while a block is made, and by hold()
  std::atomic<int> waiting_{0};  // callers of hold() the thread must let in
  std::uint64_t built_ = 0;
  std::unique_ptr<Loop> loop_;   // changed only under block_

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
  // The sound being added at the device, and how far it has gone; changed
  // only under block_.
  std::vector<float> soundLeft_, soundRight_;
  std::size_t soundAt_ = 0;
  // A Stop, or a seek while playing, asks the device to drop the song;
  // changed under block_, or once the thread has ended.
  bool cut_ = false;

  // The beat each block written began at, by its number, so the beat heard
  // is found from how many the device still queues. Read on the editing
  // thread while the device's thread writes them: each is atomic.
  static constexpr std::size_t kBeats = 256;
  // How many blocks of silence may be ahead of what is heard, stopped.
  static constexpr int kQuietBlocks = 3;
  std::array<std::atomic<double>, kBeats> beats_{};
  std::atomic<std::uint64_t> written_{0}; // blocks handed to the device
  std::atomic<std::uint64_t> played_{0};  // blocks it no longer queues
  // The first block of this Play, or since the last seek while playing.
  std::atomic<std::uint64_t> songFrom_{0};
};

} // namespace modular::daw
