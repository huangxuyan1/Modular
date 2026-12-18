#include "Delays.h"

#include <algorithm>
#include <utility>

namespace modular {

namespace {
// The events a delayed input can hold in flight before its ring grows. Any
// number may share a frame, so no length bounds them; this is many more than
// a busy input sends within a delay a node reports, at 12 KB a delayed input.
constexpr std::size_t kEventRoom = 256;
// A value's changes in flight are on different frames within one delay's
// length, so a ring that long never grows. Past this many frames the ring is
// this long, which still holds a line drawn on a 1 ms grid for a second.
constexpr std::size_t kMostValueRoom = 1024;
// What each change reserves: the bytes of a number or a small struct.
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
  const std::uint64_t end = blockStart + numFrames;
  const auto send = [&](Event e, std::uint64_t due) {
    e.offset = static_cast<std::uint32_t>(due - blockStart);
    out_.push(e);
  };
  // What waited comes out first: it came in earlier, so it is due earlier.
  while (!waiting_.empty() && waiting_.front().due < end) {
    send(waiting_.front().event, waiting_.front().due);
    waiting_.pop();
  }
  // An event of this block is due in it too when the delay is shorter than the
  // block, and goes straight out; the rest wait.
  for (const Event& e : *source_) {
    const std::uint64_t due = blockStart + e.offset + frames_;
    if (due < end) {
      send(e, due);
      continue;
    }
    Waiting& waiting = waiting_.push();
    waiting.due = due;
    waiting.event = e;
  }
}

void EventDelay::takeOver(Delay& running) noexcept {
  waiting_.swap(static_cast<EventDelay&>(running).waiting_);
}

ValueDelay::ValueDelay(const ValueSlot& source, std::uint64_t frames)
    : Delay(frames), source_(&source),
      changes_(static_cast<std::size_t>(
          std::min<std::uint64_t>(frames, kMostValueRoom))) {
  changes_.prepareSlots([](Change& change) { change.bytes.reserve(kValueBytes); });
  kept_.reserve(kValueBytes);
}

void ValueDelay::run(std::uint64_t blockStart, std::uint32_t numFrames) {
  out_.beginBlock(numFrames);
  const std::uint64_t end = blockStart + numFrames;
  const auto send = [&](std::span<const std::byte> bytes, std::uint64_t due) {
    const auto frame = static_cast<std::uint32_t>(due - blockStart);
    out_.stepBytes(frame, bytes.data(), bytes.size());
  };
  // As for events: what waited first, then this block's changes, each
  // straight out when it is due in this block, so what waits is on different
  // frames within one delay's length.
  while (!changes_.empty() && changes_.front().due < end) {
    send(changes_.front().bytes, changes_.front().due);
    changes_.pop();
  }
  const ValueView in(source_, numFrames);
  for (std::uint32_t at = 0; at < numFrames; at = in.nextStep(at)) {
    const std::span<const std::byte> bytes = in.bytesAt(at);
    // A change to what was kept last is none; it fills no room.
    if (std::equal(bytes.begin(), bytes.end(), kept_.begin(), kept_.end())) continue;
    kept_.assign(bytes.begin(), bytes.end());
    const std::uint64_t due = blockStart + at + frames_;
    if (due < end) {
      send(bytes, due);
      continue;
    }
    Change& change = changes_.push();
    change.due = due;
    change.bytes.assign(bytes.begin(), bytes.end());
  }
}

void ValueDelay::takeOver(Delay& running) noexcept {
  auto& from = static_cast<ValueDelay&>(running);
  changes_.swap(from.changes_);
  kept_.swap(from.kept_);
  // The delayed wire holds what last came out, which this one goes on from.
  std::swap(out_, from.out_);
}

} // namespace modular
