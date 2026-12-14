#include "Lanes.h"

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "Project.h"
#include "Wiring.h"
#include "modular/Supernode.h"
#include "modular/nodes/LineNode.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/ValueNodes.h"

namespace modular::daw {
namespace {

using nodes::LineNode;
using nodes::LinePoint;
using nodes::LineShape;
using nodes::SelectNode;

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

// "Keys volume", as a refusal names a control.
std::string controlName(const Workspace& project, NodeId track, const std::string& name) {
  return nameOf(project, {}, track) + ' ' + name;
}

// The track's control named so in commands, a modulator's included
// (controlNamed), or a refusal as `set` says it.
Control controlFor(const Workspace& project, NodeId track, const std::string& name) {
  auto control = controlNamed(project, track, name);
  if (!control)
    throw std::invalid_argument("control: " + nameOf(project, {}, track) +
                                " has no control named " + name);
  return std::move(*control);
}

void requireReadable(const Control& control) {
  if (control.shape == Control::Shape::Absent || control.shape == Control::Shape::Unknown)
    throw std::invalid_argument(control.refusal);
}

// The steps that set a select's switch and a lane's points, for the journal.
SettingStep pickStep(SelectNode::Pick pick) {
  return [pick](Graph& graph, NodeId node) {
    static_cast<SelectNode&>(graph.node(node)).setPick(pick);
  };
}

SettingStep pointsStep(std::vector<LinePoint> points) {
  return [points = std::move(points)](Graph& graph, NodeId node) {
    static_cast<LineNode&>(graph.node(node)).setPoints(points);
  };
}

// The graph's one transport input boundary, or kNoNode when it has not
// exactly one.
NodeId transportInput(const Graph& graph) {
  NodeId found = kNoNode;
  for (const auto id : graph.nodeIds()) {
    const auto* boundary = dynamic_cast<const BoundaryNode*>(&graph.node(id));
    if (!boundary || boundary->direction() != BoundaryDirection::Input ||
        boundary->exposed().type != PortType::event(nodes::subtype::Transport))
      continue;
    if (found != kNoNode) return kNoNode;
    found = id;
  }
  return found;
}

SelectNode::Pick pickOf(const Workspace& project, const Control& control) {
  return nodeAs<SelectNode>(project.graphAt(control.input.path), control.select).pick();
}

// Switches a chained control's select, recording the change; nothing when it
// already picks so.
bool switchTo(Workspace& project, const Control& control, SelectNode::Pick pick) {
  const auto was = pickOf(project, control);
  if (was == pick) return false;
  project.changeSetting(control.input.path, control.select, pickStep(pick),
                        pickStep(was));
  return true;
}

// Throws unless the control takes every point: a flag's are 1 or 0 on held
// segments, and any other's lie in its range.
void checkTaken(const std::string& name, const ControlKind& kind,
                const std::vector<LinePoint>& points) {
  for (const auto& point : points) {
    if (kind.flag) {
      if (point.shape != LineShape::Hold)
        throw std::invalid_argument("point: " + name +
                                    " is a flag: its lane holds only held segments");
      if (point.value != 0.0 && point.value != 1.0)
        throw std::invalid_argument("point: " + name +
                                    " is a flag: its points are on or off");
    } else if (!(point.value >= kind.low && point.value <= kind.high)) {
      throw std::invalid_argument("point: a value is outside " + name + "'s range");
    }
  }
}

} // namespace

double laneFloor(const ControlKind& kind) {
  return std::isfinite(kind.low) ? kind.low : kSilenceFloor;
}

const char* shapeWord(LineShape shape) {
  switch (shape) {
  case LineShape::Straight: return "straight";
  case LineShape::Hold: return "hold";
  case LineShape::Curve: return "curve";
  }
  return "straight";
}

std::optional<LineShape> shapeNamed(std::string_view word) {
  for (const auto shape : {LineShape::Straight, LineShape::Hold, LineShape::Curve})
    if (word == shapeWord(shape)) return shape;
  return std::nullopt;
}

bool readLane(const Graph& graph, NodeId select, Control& control) {
  const auto& selectNode = nodeAs<SelectNode>(graph, select);
  const auto second = selectNode.second();
  bool wired = false;
  for (const auto& wire : graph.connectionsOf(select, second))
    wired = wired || (wire.dstNode == select && wire.dstPort == second);
  control.lane = kNoNode;
  // No lane. A switch left on the unwired input reads zero until a hand moves
  // the control, which puts it back.
  if (!wired) return true;
  const auto lane = feeder<LineNode>(graph, select, second);
  if (!lane) return false;
  // A lane feeds its select and nothing else, so removing it takes no other
  // wire with it.
  const auto out = nodeAs<LineNode>(graph, *lane).out();
  if (graph.connectionsOf(*lane, out).size() != 1) return false;
  control.lane = *lane;
  return true;
}

std::optional<Lane> laneOf(const Workspace& project, const Control& control) {
  if (control.shape != Control::Shape::Chained || control.lane == kNoNode)
    return std::nullopt;
  const auto& node = nodeAs<LineNode>(project.graphAt(control.input.path), control.lane);
  return Lane{control.lane, pickOf(project, control) == SelectNode::Pick::First,
              node.points(), node.floor()};
}

Control laneControl(const Workspace& project, NodeId track, const std::string& name) {
  auto control = controlFor(project, track, name);
  requireReadable(control);
  if (control.lane == kNoNode)
    throw std::invalid_argument("lane: " + controlName(project, track, name) +
                                " has no lane");
  return control;
}

void addLane(Workspace& project, NodeId track, const std::string& name) {
  const auto control = controlFor(project, track, name);
  requireReadable(control);
  const auto& kind = *control.kind;
  if (control.lane != kNoNode)
    throw std::invalid_argument("lane: " + controlName(project, track, name) +
                                " already has a lane");
  const auto path = control.input.path;
  const auto transport = transportInput(project.graphAt(path));
  if (transport == kNoNode)
    throw std::invalid_argument("lane: " + nameOf(project, {}, track) +
                                " needs exactly one transport input");
  buildChain(project, track, control);
  const auto chained = controlFor(project, track, name);
  const LinePoint first{0.0, *chained.value,
                        kind.flag ? LineShape::Hold : LineShape::Straight, 0.0};
  const auto line =
      project.addNode<LineNode>(path, std::vector<LinePoint>{first}, laneFloor(kind));
  const auto& graph = project.graphAt(path);
  const auto& lineNode = nodeAs<LineNode>(graph, line);
  project.connect(path, transport, nodeAs<BoundaryNode>(graph, transport).port(), line,
                  lineNode.transport());
  project.connect(path, line, lineNode.out(), chained.select,
                  nodeAs<SelectNode>(graph, chained.select).second());
  switchTo(project, chained, SelectNode::Pick::Second);
}

void removeLane(Workspace& project, NodeId track, const std::string& name) {
  const auto control = laneControl(project, track, name);
  switchTo(project, control, SelectNode::Pick::First);
  project.deleteNodeWithConnections(control.input.path, control.lane);
}

bool enableLane(Workspace& project, NodeId track, const std::string& name) {
  return switchTo(project, laneControl(project, track, name), SelectNode::Pick::Second);
}

std::size_t enableAllLanes(Workspace& project) {
  std::size_t enabled = 0;
  for (const auto track : tracks(project))
    for (const auto& control : controlsOf(project, track))
      if (control.shape == Control::Shape::Chained && control.lane != kNoNode &&
          switchTo(project, control, SelectNode::Pick::Second))
        ++enabled;
  return enabled;
}

void setLanePoints(Workspace& project, NodeId track, const std::string& name,
                   std::vector<LinePoint> points) {
  const auto control = laneControl(project, track, name);
  const auto& node =
      nodeAs<LineNode>(project.graphAt(control.input.path), control.lane);
  checkTaken(controlName(project, track, name), *control.kind, points);
  nodes::checkLine(points, node.floor());
  if (points == node.points()) return; // no change, so no step of undo
  project.changeSetting(control.input.path, control.lane, pointsStep(std::move(points)),
                        pointsStep(node.points()));
}

} // namespace modular::daw
