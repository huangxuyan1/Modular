#include "Edits.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "Mixer.h"
#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::ConstFloatNode;
using nodes::EventMergeNode;
using nodes::GainNode;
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

// Sets the level stage after the soundfont node `font`, in the track's
// instrument at `path`, to `level`. An instrument made before level stages,
// whose soundfont node feeds its audio output directly, is given one there.
void setLevel(Workspace& project, NodeId track, const GraphPath& path, NodeId font,
              float level) {
  if (const auto stage = levelPlaceOf(project, track)) {
    setValueSource(project, path, stage->source, level);
    return;
  }
  const auto& graph = project.graphAt(path);
  const auto out = static_cast<const SoundFontNode&>(graph.node(font)).out();
  const auto wires = graph.connectionsOf(font, out);
  if (wires.size() != 1) return;
  const auto audio = wires[0];
  const auto* boundary = dynamic_cast<const BoundaryNode*>(&graph.node(audio.dstNode));
  if (!boundary || boundary->direction() != BoundaryDirection::Output) return;
  project.disconnect(path, audio.dstNode, audio.dstPort);
  const auto source = project.addNode<ConstFloatNode>(path, level);
  const auto gain = project.addNode<GainNode>(path, 2u);
  const auto& gainNode = static_cast<const GainNode&>(graph.node(gain));
  const auto value = static_cast<const ConstFloatNode&>(graph.node(source)).value();
  project.connect(path, font, out, gain, gainNode.in());
  project.connect(path, source, value, gain, gainNode.gain());
  project.connect(path, gain, gainNode.out(), audio.dstNode, audio.dstPort);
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
  innerOf(project, track); // refuses anything but a supernode
  // The mix nodes the track feeds, found before its wires go.
  std::vector<NodeId> mixes;
  for (const auto& wire : graph.connectionsOf(track))
    if (wire.srcNode == track && typeid(graph.node(wire.dstNode)) == typeid(MixNode))
      mixes.push_back(wire.dstNode);
  const auto solo = soloInputsOf(project, track);
  project.deleteNodeWithConnections(track);
  leaveSolo(project, solo);
  for (const auto mix : mixes) {
    const auto& node = static_cast<const MixNode&>(graph.node(mix));
    while (node.inputCount() > 1) {
      const auto last = node.in(node.inputCount() - 1);
      if (!graph.connectionsOf(mix, last).empty()) break;
      project.removePort({}, mix, last);
    }
  }
}

void setTrackSound(Workspace& project, NodeId track, const std::filesystem::path& file,
                   nodes::SoundFont font, std::uint16_t bank, std::uint16_t program,
                   float level) {
  const auto place = soundFontPlaceOf(project, track);
  if (!place)
    throw std::invalid_argument("track: its instrument holds no soundfont node");
  const auto& path = place->path;
  const auto old = place->node;
  auto& graph = project.graphAt(path);
  const auto& was = static_cast<const SoundFontNode&>(graph.node(old));
  // What the new node takes over, read before the old one goes.
  const auto wires = graph.connectionsOf(old);
  const auto oldMidi = was.midiIn();
  const auto oldOut = was.out();
  const auto voices = was.voiceLimit();

  for (const auto& wire : wires) project.disconnect(path, wire.dstNode, wire.dstPort);
  project.removeNode(path, old); // kept by the journal, with what it had loaded
  // The preset is chosen here, after the old node went: a file that lacks it
  // throws, and the command's batch puts the old node back.
  const auto fresh = project.addNode(path, [&](Graph& inner) {
    const auto id = inner.addNode<SoundFontNode>();
    auto& node = static_cast<SoundFontNode&>(inner.node(id));
    node.setVoiceLimit(voices);
    node.loadLinked(file, std::move(font));
    node.setPreset(bank, program);
    return id;
  });
  // A soundfont node has one input and one output; the new node's ports are
  // its own, so each wire end is mapped to its counterpart.
  const auto& node = static_cast<const SoundFontNode&>(graph.node(fresh));
  for (const auto& wire : wires) {
    if (wire.dstNode == old && wire.dstPort == oldMidi)
      project.connect(path, wire.srcNode, wire.srcPort, fresh, node.midiIn());
    else if (wire.srcNode == old && wire.srcPort == oldOut)
      project.connect(path, fresh, node.out(), wire.dstNode, wire.dstPort);
    else
      throw std::logic_error("track: a soundfont node's wire on an unknown port");
  }
  setLevel(project, track, path, fresh, level);
}

