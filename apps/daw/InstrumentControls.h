#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "Controls.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/SoundFontNode.h"

// A soundfont instrument's controls (docs/daw.md, "The instrument's controls"):
// the sustain pedal and six controllers the soundfont node follows on its
// control inputs (nodes::SoundFontNode::Control), shown on the instrument's
// face as value inputs of the same names and wired inside to the node.
// Outside, in the track, each is a control like a strip's: a value source at
// its resting value feeds it, and a chain may stand between them.
//
//   inside the instrument:  sustain input --> soundfont node's sustain input
//   inside the track:       resting value --> select --> sum --> instrument's sustain
//                                                         ^
//          clips --> merge --> controller node --cc64--> product <-- depth 1
//
// A soundfont track is built with each of the seven carrying a controller
// modulation (Modulators.h) at the depth that passes the clip's controller
// through exactly, so that with every control at rest the instrument hears the
// clip's controllers as MIDI means them: `cc64` onto the sustain at depth 1,
// and `cc1`, `cc7`, `cc10`, `cc11`, `pitch-bend` and `pressure` onto the mod
// wheel, volume, pan, expression, pitch bend and pressure at their span. An
// instrument made before control inputs has none: its soundfont node holds
// every controller, and the track lists none of the seven.
namespace modular::daw {

// The control inputs, in the soundfont node's order: the node's own port names,
// which the instrument's face inputs share, and the control table names them
// `instrument.` and the port's name.
inline constexpr std::size_t kInstrumentControls = nodes::SoundFontNode::kControlCount;
inline constexpr std::array<const char*, kInstrumentControls> kInstrumentPorts{
    "sustain", "mod-wheel", "volume", "pan", "expression", "pitch-bend", "pressure"};

// The track's instrument as its controls find it, by wires alone: the one
// supernode the track's MIDI merges feed. Nothing where there is none, or more
// than one.
std::optional<NodeId> controlledInstrument(const Workspace& project, NodeId track);

// The input of the track's instrument named `port` on its face, a float value,
// as a table row finds it; or nothing, saying in `absent` why, for a track
// without an instrument or one without that input.
std::optional<ControlInput> instrumentInput(const Workspace& project, NodeId track,
                                            std::string_view port, std::string& absent);

// The resting value of the instrument's control named `port`, from the table.
double instrumentResting(std::string_view port);

// Gives the soundfont node `font`, built with control inputs, an input on its
// instrument's face for each, named as its own and wired inside to it, through
// `edit` on the instrument's graph (PlainEdit or JournalEdit, Wiring.h). Returns
// the face's ports, in the node's order.
template <class Edit>
std::array<PortId, kInstrumentControls> addControlFace(Edit& edit, NodeId font) {
  std::array<PortId, kInstrumentControls> face{};
  for (std::size_t i = 0; i < kInstrumentControls; ++i) {
    const auto boundary =
        edit.template add<BoundaryNode>(BoundaryDirection::Input,
                                        PortType::value(nodes::subtype::Float),
                                        std::string(kInstrumentPorts[i]));
    const auto& graph = edit.graph();
    face[i] = static_cast<const BoundaryNode&>(graph.node(boundary)).port();
    const auto& node = static_cast<const nodes::SoundFontNode&>(graph.node(font));
    edit.connect(boundary, face[i], font,
                 node.controlIn(static_cast<nodes::SoundFontNode::Control>(i)));
  }
  return face;
}

// Feeds each of the instrument's face inputs `face` from a value source at its
// control's resting value, through `edit` on the track's graph: the controls as
// a hand leaves them, which the node renders as one without control inputs.
template <class Edit>
void addRestingSources(Edit& edit, NodeId instrument,
                       const std::array<PortId, kInstrumentControls>& face) {
  for (std::size_t i = 0; i < kInstrumentControls; ++i) {
    const auto source = edit.template add<nodes::ConstFloatNode>(
        static_cast<float>(instrumentResting(kInstrumentPorts[i])));
    const auto& node =
        static_cast<const nodes::ConstFloatNode&>(edit.graph().node(source));
    edit.connect(source, node.value(), instrument, face[i]);
  }
}

// Gives each of the instrument's controls the track has, wired as a hand
// leaves it, its controller modulation at the depth that passes its controller
// through, through the workspace's edit calls: a structural edit. Does nothing
// for a track whose instrument has no control inputs, or that lacks the
// transport input or the one MIDI merge a controller node follows.
void wireDefaultControllers(Workspace& project, NodeId track);

} // namespace modular::daw
