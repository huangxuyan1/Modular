#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>

// A line drawn through points along a timeline in beats: the points a user
// drew and the shape of each segment, kept as drawn (ADR-0012). Whoever plays
// a line, the line node (LineNode.h) on a value wire, and whoever draws one,
// works out its value at a beat here, so they agree.
//
// A point holds the shape of the segment that leaves it, toward the next
// point:
//
// - straight: from the point's value to the next one's, in proportion to the
//   beats along;
// - hold: the point's value until the next point;
// - curve: from the point's value to the next one's along a curve whose
//   tension runs from -1 to 1. The share of the way from the first value to
//   the last at `x` of the way along in beats, 0 to 1, is
//
//     share(x) = (1 - e^(-k x)) / (1 - e^(-k)),   k = 6 * tension,
//
//   and x itself for a tension of 0, the straight line. A positive tension
//   moves fast at first and settles into the next value; a negative one
//   starts slowly and moves fast at the end. A tension and its negative mirror
//   each other about the segment's middle: share_t(x) = 1 - share_-t(1 - x).
//   At the middle, share(1/2) = 1 / (1 + e^(-3 tension)): about 0.95 for a
//   tension of 1.
//
// Before its first point a line holds the first point's value; after its
// last, the last one's. On a point's beat it has the point's value, the last
// one's where several share a beat. A point's value may be minus infinity,
// as a level in decibels may be silence: it is minus infinity on its own beat
// and through a held segment, and counts as the line's floor, a finite value,
// inside a straight or curved segment, so a ramp to or from it is a ramp to
// or from the floor.
namespace modular::nodes {

// The values are saved (modular.line/1), so they stay as they are.
enum class LineShape : std::uint8_t { Straight = 0, Hold = 1, Curve = 2 };

struct LinePoint {
  double beat = 0.0;
  double value = 0.0;
  LineShape shape = LineShape::Straight;
  // A curve's, from -1 to 1; 0 for a straight or held segment.
  double tension = 0.0;
  bool operator==(const LinePoint&) const = default;
};

// How steep a curve of tension 1 is: k in the formula above.
inline constexpr double kCurveSteepness = 6.0;

// The share of the way along a curve of the tension at `along` of the way
// through it, both as the formula above takes them.
inline double curveShare(double along, double tension) {
  const double k = kCurveSteepness * tension;
  if (k == 0.0) return along;
  return std::expm1(-k * along) / std::expm1(-k);
}

// The value of the segment leaving `from` toward `to` at a beat between them:
// held, straight or curved by `from`'s shape, a value at minus infinity
// counting as `floor`. A beat outside them is taken at the nearer end.
inline double segmentValue(const LinePoint& from, const LinePoint& to, double beat,
                           double floor) {
  if (from.shape == LineShape::Hold) return from.value;
  const double span = to.beat - from.beat;
  const double along = span > 0 ? std::clamp((beat - from.beat) / span, 0.0, 1.0) : 1.0;
  const double first = std::isinf(from.value) ? floor : from.value;
  const double last = std::isinf(to.value) ? floor : to.value;
  const double share =
      from.shape == LineShape::Curve ? curveShare(along, from.tension) : along;
  return first + (last - first) * share;
}

// The line's value at a beat, as described above. The points are as
// checkLine() takes them.
inline double lineValueAt(std::span<const LinePoint> points, double beat, double floor) {
  // The first point after the beat: the one before it, if any, is in force.
  const auto after = std::upper_bound(
      points.begin(), points.end(), beat,
      [](double at, const LinePoint& point) { return at < point.beat; });
  if (after == points.begin()) return points.front().value;
  const auto& from = *(after - 1);
  if (after == points.end() || from.beat == beat) return from.value;
  return segmentValue(from, *after, beat, floor);
}

// Throws, saying why, unless the points make a line: at least one; each at a
// finite beat, zero or later, in beat order; each value a number or minus
// infinity; a curve's tension from -1 to 1 and any other shape's 0. And
// unless the floor is finite.
inline void checkLine(std::span<const LinePoint> points, double floor) {
  const auto refuse = [](const std::string& why) {
    throw std::invalid_argument("line: " + why);
  };
  if (!std::isfinite(floor)) refuse("the floor must be finite");
  if (points.empty()) refuse("it needs at least one point");
  double last = 0.0;
  for (const auto& point : points) {
    if (!std::isfinite(point.beat) || point.beat < 0)
      refuse("a point's beat must be finite, zero or later");
    if (point.beat < last) refuse("points must be in beat order");
    last = point.beat;
    if (std::isnan(point.value) || (std::isinf(point.value) && point.value > 0))
      refuse("a point's value must be a number or minus infinity");
    switch (point.shape) {
    case LineShape::Straight:
    case LineShape::Hold:
      if (point.tension != 0.0) refuse("only a curve has a tension");
      break;
    case LineShape::Curve:
      if (!(point.tension >= -1.0 && point.tension <= 1.0))
        refuse("a curve's tension must be from -1 to 1");
      break;
    default:
      refuse("a point's shape must be straight, hold or curve");
    }
  }
}

} // namespace modular::nodes
