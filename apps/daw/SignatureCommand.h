#pragma once

#include <string>
#include <vector>

#include "ViewData.h"
#include "modular/Workspace.h"

// The `signature` commands, kept apart from the session's other commands. They
// read and set the time signatures the project's timer holds (Bars.h,
// docs/daw.md, "Time signatures").
namespace modular::daw {

inline constexpr char kSignatureUsage[] =
    "signature [<position> <numerator>/<denominator>]";
inline constexpr char kSignatureMoveUsage[] = "signature move <position> <position>";
inline constexpr char kSignatureRemoveUsage[] = "signature remove <position>";

// Runs `signature` with its words, the first being "signature", inside the
// batch the session opened for it; the session then prints signatureView.
// The forms:
//
//   signature                  prints the time signatures
//   signature 9 3/4            sets the one from bar 9, a new change or the one there
//   signature move 9 11        moves the change at bar 9 to bar 11
//   signature remove 9         removes the change at bar 9
//
// Positions are typed through the signatures as they stand. A change is set
// or moved only to a bar line of the signatures before it: a move reads its
// second position as the bars would be without the change it moves, so the
// change then starts the bar typed. The first change, at bar 1, can be changed
// but not moved or removed. A form that cannot run throws and changes nothing;
// one that changes nothing makes no step of undo. The list is a setting of
// the timer, so every form runs while playing and builds no Engine.
void runSignature(Workspace& project, const std::vector<std::string>& words);

// The time signatures, one line each, by bar:
//
//   bar 1: 4/4
//   bar 9: 3/4
//   bar 13: 6/8, after a short bar of 2 beats
//
// A change whose bar before it is short, because the bars of the change
// before do not reach it exactly, says how long that bar is, in the bar's own
// beats (Bars::beatUnit): the eighths of a short bar of 6/8.
std::string signatureView(const ViewData& view);

} // namespace modular::daw
