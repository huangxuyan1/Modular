#include "Project.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::EventMergeNode;
using nodes::MainOutputNode;
using nodes::MixNode;
using nodes::SoundFontNode;
using nodes::TimerNode;
namespace subtype = nodes::subtype;

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

template <class T>
std::optional<NodeId> onlyOne(const Graph& graph) {
  const auto found = nodesOf<T>(graph);
  if (found.size() != 1) return std::nullopt;
  return found[0];
}

// The track's supernode; a node of any other kind is refused.
template <class G>
auto& supernode(G& graph, NodeId id) {
  using Found = std::conditional_t<std::is_const_v<G>, const Supernode, Supernode>;
  auto* found = dynamic_cast<Found*>(&graph.node(id));
  if (!found) throw std::invalid_argument("track: not a supernode");
  return *found;
}

// The boundary nodes of a graph that expose a port of this type this way.
std::vector<NodeId> boundaries(const Graph& graph, BoundaryDirection direction,
                               PortType type) {
  std::vector<NodeId> found;
  for (const auto id : nodesOf<BoundaryNode>(graph)) {
    const auto& boundary = static_cast<const BoundaryNode&>(graph.node(id));
    if (boundary.direction() == direction && boundary.exposed().type == type)
      found.push_back(id);
  }
  return found;
}

// The mix node whose output feeds the main output: where tracks are summed.
NodeId mixOf(const Workspace& project) {
  const auto& graph = project.graph();
  if (const auto output = mainOutputOf(project)) {
    const auto in = static_cast<const MainOutputNode&>(graph.node(*output)).in();
    for (const auto& wire : graph.connectionsOf(*output, in))
      if (typeid(graph.node(wire.srcNode)) == typeid(MixNode)) return wire.srcNode;
  }
  throw std::invalid_argument(
      "track: the project has no mix node feeding its main output");
}

// The track's order annotation as a number, if it reads as one.
std::optional<long long> orderOf(const Workspace& project, NodeId track) {
  const auto text = project.annotation(track, kOrderKey);
  if (!text || text->empty()) return std::nullopt;
  long long order = 0;
  const auto end = text->data() + text->size();
  const auto result = std::from_chars(text->data(), end, order);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return order;
}

bool isTransportPort(PortType type) {
  return type == PortType::event(subtype::Transport);
}
bool isAudioPort(PortType type) { return type.domain == Domain::Audio; }

template <class Keep>
std::size_t countPorts(std::span<const PortSpec> ports, Keep keep) {
  return static_cast<std::size_t>(std::count_if(
      ports.begin(), ports.end(), [&](const PortSpec& port) { return keep(port.type); }));
}

} // namespace

bool hasTrackShape(const Supernode& supernode) {
  return countPorts(supernode.inputs(), isTransportPort) == 1 &&
         countPorts(supernode.outputs(), isAudioPort) == 1;
}

Workspace newProject() {
  Workspace project;
  auto& graph = project.graph();
  graph.addNode<TimerNode>(120.0);
  const auto mix = graph.addNode<MixNode>(1u, 2u);
  const auto output = graph.addNode<MainOutputNode>();
  graph.connect(mix, static_cast<MixNode&>(graph.node(mix)).out(), output,
                static_cast<MainOutputNode&>(graph.node(output)).in());
  return project;
}

InstrumentTemplate soundFontInstrument(std::filesystem::path file,
                                       std::span<const std::uint8_t> bytes,
                                       std::uint16_t bank, std::uint16_t program) {
  return [file = std::move(file), bytes, bank, program](Graph& track) {
    // The wrapper's contents are built first, so a file that fails leaves the
    // track's graph as it was.
    Graph inner;
    const auto midi = inner.addNode<BoundaryNode>(BoundaryDirection::Input,
                                                  PortType::event(subtype::Midi), "midi");
    const auto font = inner.addNode<SoundFontNode>();
    const auto audio = inner.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                   PortType::audio(2), "audio");
    auto& sound = static_cast<SoundFontNode&>(inner.node(font));
    sound.loadLinked(file, bytes);
    sound.setPreset(bank, program);
    const auto midiPort = static_cast<BoundaryNode&>(inner.node(midi)).port();
    const auto audioPort = static_cast<BoundaryNode&>(inner.node(audio)).port();
    inner.connect(midi, midiPort, font, sound.midiIn());
    inner.connect(font, sound.out(), audio, audioPort);

    const auto wrapper = track.addNode<Supernode>();
    static_cast<Supernode&>(track.node(wrapper)).inner() = std::move(inner);
    return InstrumentPorts{wrapper, midiPort, audioPort};
  };
}

