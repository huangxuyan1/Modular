#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Controls.h"
#include "modular/Workspace.h"
#include "modular/nodes/ControllerNode.h"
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
// never hears its own result. A controller modulation is a product
// (nodes::ProductNode) of one output of the track's controller node
// (nodes::ControllerNode) and its depth: the node, one per track, follows the
// clips' MIDI, the merge's output that also feeds the instrument, and the
// transport input, with an output for each controller its modulations follow.
//
//   clips --> merge --> controller node --cc1--> product --> (a control's sum)
//                            ^                     ^
//                     transport input        depth source
//
// A modulator's output is its signal times its depth, which the product
// multiplies beside a controller node, and its depth and an LFO's rate are
// controls of their own, read and moved as every control is and named after
// the control they modulate: `pan.mod1.depth`, `pan.mod1.rate`. A depth is in
// the modulated control's units, decibels for a volume, so the sum adds it as
// it is. An LFO's rate counts its cycles in each length, and its length, in
// beats or in milliseconds, its phase and its wave are settings of the node.
//
// A modulator is numbered among its control's modulators, from 1, in the
// order of the sum's inputs it feeds: a new one is last, and removing one
// numbers those after it one lower, as removing a note does. Modulators are
// found by node types and wires alone, never by an annotation.
namespace modular::daw {

enum class ModulatorKind { Lfo, Follower, Controller };

// "lfo", "follower" or "controller", and the kind such a word names.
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
  // An LFO's wave, length and phase in degrees; a follower's attack and
  // release, in milliseconds; the controller a controller modulation follows.
  nodes::LfoNode::Wave wave = nodes::LfoNode::Wave::Sine;
  nodes::LfoNode::Length length;
  double phase = 0.0;
  double attack = 0.0;
  double release = 0.0;
  nodes::ControllerNode::Controller controller = 0;
};

// The rows a modulator's controls are read as: a depth, in the units of the
// control it modulates (a flag's depth is a plain number), any finite number
// a float holds, resting at 0; and an LFO's rate, in cycles in each of its
// lengths ("per length"), from 1/64 to 16, resting at 1. Neither is in
// controlTable().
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
// sine one beat long at phase 0 and rate 1, so nothing heard changes; builds the
// control's chain first if it has none (buildChain). Through the workspace's edit calls,
// so inside a batch it is one step of undo: a structural edit. Returns its
// number. Throws, changing nothing it has not changed through the edit calls,
// for a control that is Absent or Unknown, with its refusal; for a follower
// on a control whose wire leads into the track's instrument, which it would
// hear; and for a track whose graph there lacks the transport input, or for a
// follower the instrument output, it needs. A controller modulation is added
// by addControllerModulator.
std::size_t addModulator(Workspace& project, NodeId track, const Control& control,
                         ModulatorKind kind);

// Adds a modulation of the control by the clips' `controller`, at `depth`, 0
// unless given, so nothing heard changes: a product of the track's controller
// node's output for it and a depth source, into the control's sum. Makes the
// controller node, fed by the track's MIDI merge and transport input, if the
// track has none, and has it follow the controller if it does not. Builds the
// control's chain first if it has none. Through the workspace's edit calls: a
// structural edit. Returns its number. Throws, changing nothing it has not
// changed through the edit calls, for a control that is Absent or Unknown,
// with its refusal, and for one outside the track's own graph or a track that
// canFollowControllers says cannot.
std::size_t addControllerModulator(Workspace& project, NodeId track,
                                   const Control& control,
                                   nodes::ControllerNode::Controller controller,
                                   float depth = 0.0f);

// Whether the track's graph can hold a controller modulation: it has exactly
// one transport input, and a controller node, at most one, or exactly one MIDI
// merge for a new one to follow.
bool canFollowControllers(const Workspace& project, NodeId track);

// Removes the control's modulators numbered so, each with its depth and rate
// and anything on them: every node that feeds only what goes, but the track's
// boundaries and its instrument; and the sum inputs they fed. The chain stays.
// The controller node goes with its last modulation, and stops following a
// controller no modulation that stays follows. A structural edit. Throws for
// a number the control has no modulator for.
void removeModulators(Workspace& project, NodeId track, const Control& control,
                      const std::vector<std::size_t>& numbers);

// Sets the wave of the control's modulator numbered so, an LFO: a value
// change. Returns whether it changed anything. Throws for a number the
// control has no modulator for, and for a follower, which has no wave.
bool setWave(Workspace& project, NodeId track, const Control& control,
             std::size_t number, nodes::LfoNode::Wave wave);

// An LFO's length in commands (nodes::LfoNode::Length). In beats, one of a
// musician's lengths: 1/8, 1/4, 1/2, 1, 2, 4, 8 or 16 beats, each straight,
// "1/2", dotted, half as long again, "1/2.", or triplet, two thirds as long,
// "1/2t". A beat is a quarter note. In time, a plain decimal number of
// milliseconds from 10 to 60000 and "ms": "350ms". The length a word names, or
// nothing.
std::optional<nodes::LfoNode::Length> lfoLengthNamed(std::string_view word);
// What a length may be, as a refusal says it.
inline constexpr char kLfoLengths[] =
    "a length is 1/8, 1/4, 1/2, 1, 2, 4, 8 or 16 beats, straight, dotted (1/2.) or "
    "triplet (1/2t), or 10 to 60000 milliseconds (350ms)";
// The word lfoLengthNamed reads for a length, "1/2." or "350ms". A length in
// beats none of the list names, which only a file written elsewhere holds, is
// its number of beats to a thousandth, which lfoLengthNamed does not read.
std::string lfoLengthWord(const nodes::LfoNode::Length& length);
// How a reply and `controls` say a length: "1/2. beat", "2 beats", "350 ms".
std::string lfoLengthText(const nodes::LfoNode::Length& length);

// Sets the length or the phase, in degrees from 0 to 360, of the control's
// modulator numbered so, an LFO: a value change, a setting of the node, taken
// from the next block. A length in the other unit switches the LFO between
// the beat and time, and the place in its wave goes on from where it was.
// Returns whether it changed anything. Throws, changing nothing, for a number
// the control has no modulator for, for a follower or a controller, which have
// neither, and for a length or a phase the LFO does not take.
bool setLfoLength(Workspace& project, NodeId track, const Control& control,
                  std::size_t number, const nodes::LfoNode::Length& length);
bool setLfoPhase(Workspace& project, NodeId track, const Control& control,
                 std::size_t number, double degrees);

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
// modulate such a control. The instrument is the one the track's clips play,
// found by wires (InstrumentControls.h), or else the one declaring the role.
bool leadsIntoInstrument(const Workspace& project, NodeId track, const Control& control);

} // namespace modular::daw
