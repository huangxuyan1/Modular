#include "Mixer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <typeinfo>

#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MixerNodes.h"

namespace modular::daw {
namespace {

using nodes::AnySetNode;
using nodes::ConstFloatNode;
using nodes::GainNode;
using nodes::LevelMeterNode;
using nodes::MainOutputNode;
using nodes::MuteSoloGateNode;
using nodes::PanNode;
namespace subtype = nodes::subtype;

// The names of the two value ports a strip puts on its track's face.
constexpr char kSoloOut[] = "solo";
constexpr char kAnySoloIn[] = "any solo";

const PortType kFlag = PortType::value(subtype::Float);

const Graph& innerOf(const Workspace& project, NodeId track) {
  const auto* found = dynamic_cast<const Supernode*>(&project.graph().node(track));
  if (!found) throw std::invalid_argument("track: not a supernode");
  return found->inner();
}

// The node feeding the input, if exactly one wire comes in and its node is a T.
template <class T>
std::optional<NodeId> feeder(const Graph& graph, NodeId node, PortId port) {
  const auto wires = graph.connectionsOf(node, port);
  std::optional<NodeId> found;
  for (const auto& wire : wires) {
    if (wire.dstNode != node || wire.dstPort != port) continue;
    if (found || typeid(graph.node(wire.srcNode)) != typeid(T)) return std::nullopt;
    found = wire.srcNode;
  }
  return found;
}

template <class T>
const T& nodeAs(const Graph& graph, NodeId node) {
  return static_cast<const T&>(graph.node(node));
}

// The output boundary of the track's audio, and the one input boundary of its
// any solo flag; kNoNode when there is not exactly one.
NodeId boundaryOf(const Graph& graph, BoundaryDirection direction, PortType type,
                  const char* name = nullptr) {
  NodeId found = kNoNode;
  for (const auto id : graph.nodeIds()) {
    const auto* boundary = dynamic_cast<const BoundaryNode*>(&graph.node(id));
    if (!boundary || boundary->direction() != direction ||
        boundary->exposed().type != type)
      continue;
    if (name && boundary->exposed().name != name) continue;
    if (found != kNoNode) return kNoNode;
    found = id;
  }
  return found;
}

NodeId audioOutOf(const Graph& graph) {
  return boundaryOf(graph, BoundaryDirection::Output, PortType::audio(2));
}

PortId portOf(const Graph& graph, NodeId boundary) {
  return nodeAs<BoundaryNode>(graph, boundary).port();
}

// The step that sets a value source, for the journal.
SettingStep setConstant(float value) {
  return [value](Graph& graph, NodeId node) {
    static_cast<ConstFloatNode&>(graph.node(node)).setConstant(value);
  };
}

void setSource(Workspace& project, NodeId track, NodeId StripPlace::*which, float value) {
  const auto place = stripOf(project, track);
  if (!place) throw std::invalid_argument("track: it has no mixer strip");
  setValueSource(project, {track}, (*place).*which, value);
}

float flag(bool set) { return set ? 1.0f : 0.0f; }

std::vector<NodeId> anySetNodes(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(AnySetNode)) found.push_back(id);
  return found;
}

// The strip's nodes and wires, made through `edit`: a plain graph for a track
// not yet in the project, the workspace's edit calls for one already in it.
template <class Edit>
void stripWith(Edit& edit, NodeId fromNode, PortId fromPort, NodeId audioOut,
               PortId audioOutPort) {
  const auto& graph = edit.graph();
  const auto volumeSource = edit.template add<ConstFloatNode>(1.0f);
  const auto volume = edit.template add<GainNode>(2u);
  const auto panSource = edit.template add<ConstFloatNode>(0.0f);
  const auto pan = edit.template add<PanNode>();
  const auto muteSource = edit.template add<ConstFloatNode>(0.0f);
  const auto soloSource = edit.template add<ConstFloatNode>(0.0f);
  const auto gate = edit.template add<MuteSoloGateNode>();
  const auto gateGain = edit.template add<GainNode>(2u);
  const auto meter = edit.template add<LevelMeterNode>(2u);
  const auto soloOut =
      edit.template add<BoundaryNode>(BoundaryDirection::Output, kFlag, kSoloOut);
  const auto anySolo =
      edit.template add<BoundaryNode>(BoundaryDirection::Input, kFlag, kAnySoloIn);

  const auto& gainNode = nodeAs<GainNode>(graph, volume);
  const auto& panNode = nodeAs<PanNode>(graph, pan);
  const auto& gateNode = nodeAs<MuteSoloGateNode>(graph, gate);
  const auto& gateGainNode = nodeAs<GainNode>(graph, gateGain);
  const auto& meterNode = nodeAs<LevelMeterNode>(graph, meter);
  const auto value = [&](NodeId source) {
    return nodeAs<ConstFloatNode>(graph, source).value();
  };

  edit.connect(fromNode, fromPort, volume, gainNode.in());
  edit.connect(volumeSource, value(volumeSource), volume, gainNode.gain());
  edit.connect(volume, gainNode.out(), pan, panNode.in());
  edit.connect(panSource, value(panSource), pan, panNode.pan());
  edit.connect(pan, panNode.out(), gateGain, gateGainNode.in());
  edit.connect(muteSource, value(muteSource), gate, gateNode.mute());
  edit.connect(soloSource, value(soloSource), gate, gateNode.solo());
  edit.connect(anySolo, portOf(graph, anySolo), gate, gateNode.anySolo());
  edit.connect(soloSource, value(soloSource), soloOut, portOf(graph, soloOut));
  edit.connect(gate, gateNode.sounds(), gateGain, gateGainNode.gain());
  edit.connect(gateGain, gateGainNode.out(), meter, meterNode.in());
  edit.connect(meter, meterNode.out(), audioOut, audioOutPort);
}

struct PlainEdit {
  Graph& target;
  const Graph& graph() const { return target; }
  template <class T, class... Args>
  NodeId add(Args&&... args) {
    return target.addNode<T>(std::forward<Args>(args)...);
  }
  void connect(NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
    target.connect(src, srcPort, dst, dstPort);
  }
};

struct JournalEdit {
  Workspace& project;
  GraphPath path;
  const Graph& graph() const { return project.graphAt(path); }
  template <class T, class... Args>
  NodeId add(Args&&... args) {
    return project.addNode<T>(path, std::forward<Args>(args)...);
  }
  void connect(NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
    project.connect(path, src, srcPort, dst, dstPort);
  }
};

// The track's face port that its inner boundary of this name exposes.
PortId facePort(const Workspace& project, NodeId track, BoundaryDirection direction,
                const char* name) {
  const auto& inner = innerOf(project, track);
  const auto boundary = boundaryOf(inner, direction, kFlag, name);
  if (boundary == kNoNode)
    throw std::invalid_argument(std::string("track: needs exactly one ") + name +
                                (direction == BoundaryDirection::Input ? " input"
                                                                       : " output"));
  return portOf(inner, boundary);
}

double decibels(float gain) {
  if (!(gain > 0.0f)) return -std::numeric_limits<double>::infinity();
  return 20.0 * std::log10(static_cast<double>(gain));
}

float peakOf(std::span<const float> samples) {
  float most = 0.0f;
  for (const float sample : samples) most = std::max(most, std::abs(sample));
  return most;
}

} // namespace

