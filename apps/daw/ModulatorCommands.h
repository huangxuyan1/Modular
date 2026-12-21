#pragma once

#include <string>
#include <vector>

#include "ControlCommands.h"
#include "modular/Workspace.h"

// The commands on a control's modulators (Modulators.h), kept apart from the
// session's other commands: `mod add` adds an LFO, an envelope follower or a
// clip's controller, `mod remove` removes modulators, `mod wave`, `mod length`
// and `mod phase` set an LFO's wave, length and phase, and `mod attack` and
// `mod release` a follower's times. A modulator's depth and an LFO's rate are
// set with `set`, as any control is.
namespace modular::daw {

inline constexpr char kModAddUsage[] =
    "mod add <track> <control> lfo|follower|controller <controller>";
inline constexpr char kModRemoveUsage[] = "mod remove <track> <control> <modulators>";
inline constexpr char kModWaveUsage[] = "mod wave <track> <control> <modulator> <wave>";
inline constexpr char kModLengthUsage[] =
    "mod length <track> <control> <modulator> <length>";
inline constexpr char kModPhaseUsage[] =
    "mod phase <track> <control> <modulator> <degrees>";
inline constexpr char kModAttackUsage[] =
    "mod attack <track> <control> <modulator> <milliseconds>";
inline constexpr char kModReleaseUsage[] =
    "mod release <track> <control> <modulator> <milliseconds>";
inline constexpr char kModUsage[] = "mod add|remove|wave|length|phase|attack|release ...";

// Runs a `mod` command, its words the first being "mod", inside the batch the
// session opened for it, and replies with what it did:
//
//   mod add Keys pan lfo              added lfo pan.mod1 to Keys
//   mod add Keys pan controller cc1   added controller cc1 as pan.mod2 to Keys
//   mod remove Keys pan 1             removed pan.mod1 from Keys
//   mod wave Keys pan 1 square        Keys pan.mod1 wave square
//   mod length Keys pan 1 1/2.        Keys pan.mod1 length 1/2. beat
//   mod length Keys pan 1 350ms       Keys pan.mod1 length 350 ms
//   mod phase Keys pan 1 270          Keys pan.mod1 phase 270 degrees
//   mod attack Keys volume 1 2        Keys volume.mod1 attack 2 ms
//   mod release Keys volume 1 800     Keys volume.mod1 release 800 ms
//
// The control is any of the track's controls, a modulator's included: its
// depth is a control (`pan.mod1.depth`) and takes a modulator too. Modulators
// are named by number, "2", "1,3" or "2-4", as notes are. Waves are spelled
// sine, triangle, square, rising-saw and falling-saw; lengths as
// lfoLengthNamed reads them (Modulators.h), a length in beats following the
// beat and one in milliseconds keeping its own time; a phase is a plain
// decimal number of degrees from 0 to 360; controllers are cc0 to cc127,
// pitch-bend and pressure, as the clip's are. An LFO's wave, length and phase
// are settings of the node and no controls: they take no lane and no
// modulator. A follower's attack and
// release are milliseconds from 0 to 10000, settings of the node and no
// controls: they take no lane and no modulator. `mod add` on a track
// without a strip gives every track without one a strip, as `set` does.
// Refused, changing nothing: a control the track does not have or the DAW
// cannot read, a modulator it does not have, a wave, a length or a phase that
// is none, a wave, a length or a phase for a follower or a controller, a
// controller that is none, an attack or release for an LFO, a controller or
// out of range, and a follower on a control whose wire leads into the
// instrument it would hear.
std::string modCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack);

} // namespace modular::daw
