#include "Edits.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <vector>

#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::EventMergeNode;
using nodes::MixNode;
using nodes::SoundFontNode;

Graph& innerOf(Workspace& project, NodeId track) {
  auto* found = dynamic_cast<Supernode*>(&project.graph().node(track));
  if (!found) throw std::invalid_argument("track: not a supernode");
  return found->inner();
}

ClipNode& requireClip(Graph& inner, NodeId clip) {
  auto* found = dynamic_cast<ClipNode*>(&inner.node(clip));
  if (!found) throw std::invalid_argument("clip: not a clip node");
  return *found;
}

} // namespace

void moveTrack(Workspace& project, NodeId track, std::size_t place) {
  auto order = tracks(project);
  if (place < 1 || place > order.size())
    throw std::invalid_argument("track: no place " + std::to_string(place));
  if (std::erase(order, track) != 1) throw std::invalid_argument("track: not a track");
  order.insert(order.begin() + static_cast<std::ptrdiff_t>(place - 1), track);
  for (std::size_t i = 0; i < order.size(); ++i)
    project.setAnnotation(order[i], kOrderKey, std::to_string(i + 1));
}

void removeTrack(Workspace& project, NodeId track) {
  auto& graph = project.graph();
  innerOf(project, track); // refuses anything but a supernode, before anything goes
  // The mix nodes the track feeds, found before its wires go.
  std::vector<NodeId> mixes;
  for (const auto& wire : graph.connectionsOf(track))
    if (wire.srcNode == track && typeid(graph.node(wire.dstNode)) == typeid(MixNode))
      mixes.push_back(wire.dstNode);
  project.deleteNodeWithConnections(track);
  for (const auto mix : mixes) {
    auto& node = static_cast<MixNode&>(graph.node(mix));
    auto count = node.inputCount();
    while (count > 1 && graph.connectionsOf(mix, node.in(count - 1)).empty()) --count;
    if (count != node.inputCount()) node.configure(graph, mix, count, node.channels());
  }
}

void setTrackSound(Workspace& project, NodeId track, const std::filesystem::path& file,
                   std::span<const std::uint8_t> bytes, std::uint16_t bank,
                   std::uint16_t program) {
  auto* font = soundFontOf(project, track);
  if (!font)
    throw std::invalid_argument("track: its instrument holds no soundfont node");
  {
    // A trial on a node of its own: the file parses and holds the preset.
    Graph trial;
    auto& check = static_cast<SoundFontNode&>(trial.node(trial.addNode<SoundFontNode>()));
    check.loadLinked(file, bytes);
    check.setPreset(bank, program);
  }
  font->loadLinked(file, bytes);
  font->setPreset(bank, program);
}

void replaceInstrument(Workspace& project, NodeId track,
                       const InstrumentTemplate& instrument) {
  auto& inner = innerOf(project, track);
  const auto old = instrumentOf(project, track);
  if (!old) throw std::invalid_argument("track: it has no instrument");
  const auto ports = instrument(inner);
  if (!dynamic_cast<const Supernode*>(&inner.node(ports.node))) {
    inner.removeNode(ports.node);
    throw std::invalid_argument("track: an instrument must be a supernode");
  }
  // The old instrument's wires, found before they go: what fed its MIDI input
  // and what its audio output fed.
  std::vector<std::pair<NodeId, PortId>> feeds, fed;
  for (const auto& wire : inner.connectionsOf(*old)) {
    if (wire.dstNode == *old) feeds.emplace_back(wire.srcNode, wire.srcPort);
    else fed.emplace_back(wire.dstNode, wire.dstPort);
  }
  for (const auto& wire : inner.connectionsOf(*old))
    inner.disconnect(wire.dstNode, wire.dstPort);
  // A node removed from an inner graph directly keeps its annotations out of
  // reach but present, so they go first.
  for (const auto& entry : project.annotations({track}, *old))
    project.removeAnnotation({track}, *old, entry.port, entry.key);
  inner.removeNode(*old);
  for (const auto& [node, port] : feeds)
    inner.connect(node, port, ports.node, ports.midiIn);
  for (const auto& [node, port] : fed)
    inner.connect(ports.node, ports.audioOut, node, port);
  project.setAnnotation({track}, ports.node, kNoPort, kRoleKey, kInstrumentRole);
  for (const auto& [key, value] : ports.annotations)
    project.setAnnotation({track}, ports.node, kNoPort, key, value);
}

void moveClip(Workspace& project, NodeId track, NodeId clip, double start) {
  requireClip(innerOf(project, track), clip).setStart(start);
}

void removeClip(Workspace& project, NodeId track, NodeId clip) {
  auto& inner = innerOf(project, track);
  requireClip(inner, clip);
  // The merge inputs it feeds, found before its wires go.
  std::vector<std::pair<NodeId, PortId>> fed;
  for (const auto& wire : inner.connectionsOf(clip))
    if (wire.srcNode == clip) fed.emplace_back(wire.dstNode, wire.dstPort);
  for (const auto& wire : inner.connectionsOf(clip))
    inner.disconnect(wire.dstNode, wire.dstPort);
  for (const auto& [merge, port] : fed)
    if (typeid(inner.node(merge)) == typeid(EventMergeNode))
      inner.removePort(merge, port);
  // A node removed from an inner graph directly keeps its annotations out of
  // reach but present, so they go first.
  for (const auto& entry : project.annotations({track}, clip))
    project.removeAnnotation({track}, clip, entry.port, entry.key);
  inner.removeNode(clip);
}

} // namespace modular::daw
