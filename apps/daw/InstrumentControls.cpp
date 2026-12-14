#include "InstrumentControls.h"

#include <iterator>
#include <stdexcept>
#include <string>

#include "Modulators.h"
#include "Project.h"
#include "modular/nodes/ControllerNode.h"

namespace modular::daw {
namespace {

using nodes::ControllerNode;

// The controller a soundfont track's control carries from the start, and the
// depth that passes it through: the pedal's switch at 1, every other at its
// span, so its signal times the depth is its value less its resting value.
struct DefaultController {
  const char* port;
  ControllerNode::Controller controller;
};
constexpr DefaultController kDefaults[]{
    {"sustain", ControllerNode::kSustain},
    {"mod-wheel", ControllerNode::kModWheel},
    {"volume", ControllerNode::kVolume},
    {"pan", ControllerNode::kPan},
    {"expression", ControllerNode::kExpression},
    {"pitch-bend", ControllerNode::kPitchBend},
    {"pressure", ControllerNode::kPressure}};
static_assert(std::size(kDefaults) == kInstrumentControls);

float passingDepth(ControllerNode::Controller controller) {
  if (controller == ControllerNode::kSustain) return 1.0f;
  return static_cast<float>(ControllerNode::spanOf(controller));
}

// The table's row for the instrument's control named `port`.
const ControlKind& instrumentKind(std::string_view port) {
  const auto* kind = controlKindNamed("instrument." + std::string(port));
  if (!kind)
    throw std::logic_error("control: no instrument control " + std::string(port));
  return *kind;
}

} // namespace

std::optional<NodeId> controlledInstrument(const Workspace& project, NodeId track) {
  const auto& graph = project.graphAt({track});
  std::optional<NodeId> found;
  for (const auto merge : graph.nodeIds()) {
    const auto* node = dynamic_cast<const nodes::EventMergeNode*>(&graph.node(merge));
    if (!node || node->eventSubtype() != nodes::subtype::Midi) continue;
    for (const auto& wire : graph.connectionsOf(merge, node->out())) {
      if (wire.srcNode != merge ||
          !dynamic_cast<const Supernode*>(&graph.node(wire.dstNode)))
        continue;
      if (found && *found != wire.dstNode) return std::nullopt;
      found = wire.dstNode;
    }
  }
  return found;
}

std::optional<ControlInput> instrumentInput(const Workspace& project, NodeId track,
                                            std::string_view port, std::string& absent) {
  const auto instrument = controlledInstrument(project, track);
  if (!instrument) {
    absent =
        "control: " + nameOf(project, {}, track) + " has no instrument its clips play";
    return std::nullopt;
  }
  const auto& node = project.graphAt({track}).node(*instrument);
  for (const auto& input : node.inputs())
    if (input.name == port && input.type == PortType::value(nodes::subtype::Float))
      return ControlInput{{track}, *instrument, input.id};
  absent = "control: " + nameOf(project, {}, track) + "'s instrument has no " +
           std::string(port) + " input";
  return std::nullopt;
}

double instrumentResting(std::string_view port) { return instrumentKind(port).resting; }

void wireDefaultControllers(Workspace& project, NodeId track) {
  if (!canFollowControllers(project, track)) return;
  for (const auto& wanted : kDefaults) {
    const auto control = controlOf(project, track, instrumentKind(wanted.port));
    // Absent on an instrument without control inputs; a control with a chain
    // keeps what it has.
    if (control.shape != Control::Shape::Direct) continue;
    addControllerModulator(project, track, control, wanted.controller,
                           passingDepth(wanted.controller));
  }
}

} // namespace modular::daw
