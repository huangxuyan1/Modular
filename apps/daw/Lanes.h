#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Controls.h"
#include "modular/Graph.h"
#include "modular/Workspace.h"
#include "modular/nodes/Line.h"

// A control's lane (docs/daw.md, "Lanes"): the automation a user draws for one
// control of a track, as points along the timeline in beats and the shape of
// each segment. In the graph it is a line node (LineNode.h) in the graph the
// control's chain is in, the track's own, following the track's transport
// input as clips do and feeding the second input of the chain's select
// (Controls.h):
//
//   hand-set value --> select --> sum --> [unit node] --> control input
//   transport --> lane --^
//
// The lane replaces the hand-set value while the select picks it. A hand
// moving the control (setControl) puts the switch back on the hand-set value:
// the lane is overridden, and stays so until it is enabled again. The switch
// is the override, a setting, saved and undone like any edit. A lane holds at
// least one point; its values are in the control's units, decibels for a
// volume, and a flag's are 1 and 0, on held segments only. A lane is found by
// its node and wires alone, never by an annotation.
//
// Adding or removing a lane is a structural edit; its points and its override
// are settings, so editing them never recompiles.
namespace modular::daw {

// A volume lane's point at minus infinity counts as this many decibels inside
// a straight or curved segment, and is silence on its own beat.
inline constexpr double kSilenceFloor = -96.0;

// A new curve's tension, when none is given.
inline constexpr double kDefaultTension = 0.5;

// What the line node of a control's lane takes as its floor: the bottom of the
// control's range, or kSilenceFloor where the range goes down to minus
// infinity.
double laneFloor(const ControlKind& kind);

// "straight", "hold", "curve"; and back, or nothing for any other word.
const char* shapeWord(nodes::LineShape shape);
std::optional<nodes::LineShape> shapeNamed(std::string_view word);

// Part of reading a chain (Controls.cpp): the select's second input is unwired,
// and the control has no lane, or fed by exactly one line node that feeds
// nothing else, its lane, which is recorded in `control.lane`. False for
// anything else, a shape the DAW cannot read.
bool readLane(const Graph& graph, NodeId select, Control& control);

// A control's lane as the graph holds it.
struct Lane {
  // The line node, in the graph at the control's input path.
  NodeId node = kNoNode;
  // The select picks the hand-set value: a hand moved the control.
  bool overridden = false;
  std::vector<nodes::LinePoint> points;
  double floor = 0.0;
};

// The lane of a control read by controlOf, or nothing when it has none.
std::optional<Lane> laneOf(const Workspace& project, const Control& control);

// Each call below names the control by its name in commands, "volume" or a
// modulator's "pan.mod1.depth" (controlNamed), and refuses a name the track has
// no control of: "control: Keys has no control named loudness".

// The control of the track, read from the graph, when it has a lane. Throws,
// saying why, for a control that is Absent or Unknown, with its refusal, and
// for one with no lane: "lane: Keys volume has no lane".
Control laneControl(const Workspace& project, NodeId track, const std::string& control);

// Adds a lane to the control through the workspace's edit calls, building its
// chain first if it has none: a line node with one point at beat 0 holding the
// control's hand-set value, held for a flag and straight otherwise, wired from
// the track's transport input to the select's second input, and the select
// switched to it, so nothing heard changes. A structural edit. Throws for a
// control that is Absent or Unknown, that has a lane already, or whose graph
// has not exactly one transport input.
void addLane(Workspace& project, NodeId track, const std::string& control);

// Removes the control's lane: the select back on the hand-set value, the line
// node's wires and the node itself. The chain stays. A structural edit.
// Throws as laneControl does.
void removeLane(Workspace& project, NodeId track, const std::string& control);

// Plays an overridden lane again, switching its select back to it: a value
// change. Returns whether it was overridden; a lane already on records
// nothing. Throws as laneControl does.
bool enableLane(Workspace& project, NodeId track, const std::string& control);

// Enables every overridden lane of every track. Returns how many it enabled.
// A control the DAW cannot read is passed over.
std::size_t enableAllLanes(Workspace& project);

// Replaces the lane's points as a value change: no node, port or wire changes.
// Points it already holds record nothing. Throws, changing nothing, as
// laneControl does, for points the line node refuses (checkLine, Line.h), and
// for points the control does not take: a value outside its range, minus
// infinity only where its range goes there, and for a flag 1 or 0 on held
// segments only, refused with
// "point: Keys mute is a flag: its lane holds only held segments".
void setLanePoints(Workspace& project, NodeId track, const std::string& control,
                   std::vector<nodes::LinePoint> points);

} // namespace modular::daw
