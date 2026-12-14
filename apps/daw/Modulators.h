#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Controls.h"
#include "modular/Workspace.h"
#include "modular/nodes/ModulatorNodes.h"

// A control's modulators (docs/daw.md, "Modulators"): nodes in the control's
// track that move it by themselves, each feeding one input of the control's
// sum beside its base (Controls.h), so its output is added to the hand-set
// value:
//
//   hand-set value --> select --> sum --> [unit node] --> control input
//                                 ^  ^
//                   LFO ----------+  +---------- envelope follower
//                   ^  ^                          ^           ^
//        depth source  rate source       depth source   the instrument's output
//
// An LFO (nodes::LfoNode) follows the track's transport input; an envelope
// follower (nodes::EnvelopeFollowerNode) follows it too and hears the track's
// instrument output, before the strip, so a follower on the track's volume
// never hears its own result. A modulator's output is its signal times its
// depth, and its depth and an LFO's rate are controls of their own, read and
// moved as every control is and named after the control they modulate:
// `pan.mod1.depth`, `pan.mod1.rate`. A depth is in the modulated control's
// units, decibels for a volume, so the sum adds it as it is.
//
// A modulator is numbered among its control's modulators, from 1, in the
// order of the sum's inputs it feeds: a new one is last, and removing one
// numbers those after it one lower, as removing a note does. Modulators are
// found by node types and wires alone, never by an annotation.
namespace modular::daw {

enum class ModulatorKind { Lfo, Follower };

// "lfo" or "follower", and the kind such a word names.
const char* modulatorKindName(ModulatorKind kind);
std::optional<ModulatorKind> modulatorKindNamed(std::string_view word);

// A modulator's name in commands: the control's with `.mod` and its number,
// "pan.mod1". Its controls add `.depth` and `.rate`.
std::string modulatorName(const Control& control, std::size_t number);

// One modulator of a control, as its graph holds it.
struct Modulator {
  ModulatorKind kind = ModulatorKind::Lfo;
  std::size_t number = 0;
  // In the graph at the control's input path: the modulator, and the input of
  // the control's sum it feeds.
  NodeId node = kNoNode;
  PortId sumInput = kNoPort;
  // An LFO's wave; a follower's attack and release, in milliseconds.
  nodes::LfoNode::Wave wave = nodes::LfoNode::Wave::Sine;
  double attack = 0.0;
  double release = 0.0;
};

// The rows a modulator's controls are read as: a depth, in the units of the
// control it modulates (a flag's depth is a plain number), any finite number
// a float holds, resting at 0; and an LFO's rate, in cycles per beat ("per
// beat"), from 1/64 to 16, resting at 1. Neither is in controlTable().
const ControlKind& depthKindOf(const ControlKind& modulated);
const ControlKind& rateKind();

// Whether each input of the chained control's sum, but the base the select
// feeds, is unwired or fed by a modulator whose output feeds nothing else.
// Anything else makes the chain one the DAW cannot read.
bool modulatorsReadable(const Graph& graph, const Control& control);

// The control's modulators by number; none for a control without a chain.
std::vector<Modulator> modulatorsOf(const Workspace& project, const Control& control);

// A modulator's own controls: its depth, then an LFO's rate.
std::vector<Control> modulatorControls(const Workspace& project, NodeId track,
                                       const Control& control,
                                       const Modulator& modulator);

// Appends to `out` the controls of each of the control's modulators, each
// followed by its own modulators' controls, depth first.
void appendModulatorControls(const Workspace& project, NodeId track,
                             const Control& control, std::vector<Control>& out);

// Adds a modulator of the kind to the control, at depth 0 and, for an LFO, a
// sine at 1 cycle per beat, so nothing heard changes; builds the control's
// chain first if it has none (buildChain). Through the workspace's edit calls,
// so inside a batch it is one step of undo: a structural edit. Returns its
// number. Throws, changing nothing it has not changed through the edit calls,
// for a control that is Absent or Unknown, with its refusal; for a follower
// on a control whose wire leads into the track's instrument, which it would
// hear; and for a track whose graph there lacks the transport input, or for a
// follower the instrument output, it needs.
std::size_t addModulator(Workspace& project, NodeId track, const Control& control,
                         ModulatorKind kind);

// Removes the control's modulators numbered so, each with its depth and rate
// and anything on them: every node that feeds only what goes, but the track's
// boundaries and its instrument; and the sum inputs they fed. The chain stays.
// A structural edit. Throws for a number the control has no modulator for.
void removeModulators(Workspace& project, NodeId track, const Control& control,
                      const std::vector<std::size_t>& numbers);

// Sets the wave of the control's modulator numbered so, an LFO: a value
// change. Returns whether it changed anything. Throws for a number the
// control has no modulator for, and for a follower, which has no wave.
bool setWave(Workspace& project, NodeId track, const Control& control,
             std::size_t number, nodes::LfoNode::Wave wave);

// A follower's two times, and their words: "attack", "release".
enum class FollowerTime { Attack, Release };
const char* followerTimeName(FollowerTime time);

// Sets the attack or the release of the control's modulator numbered so, a
// follower, in milliseconds: a value change, a setting of the node, taken from
// the next block. Returns whether it changed anything. Throws, changing
// nothing, for a number the control has no modulator for, for an LFO, which
// has neither, and for a time the follower does not take, from 0 to
// EnvelopeFollowerNode::kLongest.
bool setFollowerTime(Workspace& project, NodeId track, const Control& control,
                     std::size_t number, FollowerTime time, double milliseconds);

// Whether the control's wire leads into the track's instrument: its input is
// the instrument's or inside it, or its input's node feeds the instrument
// through the track's wires. A follower hears that instrument, so it may not
// modulate such a control.
bool leadsIntoInstrument(const Workspace& project, NodeId track, const Control& control);

} // namespace modular::daw