void moveClip(Workspace& project, NodeId track, NodeId clip, double start) {
  const auto was = requireClip(innerOf(project, track), clip).start();
  if (start == was) return; // no change, so no step of undo
  const auto setStart = [](double beat) -> SettingStep {
    return [beat](Graph& graph, NodeId node) {
      static_cast<ClipNode&>(graph.node(node)).setStart(beat);
    };
  };
  project.changeSetting({track}, clip, setStart(start), setStart(was));
}

void removeClip(Workspace& project, NodeId track, NodeId clip) {
  auto& inner = innerOf(project, track);
  requireClip(inner, clip);
  // The merge inputs it feeds, found before its wires go.
  std::vector<std::pair<NodeId, PortId>> fed;
  for (const auto& wire : inner.connectionsOf(clip))
    if (wire.srcNode == clip) fed.emplace_back(wire.dstNode, wire.dstPort);
  for (const auto& wire : inner.connectionsOf(clip))
    project.disconnect({track}, wire.dstNode, wire.dstPort);
  for (const auto& [merge, port] : fed)
    if (typeid(inner.node(merge)) == typeid(EventMergeNode))
      project.removePort({track}, merge, port);
  project.removeNode({track}, clip); // its annotations go with it
}

void setClipWindow(Workspace& project, NodeId track, NodeId clip, double start,
                   double length, double offset) {
  const auto& node = requireClip(innerOf(project, track), clip);
  const auto wasStart = node.start(), wasLength = node.length(),
             wasOffset = node.offset();
  if (start == wasStart && length == wasLength && offset == wasOffset) return;
  const auto setWindow = [](double start, double length, double offset) -> SettingStep {
    return [=](Graph& graph, NodeId node) {
      static_cast<ClipNode&>(graph.node(node)).setWindow(start, length, offset);
    };
  };
  project.changeSetting({track}, clip, setWindow(start, length, offset),
                        setWindow(wasStart, wasLength, wasOffset));
}

void trimClip(Workspace& project, NodeId track, NodeId clip, ClipEdge edge, double at) {
  const auto& node = requireClip(innerOf(project, track), clip);
  const double origin = node.start() - node.offset(); // where the content begins
  const double end = node.start() + node.length();
  if (edge == ClipEdge::Start) {
    if (!(at >= origin && at < end))
      throw std::invalid_argument("clip: the start edge must lie in the content, "
                                  "before the end");
    setClipWindow(project, track, clip, at, end - at, at - origin);
  } else {
    if (!(at > node.start()))
      throw std::invalid_argument("clip: the end edge must be after the start");
    setClipWindow(project, track, clip, node.start(), at - node.start(), node.offset());
  }
}

NodeId copyClip(Workspace& project, NodeId track, NodeId clip, NodeId to, double start) {
  const auto& node = requireClip(innerOf(project, track), clip);
  innerOf(project, to); // refuses anything but a supernode
  return addClip(project, to, start, node.length(), node.entries(), node.offset(),
                 nameOf(project, {track}, clip));
}

NodeId splitClip(Workspace& project, NodeId track, NodeId clip, double at) {
  const auto& node = requireClip(innerOf(project, track), clip);
  const double start = node.start();
  if (!(at > start && at < start + node.length()))
    throw std::invalid_argument("clip: a split must fall inside the clip");
  const auto copy = copyClip(project, track, clip, track, start);
  trimClip(project, track, copy, ClipEdge::Start, at);
  trimClip(project, track, clip, ClipEdge::End, at);
  return copy;
}

} // namespace modular::daw
