#pragma once

#include <string>
#include <vector>

#include "ControlCommands.h"
#include "ViewData.h"
#include "modular/Workspace.h"

// The commands on a control's lane (Lanes.h), kept apart from the session's
// other commands: `lane` adds, removes and enables lanes, `points` lists a
// lane's points and `point` edits them. A lane is named by its track and its
// control, `<track> <control>`, as `set` names a control, or `tempo` for the
// tempo lane (TempoLane.h), whose points are tempos in beats per minute; its
// points by their numbers in beat order, as notes are: "3", "1,4", "2-5". The
// word `tempo` where a lane is named is always the tempo lane: a track named
// tempo is named by its number or its id there.
//
// Each runs inside the batch the session opened for it, refuses what it cannot
// do with its reason, changing nothing, and is no step of undo when it changes
// nothing.
namespace modular::daw {

inline constexpr char kLaneUsage[] = "lane add|remove|enable ...";
inline constexpr char kLaneAddUsage[] = "lane add <track> <control>";
inline constexpr char kLaneRemoveUsage[] = "lane remove <track> <control>";
inline constexpr char kLaneEnableUsage[] = "lane enable <track> <control>";
inline constexpr char kLaneEnableAllUsage[] = "lane enable all";
inline constexpr char kPointsUsage[] = "points <track> <control>";
inline constexpr char kPointUsage[] = "point add|move|shape|remove ...";
inline constexpr char kPointAddUsage[] =
    "point add <track> <control> <position> <value> [straight|hold|curve [tension]]";
inline constexpr char kPointMoveUsage[] =
    "point move <track> <control> <points> <position> [value]";
inline constexpr char kPointShapeUsage[] =
    "point shape <track> <control> <points> straight|hold|curve [tension]";
inline constexpr char kPointRemoveUsage[] = "point remove <track> <control> <points>";
// The same commands on the tempo lane, as `help` lists them; each one's usage
// is the control lane's with `tempo` for `<track> <control>`.
inline constexpr char kTempoLaneUsage[] = "lane add|remove|enable tempo";
inline constexpr char kTempoPointsUsage[] = "points tempo";
inline constexpr char kTempoPointUsage[] = "point add|move|shape|remove tempo ...";

// Runs `lane add|remove|enable ...`, its words the first being "lane":
//
// - `lane add <track> <control>` adds a lane at the control's hand-set value,
//   building its chain if it has none; a track without a strip gains one, as
//   every such track does, as `set` gives one. "added a lane to Keys volume".
// - `lane remove <track> <control>` removes it; the control keeps its hand-set
//   value. "removed the lane from Keys volume".
// - `lane enable <track> <control>` plays an overridden lane again: "Keys
//   volume lane on". `lane enable all` enables every overridden lane, the
//   tempo lane's included: "enabled 2 lanes", or "no lane is overridden".
// - `lane add tempo`, `lane remove tempo` and `lane enable tempo` do the same
//   on the tempo lane: "added a lane to the tempo", "the tempo lane on".
std::string laneCommand(Workspace& project, const std::vector<std::string>& words,
                        const TrackFinder& findTrack);

// Runs `points <track> <control>`: the lane's points as pointsView prints them
// from the view data. Refused for a control without a lane.
std::string listPoints(const Workspace& project, const ViewData& view,
                       const std::vector<std::string>& words,
                       const TrackFinder& findTrack);

// Runs `point add|move|shape|remove ...`, its words the first being "point":
//
// - `point add <track> <control> <position> <value> [shape [tension]]` adds a
//   point, after any on its beat, with the segment leaving it straight, or held
//   for a flag, unless told; a curve with no tension takes kDefaultTension.
//   "added point 2 to Keys volume at bar 5:1, -12 dB".
// - `point move <track> <control> <points> <position> [value]` moves the points
//   together, as `note move` does: the first by number to the position and, if
//   given, the value; each other keeps its distance from it in beats and in
//   value. A distance in decibels counts minus infinity as the lane's floor, and
//   a point at minus infinity stays there; a flag's points equal to the first's
//   stay equal and the others stay different. Moved points go after the others
//   on a beat they share. Refused when a value would leave the control's range.
//   "moved 2 points of Keys volume to bar 6:1, -6 dB".
// - `point shape <track> <control> <points> straight|hold|curve [tension]` sets
//   the segments leaving the points. "set point 2 of Keys volume to curve 0.5".
// - `point remove <track> <control> <points>` removes them; refused when they
//   are every point the lane has. "removed point 2 from Keys volume".
std::string pointCommand(Workspace& project, const std::vector<std::string>& words,
                         const TrackFinder& findTrack);

} // namespace modular::daw
