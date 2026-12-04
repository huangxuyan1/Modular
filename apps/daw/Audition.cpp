#include "Audition.h"

#include <algorithm>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "Notes.h"
#include "Project.h"

namespace modular::daw {

Rendering renderKey(const nodes::SoundFontNode& font, std::uint8_t key,
                    std::uint8_t velocity) {
  if (!font.ready()) throw std::invalid_argument("audition: its soundfont is not loaded");
  // A private project at a new project's tempo, never seen by the session.
  auto song = newProject();
  const auto file = font.linked() ? font.linkedFile() : std::filesystem::path("key.sf2");
  const auto track =
      makeTrack(song, "key",
                soundFontInstrument(file, font.soundFont().bytes(), font.bank(),
                                    font.program()));
  const auto clip = addClip(song, track, 0.0, kAuditionBeats, {}, 0.0, "key");
  addNote(song, track, clip, Note{0.0, kAuditionBeats, key, velocity, 1});
  return renderSong(song);
}

Audition::Audition(OpenDevice open, std::uint32_t blockFrames, bool stepByHand)
    : open_(std::move(open)), blockFrames_(blockFrames), stepByHand_(stepByHand) {}

Audition::~Audition() { stop(); }

void Audition::play(const Rendering& rendering) {
  if (!open_) throw std::invalid_argument("audition: there is no sound device");
  if (blockFrames_ == 0)
    throw std::invalid_argument("audition: block size must be positive");
  stop();
  auto run = std::make_unique<Run>();
  run->device = open_(kPlayRate, blockFrames_);
  if (!run->device) throw std::invalid_argument("audition: there is no sound device");
  for (std::size_t i = 0; i < rendering.frames; ++i) {
    run->left.push_back(rendering.interleaved[2 * i]);
    run->right.push_back(rendering.interleaved[2 * i + 1]);
  }
  if (stepByHand_) {
    playOut(*run);
    return;
  }
  auto* running = run.get();
  try {
    run->worker = std::thread([this, running] { playOut(*running); });
  } catch (const std::system_error&) {
    throw std::invalid_argument("audition: cannot start a thread to play on");
  }
  run_ = std::move(run);
}

void Audition::stop() {
  if (!run_) return;
  run_->quit.store(true, std::memory_order_release);
  if (run_->worker.joinable()) run_->worker.join();
  run_.reset();
}

// Block by block to the device, which sets the pace; a device failure ends it
// quietly, since nobody waits for its message. Played to the end, the device
// plays out what it queued.
void Audition::playOut(Run& run) const {
  try {
    for (std::size_t at = 0; at < run.left.size(); at += blockFrames_) {
      if (run.quit.load(std::memory_order_acquire)) return;
      const auto frames = std::min<std::size_t>(blockFrames_, run.left.size() - at);
      const std::span<const float> left(run.left.data() + at, frames);
      const std::span<const float> right(run.right.data() + at, frames);
      if (!run.device->write(left, right).empty()) return;
    }
    run.device->finish();
    run.device.reset(); // the device closes once the key has played out
  } catch (const std::exception&) {
    // As a failed write: the key is cut short and nothing else changes.
  }
}

} // namespace modular::daw
