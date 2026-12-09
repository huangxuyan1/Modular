#pragma once

#include <cstdint>

#include "Bounce.h"
#include "modular/nodes/SoundFontNode.h"

// The piano roll's keyboard: a key sounded on a track's instrument without
// changing the project. The key is rendered apart from the project, as a
// one-note song on a private project holding a track with the same soundfont,
// shared and not parsed again, and preset. Play's sound device adds its samples
// to what it plays, stopped or playing (Playback::sound). Nothing is added to
// the project, so nothing is saved, journaled or heard by a bounce.
namespace modular::daw {

// How long an auditioned key is held: one beat at 120 beats per minute.
inline constexpr double kAuditionBeats = 1.0;

// The key as a bounce of a one-note song renders it: held for kAuditionBeats
// on channel 1, then rung out by the bounce's rule, through a level stage at
// `level`, the gain its track's instrument plays at (instrumentLevelOf).
// Throws for a soundfont node that holds no playable file.
Rendering renderKey(const nodes::SoundFontNode& font, float level, std::uint8_t key,
                    std::uint8_t velocity);

} // namespace modular::daw
