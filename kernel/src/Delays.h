#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "modular/Buffers.h"

// Kernel-internal (deliberately not under include/modular): the delays a compile
// adds are the Engine's own storage. No node names one, no graph holds one and
// nothing saves one. The audio storage behind an output is here too, since a
// delay reads one and owns another.

namespace modular {

// Engine-owned storage backing one audio output port.
struct AudioStorage {
  std::vector<std::vector<float>> data; // [channel][frame]
  std::vector<float*> ptrs;             // rebuilt after allocation

  void allocate(std::uint32_t channels, std::uint32_t maxFrames) {
    data.assign(channels, std::vector<float>(maxFrames, 0.0f));
    ptrs.resize(channels);
    for (std::uint32_t c = 0; c < channels; ++c) ptrs[c] = data[c].data();
  }
};

// A first-in, first-out queue on a ring of slots the compile allocates. A slot
// is reused with whatever storage its last item left in it, so a block
// allocates nothing while no more is in flight than the compile made room
// for. Past that the ring doubles on the block loop, an allocation the kernel
// documents beside EventBuffer::push()'s and a value's writes.
template <class T>
class Fifo {
public:
  explicit Fifo(std::size_t room) : slots_(room > 0 ? room : 1) {}

  // Readies every slot the compile allocated, such as by reserving its storage.
  template <class Prepare>
  void prepareSlots(Prepare prepare) {
    for (T& slot : slots_) prepare(slot);
  }

  bool empty() const { return size_ == 0; }
  T& front() { return slots_[head_]; }
  void pop() {
    head_ = (head_ + 1) % slots_.size();
    --size_;
  }
  // Adds a slot at the back and returns it, as its last use left it.
  T& push() {
    if (size_ == slots_.size()) grow();
    T& slot = slots_[(head_ + size_) % slots_.size()];
    ++size_;
    return slot;
  }

  void swap(Fifo& other) noexcept {
    slots_.swap(other.slots_);
    std::swap(head_, other.head_);
    std::swap(size_, other.size_);
  }

private:
  void grow() {
    std::vector<T> wider(slots_.size() * 2);
    for (std::size_t i = 0; i < size_; ++i)
      wider[i] = std::move(slots_[(head_ + i) % slots_.size()]);
    slots_.swap(wider);
    head_ = 0;
  }

  std::vector<T> slots_;
  std::size_t head_ = 0; // the front's slot
  std::size_t size_ = 0;
};

// A delay the compile puts on an input whose paths are shorter than the
// longest into its node, so the node hears all its inputs lined up. What comes
// out is what went in `frames` earlier; before anything went in, the domain's
// default. Built at compile, on the thread that compiles, from the storage of
// the output that feeds it; run once a block, just before its node.
class Delay {
public:
  explicit Delay(std::uint64_t frames) : frames_(frames) {}
  virtual ~Delay() = default;
  Delay(const Delay&) = delete;
  Delay& operator=(const Delay&) = delete;

  std::uint64_t frames() const { return frames_; }

  // Brings the output up to this block. An audio delay allocates nothing. An
  // event or value delay writes its output as any wire is written, which may
  // allocate as EventBuffer::push() and a value's writes may, and allocates
  // otherwise only to hold more in flight than the room its compile made, or a
  // value bigger than each change reserved.
  virtual void run(std::uint64_t blockStart, std::uint32_t numFrames) = 0;

  // Takes what a running Engine's delay holds in flight, and leaves it this
  // one's empty start: a recompile does so for a delay on the same input, fed
  // by the same output, of the same type and length, so that an edit which
  // changed nothing on the way to an input interrupts nothing on it
  // (ADR-0011). Never throws.
  virtual void takeOver(Delay& running) noexcept = 0;

protected:
  const std::uint64_t frames_;
};

// Audio: one line per channel, `frames` long, read and then written at one
// position that goes round it.
class AudioDelay final : public Delay {
public:
  AudioDelay(const AudioStorage& source, std::uint64_t frames, std::uint32_t channels,
             std::uint32_t maxBlockFrames);

  const AudioStorage& out() const { return out_; }
  void run(std::uint64_t blockStart, std::uint32_t numFrames) override;
  void takeOver(Delay& running) noexcept override;

private:
  const AudioStorage* source_;
  std::vector<std::vector<float>> line_; // [channel][position]
  std::size_t at_ = 0;                   // where this block's first frame goes
  AudioStorage out_;
};

// Events: each waits, with the stream frame it is due on, until the block that
// holds that frame, and comes out on it. They leave in the order they came, so
// events on one frame keep their order.
class EventDelay final : public Delay {
public:
  EventDelay(const EventBuffer& source, std::uint64_t frames);

  const EventBuffer& out() const { return out_; }
  void run(std::uint64_t blockStart, std::uint32_t numFrames) override;
  void takeOver(Delay& running) noexcept override;

private:
  struct Waiting {
    std::uint64_t due = 0; // the stream frame it comes out on
    Event event;
  };
  const EventBuffer* source_;
  Fifo<Waiting> waiting_; // due frames ascending, as they came
  EventBuffer out_;
};

// Values: the value in force at each block's first frame, and every step after
// it, waits as a change with the stream frame it is due on, and comes out as a
// step on the delayed wire (ADR-0012). A change to the bytes kept last is no
// change, so a writer that sets one value every block fills no room, and the
// changes waiting are on different frames: no more than the delay's length.
class ValueDelay final : public Delay {
public:
  ValueDelay(const ValueSlot& source, std::uint64_t frames);

  const ValueSlot& out() const { return out_; }
  void run(std::uint64_t blockStart, std::uint32_t numFrames) override;
  void takeOver(Delay& running) noexcept override;

private:
  struct Change {
    std::uint64_t due = 0; // the stream frame it comes out on
    std::vector<std::byte> bytes;
  };

  const ValueSlot* source_;
  Fifo<Change> changes_;        // due frames ascending
  std::vector<std::byte> kept_; // the last change kept; empty, as the wire starts
  ValueSlot out_;
};

} // namespace modular
