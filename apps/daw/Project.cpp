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

#include "InstrumentControls.h"
#include "InstrumentLevel.h"
#include "Mixer.h"
#include "Transport.h"
#include "Wiring.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::ConstFloatNode;
using nodes::EventMergeNode;
using nodes::GainNode;
using nodes::LiveEventNode;
using nodes::MainOutputNode;
using nodes::MixNode;
using nodes::SoundFontNode;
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
  const auto transport = addTransport(graph, 120.0);
  project.setAnnotation(transport, kRoleKey, kTransportRole);
  const auto mix = graph.addNode<MixNode>(1u, 2u);
  const auto output = graph.addNode<MainOutputNode>();
  graph.connect(mix, static_cast<MixNode&>(graph.node(mix)).out(), output,
                static_cast<MainOutputNode&>(graph.node(output)).in());
  return project;
}

namespace {

// The level stage's nodes and wires, made through `edit`, between the
// soundfont node's output and the instrument's audio output.
template <class Edit>
void levelStageWith(Edit& edit, NodeId font, PortId fontOut, NodeId audio,
                    PortId audioPort, float gain) {
  const auto source = edit.template add<ConstFloatNode>(gain);
  const auto stage = edit.template add<GainNode>(2u);
  const auto& graph = edit.graph();
  const auto& stageNode = static_cast<const GainNode&>(graph.node(stage));
  const auto value = static_cast<const ConstFloatNode&>(graph.node(source)).value();
  edit.connect(font, fontOut, stage, stageNode.in());
  edit.connect(source, value, stage, stageNode.gain());
  edit.connect(stage, stageNode.out(), audio, audioPort);
}

// The track's live-notes source, made through `edit` and wired into `input`,
// a free input of its MIDI merge.
template <class Edit>
void liveNotesWith(Edit& edit, NodeId merge, PortId input) {
  const auto source = edit.template add<LiveEventNode>(subtype::Midi);
  const auto out = static_cast<const LiveEventNode&>(edit.graph().node(source)).out();
  edit.connect(source, out, merge, input);
}

// The track's MIDI merge nodes.
std::vector<NodeId> midiMergesOf(const Graph& inner) {
  std::vector<NodeId> merges;
  for (const auto id : nodesOf<EventMergeNode>(inner))
    if (static_cast<const EventMergeNode&>(inner.node(id)).eventSubtype() ==
        subtype::Midi)
      merges.push_back(id);
  return merges;
}

// The instrument's one stereo audio output, if it has exactly one.
std::optional<NodeId> audioOutOf(const Graph& instrument) {
  const auto found =
      boundaries(instrument, BoundaryDirection::Output, PortType::audio(2));
  if (found.size() != 1) return std::nullopt;
  return found[0];
}

PortId portOf(const Graph& graph, NodeId boundary) {
  return static_cast<const BoundaryNode&>(graph.node(boundary)).port();
}

// The supernode around one soundfont node, which `load` fills, built with
// control inputs on its face (InstrumentControls.h), and its level stage at
// `gain`; and in the track a value source at each control's resting value.
template <class Load>
InstrumentPorts soundFontWrapper(Graph& track, const Load& load, float gain) {
  // The wrapper's contents are built first, so a file that fails leaves the
  // track's graph as it was.
  Graph inner;
  const auto midi = inner.addNode<BoundaryNode>(BoundaryDirection::Input,
                                                PortType::event(subtype::Midi), "midi");
  const auto font = inner.addNode<SoundFontNode>(SoundFontNode::Controls::kInputs);
  const auto audio = inner.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                 PortType::audio(2), "audio");
  auto& sound = static_cast<SoundFontNode&>(inner.node(font));
  load(sound);
  const auto midiPort = portOf(inner, midi);
  const auto audioPort = portOf(inner, audio);
  inner.connect(midi, midiPort, font, sound.midiIn());
  PlainEdit edit{inner};
  levelStageWith(edit, font, sound.out(), audio, audioPort, gain);
  const auto face = addControlFace(edit, font);

  const auto wrapper = track.addNode<Supernode>();
  static_cast<Supernode&>(track.node(wrapper)).inner() = std::move(inner);
  PlainEdit outside{track};
  addRestingSources(outside, wrapper, face);
  return InstrumentPorts{wrapper, midiPort, audioPort};
}

} // namespace

InstrumentTemplate soundFontInstrument(std::filesystem::path file,
                                       std::span<const std::uint8_t> bytes,
                                       std::uint16_t bank, std::uint16_t program) {
  return [file = std::move(file), bytes, bank, program](Graph& track) {
    auto font = nodes::SoundFont::parse(bytes);
    const auto gain = soundFontGain(font, {bank, program});
    return soundFontWrapper(
        track,
        [&](SoundFontNode& sound) {
          sound.loadLinked(file, std::move(font));
          sound.setPreset(bank, program);
        },
        gain);
  };
}

