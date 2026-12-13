#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "modular/Graph.h"
#include "modular/Workspace.h"

namespace modular::nodes {
class LevelMeterNode;
class MainOutputNode;
} // namespace modular::nodes

// A track's mixer strip and the solo node: volume, pan, mute and solo made of
// small nodes on value wires (docs/daw.md, "The mixer"). Inside a track:
//
//   instrument --> volume gain --> pan --> gate gain --> meter --> audio out
//                       ^           ^          ^
//               volume source  pan source   mute-solo gate <-- mute source
//                                               ^   ^
//                     solo source --------------+   +---------- any solo in
//                          +--> solo out
//
// and at the top level one any-set node, the solo node: every strip's solo
// out feeds one of its inputs and its output feeds every strip's any solo in.
// A strip is recognized by that chain alone, read upstream from the track's
// audio output; nothing annotates it. Volume, pan and mute are controls
// (Controls.h): what feeds their inputs, a value source or a control's chain,
// is no part of the strip's shape, and they are read and set as controls. A
// track made before strips existed has none: it plays as it did, its values
// read as the defaults, and ensureStrips gives it one.
namespace modular::daw {

// What a strip holds, and what a track without one reads as. Volume in
// decibels, minus infinity for silence; pan from -1, full left, to 1.
struct StripValues {
  double volume = 0.0;
  double pan = 0.0;
  bool mute = false;
  bool solo = false;
};

// What a command on a strip says of a track without one.
inline constexpr char kNoStrip[] = "track: it has no mixer strip";

// The loudest volume a user may set, in decibels.
inline constexpr double kLoudestVolume = 6.0;

// The gain of a level in decibels, 0 for minus infinity, 1 for 0 dB: what an
// instrument's level stage holds.
float gainOf(double decibels);

// Where a track's strip is, all in the track's own graph: the volume gain,
// whose gain input is the volume control; the pan node, whose pan input is the
// pan control; the mute-solo gate, whose mute input is the mute control; the
// solo flag's value source; and the meter.
struct StripPlace {
  NodeId volume = kNoNode;
  NodeId pan = kNoNode;
  NodeId gate = kNoNode;
  NodeId solo = kNoNode;
  NodeId meter = kNoNode;
};

// The strip inside the track, if it has one.
std::optional<StripPlace> stripOf(const Workspace& project, NodeId track);

// The track's strip values, or the defaults when it has no strip. Volume,
// pan and mute are their controls' hand-set values, and a control the DAW
// cannot read reads as its default here.
StripValues stripValuesOf(const Workspace& project, NodeId track);

// The top level's one any-set node, or nothing when there is none or more
// than one.
std::optional<NodeId> soloNodeOf(const Workspace& project);

// Builds a strip in a track's graph that is not yet in the project, between
// `from`, which feeds the audio output, and `audioOut`, the output boundary.
// Adds the track's solo output and any solo input boundaries. joinSolo wires
// them once the track is in the project.
void buildStrip(Graph& track, NodeId fromNode, PortId fromPort, NodeId audioOut,
                PortId audioOutPort);

// Wires the track's solo output into a new input of the solo node and the
// solo node into its any solo input, adding the solo node when the project
// has none. Throws, before changing anything, when the project has more than
// one any-set node.
void joinSolo(Workspace& project, NodeId track);

// The solo node's inputs the track feeds, found before the track goes; then,
// once its wires are gone, leaveSolo takes those inputs off the solo node, and
// the solo node too once it has no wire left.
std::vector<PortId> soloInputsOf(const Workspace& project, NodeId track);
void leaveSolo(Workspace& project, const std::vector<PortId>& inputs);

// Gives every track without a strip one, through the workspace's edit calls,
// so inside a batch it is one step of undo with the command that asked for it.
// A track whose stereo audio output is not fed by exactly one wire is left
// without. Returns whether it changed anything.
bool ensureStrips(Workspace& project);

// Sets the value source at `path` and `source` to `value` as a setting change:
// no node, wire or port changes. A value it already has records nothing.
void setValueSource(Workspace& project, const GraphPath& path, NodeId source,
                    float value);

// Set one value of the track's strip as a setting change, as setValueSource
// does: volume, pan and mute as their controls are moved by hand
// (setControl), and solo on its value source. Throws for a track without a
// strip, and for a control the DAW cannot read.
void setVolume(Workspace& project, NodeId track, double decibels);
void setPan(Workspace& project, NodeId track, double pan);
void setMute(Workspace& project, NodeId track, bool mute);
void setSolo(Workspace& project, NodeId track, bool solo);

// The meter levels while playing: each track's strip meter and the song's
// main output, as the largest sample magnitude of the last block.
//
// find() runs on the session's thread: before Play starts, and after each
// command while the play loop is held, since an edit may add or take away a
// meter. take() runs on the thread that runs the Engine, between blocks, and
// reads those nodes only: it never looks anything up in the project, which the
// session's thread may be reading then (a supernode re-derives its ports on
// every read). read() runs on any thread.
struct TrackLevel {
  NodeId track = kNoNode;
  double level = 0.0;
};
struct Levels {
  std::optional<double> song;
  std::vector<TrackLevel> tracks;
};
class LevelMeters {
public:
  // Finds each track's strip meter and the main output. Never beside take().
  // The nodes found must outlive every take() until the next find() or
  // clear(). The levels are kept when the meters found are the ones found
  // before, and cleared otherwise.
  void find(Workspace& project);
  // Takes each found strip meter's peak and the main output's block peak.
  // It reads only the nodes find() found, never the project: a lookup there
  // (a supernode's face, for one) is not safe beside the session thread's
  // reads of the same project.
  void take();
  Levels read() const;
  // Forgets the levels and the meters. Never beside take().
  void clear();

private:
  struct Meter {
    NodeId track = kNoNode;
    nodes::LevelMeterNode* node = nullptr;
  };
  std::vector<Meter> meters_;
  const nodes::MainOutputNode* output_ = nullptr;
  Levels taken_; // the play loop's own, reused block after block
  mutable std::mutex mutex_;
  Levels levels_;
};

} // namespace modular::daw
