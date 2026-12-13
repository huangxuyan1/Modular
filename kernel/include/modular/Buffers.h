#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <vector>

namespace modular {

class Engine;

// ---------------------------------------------------------------------------
// Audio: planar float buffers. The engine owns storage; nodes get views that
// are valid only for the duration of one process() call.
// ---------------------------------------------------------------------------

struct ConstAudioView {
  const float* const* channels = nullptr;
  std::uint32_t numChannels = 0;
  std::uint32_t numFrames = 0;
};

struct AudioView {
  float* const* channels = nullptr;
  std::uint32_t numChannels = 0;
  std::uint32_t numFrames = 0;
};

// ---------------------------------------------------------------------------
// Events: an event is an instant — a frame offset within the current block
// plus a small POD payload. The intra-block offset is the event domain's core
// mechanic; it is what makes timing sample-accurate and block-size-independent.
// The kernel never interprets payload bytes; typed access is via as<T>().
// An event carries no musical position: a node needing ppq reads a value input.
// ---------------------------------------------------------------------------

struct Event {
  // Sized by the plugin oracle: the widest ordinary note body it defines plus
  // headroom. Fixed stride is a contract choice, not a performance one — it keeps
  // overflow a compile error below, and an Event a copyable value. Rationale,
  // measurements and rejected alternatives: ADR-0002.
  static constexpr std::size_t kInlineBytes = 32;

  std::uint32_t offset = 0; // frame within block, in [0, numFrames)
  std::array<std::byte, kInlineBytes> payload{};

  template <class T>
  static Event make(std::uint32_t offset, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>, "event payloads are POD");
    static_assert(sizeof(T) <= kInlineBytes, "payload too large for inline event");
    Event e;
    e.offset = offset;
    std::memcpy(e.payload.data(), &v, sizeof(T));
    return e;
  }

  template <class T>
  T as() const {
    static_assert(std::is_trivially_copyable_v<T>, "event payloads are POD");
    static_assert(sizeof(T) <= kInlineBytes, "payload too large for inline event");
    T v;
    std::memcpy(&v, payload.data(), sizeof(T));
    return v;
  }
};

// Per-block event list, kept sorted by offset (stable: equal offsets keep
// push order). Cleared by the engine before each block.
//
// Iteration is forward-only by design — there is deliberately no operator[], so
// the surface stays cursor-shaped. Don't add indexed access back without first
// settling the variable-stride question it would foreclose (ADR-0002).
//
// NOTE: uses std::vector; fine for the single-threaded offline v1 engine.
// A real-time engine will preallocate.
class EventBuffer {
public:
  void push(const Event& e) {
    // Insertion keeping stable order; per-block lists are tiny.
    auto it = events_.end();
    while (it != events_.begin() && (it - 1)->offset > e.offset) --it;
    events_.insert(it, e);
  }

  void clear() { events_.clear(); }
  bool empty() const { return events_.empty(); }
  std::size_t size() const { return events_.size(); }
  const Event* begin() const { return events_.data(); }
  const Event* end() const { return events_.data() + events_.size(); }

private:
  std::vector<Event> events_;
};

// ---------------------------------------------------------------------------
// Values: a held value — always readable, changing only at discrete moments.
// Storage persists across blocks (unlike events) and is *size-free*: a value
// is whatever bytes its subtype needs (a float, a chunk of text, ...). The
// kernel copies the bytes and compares them for equality; it never interprets
// them, and nothing here interpolates. Writes may allocate; that is fine for
// the offline v1 engine and a known question for a future real-time engine.
//
// A value wire carries steps (ADR-0012). For each block it holds the value in
// force from the block's first frame and any steps inside the block, each at
// its frame: "from this frame on, the value is these bytes". valueAt(frame)
// reads the value in force at that frame.
//
//   block N            block N+1
//   |aaaaaaabbbbbcccc| |cccccccccccccccc|    a, b, c: the bytes in force
//    ^      ^    ^      ^
//    set    step step   held: what the last step left, until the writer writes
//
// Writing. The node that drives the wire writes it every block, since an
// Engine's storage starts empty (ADR-0011): set() for the value the block
// starts with, then step() for each change inside the block, in frame order.
// set() is a step on frame 0, so a writer that only calls set() makes a block
// with no step in it. Steps belong to the block they were written in; the
// next block starts with the value the last one left, until its writer
// writes. Of several steps on one frame the last written holds. A step before
// one already written, or past the block's last frame, is an assertion:
// process paths do not throw.
//
// Reading. valueAt(frame) answers for one frame; nextStep(frame) finds the
// steps without asking every frame, so a reader works in runs between them:
//
//   for (std::uint32_t at = 0; at < frames;) {
//     const std::uint32_t end = in.nextStep(at); // the block's end if none
//     use(in.valueAt<float>(at));                 // in force over [at, end)
//     at = end;
//   }
//
// With several inputs a run ends at the smallest of their nextStep(at).
//
// A step always changes the bytes: writing the bytes already in force is no
// step. What a reader finds inside a block therefore follows from the value
// at each frame alone, not from how its writer came to write it. A block's
// first frame carries no such mark: one change is a step inside one block and
// the first frame of another, as the frames happen to be cut. So a reader
// acts on the value in force, never on the fact of a step, and keeps for
// itself what it last acted on. A reader that asks only valueAt(0) is
// block-latched: once its input steps inside a block, what it does depends on
// the block size.
//
// An empty slot (an unconnected input, or a wire not yet written in this
// Engine) reads as zero / empty bytes at every frame and has no step.
// ---------------------------------------------------------------------------