NodeId makeTrack(Workspace& project, const std::string& name,
                 const InstrumentTemplate& instrument) {
  auto& graph = project.graph();
  const auto timer = timerOf(project);
  if (!timer) throw std::invalid_argument("track: the project needs exactly one timer");
  const auto mix = mixOf(project);

  // The track's contents, built apart from the project, so a template that
  // throws leaves the project as it was.
  Graph inner;
  const auto transport = inner.addNode<BoundaryNode>(
      BoundaryDirection::Input, PortType::event(subtype::Transport), "transport");
  const auto merge = inner.addNode<EventMergeNode>(subtype::Midi, 0u);
  const auto ports = instrument(inner);
  if (!dynamic_cast<const Supernode*>(&inner.node(ports.node)))
    throw std::invalid_argument("track: an instrument must be a supernode");
  const auto audio = inner.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                 PortType::audio(2), "audio");
  inner.connect(merge, static_cast<EventMergeNode&>(inner.node(merge)).out(), ports.node,
                ports.midiIn);
  const auto audioPort = static_cast<BoundaryNode&>(inner.node(audio)).port();
  inner.connect(ports.node, ports.audioOut, audio, audioPort);
  const auto transportPort = static_cast<BoundaryNode&>(inner.node(transport)).port();

  long long order = 0;
  for (const auto other : tracks(project))
    if (const auto number = orderOf(project, other)) order = std::max(order, *number);

  // A free mix input, or a new one.
  auto& mixNode = static_cast<MixNode&>(graph.node(mix));
  const auto inputs = mixNode.inputCount();
  std::optional<PortId> free;
  for (std::uint32_t i = 0; i < inputs && !free; ++i)
    if (graph.connectionsOf(mix, mixNode.in(i)).empty()) free = mixNode.in(i);
  if (!free) {
    mixNode.configure(graph, mix, inputs + 1, mixNode.channels());
    free = mixNode.in(inputs);
  }

  // From here the project changes; a failure takes back every step.
  std::optional<NodeId> track;
  try {
    track = graph.addNode<Supernode>();
    static_cast<Supernode&>(graph.node(*track)).inner() = std::move(inner);
    graph.connect(*timer, static_cast<TimerNode&>(graph.node(*timer)).transport(),
                  *track, transportPort);
    graph.connect(*track, audioPort, mix, *free);
    project.setAnnotation(*track, kRoleKey, kTrackRole);
    project.setAnnotation(*track, kNameKey, name);
    project.setAnnotation(*track, kOrderKey, std::to_string(order + 1));
    declareInstrument(project, *track, ports);
  } catch (...) {
    if (track) project.deleteNodeWithConnections(*track);
    if (mixNode.inputCount() != inputs)
      mixNode.configure(graph, mix, inputs, mixNode.channels());
    throw;
  }
  return *track;
}

void declareInstrument(Workspace& project, NodeId track, const InstrumentPorts& ports) {
  project.setAnnotation({track}, ports.node, kNoPort, kRoleKey, kInstrumentRole);
  for (const auto& [key, value] : ports.annotations)
    project.setAnnotation({track}, ports.node, kNoPort, key, value);
}

NodeId importClip(Workspace& project, NodeId track, double start,
                  const nodes::MidiFile& file, const std::string& name) {
  auto& inner = supernode(project.graph(), track).inner();
  const auto transports = boundaries(inner, BoundaryDirection::Input,
                                     PortType::event(subtype::Transport));
  std::vector<NodeId> merges;
  for (const auto id : nodesOf<EventMergeNode>(inner))
    if (static_cast<const EventMergeNode&>(inner.node(id)).eventSubtype() ==
        subtype::Midi)
      merges.push_back(id);
  if (transports.size() != 1 || merges.size() != 1)
    throw std::invalid_argument(
        "clip: the track needs exactly one transport input and one MIDI merge");

  // The clip checks its start and the file first, before anything is wired.
  const auto clip = inner.addNode<ClipNode>(start, file);
  auto& clipNode = static_cast<ClipNode&>(inner.node(clip));
  auto& merge = static_cast<EventMergeNode&>(inner.node(merges[0]));
  std::optional<PortId> input;
  try {
    input = merge.appendInput();
    const auto transport = static_cast<BoundaryNode&>(inner.node(transports[0])).port();
    inner.connect(transports[0], transport, clip, clipNode.transport());
    inner.connect(clip, clipNode.midi(), merges[0], *input);
    project.setAnnotation({track}, clip, kNoPort, kNameKey, name);
  } catch (...) {
    // Takes back every step; the annotation is the last, so none was written.
    for (const auto& wire : inner.connectionsOf(clip))
      inner.disconnect(wire.dstNode, wire.dstPort);
    if (input) inner.removePort(merges[0], *input);
    inner.removeNode(clip);
    throw;
  }
  return clip;
}

std::vector<NodeId> tracks(const Workspace& project) {
  struct Entry {
    NodeId id;
    std::optional<long long> order;
  };
  std::vector<Entry> found;
  const auto& graph = project.graph();
  for (const auto id : nodesOf<Supernode>(graph))
    if (project.annotation(id, kRoleKey) == kTrackRole &&
        hasTrackShape(static_cast<const Supernode&>(graph.node(id))))
      found.push_back({id, orderOf(project, id)});
  // Stable: equal numbers, and the unnumbered, keep the order of addition.
  std::stable_sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) {
    if (a.order && b.order) return *a.order < *b.order;
    return a.order.has_value() && !b.order.has_value();
  });
  std::vector<NodeId> ids;
  for (const auto& entry : found) ids.push_back(entry.id);
  return ids;
}

