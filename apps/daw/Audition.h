#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include "Bounce.h"
#include "Playback.h"
#include "modular/nodes/SoundFontNode.h"

// The piano roll's keyboard: a key sounded on a track's instrument without
// changing the project. The key is rendered apart from the project, as a
// one-note song on a private project holding a track with the same soundfont
// and preset, and its samples go to a sound device of their own, beside Play's
// if it plays. Nothing is added to the project, so nothing is saved, journaled
// or heard by a bounce.
namespace modular::daw {

// How long an auditioned key is held: one beat at 120 beats per minute.
inline constexpr double kAuditionBeats = 1.0;

// The key as a bounce of a one-note song renders it: held for kAuditionBeats
// on channel 1, then rung out by the bounce's rule. Throws for a soundfont
// node that holds no playable file.
Rendering renderKey(const nodes::SoundFontNode& font, std::uint8_t key,
                    std::uint8_t velocity);

// Plays renderings on a sound device of its own, one at a time: a new one
// cuts the one still playing. It plays on a worker thread, or, when stepped
// by hand, at once inside play(), so a test hears it without a thread.
class Audition {
public:
  Audition(OpenDevice open, std::uint32_t blockFrames, bool stepByHand);
  ~Audition();
  Audition(const Audition&) = delete;
  Audition& operator=(const Audition&) = delete;

  // Throws, playing nothing, without a sound device, when the device cannot
  // be opened, or when no thread can be started to play on.
  void play(const Rendering& rendering);
  // Cuts what is playing, if anything.
  void stop();

private:
  struct Run {
    std::unique_ptr<SoundDevice> device;
    std::vector<float> left, right;
    std::atomic<bool> quit{false};
    std::thread worker;
  };
  void playOut(Run& run) const;

  OpenDevice open_;
  std::uint32_t blockFrames_;
  bool stepByHand_;
  std::unique_ptr<Run> run_;
};

} // namespace modular::daw
