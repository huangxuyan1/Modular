#pragma once

#include <optional>
#include <vector>

#include "Controls.h"
#include "modular/Workspace.h"
#include "modular/nodes/Line.h"

// The tempo lane (docs/daw.md, "The tempo lane"): tempo points drawn along the
// timeline in beats, as a control's lane's are (Lanes.h), each a tempo in beats
// per minute with the shape of the segment that leaves it. In the graph it is
// the tempo line of the transport's loop node (TimelineNodes.h), beside the
// timer, which keeps the hand-set tempo and counts by it:
//
//   inside the transport:   timer --> loop node --> transport out
//                       hand-set tempo   tempo lane
//
// The loop node knows the beat heard, so it plays the lane: each point and
// each step of a ramp is an ordinary tempo anchor, and a loop over a tempo
// change plays every pass alike (spec, S1). The tempo is no control, so the
// lane needs no chain.
//
// `tempo <bpm>` sets the hand-set tempo and overrides the lane, as a hand
// moving a control overrides its lane: the loop node's tempo-line switch goes
// off, and the hand-set tempo is heard until the lane is enabled again. The
// switch is the override, a setting, saved and undone like any edit. The lane
// is found by node type and wires alone (transportOf), never by an annotation.
//
// A tempo lane's points and its override are settings of the loop node, so
// editing them never recompiles, and adding or removing the lane neither,
// except where its first command replaces a bare timer with a transport
// supernode (upgradeTransport), a structural edit.
namespace modular::daw {

// A tempo as the lane commands read and print a tempo point's value: named
// "tempo", in "bpm", from 1 to 1000 as `tempo` takes it. Not a row of the
// control table: the tempo is no value input.
const ControlKind& tempoKind();

// The project's tempo lane as the graph holds it.
struct TempoLane {
  // `tempo <bpm>` put the hand-set tempo back: the switch is off.
  bool overridden = false;
  // At least one, each value in beats per minute.
  std::vector<nodes::LinePoint> points;
};

// The tempo lane, or nothing: the loop node of the one transport holds no
// tempo line, the transport is a bare timer, or there is not exactly one.
std::optional<TempoLane> tempoLaneOf(const Workspace& project);

// The tempo lane, refused without one: "lane: the tempo has no lane".
TempoLane heldTempoLane(const Workspace& project);

// Adds a tempo lane at the hand-set tempo through the workspace's edit calls:
// one point at beat 0 holding the timer's tempo, its segment straight, and the
// lane on, so nothing heard changes. A bare timer is first replaced by a
// transport supernode (upgradeTransport), in the same batch. Throws, changing
// nothing it has not changed through the edit calls, without exactly one
// transport, or with a tempo lane already: "lane: the tempo already has a
// lane".
void addTempoLane(Workspace& project);

// Takes the tempo lane away: the hand-set tempo is heard again. Throws without
// one: "lane: the tempo has no lane".
void removeTempoLane(Workspace& project);

// Plays an overridden tempo lane again. Returns whether it was overridden; a
// lane already on records nothing. Throws without one.
bool enableTempoLane(Workspace& project);

// What `tempo <bpm>` does beside setting the hand-set tempo: overrides the
// tempo lane where there is one and it is on, as a value change. Records
// nothing otherwise.
void overrideTempoLane(Workspace& project);

// Replaces the tempo lane's points as a value change. Points it already holds
// record nothing. Throws, changing nothing, without a lane, for points that
// are no line (checkLine, Line.h), and for a tempo outside tempoKind's range:
// "point: a value is outside the tempo's range".
void setTempoPoints(Workspace& project, std::vector<nodes::LinePoint> points);

} // namespace modular::daw
