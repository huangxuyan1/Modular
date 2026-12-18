#include "Delays.h"

#include <algorithm>
#include <utility>

namespace modular {

namespace {
// The events a delayed input can hold in flight before its ring grows: many
// more than a busy input sends within any delay a node reports, at a few
// kilobytes for each delayed input.
constexpr std::size_t kEventRoom = 256;
// The same for a delayed value's changes, each with room for the bytes of a
// number or a small struct; a value's changes are fewer than its frames.
constexpr std::size_t kValueRoom = 64;
constexpr std::size_t kValueBytes = 16;
} // namespace

AudioDelay::AudioDelay(const AudioStorage& source, std::uint64_t frames,
                       std::uint32_t channels, std::uint32_t maxBlockFrames)
    : Delay(frames), source_(&source),
      line_(channels, std::vector<float>(static_cast<std::size_t>(frames), 0.0f)) {
  out_.allocate(channels, maxBlockFrames);
}

void AudioDelay::run(std::uint64_t, std::uint32_t numFrames) {
  // In runs up to the line's end: each frame of the run reads what was written
  // at its place a whole line ago, then writes the frame that came in.
  const std::size_t length = static_cast<std::size_t>(frames_);
  for (std::uint32_t done = 0; done < numFrames;) {
    const std::size_t run = std::min<std::size_t>(numFrames - done, length - at_);
    for (std::size_t c = 0; c < line_.size(); ++c) {
      float* line = line_[c].data() + at_;
      std::copy_n(line, run, out_.data[c].data() + done);
      std::copy_n(source_->data[c].data() + done, run, line);
    }
    done += static_cast<std::uint32_t>(run);
    at_ += run;
    if (at_ == length) at_ = 0;
  }
}

void AudioDelay::takeOver(Delay& running) noexcept {
  auto& from = static_cast<AudioDelay&>(running);
  line_.swap(from.line_);
  std::swap(at_, from.at_);
}

EventDelay::EventDelay(const EventBuffer& source, std::uint64_t frames)
    : Delay(frames), source_(&source), waiting_(kEventRoom) {}

void EventDelay::run(std::uint64_t blockStart, std::uint32_t numFrames) {
  out_.clear();
  for (const Event& e : *source_) {
    Waiting& waiting = waiting_.push();
    waiting.due = blockStart + e.offset + frames_;
    waiting.event = e;
  }
  // What came in this block can be due in it too, when the delay is shorter.
  const std::uint64_t end = blockStart + numFrames;
  while (!waiting_.empty() && waiting_.front().due < end) {
    Event e = waiting_.front().event;
    e.offset = static_cast<std::uint32_t>(waiting_.front().due - blockStart);
    out_.push(e);
    waiting_.pop();
  }
}

void EventDelay::takeOver(Delay& running) noexcept {
  waiting_.swap(static_cast<EventDelay&>(running).waiting_);
}

ValueDelay::ValueDelay(const ValueSlot& source, std::uint64_t frames)
    : Delay(frames), source_(&source), changes_(kValueRoom) {
  changes_.prepareSlots([](Change& change) { change.bytes.reserve(kValueBytes); });
  kept_.reserve(kValueBytes);
}

void ValueDelay::run(std::uint64_t blockStart, std::uint32_t numFrames) {
  out_.beginBlock(numFrames);
  const ValueView in(source_, numFrames);
  for (std::uint32_t at = 0; at < numFrames; at = in.nextStep(at))
    keep(blockStart + at + frames_, in.bytesAt(at));
  const std::uint64_t end = blockStart + numFrames;
  while (!changes_.empty() && changes_.front().due < end) {
    const Change& change = changes_.front();
    const auto frame = static_cast<std::uint32_t>(change.due - blockStart);
    out_.stepBytes(frame, change.bytes.data(), change.bytes.size());
    changes_.pop();
  }
}

void ValueDelay::takeOver(Delay& running) noexcept {
  auto& from = static_cast<ValueDelay&>(running);
  changes_.swap(from.changes_);
  kept_.swap(from.kept_);
  // The delayed wire holds what last came out, which this one goes on from.
  std::swap(out_, from.out_);
}

void ValueDelay::keep(std::uint64_t due, std::span<const std::byte> bytes) {
  if (std::equal(bytes.begin(), bytes.end(), kept_.begin(), kept_.end())) return;
  kept_.assign(bytes.begin(), bytes.end());
  Change& change = changes_.push();
  change.due = due;
  change.bytes.assign(bytes.begin(), bytes.end());
}

} // namespace modular