std::string nameOf(const Workspace& project, const GraphPath& path, NodeId node) {
  return project.annotation(path, node, kNoPort, kNameKey).value_or("");
}

std::vector<NodeId> clipsOf(const Workspace& project, NodeId track) {
  const auto& inner = supernode(project.graph(), track).inner();
  auto clips = nodesOf<ClipNode>(inner);
  std::stable_sort(clips.begin(), clips.end(), [&](NodeId a, NodeId b) {
    return static_cast<const ClipNode&>(inner.node(a)).start() <
           static_cast<const ClipNode&>(inner.node(b)).start();
  });
  return clips;
}

std::optional<NodeId> instrumentOf(const Workspace& project, NodeId track) {
  const auto& inner = supernode(project.graph(), track).inner();
  for (const auto id : nodesOf<Supernode>(inner))
    if (project.annotation({track}, id, kNoPort, kRoleKey) == kInstrumentRole) return id;
  return std::nullopt;
}

const SoundFontNode* soundFontOf(const Workspace& project, NodeId track) {
  const auto instrument = instrumentOf(project, track);
  if (!instrument) return nullptr;
  const auto& inner =
      supernode(supernode(project.graph(), track).inner(), *instrument).inner();
  const auto fonts = nodesOf<SoundFontNode>(inner);
  if (fonts.empty()) return nullptr;
  return &static_cast<const SoundFontNode&>(inner.node(fonts[0]));
}

SoundFontNode* soundFontOf(Workspace& project, NodeId track) {
  // The same node the const query finds; the project it is in is not const.
  return const_cast<SoundFontNode*>(
      soundFontOf(static_cast<const Workspace&>(project), track));
}

std::optional<std::filesystem::path> pluginFileOf(const Workspace& project,
                                                  NodeId track) {
  const auto instrument = instrumentOf(project, track);
  if (!instrument) return std::nullopt;
  const auto file = project.annotation({track}, *instrument, kNoPort, kPluginKey);
  if (!file) return std::nullopt;
  return std::filesystem::u8path(*file);
}

std::optional<NodeId> timerOf(const Workspace& project) {
  return onlyOne<TimerNode>(project.graph());
}

std::optional<NodeId> mainOutputOf(const Workspace& project) {
  return onlyOne<MainOutputNode>(project.graph());
}

double parsePosition(const std::string& text) {
  const auto refuse = [&]() -> double {
    throw std::invalid_argument(
        "position: must be a bar, or bar:beat, counted from 1: " + text);
  };
  const auto colon = text.find(':');
  const auto barText = text.substr(0, colon);
  const auto bar = wholeNumber<std::uint32_t>(barText);
  if (!bar || *bar < 1 || *bar > 1000000) return refuse();
  double beat = 1.0;
  if (colon != std::string::npos) {
    const auto beatText = text.substr(colon + 1);
    // Digits first: no sign, no "nan", no "inf".
    if (beatText.empty() || beatText[0] < '0' || beatText[0] > '9') return refuse();
    const auto end = beatText.data() + beatText.size();
    const auto result = std::from_chars(beatText.data(), end, beat);
    if (result.ec != std::errc{} || result.ptr != end || !(beat >= 1.0) ||
        !(beat < 1.0 + kBeatsPerBar))
      return refuse();
  }
  return (*bar - 1) * kBeatsPerBar + (beat - 1.0);
}

std::string formatPosition(double beat) {
  // To a thousandth of a beat before splitting, so 3.9999 reads 2:1, not 1:5.
  const auto thousandths = std::llround(beat * 1000.0);
  const auto perBar = static_cast<long long>(kBeatsPerBar) * 1000;
  const auto bar = thousandths / perBar + 1;
  return std::to_string(bar) + ':' +
         formatNumber(static_cast<double>(thousandths % perBar + 1000) / 1000.0);
}

std::string formatNumber(double value) {
  const auto thousandths = std::llround(value * 1000.0);
  const auto whole = std::llabs(thousandths) / 1000;
  auto fraction = std::to_string(1000 + std::llabs(thousandths) % 1000).substr(1);
  while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
  return (thousandths < 0 ? "-" : "") + std::to_string(whole) +
         (fraction.empty() ? "" : '.' + fraction);
}

std::string formatThousandths(double value) {
  const auto thousandths = std::llround(value * 1000.0);
  const auto size = std::llabs(thousandths);
  return (thousandths < 0 ? "-" : "") + std::to_string(size / 1000) + '.' +
         std::to_string(1000 + size % 1000).substr(1);
}

} // namespace modular::daw
