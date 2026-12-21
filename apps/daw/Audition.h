#pragma once

#include <cstdint>

#include "Playback.h"
#include "modular/Workspace.h"

// The piano roll's keyboard: a key sounded on a track's own instrument through
// the project's running Engine, without changing the project. The key goes
// into the track's live-notes source (liveNotesOf, Project.h), merged with its
// clips, so it is heard through whatever instrument the track plays and
// through its strip: its volume, pan and mute. Nothing it sends is saved,
// journaled or heard by a bounce, which prepares every node afresh.
namespace modular::daw {

// How long an auditioned key is held: half a second at the play rate, a beat
// at 120 beats per minute. Then it is released and rings out as the
// instrument rings.
inline constexpr std::uint64_t kAuditionFrames =
    static_cast<std::uint64_t>(kPlayRate / 2);

// Sounds the key on the track's instrument from the next block: first the
// keys the track's live notes still hold are released, so a new key ends the
// one before it, then the key's note-on on channel 1 at `velocity` goes, and
// its note-off kAuditionFrames later. Made between two blocks, under
// Playback::hold(). Throws, sending nothing, for a track without a live-notes
// source.
void auditionKey(Workspace& project, NodeId track, std::uint8_t key,
                 std::uint8_t velocity);

} // namespace modular::daw