std::optional<StripPlace> stripOf(const Workspace& project, NodeId track) {
  const auto& inner = innerOf(project, track);
  const auto out = audioOutOf(inner);
  if (out == kNoNode) return std::nullopt;
  const auto meter = feeder<LevelMeterNode>(inner, out, portOf(inner, out));
  if (!meter) return std::nullopt;
  const auto gateGain =
      feeder<GainNode>(inner, *meter, nodeAs<LevelMeterNode>(inner, *meter).in());
  if (!gateGain) return std::nullopt;
  const auto& gateGainNode = nodeAs<GainNode>(inner, *gateGain);
  const auto gate = feeder<MuteSoloGateNode>(inner, *gateGain, gateGainNode.gain());
  const auto pan = feeder<PanNode>(inner, *gateGain, gateGainNode.in());
  if (!gate || !pan) return std::nullopt;
  const auto& panNode = nodeAs<PanNode>(inner, *pan);
  const auto volume = feeder<GainNode>(inner, *pan, panNode.in());
  const auto panSource = feeder<ConstFloatNode>(inner, *pan, panNode.pan());
  if (!volume || !panSource) return std::nullopt;
  const auto volumeSource =
      feeder<ConstFloatNode>(inner, *volume, nodeAs<GainNode>(inner, *volume).gain());
  const auto& gateNode = nodeAs<MuteSoloGateNode>(inner, *gate);
  const auto mute = feeder<ConstFloatNode>(inner, *gate, gateNode.mute());
  const auto solo = feeder<ConstFloatNode>(inner, *gate, gateNode.solo());
  if (!volumeSource || !mute || !solo) return std::nullopt;
  return StripPlace{*volumeSource, *panSource, *mute, *solo, *meter};
}

