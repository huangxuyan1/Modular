#include "Delays.h"

#include <algorithm>

namespace modular {

AudioDelay::AudioDelay(const AudioStorage& source, std::uint32_t channels,
                       std::uint64_t frames, std::uint32_t maxBlockFrames)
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

} // namespace modular