InstrumentTemplate soundFontInstrument(std::filesystem::path file, nodes::SoundFont font,
                                       std::uint16_t bank, std::uint16_t program,
                                       float gain) {
  return [file = std::move(file), font = std::move(font), bank, program,
          gain](Graph& track) {
    return soundFontWrapper(
        track,
        [&](SoundFontNode& sound) {
          sound.loadLinked(file, font);
          sound.setPreset(bank, program);
        },
        gain);
  };
}

NodeId makeTrack(Workspace& project, const std::string& name,
                 const InstrumentTemplate& instrument) {
  return insertTrack(project, buildTrack(project, name, instrument));
}

BuiltTrack buildTrack(const Workspace& project, const std::string& name,
                      const InstrumentTemplate& instrument) {
  const auto source = transportOf(project);
  if (!source)
    throw std::invalid_argument("track: the project needs exactly one transport");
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
  buildStrip(inner, ports.node, ports.audioOut, audio, audioPort);
  const auto transportPort = static_cast<BoundaryNode&>(inner.node(transport)).port();
  // The live-notes source comes last, so the ids above are those a track had
  // before it.
  const auto liveInput = static_cast<EventMergeNode&>(inner.node(merge)).appendInput();
  PlainEdit plain{inner};
  liveNotesWith(plain, merge, liveInput);

  long long order = 0;
  for (const auto other : tracks(project))
    if (const auto number = orderOf(project, other)) order = std::max(order, *number);
  return {name,         std::move(inner), ports.node, transportPort, audioPort,
          source->node, source->out,      mix,        order + 1};
}

NodeId insertTrack(Workspace& project, BuiltTrack built) {
  auto& graph = project.graph();
  const auto mix = built.mix;
  // The project changes here, through the workspace's edit calls.
  // A free mix input, or a new one.
  const auto& mixNode = static_cast<const MixNode&>(graph.node(mix));
  std::optional<PortId> free;
  for (std::uint32_t i = 0; i < mixNode.inputCount() && !free; ++i)
    if (graph.connectionsOf(mix, mixNode.in(i)).empty()) free = mixNode.in(i);
  if (!free)
    free = project.addPorts({}, mix, [](Graph& top, NodeId node) {
      auto& grown = static_cast<MixNode&>(top.node(node));
      grown.configure(top, node, grown.inputCount() + 1, grown.channels());
    }).at(0);

  const auto track = project.addNode({}, [&](Graph& top) {
    const auto id = top.addNode<Supernode>();
    static_cast<Supernode&>(top.node(id)).inner() = std::move(built.inner);
    return id;
  });
  project.connect({}, built.transport, built.transportOut, track, built.transportIn);
  project.connect({}, track, built.audioOut, mix, *free);
  joinSolo(project, track);
  project.setAnnotation(track, kRoleKey, kTrackRole);
  project.setAnnotation(track, kNameKey, built.name);
  project.setAnnotation(track, kOrderKey, std::to_string(built.order));
  project.setAnnotation({track}, built.instrument, kNoPort, kRoleKey, kInstrumentRole);
  // An instrument's controls carry the clips' controllers from the start.
  wireDefaultControllers(project, track);
  return track;
}

namespace {

// Adds the clip node `build` makes inside the track, wired from the track's
// transport input to a new input of its merge node, and names it: what
// importClip and addClip share.
NodeId placeClip(Workspace& project, NodeId track,
                 const std::function<NodeId(Graph&)>& build, const std::string& name) {
  auto& inner = supernode(project.graph(), track).inner();
  const auto transports = boundaries(inner, BoundaryDirection::Input,
                                     PortType::event(subtype::Transport));
  const auto merges = midiMergesOf(inner);
  if (transports.size() != 1 || merges.size() != 1)
    throw std::invalid_argument(
        "clip: the track needs exactly one transport input and one MIDI merge");

  const GraphPath path{track};
  const auto clip = project.addNode(path, build);
  const auto& clipNode = static_cast<const ClipNode&>(inner.node(clip));
  const auto input = project.addPorts(path, merges[0], [](Graph& graph, NodeId node) {
    static_cast<EventMergeNode&>(graph.node(node)).appendInput();
  }).at(0);
  const auto& boundary = static_cast<const BoundaryNode&>(inner.node(transports[0]));
  project.connect(path, transports[0], boundary.port(), clip, clipNode.transport());
  project.connect(path, clip, clipNode.midi(), merges[0], input);
  project.setAnnotation(path, clip, kNoPort, kNameKey, name);
  return clip;
}

} // namespace

NodeId importClip(Workspace& project, NodeId track, double start,
                  const nodes::MidiFile& file, const std::string& name) {
  return placeClip(
      project, track, [&](Graph& graph) { return graph.addNode<ClipNode>(start, file); },
      name);
}