// What a node writes a value output through: ProcessContext::valueOut().
class ValueSlot {
public:
  // The value this block holds from its first frame: a step on frame 0.
  template <class T>
  void set(const T& v) {
    step(0, v);
  }
  void setBytes(const std::byte* data, std::size_t size) { stepBytes(0, data, size); }

  // From this frame of the block on, the value is `v`.
  template <class T>
  void step(std::uint32_t frameOffset, const T& v) {
    static_assert(std::is_trivially_copyable_v<T>, "use stepBytes for non-POD values");
    std::array<std::byte, sizeof(T)> bytes;
    std::memcpy(bytes.data(), &v, sizeof(T));
    stepBytes(frameOffset, bytes.data(), bytes.size());
  }

  void stepBytes(std::uint32_t frameOffset, const std::byte* data, std::size_t size) {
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
      stepBytes_.resize(steps_.back().begin);
      steps_.pop_back();
    }
    const std::span<const std::byte> held = bytesAt(frame);
    if (held.size() == size && std::equal(held.begin(), held.end(), data)) return;
    steps_.push_back({frame, stepBytes_.size()});
    stepBytes_.insert(stepBytes_.end(), data, data + size);
  }

private:
  friend class Engine;
  friend class ValueView;

  struct Step {
    std::uint32_t frame = 0; // in the block, never 0
    std::size_t begin = 0;   // in stepBytes_; its bytes run to the next step's
  };

  // Called by the Engine before each block. The steps of the block before
  // are behind it, and the value they left is what this block starts with.
  void beginBlock(std::uint32_t numFrames) {
    numFrames_ = numFrames;
    if (steps_.empty()) return;
    first_.assign(stepBytes_.begin() + static_cast<std::ptrdiff_t>(steps_.back().begin),
                  stepBytes_.end());
    steps_.clear();
    stepBytes_.clear();
  }

  std::vector<Step>::const_iterator firstStepAfter(std::uint32_t frameOffset) const {
    return std::upper_bound(
        steps_.begin(), steps_.end(), frameOffset,
        [](std::uint32_t frame, const Step& step) { return frame < step.frame; });
  }

  std::span<const std::byte> bytesAt(std::uint32_t frameOffset) const {
    const auto after = firstStepAfter(frameOffset);
    if (after == steps_.begin()) return {first_.data(), first_.size()};
    const std::size_t begin = (after - 1)->begin;
    const std::size_t end = after == steps_.end() ? stepBytes_.size() : after->begin;
    return {stepBytes_.data() + begin, end - begin};
  }

  static constexpr std::uint32_t kNoStep = UINT32_MAX;
  std::uint32_t nextStep(std::uint32_t frameOffset) const {
    const auto after = firstStepAfter(frameOffset);
    return after == steps_.end() ? kNoStep : after->frame;
  }

  std::vector<std::byte> first_;     // from the block's first frame; empty = unset
  std::vector<Step> steps_;          // inside the block, frames ascending
  std::vector<std::byte> stepBytes_; // the steps' bytes, end to end
  std::uint32_t numFrames_ = UINT32_MAX; // of the block being written
};

// What a node reads a value input through: ProcessContext::valueIn(). Valid
// for that process() call only.
class ValueView {
public:
  ValueView() = default;
  ValueView(const ValueSlot* slot, std::uint32_t numFrames)
      : slot_(slot), numFrames_(numFrames) {}

  // The value in force at this frame of the block. Reads as much of T as the
  // value holds; missing bytes are zero, so an empty slot yields a zeroed T.
  template <class T>
  T valueAt(std::uint32_t frameOffset) const {
    static_assert(std::is_trivially_copyable_v<T>, "use bytesAt for non-POD values");
    const std::span<const std::byte> bytes = bytesAt(frameOffset);
    T v{};
    const std::size_t n = bytes.size() < sizeof(T) ? bytes.size() : sizeof(T);
    if (n > 0) std::memcpy(&v, bytes.data(), n);
    return v;
  }

  // The same value as the bytes it is, for a value that is no fixed-size T.
  std::span<const std::byte> bytesAt(std::uint32_t frameOffset) const {
    assert(slot_ != nullptr);
    return slot_->bytesAt(frameOffset);
  }

  // The frame of the first step after `frameOffset`, or the block's frame
  // count when the value in force there holds to the block's end.
  std::uint32_t nextStep(std::uint32_t frameOffset) const {
    assert(slot_ != nullptr);
    return std::min(numFrames_, slot_->nextStep(frameOffset));
  }

private:
  const ValueSlot* slot_ = nullptr;
  std::uint32_t numFrames_ = 0;
};

} // namespace modular
