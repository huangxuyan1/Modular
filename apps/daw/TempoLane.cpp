#include "TempoLane.h"

#include <stdexcept>
#include <utility>

#include "Transport.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::LinePoint;
using nodes::LoopNode;

// The step that sets the loop node's tempo line and its switch, for the
// journal.
SettingStep lineStep(std::vector<LinePoint> points, bool on) {
  return [points = std::move(points), on](Graph& graph, NodeId node) {
    auto& loop = static_cast<LoopNode&>(graph.node(node));
    loop.setTempoLine(points);
    loop.setTempoLineOn(on);
  };
}

TransportPlace placeOf(const Workspace& project) {
  const auto place = transportOf(project);
  if (!place)
    throw std::invalid_argument("lane: the project needs exactly one transport");
  return *place;
}

// The transport whose loop node holds the tempo lane, refused as heldTempoLane
// refuses.
TransportPlace laneHeld(const Workspace& project) {
  heldTempoLane(project);
  return *transportOf(project);
}

// Sets the loop node's line and switch, recording the change; nothing when it
// holds them already.
void setLine(Workspace& project, const TransportPlace& place,
            std::vector<LinePoint> points, bool on) {
  const auto& loop = *loopAt(project, place);
  if (points == loop.tempoLine() && on == loop.tempoLineOn()) return;
  project.changeSetting(place.path, place.loop, lineStep(std::move(points), on),
                        lineStep(loop.tempoLine(), loop.tempoLineOn()));
}

} // namespace

const ControlKind& tempoKind() {
  static const ControlKind kind{"tempo", "bpm", 1.0, 1000.0, 120.0, false,
                                UnitNode::None, nullptr};
  return kind;
}

std::optional<TempoLane> tempoLaneOf(const Workspace& project) {
  const auto place = transportOf(project);
  if (!place) return std::nullopt;
  const auto* loop = loopAt(project, *place);
  if (!loop || loop->tempoLine().empty()) return std::nullopt;
  return TempoLane{!loop->tempoLineOn(), loop->tempoLine()};
}

TempoLane heldTempoLane(const Workspace& project) {
  auto lane = tempoLaneOf(project);
  if (!lane) throw std::invalid_argument("lane: the tempo has no lane");
  return std::move(*lane);
}

void addTempoLane(Workspace& project) {
  if (tempoLaneOf(project))
    throw std::invalid_argument("lane: the tempo already has a lane");
  placeOf(project);
  const auto place = upgradeTransport(project);
  const LinePoint first{0.0, timerAt(project, place).tempo(), nodes::LineShape::Straight,
                        0.0};
  setLine(project, place, {first}, true);
}

void removeTempoLane(Workspace& project) {
  setLine(project, laneHeld(project), {}, true);
}

bool enableTempoLane(Workspace& project) {
  const auto place = laneHeld(project);
  const auto& loop = *loopAt(project, place);
  if (loop.tempoLineOn()) return false;
  setLine(project, place, loop.tempoLine(), true);
  return true;
}

void overrideTempoLane(Workspace& project) {
  const auto lane = tempoLaneOf(project);
  if (!lane || lane->overridden) return;
  setLine(project, *transportOf(project), lane->points, false);
}

void setTempoPoints(Workspace& project, std::vector<LinePoint> points) {
  const auto place = laneHeld(project);
  const auto& kind = tempoKind();
  for (const auto& point : points)
    if (!(point.value >= kind.low && point.value <= kind.high))
      throw std::invalid_argument("point: a value is outside the tempo's range");
  nodes::checkLine(points, kind.low);
  setLine(project, place, std::move(points), loopAt(project, place)->tempoLineOn());
}

} // namespace modular::daw