StripValues stripValuesOf(const Workspace& project, NodeId track) {
  const auto place = stripOf(project, track);
  if (!place) return {};
  const auto& inner = innerOf(project, track);
  const auto value = [&](NodeId source) {
    return nodeAs<ConstFloatNode>(inner, source).constant();
  };
  return {decibels(value(place->volume)), value(place->pan),
          nodes::flagIsSet(value(place->mute)), nodes::flagIsSet(value(place->solo))};
}

std::optional<NodeId> soloNodeOf(const Workspace& project) {
  const auto found = anySetNodes(project.graph());
  if (found.size() != 1) return std::nullopt;
  return found[0];
}

void buildStrip(Graph& track, NodeId fromNode, PortId fromPort, NodeId audioOut,
                PortId audioOutPort) {
  PlainEdit edit{track};
  stripWith(edit, fromNode, fromPort, audioOut, audioOutPort);
}

void joinSolo(Workspace& project, NodeId track) {
  auto& graph = project.graph();
  const auto soloOut = facePort(project, track, BoundaryDirection::Output, kSoloOut);
  const auto anySolo = facePort(project, track, BoundaryDirection::Input, kAnySoloIn);
  const auto found = anySetNodes(graph);
  if (found.size() > 1)
    throw std::invalid_argument("mixer: the project needs at most one solo node");
  const auto solo =
      found.empty() ? project.addNode<AnySetNode>({}, 0u) : found[0];
  const auto input = project.addPorts({}, solo, [](Graph& top, NodeId node) {
    static_cast<AnySetNode&>(top.node(node)).appendInput();
  }).at(0);
  project.connect({}, track, soloOut, solo, input);
  project.connect({}, solo, nodeAs<AnySetNode>(graph, solo).out(), track, anySolo);
}

std::vector<PortId> soloInputsOf(const Workspace& project, NodeId track) {
  const auto& graph = project.graph();
  const auto solo = soloNodeOf(project);
  std::vector<PortId> inputs;
  if (!solo) return inputs;
  for (const auto& wire : graph.connectionsOf(track))
    if (wire.srcNode == track && wire.dstNode == *solo) inputs.push_back(wire.dstPort);
  return inputs;
}

void leaveSolo(Workspace& project, const std::vector<PortId>& inputs) {
  const auto solo = soloNodeOf(project);
  if (!solo) return;
  for (const auto port : inputs) project.removePort({}, *solo, port);
  const auto& graph = project.graph();
  if (nodeAs<AnySetNode>(graph, *solo).inputCount() == 0 &&
      graph.connectionsOf(*solo).empty())
    project.removeNode({}, *solo);
}

