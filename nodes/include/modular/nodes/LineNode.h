#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Line.h"
#include "Payloads.h"
#include "TransportFollower.h"

// Plays a line (Line.h) on a value wire as steps (ADR-0012): the points it
// holds as its setting, in beats, followed on a transport input as a clip
// follows it (TransportFollower.h), so a loop, a seek and a tempo change reach
// it with no wiring of its own. It knows nothing of what it feeds.
//
// While it follows:
//
// - every point's value is a step on its own beat's frame, the frame a clip
//   would send a message at that beat; of several points on one frame the
//   last holds;
// - a straight or curved segment adds a step at each frame of the follower's
//   grid strictly between its two points' frames, at the line's value at that
//   grid frame's beat; a held segment adds none;
// - so the value at a frame is the line's value at the last grid frame or
//   point frame at or before it, whichever is later, and where a play from the
//   same anchor steps never depends on how frames are cut into blocks.
//
// A tempo anchor moves the frames of the points after it with the beat, and
// the beat of a grid frame is read from the anchor in force: one that lands
// between two grid frames, a tempo typed while playing, steps a ramp there to
// its value under the new tempo. Tempo steps on the grid itself land on grid
// frames.
//
// Stopped, or before any anchor starts it, it holds the line's value at the
// beat the follower stands at. The points are set between two blocks, as
// every setting is: no recompile, and the next block finds the value again.
//
// Execution state is the follower alone: nothing played is saved.
namespace modular::nodes {

class LineNode : public Node {
public:
  // Throws, changing nothing, for points or a floor checkLine() refuses.
  LineNode(Graph& graph, std::vector<LinePoint> points, double floor)
      : Node(graph), points_(checked(std::move(points), floor)), floor_(floor) {
    transport_ = addInput(PortType::event(subtype::Transport), "transport");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId transport() const { return transport_; }
  PortId out() const { return out_; }

  const std::vector<LinePoint>& points() const { return points_; }
  // What a point at minus infinity counts as inside a straight or curved
  // segment (Line.h).
  double floor() const { return floor_; }

  // Replaces the points whole, between blocks. Throws, changing nothing, for
  // points checkLine() refuses.
  void setPoints(std::vector<LinePoint> points) {
    points_ = checked(std::move(points), floor_);
  }

  void prepare(const PrepareInfo& info) override { follower_.prepare(info.sampleRate); }

  void process(ProcessContext& ctx) override {
    ValueSlot& out = ctx.valueOut(out_);
    const std::uint64_t start = ctx.blockStartFrame();
    follower_.walk(ctx.eventsIn(transport_), start, ctx.numFrames(),
                   [&](TransportFollower::Stretch run) {
                     play(out, start, start + run.from, start + run.to);
                   });
    // A block of no frames still writes the wire.
    if (ctx.numFrames() == 0) out.set(static_cast<float>(valueAt(start)));
  }

private:
  static constexpr std::uint64_t kNever = std::numeric_limits<std::uint64_t>::max();
  // 2^63: past any stream frame a block reaches, and a double converts below it
  // exactly.
  static constexpr double kLastFrame = 9223372036854775808.0;

  static std::vector<LinePoint> checked(std::vector<LinePoint> points, double floor) {
    checkLine(points, floor);
    return points;
  }

  // Steps over the stream frames [from, to), under one anchor.
  void play(ValueSlot& out, std::uint64_t blockStart, std::uint64_t from,
            std::uint64_t to) const {
    for (auto frame = from; frame < to; frame = nextChange(frame))
      out.step(static_cast<std::uint32_t>(frame - blockStart),
               static_cast<float>(valueAt(frame)));
  }

  double frameOf(const LinePoint& point) const { return follower_.frameOf(point.beat); }

  // How many points fall on the frame or before it.
  std::size_t pointsBy(std::uint64_t frame) const {
    const double at = static_cast<double>(frame);
    return static_cast<std::size_t>(
        std::upper_bound(points_.begin(), points_.end(), at,
                         [&](double f, const LinePoint& point) {
                           return f < frameOf(point);
                         }) -
        points_.begin());
  }

  // The last grid frame at or before the frame, while following.
  std::uint64_t gridAtOrBefore(std::uint64_t frame) const {
    const auto next = follower_.gridAtOrAfter(frame);
    if (next == frame || next == follower_.startFrame()) return next;
    return next - follower_.gridFrames();
  }

  double valueAt(std::uint64_t frame) const {
    if (!follower_.following())
      return lineValueAt(points_, follower_.beatAt(frame), floor_);
    const auto by = pointsBy(frame);
    if (by == 0) return points_.front().value;
    const auto& last = points_[by - 1];
    if (by == points_.size() || last.shape == LineShape::Hold) return last.value;
    const auto grid = gridAtOrBefore(frame);
    if (static_cast<double>(grid) <= frameOf(last)) return last.value;
    return segmentValue(last, points_[by], follower_.beatAt(grid), floor_);
  }

  // The first frame after this one at which the value may change: the next
  // point's, or inside a straight or curved segment the next grid frame.
  std::uint64_t nextChange(std::uint64_t frame) const {
    if (!follower_.following()) return kNever;
    const auto by = pointsBy(frame);
    if (by == points_.size()) return kNever;
    // A point too far off for a stream frame is never reached.
    const double at = frameOf(points_[by]);
    auto next = at < kLastFrame ? static_cast<std::uint64_t>(at) : kNever;
    if (by > 0 && points_[by - 1].shape != LineShape::Hold)
      next = std::min(next, follower_.gridAtOrAfter(frame + 1));
    return next;
  }

  std::vector<LinePoint> points_;
  double floor_;
  PortId transport_ = kNoPort, out_ = kNoPort;
  TransportFollower follower_;
};

} // namespace modular::nodes
