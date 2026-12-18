#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "modular/Buffers.h"

// Kernel-internal (deliberately not under include/modular): the delays a compile
// adds are the Engine's own storage. No node names one, no graph holds one and
// nothing saves one.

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

  // Brings the output up to this block. Allocates nothing.
  virtual void run(std::uint64_t blockStart, std::uint32_t numFrames) = 0;

protected:
  const std::uint64_t frames_;
};

// Audio: one line per channel, `frames` long, read and then written at one
// position that goes round it.
class AudioDelay final : public Delay {
public:
  AudioDelay(const AudioStorage& source, std::uint32_t channels, std::uint64_t frames,
             std::uint32_t maxBlockFrames);

  const AudioStorage& out() const { return out_; }
  void run(std::uint64_t blockStart, std::uint32_t numFrames) override;

private:
  const AudioStorage* source_;
  std::vector<std::vector<float>> line_; // [channel][position]
  std::size_t at_ = 0;                   // where this block's first frame goes
  AudioStorage out_;
};

} // namespace modular
