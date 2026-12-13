#include "modular/Buffers.h"

namespace modular {

void ValueSlot::stepBytes(std::uint32_t frameOffset, const std::byte* data,
                          std::size_t size) {
  const std::uint32_t latest = steps_.empty() ? 0 : steps_.back().frame;
  assert(frameOffset >= latest && "value: a step before one already written");
  assert((frameOffset == 0 || frameOffset < numFrames_) &&
         "value: a step past its block's last frame");
  // Where asserts are compiled out, a step out of order holds from the
  // latest frame written.
  const std::uint32_t frame = std::max(frameOffset, latest);
  if (frame == 0) {
    first_.assign(data, data + size);
    return;
  }
  // Of several steps on one frame the last written holds.
  if (!steps_.empty() && steps_.back().frame == frame) {
    stepBytes_.resize(steps_.back().bytesBegin);
    steps_.pop_back();
  }
  // A step to the bytes in force is no step, so that what a reader finds
  // follows from the value at each frame alone.
  const std::span<const std::byte> held = bytesAt(frame);
  if (held.size() == size && std::equal(held.begin(), held.end(), data)) return;
  steps_.push_back({frame, stepBytes_.size()});
  stepBytes_.insert(stepBytes_.end(), data, data + size);
}

void ValueSlot::beginBlock(std::uint32_t numFrames) {
  numFrames_ = numFrames;
  if (steps_.empty()) return;
  // The block loop does not allocate: the last step's bytes move to the front
  // of their buffer, which then trades places with the first-frame value's.
  stepBytes_.erase(stepBytes_.begin(),
                   stepBytes_.begin() +
                       static_cast<std::ptrdiff_t>(steps_.back().bytesBegin));
  first_.swap(stepBytes_);
  stepBytes_.clear();
  steps_.clear();
}

std::vector<ValueSlot::Step>::const_iterator ValueSlot::firstStepAfter(
    std::uint32_t frameOffset) const {
  return std::upper_bound(
      steps_.begin(), steps_.end(), frameOffset,
      [](std::uint32_t frame, const Step& step) { return frame < step.frame; });
}

std::span<const std::byte> ValueSlot::bytesAt(std::uint32_t frameOffset) const {
  const auto after = firstStepAfter(frameOffset);
  if (after == steps_.begin()) return {first_.data(), first_.size()};
  const std::size_t begin = (after - 1)->bytesBegin;
  const std::size_t end = after == steps_.end() ? stepBytes_.size() : after->bytesBegin;
  return {stepBytes_.data() + begin, end - begin};
}

std::uint32_t ValueSlot::nextStep(std::uint32_t frameOffset) const {
  const auto after = firstStepAfter(frameOffset);
  return after == steps_.end() ? kNoStep : after->frame;
}

} // namespace modular