NodeId addClip(Workspace& project, NodeId track, double start, double length,
               std::vector<nodes::ClipNode::Entry> entries, double offset,
               const std::string& name) {
  return placeClip(project, track,
                   [&](Graph& graph) {
                     return graph.addNode<ClipNode>(start, length, std::move(entries),
                                                    offset);
                   },
                   name);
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

namespace {

// The track's one MIDI merge and the live-notes source feeding it directly, if
// it has one.
struct LiveNotesPlace {
  std::optional<NodeId> merge;
  std::optional<NodeId> source;
};

LiveNotesPlace liveNotesPlaceOf(const Graph& inner) {
  const auto merges = midiMergesOf(inner);
  if (merges.size() != 1) return {};
  for (const auto& wire : inner.connectionsOf(merges[0])) {
    if (wire.dstNode != merges[0]) continue;
    const auto* source = dynamic_cast<const LiveEventNode*>(&inner.node(wire.srcNode));
    if (source && source->eventSubtype() == subtype::Midi)
      return {merges[0], wire.srcNode};
  }
  return {merges[0], std::nullopt};
}

} // namespace

LiveEventNode* liveNotesOf(Workspace& project, NodeId track) {
  auto& inner = supernode(project.graph(), track).inner();
  const auto place = liveNotesPlaceOf(inner);
  if (!place.source) return nullptr;
  return &static_cast<LiveEventNode&>(inner.node(*place.source));
}

bool ensureLiveNotes(Workspace& project) {
  bool changed = false;
  for (const auto track : tracks(project)) {
    const auto place = liveNotesPlaceOf(supernode(project.graph(), track).inner());
    // A track without exactly one MIDI merge has nothing to merge its keys
    // with; it is left as it is, and an audition on it says so.
    if (!place.merge || place.source) continue;
    const GraphPath path{track};
    const auto grow = [](Graph& graph, NodeId node) {
      static_cast<EventMergeNode&>(graph.node(node)).appendInput();
    };
    const auto input = project.addPorts(path, *place.merge, grow).at(0);
    JournalEdit edit{project, path};
    liveNotesWith(edit, *place.merge, input);
    changed = true;
  }
  return changed;
}

std::optional<SoundFontPlace> soundFontPlaceOf(const Workspace& project, NodeId track) {
  const auto instrument = instrumentOf(project, track);
  if (!instrument) return std::nullopt;
  const auto& inner =
      supernode(supernode(project.graph(), track).inner(), *instrument).inner();
  const auto fonts = nodesOf<SoundFontNode>(inner);
  if (fonts.empty()) return std::nullopt;
  return SoundFontPlace{{track, *instrument}, fonts[0]};
}

const SoundFontNode* soundFontOf(const Workspace& project, NodeId track) {
  const auto place = soundFontPlaceOf(project, track);
  if (!place) return nullptr;
  return &static_cast<const SoundFontNode&>(
      project.graphAt(place->path).node(place->node));
}

SoundFontNode* soundFontOf(Workspace& project, NodeId track) {
  // The same node the const query finds; the project it is in is not const.
  return const_cast<SoundFontNode*>(
      soundFontOf(static_cast<const Workspace&>(project), track));
}

std::optional<LevelPlace> levelPlaceOf(const Workspace& project, NodeId track) {
  const auto place = soundFontPlaceOf(project, track);
  if (!place) return std::nullopt;
  const auto& graph = project.graphAt(place->path);
  const auto out = audioOutOf(graph);
  if (!out) return std::nullopt;
  const auto stage = feeder<GainNode>(graph, *out, portOf(graph, *out));
  if (!stage) return std::nullopt;
  const auto& stageNode = static_cast<const GainNode&>(graph.node(*stage));
  const auto source = feeder<ConstFloatNode>(graph, *stage, stageNode.gain());
  if (feeder<SoundFontNode>(graph, *stage, stageNode.in()) != place->node || !source)
    return std::nullopt;
  return LevelPlace{place->path, *source};
}

float instrumentGainOf(const Workspace& project, NodeId track) {
  const auto place = levelPlaceOf(project, track);
  if (!place) return 1.0f;
  const auto& graph = project.graphAt(place->path);
  return static_cast<const ConstFloatNode&>(graph.node(place->source)).constant();
}

bool addLevelStage(Workspace& project, NodeId track, float gain) {
  const auto place = soundFontPlaceOf(project, track);
  if (!place) return false;
  const auto& graph = project.graphAt(place->path);
  const auto out = audioOutOf(graph);
  if (!out) return false;
  const auto outPort = portOf(graph, *out);
  if (feeder<SoundFontNode>(graph, *out, outPort) != place->node) return false;
  const auto fontOut = static_cast<const SoundFontNode&>(graph.node(place->node)).out();
  project.disconnect(place->path, *out, outPort);
  JournalEdit edit{project, place->path};
  levelStageWith(edit, place->node, fontOut, *out, outPort, gain);
  return true;
}

std::optional<NodeId> mainOutputOf(const Workspace& project) {
  return onlyOne<MainOutputNode>(project.graph());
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
