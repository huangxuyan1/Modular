#pragma once

#include <string>
#include <vector>

#include "ViewData.h"
#include "modular/Workspace.h"

// The `loop` command, kept apart from the session's other commands. It reads
// and sets the loop node of the project's transport (Transport.h).
namespace modular::daw {

inline constexpr char kLoopUsage[] = "loop [<start> <end>] [on|off]";

// Runs `loop` with its words, the first being "loop", inside the batch the
// session opened for it; the session then prints loopView. The forms:
//
//   loop             prints the loop
//   loop on|off      switches it
//   loop 5 9         sets its range, from bar 5 up to bar 9: bars 5 to 8
//   loop 5 9 on      sets its range and switches it, in one step of undo
//
// Positions are typed as everywhere else, through the time signatures
// (parsePosition, Bars.h). A form that sets
// something first upgrades a bare timer to a transport supernode
// (upgradeTransport), so on a project saved before the loop it is one step of
// undo with the upgrade; setting what the loop already holds changes nothing
// else. Every form runs while playing: the range and the switch are values the
// loop node reads at its next block, and the upgrade is an edit the play loop
// follows (docs/daw.md, "Editing while playing").
void runLoop(Workspace& project, const std::vector<std::string>& words);

// "loop bar 5:1 to bar 9:1, on", "no loop" for a bare timer: the loop
// command's view of the view data.
std::string loopView(const ViewData& view);

} // namespace modular::daw
