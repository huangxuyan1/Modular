#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "modular/Buffers.h"
#include "Payloads.h"
#include "TimelineNodes.h"

// What a node that writes values over a timeline shares with a clip: it
// follows the anchors on a transport input, as ClipNode does (TimelineNodes.h),
// and reads from them the beat at any frame and a grid of frames to step on.
// A node keeps one, feeds it its transport input's events each block, and asks
// it; the follower writes nothing itself.
//
// - A play-from anchor (Play, a seek, a loop's wrap) starts the follower from
//   its beat, on its frame. A place anchor does the same for a follower that
//   follows nothing, and is ignored by one that follows, as a clip ignores it.
// - A tempo anchor re-anchors a follower that follows: the beat goes on from
//   the anchor's beat at the new tempo. It does not start it.
// - A stop anchor stops it at its beat, or at the beat reached when it names
//   none.
// - An anchor naming no finite beat or no positive tempo is ignored, but a
//   stop.
//
// The beat at a frame comes from the last anchor alone, as a clip's frames do,
// and a beat falls on the frame a clip would send a message at that beat. The
// grid is every millisecond's worth of frames, the sample rate's frames in a
// millisecond rounded, counted from the frame of the last anchor that started
// the follower, so where it falls never depends on how frames are cut into
// blocks, and a passage played from the same anchor steps alike every time.
//
// The time at a frame, in seconds, is the time the anchor that last started
// the follower says (its `seconds`, Payloads.h, or its beat at its tempo from
// beat 0 where it says none), counted on by the frames since at the sample
// rate. A tempo anchor changes how fast beats pass, never how fast time does.
//
// Execution state only: nothing here is saved.
namespace modular::nodes {

class TransportFollower {
public:
  // A stretch of a block under one anchor: frames [from, to), as offsets in
  // the block. `started` says an anchor on `from` started the follower.
  struct Stretch {
    std::uint32_t from = 0;
    std::uint32_t to = 0;
    bool started = false;
  };

  // Each Engine is a new stream: the follower follows nothing until an anchor
  // starts it, and its grid counts from frame 0 until then.
  void prepare(double sampleRate) {
    sample_rate_ = sampleRate;
    grid_ = static_cast<std::uint32_t>(std::max(1.0, std::round(sampleRate / 1000.0)));
    following_ = false;
    start_frame_ = 0;
    anchor_frame_ = 0;
    anchor_beat_ = 0.0;
    frames_per_beat_ = 0.0;
    start_seconds_ = 0.0;
  }

  // Takes one anchor arriving on the stream frame. Returns whether it started
  // the follower.
  bool take(const TransportAnchor& anchor, std::uint64_t frame) {
    const bool usable =
        std::isfinite(anchor.beat) && std::isfinite(anchor.tempo) && anchor.tempo > 0;
    switch (anchor.kind) {
    case TransportAnchor::Kind::PlayFrom:
      if (!usable) return false;
      start(anchor, frame);
      return true;
    case TransportAnchor::Kind::Place:
      if (!usable || following_) return false;
      start(anchor, frame);
      return true;
    case TransportAnchor::Kind::Tempo:
      if (!usable || !following_) return false;
      anchor_frame_ = frame;
      anchor_beat_ = anchor.beat;
      frames_per_beat_ = framesPerBeat(sample_rate_, anchor.tempo);
      return false;
    case TransportAnchor::Kind::Stop:
      // At the beat it names, or the beat reached when it names none.
      if (following_) {
        start_seconds_ = secondsAt(frame);
        anchor_beat_ = std::isfinite(anchor.beat) ? anchor.beat : beatAt(frame);
      }
      following_ = false;
      return false;
    }
    return false;
  }

  // Takes the block's anchors in order and calls run(Stretch) for each stretch of
  // the block between them, with the follower as it stands over that
  // stretch: up to the first frame holding an anchor, then from each such
  // frame, once every anchor on it is taken, to the next. An empty stretch is
  // not run.
  template <class Each>
  void walk(const EventBuffer& anchors, std::uint64_t blockStart, std::uint32_t frames,
            Each&& run) {
    std::uint32_t from = 0;
    bool started = false;
    for (const Event& event : anchors) {
      if (event.offset > from) {
        run(Stretch{from, event.offset, started});
        from = event.offset;
        started = false;
      }
      started = take(event.as<TransportAnchor>(), blockStart + event.offset) || started;
    }
    if (frames > from) run(Stretch{from, frames, started});
  }

  bool following() const { return following_; }

  // The beat at a stream frame: from the last anchor while following, and the
  // beat it stopped at, or 0, otherwise.
  double beatAt(std::uint64_t frame) const {
    if (!following_) return anchor_beat_;
    const double after =
        static_cast<double>(frame) - static_cast<double>(anchor_frame_);
    return anchor_beat_ + after / frames_per_beat_;
  }

  // The time at a stream frame, in seconds: from the anchor that last started
  // the follower, counted on by frames while following; the time it stopped
  // at, or 0, otherwise.
  double secondsAt(std::uint64_t frame) const {
    if (!following_) return start_seconds_;
    const double after = static_cast<double>(frame) - static_cast<double>(start_frame_);
    return start_seconds_ + after / sample_rate_;
  }

  // The stream frame a beat falls on while following, as a clip rounds it:
  // the anchor's frame plus the beats after it in frames, rounded. Before the
  // anchor's frame for a beat before its beat.
  double frameOf(double beat) const {
    return static_cast<double>(anchor_frame_) +
           std::round((beat - anchor_beat_) * frames_per_beat_);
  }

  // The frame of the last anchor that started the follower, or 0 before any.
  std::uint64_t startFrame() const { return start_frame_; }

  // The grid's spacing: the sample rate's frames in a millisecond, rounded, at
  // least 1.
  std::uint32_t gridFrames() const { return grid_; }

  // The first grid frame at or after the stream frame: startFrame() plus a
  // whole number of gridFrames(), and startFrame() itself for a frame before it.
  std::uint64_t gridAtOrAfter(std::uint64_t frame) const {
    if (frame <= start_frame_) return start_frame_;
    const std::uint64_t past = frame - start_frame_;
    return start_frame_ + (past + grid_ - 1) / grid_ * grid_;
  }

private:
  void start(const TransportAnchor& anchor, std::uint64_t frame) {
    following_ = true;
    start_frame_ = frame;
    anchor_frame_ = frame;
    anchor_beat_ = anchor.beat;
    frames_per_beat_ = framesPerBeat(sample_rate_, anchor.tempo);
    start_seconds_ = std::isfinite(anchor.seconds)
                         ? anchor.seconds
                         : anchor.beat * frames_per_beat_ / sample_rate_;
  }

  double sample_rate_ = 48000.0;
  std::uint32_t grid_ = 48;
  bool following_ = false;
  std::uint64_t start_frame_ = 0;
  std::uint64_t anchor_frame_ = 0;
  double anchor_beat_ = 0.0;
  double frames_per_beat_ = 0.0;
  double start_seconds_ = 0.0; // the time at start_frame_
};

} // namespace modular::nodes
