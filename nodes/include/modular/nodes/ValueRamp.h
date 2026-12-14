#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

// How a node that reads a value input moves to a new value without a jump in
// what is heard: a straight line over a fixed time, frame by frame. The time
// is in seconds, so a ramp covers the same stretch of sound at any rate, and
// the state moves one frame at a time, so the result depends on the frames the
// changes land on and never on how the frames are cut into blocks. The node
// calls target() on the first frame of each run of its input (ValueRuns.h),
// so a step inside a block starts its ramp on the step's own frame.

namespace modular::nodes {

class ValueRamp {
public:
  static constexpr double kSeconds = 0.005;

  // The ramp's length at a rate, in frames: at least one.
  static std::uint32_t framesAt(double sampleRate) {
    return static_cast<std::uint32_t>(
        std::max(1.0, std::round(sampleRate * kSeconds)));
  }

  // Called from prepare(): the next target() is the start value, with no ramp.
  void prepare(double sampleRate) {
    frames_ = framesAt(sampleRate);
    started_ = false;
    remaining_ = 0;
  }

  // The value input's value from this frame on. A new value starts a ramp from
  // wherever the last one reached, over the whole ramp time again. A value
  // that is not finite, or a change away from one, is taken with no ramp.
  void target(float value) {
    if (!started_) {
      started_ = true;
      target_ = value;
      current_ = value;
      remaining_ = 0;
      return;
    }
    if (std::bit_cast<std::uint32_t>(value) == std::bit_cast<std::uint32_t>(target_))
      return;
    target_ = value;
    // No line runs to or from a value that is not finite: it is taken at once.
    if (!std::isfinite(value) || !std::isfinite(current_)) {
      current_ = value;
      remaining_ = 0;
      return;
    }
    step_ = (static_cast<double>(value) - current_) / frames_;
    remaining_ = frames_;
  }

  // This frame's value. At rest it is the target exactly, so a constant input
  // gives what it gave before smoothing existed.
  float next() {
    if (remaining_ == 0) return target_;
    --remaining_;
    current_ = remaining_ == 0 ? static_cast<double>(target_) : current_ + step_;
    return static_cast<float>(current_);
  }

private:
  std::uint32_t frames_ = 1;
  std::uint32_t remaining_ = 0;
  bool started_ = false;
  float target_ = 0.0f;
  double current_ = 0.0;
  double step_ = 0.0;
};

} // namespace modular::nodes
