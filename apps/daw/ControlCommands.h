#pragma once

#include <functional>
#include <string>
#include <vector>

#include "ViewData.h"
#include "modular/Workspace.h"

// The commands on a track's controls (Controls.h), kept apart from the
// session's other commands: `controls` lists them and `set` moves one by hand.
namespace modular::daw {

inline constexpr char kControlsUsage[] = "controls <track>";
inline constexpr char kSetUsage[] = "set <track> <control> <value>";

// Finds the track a word names, as every command does, or throws.
using TrackFinder = std::function<NodeId(const std::string& word)>;

// Runs `controls <track>`, its words the first being "controls": the track's
// controls as controlsView prints them from the view data.
std::string listControls(const ViewData& view, const std::vector<std::string>& words,
                         const TrackFinder& findTrack);

// Runs `set <track> <control> <value>`, its words the first being "set",
// inside the batch the session opened for it, and replies with what the
// control now holds: "Keys volume -6 dB". The control may be a modulator's,
// "pan.mod1.depth" (Modulators.h). The value is what the control's range takes
// (parseControlValue). A track without a strip gains one, as does
// every other such track, as the mixer commands do. Refused, changing nothing:
// a control the track does not have, a value it does not take, and a control
// the DAW cannot read.
std::string setCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack);

} // namespace modular::daw
