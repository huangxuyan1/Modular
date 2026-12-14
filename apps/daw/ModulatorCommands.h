#pragma once

#include <string>
#include <vector>

#include "ControlCommands.h"
#include "modular/Workspace.h"

// The commands on a control's modulators (Modulators.h), kept apart from the
// session's other commands: `mod add` adds an LFO, an envelope follower or a
// clip's controller, `mod remove` removes modulators, and `mod wave` sets an
// LFO's wave. A modulator's depth and rate are set with `set`, as any control
// is.
namespace modular::daw {

inline constexpr char kModAddUsage[] =
    "mod add <track> <control> lfo|follower|controller <controller>";
inline constexpr char kModRemoveUsage[] = "mod remove <track> <control> <modulators>";
inline constexpr char kModWaveUsage[] = "mod wave <track> <control> <modulator> <wave>";
inline constexpr char kModUsage[] = "mod add|remove|wave ...";

// Runs a `mod` command, its words the first being "mod", inside the batch the
// session opened for it, and replies with what it did:
//
//   mod add Keys pan lfo              added lfo pan.mod1 to Keys
//   mod add Keys pan controller cc1   added controller cc1 as pan.mod2 to Keys
//   mod remove Keys pan 1             removed pan.mod1 from Keys
//   mod wave Keys pan 1 square        Keys pan.mod1 wave square
//
// The control is any of the track's controls, a modulator's included: its
// depth is a control (`pan.mod1.depth`) and takes a modulator too. Modulators
// are named by number, "2", "1,3" or "2-4", as notes are. Waves are spelled
// sine, triangle, square, rising-saw and falling-saw; controllers cc0 to
// cc127, pitch-bend and pressure, as the clip's are. `mod add` on a track
// without a strip gives every track without one a strip, as `set` does.
// Refused, changing nothing: a control the track does not have or the DAW
// cannot read, a modulator it does not have, a wave that is none, a wave for
// a follower or a controller, a controller that is none, and a follower on a
// control whose wire leads into the instrument it would hear.
std::string modCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack);

} // namespace modular::daw
