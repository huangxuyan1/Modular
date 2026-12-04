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
// Positions are typed as everywhere else (parsePosition). A form that sets
// something first upgrades a bare timer to a transport supernode
// (upgradeTransport), so on a project saved before the loop it is one step of
// undo with the upgrade; setting what the loop already holds changes nothing
// else. While playing only the printing form runs, and the others answer
// "stop before editing" until editing while playing arrives.
void runLoop(Workspace& project, const std::vector<std::string>& words, bool playing);

// "loop bar 5:1 to bar 9:1, on", "no loop" for a bare timer: the loop
// command's view of the view data.
std::string loopView(const ViewData& view);

} // namespace modular::daw