bool ensureStrips(Workspace& project) {
  bool changed = false;
  for (const auto track : tracks(project)) {
    if (stripOf(project, track)) continue;
    // A track whose stereo output is not fed by one wire has nothing a strip
    // could sit after; it is left as it is, and a command naming it says it
    // has no strip, so it never stops the others' mixer.
    const auto& inner = innerOf(project, track);
    const auto out = audioOutOf(inner);
    if (out == kNoNode) continue;
    const auto outPort = portOf(inner, out);
    const auto wires = inner.connectionsOf(out, outPort);
    if (wires.size() != 1) continue;
    const auto from = wires[0];
    project.disconnect({track}, out, outPort);
    JournalEdit edit{project, {track}};
    stripWith(edit, from.srcNode, from.srcPort, out, outPort);
    joinSolo(project, track);
    changed = true;
  }
  return changed;
}

void setValueSource(Workspace& project, const GraphPath& path, NodeId source,
                    float value) {
  const float was = nodeAs<ConstFloatNode>(project.graphAt(path), source).constant();
  if (value == was) return; // no change, so no step of undo
  project.changeSetting(path, source, setConstant(value), setConstant(was));
}

float gainOf(double decibels) {
  if (std::isinf(decibels) && decibels < 0) return 0.0f;
  return static_cast<float>(std::pow(10.0, decibels / 20.0));
}

void setVolume(Workspace& project, NodeId track, double decibels) {
  setSource(project, track, &StripPlace::volume, gainOf(decibels));
}

void setPan(Workspace& project, NodeId track, double pan) {
  setSource(project, track, &StripPlace::pan, static_cast<float>(pan));
}

void setMute(Workspace& project, NodeId track, bool mute) {
  setSource(project, track, &StripPlace::mute, flag(mute));
}

void setSolo(Workspace& project, NodeId track, bool solo) {
  setSource(project, track, &StripPlace::solo, flag(solo));
}

void LevelMeters::find(Workspace& project) {
  // Found apart and then put in place, so a throw leaves what was found before.
  std::vector<Meter> meters;
  auto& graph = project.graph();
  for (const auto track : tracks(project)) {
    const auto place = stripOf(project, track);
    if (!place) continue;
    auto& inner = static_cast<Supernode&>(graph.node(track)).inner();
    meters.push_back({track, &static_cast<LevelMeterNode&>(inner.node(place->meter))});
  }
  const auto found = mainOutputOf(project);
  const MainOutputNode* output = found ? &nodeAs<MainOutputNode>(graph, *found) : nullptr;
  // Room for every level, so take() fills them in place.
  Levels taken;
  taken.tracks.assign(meters.size(), TrackLevel{});
  const bool same = output == output_ &&
                    std::equal(meters.begin(), meters.end(), meters_.begin(),
                               meters_.end(), [](const Meter& a, const Meter& b) {
                                 return a.track == b.track && a.node == b.node;
                               });
  meters_ = std::move(meters);
  output_ = output;
  taken_ = std::move(taken);
  // The same meters keep their levels: a command that changed none of them
  // does not blank what the views show until the next block.
  if (same) return;
  const std::lock_guard lock(mutex_);
  levels_ = {};
  levels_.tracks.reserve(meters_.size());
}

void LevelMeters::take() {
  for (std::size_t i = 0; i < meters_.size(); ++i)
    taken_.tracks[i] = {meters_[i].track, meters_[i].node->takePeak()};
  taken_.song.reset();
  if (output_) taken_.song = std::max(peakOf(output_->left()), peakOf(output_->right()));
  const std::lock_guard lock(mutex_);
  levels_ = taken_;
}

Levels LevelMeters::read() const {
  const std::lock_guard lock(mutex_);
  return levels_;
}

void LevelMeters::clear() {
  meters_.clear();
  output_ = nullptr;
  taken_ = {};
  const std::lock_guard lock(mutex_);
  levels_ = {};
}

} // namespace modular::daw
