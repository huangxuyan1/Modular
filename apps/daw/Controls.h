#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "modular/Workspace.h"

// A track's controls (docs/daw.md, "Controls"): every value input the DAW lets
// a user move by hand, and later automate and modulate. One table declares
// them; `controls`, `set`, the mixer commands and the views work from it, and
// nothing else in the DAW knows a control by kind. The kernel and the
// workspace see a value input.
//
// A control is fed by one wire. Moved by hand only, it is wired as before any
// lane: its value source feeds its input. Its chain puts a select, a sum and,
// where the table names one, a unit node between them:
//
//   hand-set value --> select --> sum --> [unit node] --> control input
//                        ^         ^
//    a lane (Lanes.h)   (modulators, later)
//
// The select's switch picks the hand-set value until a lane is wired to its
// second input, and the sum has the base as its first input; so a chain with
// neither passes the hand-set value bit for bit. A hand moving the control
// puts the switch back on the hand-set value: it overrides the lane. The
// select's second input is unwired or fed by one lane. Modulators
// (Modulators.h) feed the sum's other inputs, and a modulator's depth and an
// LFO's rate are controls of their own, named after the control they
// modulate: `pan.mod1.depth`. Both shapes are found by node
// types and wires alone, read upstream from the input, never by an
// annotation. Anything else feeding the input is a shape the DAW cannot read.
namespace modular::daw {

// What a control's chain turns its value into before its input reads it.
enum class UnitNode {
  None,
  // Decibels into the factor a gain multiplies by (DecibelsToGainNode).
  DecibelsToGain,
};

// Where a control's input is: input `port` of `node` in the graph at `path`.
struct ControlInput {
  GraphPath path;
  NodeId node = kNoNode;
  PortId port = kNoPort;
};

// One row of the control table.
struct ControlKind {
  // Its name in commands: "volume".
  const char* name;
  // Its units as a value is printed after its number: "dB", or empty; "flag"
  // for a flag.
  const char* units;
  // The values a hand may set it to; `low` may be minus infinity. A flag's
  // are 0, off, and 1, on.
  double low;
  double high;
  // Its value where the track has no such input, such as a track made before
  // strips, and its value when first made.
  double resting;
  bool flag;
  // The unit node its chain puts before its input, if any. Without a chain its
  // value source holds what that node would make: a volume's holds a factor.
  UnitNode unitNode;
  // Finds the control's input in the track, by node types, wires and ports.
  // A track with no such input sets `absent` to why it cannot be moved. Null
  // for a modulator's control, which is found through its modulator.
  std::optional<ControlInput> (*find)(const Workspace& project, NodeId track,
                                      std::string& absent);
  // Whether a track with no such input lists it, at its resting value: a
  // strip's controls are listed on a track made before strips, an
  // instrument's only where its instrument has the input.
  bool listedWhenAbsent = true;
  // What its ends mean, where a refusal names them (RangeWords): "full left"
  // and "full right" for a track's pan. Null where an end is its number alone.
  const char* lowEnd = nullptr;
  const char* highEnd = nullptr;
};

// Every kind of control a track may have, in the order the views list them: a
// track's volume, pan and mute, then its soundfont instrument's sustain pedal,
// mod wheel, volume, pan, expression, pitch bend and pressure
// (InstrumentControls.h).
std::span<const ControlKind> controlTable();

// The row named so, or nothing.
const ControlKind* controlKindNamed(std::string_view name);

// A track's control as its graph holds it.
struct Control {
  enum class Shape {
    // The track has no such input: it reads at its resting value.
    Absent,
    // Its value source feeds its input, as before any lane.
    Direct,
    // Its value source feeds its chain, which feeds its input.
    Chained,
    // Something else feeds its input: its value cannot be read.
    Unknown,
  };
  const ControlKind* kind = nullptr;
  // Its name in commands: the row's name, or a modulator's control's,
  // "pan.mod1.depth".
  std::string name;
  Shape shape = Shape::Absent;
  ControlInput input;
  // The hand-set value's source, Direct and Chained; the chain's nodes,
  // Chained; each in the graph at input.path.
  NodeId source = kNoNode;
  NodeId select = kNoNode;
  NodeId sum = kNoNode;
  NodeId unit = kNoNode;
  // Chained: its lane's line node, feeding the select's second input, or
  // kNoNode when it has no lane (Lanes.h).
  NodeId lane = kNoNode;
  // The hand-set value in the control's units: 1 or 0 for a flag, minus
  // infinity for silence. None when Unknown.
  std::optional<double> value;
  // Absent and Unknown: why it cannot be moved, as a refusal says it.
  std::string refusal;
};

// The control of the track that the row declares, read from the graph.
Control controlOf(const Workspace& project, NodeId track, const ControlKind& kind);

// The control of the track whose input is `input`, read as a `kind` named
// `name`: how a modulator's control is read.
Control controlAt(const Workspace& project, NodeId track, const ControlKind& kind,
                  std::string name, const ControlInput& input);

// Every control of the track: each row's in the table's order, but a row the
// track has no input for that is not listed when absent, each followed by its
// modulators' controls, and theirs, depth first.
std::vector<Control> controlsOf(const Workspace& project, NodeId track);

// The track's control named so in commands, a modulator's included, or
// nothing.
std::optional<Control> controlNamed(const Workspace& project, NodeId track,
                                    std::string_view name);

// How a refusal says a row's range: by its numbers, "from -1 to 1", as `set`
// and the lane commands say it, or naming what its ends mean where the row
// does, "from -1, full left, to 1, full right", as the mixer commands say it.
enum class RangeWords { Numbers, NamedEnds };

// Reads a hand-set value typed for the control: a flag's `on` or `off`, or a
// number in its range (decimalNumber, Project.h), `-inf` where the range
// starts there. Throws on anything else, saying what it takes.
double parseControlValue(const ControlKind& kind, const std::string& text);
// The same for a control named `name` in what it says, its range said in
// `words`.
double parseControlValue(const ControlKind& kind, const std::string& name,
                         const std::string& text,
                         RangeWords words = RangeWords::Numbers);

// Moves the control by hand to `value`, in its units and in its range: sets
// its value source, and for a chained control the select's switch to the
// hand-set value, through the workspace's edit calls, so inside a batch it is
// one step of undo. A value change: no node, port or wire changes. Setting
// what it already holds records nothing. Throws, changing nothing, for a
// control that is Absent or Unknown, with its refusal.
void setControl(Workspace& project, NodeId track, const ControlKind& kind, double value);
// The same for a control read from the graph, a modulator's included.
void setControl(Workspace& project, NodeId track, const Control& control, double value);

// Builds the control's chain in one go through the workspace's edit calls:
// the value source, a select picking it, a sum with it as its one input, the
// unit node where the row names one, then the input. A volume's value source,
// which holds a factor before its chain, then holds the same level in
// decibels, so nothing heard changes. A structural edit. Does nothing for a
// control already chained. Throws, changing nothing it has not changed
// through the edit calls, for one that is Absent or Unknown, or whose value
// source feeds anything else when the chain needs a unit node.
void buildChain(Workspace& project, NodeId track, const ControlKind& kind);
// The same for a control read from the graph, a modulator's included.
void buildChain(Workspace& project, NodeId track, const Control& control);

// The level in decibels a volume's value source holds as a factor, read as
// the decibels a chain would hold for it: a float number of decibels whose
// factor is exactly that one, and of the many that may be, the one printed
// with the fewest decimal places, then the one nearest the exact level; or
// the nearest when none is. Minus infinity for 0 or less.
double decibelsOfFactor(float factor);

} // namespace modular::daw
