#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "Bounce.h"
#include "InstrumentLevel.h"
#include "Project.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/SoundFont.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The mixer strip on every track and its commands, driven by command text as
// the prompt drives it (docs/daw.md, "The mixer"), and the level stage in
// every soundfont instrument before it. Every soundfont and MIDI file is built
// here; the repository ships none.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-mixer-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  std::string write(const std::string& name, std::span<const std::uint8_t> bytes) const {
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return quoted(name);
  }
  std::string write(const std::string& name, const std::string& text) const {
    return write(name, std::span(reinterpret_cast<const std::uint8_t*>(text.data()),
                                 text.size()));
  }
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
  }
  std::vector<std::uint8_t> read(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

std::vector<std::int16_t> sine(double cyclesPerPoint, std::size_t points) {
  std::vector<std::int16_t> result(points);
  for (std::size_t i = 0; i < points; ++i)
    result[i] = static_cast<std::int16_t>(
        std::lround(12000 * std::sin(2 * 3.14159265358979 * cyclesPerPoint * i)));
  return result;
}

// A looping sine under a short release, on two presets: 0:0 and 0:33. The
// same font the session tests and the fixture below were made with.
sf2test::Bytes toneFont() {
  sf2test::File file;
  sf2test::Sample tone{"tone", sine(0.01, 4410), 44100, 57};
  tone.loop = sf2test::Loop{100, 4100};
  file.samples = {tone};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{set(gen::kReleaseVolEnv, -1200), set(gen::kSampleModes, 1),
                               set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"piano", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  file.presets.push_back({"bass", 33, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// 480 ticks to a beat: one note per beat for `beats` beats.
sf2test::Bytes notes(int beats, int key = 60) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, 100));
    events.push_back(miditest::noteOff(480 * beat + 240, key));
  }
  return miditest::midiFile(events, 480 * beats);
}

// A project saved by daw_cli before tracks had strips: tempo 128, Bass on the
// tone font's preset 0:33 playing four beats of key 60 from bar 1, and Keys on
// preset 0:0 playing three beats of key 67 from beat 2, named hook.
constexpr char kSavedBeforeStrips[] =
    "MODULAR_GRAPH 3\n"
    "NEXT 11\n"
    "NODES 5\n"
    "NODE 2 \"modular.timer/1\"\n"
    "SETTINGS \"128\"\n"
    "CONTENT \"\"\n"
    "INPUTS 0\n"
    "OUTPUTS 1\n"
    "PORT 1 2 5 0 \"transport\"\n"
    "NODE 5 \"modular.mix/1\"\n"
    "SETTINGS \"2\"\n"
    "CONTENT \"\"\n"
    "INPUTS 2\n"
    "PORT 3 0 0 2 \"in0\"\n"
    "PORT 9 0 0 2 \"in1\"\n"
    "OUTPUTS 1\n"
    "PORT 4 0 0 2 \"out\"\n"
    "NODE 7 \"modular.main-output/1\"\n"
    "SETTINGS \"\"\n"
    "CONTENT \"\"\n"
    "INPUTS 1\n"
    "PORT 6 0 0 2 \"in\"\n"
    "OUTPUTS 0\n"
    "SUPERNODE 8\n"
    "NEXT 12\n"
    "NODES 5\n"
    "BOUNDARY 2 input\n"
    "PORT 1 2 5 0 \"transport\"\n"
    "NODE 4 \"modular.event-merge/1\"\n"
    "SETTINGS \"2\"\n"
    "CONTENT \"\"\n"
    "INPUTS 1\n"
    "PORT 11 2 2 0 \"in\"\n"
    "OUTPUTS 1\n"
    "PORT 3 2 2 0 \"out\"\n"
    "SUPERNODE 5\n"
    "NEXT 8\n"
    "NODES 3\n"
    "BOUNDARY 2 input\n"
    "PORT 1 2 2 0 \"midi\"\n"
    "NODE 5 \"modular.soundfont-link/1\"\n"
    "SETTINGS \"linked \\\"tone.sf2\\\" 0 33 256\"\n"
    "CONTENT \"\"\n"
    "INPUTS 1\n"
    "PORT 3 2 2 0 \"midi\"\n"
    "OUTPUTS 1\n"
    "PORT 4 0 0 2 \"out\"\n"
    "BOUNDARY 7 output\n"
    "PORT 6 0 0 2 \"audio\"\n"
    "WIRES 2\n"
    "WIRE 2 1 5 3\n"
    "WIRE 5 4 7 6\n"
    "END_SUPERNODE\n"
    "BOUNDARY 7 output\n"
    "PORT 6 0 0 2 \"audio\"\n"
    "NODE 10 \"modular.clip/1\"\n"
    "SETTINGS \"\"\n"
    "CONTENT \"30203420380a3020313434203630203130300a302e352031323820363020300a31"
    "20313434203630203130300a312e352031323820363020300a3220313434203630203130300a"
    "322e352031323820363020300a3320313434203630203130300a332e35203132382036302030"
    "0a\"\n"
    "INPUTS 1\n"
    "PORT 8 2 5 0 \"transport\"\n"
    "OUTPUTS 1\n"
    "PORT 9 2 2 0 \"midi\"\n"
    "WIRES 4\n"
    "WIRE 4 3 5 1\n"
    "WIRE 5 6 7 6\n"
    "WIRE 2 1 10 8\n"
    "WIRE 10 9 4 11\n"
    "END_SUPERNODE\n"
    "SUPERNODE 10\n"
    "NEXT 12\n"
    "NODES 5\n"
    "BOUNDARY 2 input\n"
    "PORT 1 2 5 0 \"transport\"\n"
    "NODE 4 \"modular.event-merge/1\"\n"
    "SETTINGS \"2\"\n"
    "CONTENT \"\"\n"
    "INPUTS 1\n"
    "PORT 11 2 2 0 \"in\"\n"
    "OUTPUTS 1\n"
    "PORT 3 2 2 0 \"out\"\n"
    "SUPERNODE 5\n"
    "NEXT 8\n"
    "NODES 3\n"
    "BOUNDARY 2 input\n"
    "PORT 1 2 2 0 \"midi\"\n"
    "NODE 5 \"modular.soundfont-link/1\"\n"
    "SETTINGS \"linked \\\"tone.sf2\\\" 0 0 256\"\n"
    "CONTENT \"\"\n"
    "INPUTS 1\n"
    "PORT 3 2 2 0 \"midi\"\n"
    "OUTPUTS 1\n"
    "PORT 4 0 0 2 \"out\"\n"
    "BOUNDARY 7 output\n"
    "PORT 6 0 0 2 \"audio\"\n"
    "WIRES 2\n"
    "WIRE 2 1 5 3\n"
    "WIRE 5 4 7 6\n"
    "END_SUPERNODE\n"
    "BOUNDARY 7 output\n"
    "PORT 6 0 0 2 \"audio\"\n"
    "NODE 10 \"modular.clip/1\"\n"
    "SETTINGS \"\"\n"
    "CONTENT \"34203320360a3020313434203637203130300a302e352031323820363720300a31"
    "20313434203637203130300a312e352031323820363720300a3220313434203637203130300a"
    "322e352031323820363720300a\"\n"
    "INPUTS 1\n"
    "PORT 8 2 5 0 \"transport\"\n"
    "OUTPUTS 1\n"
    "PORT 9 2 2 0 \"midi\"\n"
    "WIRES 4\n"
    "WIRE 4 3 5 1\n"
    "WIRE 5 6 7 6\n"
    "WIRE 2 1 10 8\n"
    "WIRE 10 9 4 11\n"
    "END_SUPERNODE\n"
    "WIRES 5\n"
    "WIRE 5 4 7 6\n"
    "WIRE 2 1 8 1\n"
    "WIRE 8 6 5 3\n"
    "WIRE 2 1 10 1\n"
    "WIRE 10 6 5 9\n"
    "ANNOTATIONS 10\n"
    "ANNOTATION 0 8 0 \"daw.name\" \"Bass\"\n"
    "ANNOTATION 0 8 0 \"daw.order\" \"1\"\n"
    "ANNOTATION 0 8 0 \"daw.role\" \"track\"\n"
    "ANNOTATION 1 8 5 0 \"daw.role\" \"instrument\"\n"
    "ANNOTATION 1 8 10 0 \"daw.name\" \"riff\"\n"
    "ANNOTATION 0 10 0 \"daw.name\" \"Keys\"\n"
    "ANNOTATION 0 10 0 \"daw.order\" \"2\"\n"
    "ANNOTATION 0 10 0 \"daw.role\" \"track\"\n"
    "ANNOTATION 1 10 5 0 \"daw.role\" \"instrument\"\n"
    "ANNOTATION 1 10 10 0 \"daw.name\" \"hook\"\n"
    "END\n";

// --- graph inspection ------------------------------------------------------

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

// The one wire into the input, or none.
std::optional<Connection> into(const Graph& graph, NodeId node, PortId port) {
  const auto wires = graph.connectionsOf(node, port);
  for (const auto& wire : wires)
    if (wire.dstNode == node && wire.dstPort == port) return wire;
  return std::nullopt;
}

template <class T>
const T& as(const Graph& graph, NodeId node) {
  const auto* found = dynamic_cast<const T*>(&graph.node(node));
  REQUIRE(found);
  return *found;
}

const Supernode& trackAt(const Session& session, NodeId track) {
  return as<Supernode>(session.workspace().graph(), track);
}

// Nodes, ports and wires at every depth; no settings. Equal text means the
// graph's shape did not change.
void describe(const Graph& graph, std::ostream& out) {
  out << "next " << graph.nextIdentity() << '\n';
  for (const auto id : graph.nodeIds()) {
    const auto& node = graph.node(id);
    out << "node " << id << ' ' << typeid(node).name();
    for (const auto& port : node.inputs()) out << " in" << port.id;
    for (const auto& port : node.outputs()) out << " out" << port.id;
    out << '\n';
    if (const auto* supernode = dynamic_cast<const Supernode*>(&node))
      describe(supernode->inner(), out);
  }
  for (const auto& c : graph.connections())
    out << "wire " << c.srcNode << ':' << c.srcPort << ' ' << c.dstNode << ':'
        << c.dstPort << '\n';
}

std::string shapeOf(const Session& session) {
  std::ostringstream out;
  describe(session.workspace().graph(), out);
  return out.str();
}

// --- sessions ----------------------------------------------------------------

std::string runOk(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
  return reply;
}

// Two tracks on the tone font: Bass plays a riff from bar 1, Keys a hook from
// bar 2.
struct Song {
  Folder folder;
  Session session;
  std::string font = folder.write("tone.sf2", toneFont());
  Song() {
    run("tempo 128");
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("riff.mid", notes(4)));
    run("clip import Keys " + folder.write("hook.mid", notes(3, 67)) + " 2 hook");
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  std::vector<std::uint8_t> bounce(const std::string& name = "song.wav") {
    run("bounce " + folder.quoted(name));
    return folder.read(name);
  }
};

// The song's rendering, as bounce makes it, by channel.
struct Rendered {
  std::vector<float> left, right;
};
Rendered rendered(Session& session) {
  const auto rendering = daw::renderSong(session.workspace());
  Rendered result;
  for (std::size_t i = 0; i < rendering.frames; ++i) {
    result.left.push_back(rendering.interleaved[2 * i]);
    result.right.push_back(rendering.interleaved[2 * i + 1]);
  }
  return result;
}

bool allZero(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(),
                     [](float sample) { return sample == 0.0f; });
}

bool anyNonZero(const std::vector<float>& samples) { return !allZero(samples); }

// Whether two renderings of one song sound the same. A bounce ends at the end
// of the last clip, muted or not, plus a ring-out cut below -80 dBFS, so one
// may run on past the other: there it holds no more than that.
bool sameSound(const std::vector<float>& a, const std::vector<float>& b) {
  const auto common = std::min(a.size(), b.size());
  if (!std::equal(a.begin(), a.begin() + common, b.begin())) return false;
  const auto& longer = a.size() > b.size() ? a : b;
  return std::all_of(longer.begin() + common, longer.end(),
                     [](float sample) { return std::abs(sample) < 1e-4f; });
}

// The song with only one of its tracks, the other removed.
Rendered alone(const std::string& keep) {
  Song song;
  song.run(std::string("track remove ") + (keep == "Bass" ? "Keys" : "Bass"));
  return rendered(song.session);
}

// --- the instrument's level stage, as the tests below find it ---------------------

// One zone of a level font: its sample's points, and its generators before its
// sampleID, a key or velocity range first.
struct LevelZone {
  std::vector<std::int16_t> points;
  std::vector<sf2test::Generator> generators;
};

// A font whose preset 0:0 plays the zones, each on a sample of its own.
SoundFont levelFont(const std::vector<LevelZone>& zones) {
  sf2test::File file;
  sf2test::Instrument instrument{"level", {}};
  for (std::size_t i = 0; i < zones.size(); ++i) {
    file.samples.push_back(sf2test::Sample{"zone" + std::to_string(i), zones[i].points});
    auto generators = zones[i].generators;
    generators.push_back(set(gen::kSampleId, static_cast<int>(i)));
    instrument.zones.push_back({generators, {}});
  }
  file.instruments.push_back(instrument);
  file.presets.push_back({"level", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return SoundFont::parse(sf2test::build(file));
}

double levelOf(const std::vector<LevelZone>& zones) {
  return daw::soundFontLevel(levelFont(zones), {0, 0});
}

// 400 points, every one at `value`.
std::vector<std::int16_t> steady(std::int16_t value) {
  return std::vector<std::int16_t>(400, value);
}

// One zone looping a steady sample of `value`, full left.
sf2test::Bytes steadyFont(std::int16_t value) {
  sf2test::File file;
  sf2test::Sample sample{"steady", steady(value)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"steady", {{{set(gen::kPan, -500), set(gen::kSampleModes, 1),
                    set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// The gain of a level in decibels, as a value source holds it.
float gainAt(double decibels) {
  return static_cast<float>(std::pow(10.0, decibels / 20.0));
}

// The graph of the track's one instrument.
Graph& instrumentGraph(Session& session, NodeId track) {
  auto& inner = static_cast<Supernode&>(session.workspace().graph().node(track)).inner();
  const auto instruments = nodesOf<Supernode>(inner);
  REQUIRE(instruments.size() == 1);
  return static_cast<Supernode&>(inner.node(instruments[0])).inner();
}

// The value source of the level stage in the track's instrument: on the gain
// input of the gain node the soundfont node feeds, which feeds the audio
// output. Null for an instrument whose soundfont node feeds its audio output
// directly, as one made before level stages does.
ConstFloatNode* levelSource(Session& session, NodeId track) {
  auto& graph = instrumentGraph(session, track);
  const auto fonts = nodesOf<SoundFontNode>(graph);
  REQUIRE(fonts.size() == 1);
  const auto& font = as<SoundFontNode>(graph, fonts[0]);
  const auto wires = graph.connectionsOf(fonts[0], font.out());
  REQUIRE(wires.size() == 1);
  const auto next = wires[0].dstNode;
  if (const auto* out = dynamic_cast<const BoundaryNode*>(&graph.node(next))) {
    CHECK(out->direction() == BoundaryDirection::Output);
    CHECK(graph.nodeCount() == 3);
    return nullptr;
  }
  const auto& gain = as<GainNode>(graph, next);
  CHECK(wires[0].dstPort == gain.in());
  const auto out = graph.connectionsOf(next, gain.out());
  REQUIRE(out.size() == 1);
  CHECK(as<BoundaryNode>(graph, out[0].dstNode).direction() == BoundaryDirection::Output);
  const auto source = into(graph, next, gain.gain());
  REQUIRE(source);
  // With control inputs, an input boundary for each of the seven
  // (test_daw_instrument_controls.cpp).
  CHECK(graph.nodeCount() == (font.hasControlInputs() ? 12u : 5u));
  return &static_cast<ConstFloatNode&>(graph.node(source->srcNode));
}

std::optional<float> levelStage(Session& session, NodeId track) {
  const auto* source = levelSource(session, track);
  if (!source) return std::nullopt;
  return source->constant();
}

NodeId trackNamed(const Session& session, const std::string& name) {
  for (const auto& track : session.view().tracks)
    if (track.name == name) return track.id;
  FAIL("no track named " << name);
  return kNoNode;
}

// The tone font's presets: a centred sine of 12000 at no attenuation, -15.9
// dBFS at velocity 127, so 9.9 dB. The steady font of 8000, full left, is
// -16.4 dBFS there, so 10.4 dB.
constexpr double kToneLevel = 9.9;
constexpr double kSteadyLevel = 10.4;

} // namespace

// --- the strip's shape ---------------------------------------------------------

TEST_CASE("a new track holds a strip between its instrument and its audio output, each "
          "control fed down a value wire from a value source") {
  Song song;
  const auto& graph = song.session.workspace().graph();
  // The tracks, not the transport supernode beside them.
  std::vector<NodeId> tracks;
  for (const auto& track : song.session.view().tracks) tracks.push_back(track.id);
  REQUIRE(tracks.size() == 2);
  for (const auto track : tracks) {
    CAPTURE(track);
    const auto& inner = trackAt(song.session, track).inner();
    // audio out <- meter <- gate gain <- pan <- volume gain <- instrument
    const auto outs = nodesOf<BoundaryNode>(inner);
    NodeId audioOut = kNoNode;
    for (const auto id : outs) {
      const auto& boundary = as<BoundaryNode>(inner, id);
      if (boundary.direction() == BoundaryDirection::Output &&
          boundary.exposed().type == PortType::audio(2))
        audioOut = id;
    }
    REQUIRE(audioOut != kNoNode);
    const auto toOut = into(inner, audioOut, as<BoundaryNode>(inner, audioOut).port());
    REQUIRE(toOut);
    const auto& meter = as<LevelMeterNode>(inner, toOut->srcNode);
    const auto toMeter = into(inner, toOut->srcNode, meter.in());
    REQUIRE(toMeter);
    const auto& gate = as<GainNode>(inner, toMeter->srcNode);
    const auto toGateGain = into(inner, toMeter->srcNode, gate.gain());
    REQUIRE(toGateGain);
    const auto& sounds = as<MuteSoloGateNode>(inner, toGateGain->srcNode);
    const auto toPan = into(inner, toMeter->srcNode, gate.in());
    REQUIRE(toPan);
    const auto& pan = as<PanNode>(inner, toPan->srcNode);
    const auto toVolume = into(inner, toPan->srcNode, pan.in());
    REQUIRE(toVolume);
    const auto& volume = as<GainNode>(inner, toVolume->srcNode);
    const auto fromInstrument = into(inner, toVolume->srcNode, volume.in());
    REQUIRE(fromInstrument);
    CHECK(dynamic_cast<const Supernode*>(&inner.node(fromInstrument->srcNode)));

    // Each control's value source.
    const auto source = [&](NodeId node, PortId port) {
      const auto wire = into(inner, node, port);
      REQUIRE(wire);
      return as<ConstFloatNode>(inner, wire->srcNode).constant();
    };
    CHECK(source(toVolume->srcNode, volume.gain()) == 1.0f);
    CHECK(source(toPan->srcNode, pan.pan()) == 0.0f);
    CHECK(source(toGateGain->srcNode, sounds.mute()) == 0.0f);
    CHECK(source(toGateGain->srcNode, sounds.solo()) == 0.0f);
    // The any-solo input comes in from outside the track.
    const auto anySolo = into(inner, toGateGain->srcNode, sounds.anySolo());
    REQUIRE(anySolo);
    CHECK(as<BoundaryNode>(inner, anySolo->srcNode).direction() ==
          BoundaryDirection::Input);
  }

  // At the top level, one any-set node: each track's solo flag in, and its
  // value back into every track.
  const auto solos = nodesOf<AnySetNode>(graph);
  REQUIRE(solos.size() == 1);
  const auto& solo = as<AnySetNode>(graph, solos[0]);
  CHECK(solo.inputCount() == 2);
  for (std::uint32_t i = 0; i < 2; ++i) {
    const auto wire = into(graph, solos[0], solo.in(i));
    REQUIRE(wire);
    CHECK(wire->srcNode == tracks[i]);
  }
  for (const auto track : tracks) {
    bool fed = false;
    for (const auto& wire : graph.connectionsOf(solos[0], solo.out()))
      fed = fed || wire.dstNode == track;
    CHECK(fed);
  }
  CHECK(song.run("problems") == "no problems\n");
}

TEST_CASE("adding and removing tracks keeps the solo node's inputs in step, and the last "
          "track takes it away") {
  Song song;
  const auto& graph = song.session.workspace().graph();
  const auto soloId = nodesOf<AnySetNode>(graph).at(0);
  const auto& solo = as<AnySetNode>(graph, soloId);
  song.run("track add Pad " + song.font);
  CHECK(solo.inputCount() == 3);
  song.run("track remove Keys");
  CHECK(solo.inputCount() == 2);
  for (std::uint32_t i = 0; i < solo.inputCount(); ++i)
    CHECK(into(graph, soloId, solo.in(i)));
  // Solo on Pad, which has no clip, silences Bass through the inputs left.
  song.run("track solo Pad");
  CHECK(allZero(rendered(song.session).left));
  song.run("track remove Pad");
  song.run("track remove Bass");
  CHECK(nodesOf<AnySetNode>(graph).empty());
  CHECK(graph.nodeCount() == 3);
  CHECK(graph.connections().size() == 1);
}

// --- the commands and the mixer view -----------------------------------------

TEST_CASE("mixer prints every strip, and the four commands set what it prints") {
  Song song;
  const auto view = song.session.view();
  const auto bass = "#" + std::to_string(view.tracks[0].id);
  const auto keys = "#" + std::to_string(view.tracks[1].id);
  CHECK(song.run("mixer") ==
        "1. " + bass + " Bass: volume 0 dB, pan 0, mute off, solo off\n"
        "2. " + keys + " Keys: volume 0 dB, pan 0, mute off, solo off\n");
  CHECK(song.run("track volume Keys -6") == "Keys volume -6 dB\n");
  CHECK(song.run("track pan Keys -0.5") == "Keys pan -0.5\n");
  CHECK(song.run("track mute Bass") == "Bass mute on\n");
  CHECK(song.run("track solo " + keys + " on") == "Keys solo on\n");
  CHECK(song.run("mixer") ==
        "1. " + bass + " Bass: volume 0 dB, pan 0, mute on, solo off\n"
        "2. " + keys + " Keys: volume -6 dB, pan -0.5, mute off, solo on\n");
  CHECK(song.run("track mute Bass off") == "Bass mute off\n");
  CHECK(song.run("track solo 2 off") == "Keys solo off\n");
  CHECK(song.run("track volume Keys -inf") == "Keys volume -inf dB\n");
  CHECK(song.run("track volume Keys 6") == "Keys volume 6 dB\n");
  CHECK(song.run("track pan Keys 1") == "Keys pan 1\n");

  const auto data = song.session.view();
  CHECK(data.tracks[1].volume == doctest::Approx(6.0).epsilon(1e-6));
  CHECK(data.tracks[1].pan == 1.0);
  CHECK_FALSE(data.tracks[1].mute);
  CHECK_FALSE(data.tracks[1].solo);
  CHECK(data.tracks[0].volume == 0.0);

  Session empty;
  CHECK(empty.run("mixer") == "no tracks\n");
}

TEST_CASE("the view data carries the four values per track, and view prints them") {
  Song song;
  song.run("track volume Bass -inf");
  song.run("track pan Bass -0.25");
  song.run("track mute Keys");
  song.run("track solo Keys");
  const auto view = song.session.view();
  CHECK(view.tracks[0].volume == -std::numeric_limits<double>::infinity());
  CHECK(view.tracks[0].pan == -0.25);
  CHECK(view.tracks[1].mute);
  CHECK(view.tracks[1].solo);
  const auto text = song.run("view");
  CHECK(text.find("name \"Bass\" instrument \"soundfont tone.sf2, preset 0:33\" volume "
                  "-inf pan -0.25 mute off solo off\n") != std::string::npos);
  CHECK(text.find("name \"Keys\" instrument \"soundfont tone.sf2, preset 0:0\" volume 0 "
                  "pan 0 mute on solo on\n") != std::string::npos);
}

TEST_CASE("a mixer command refused changes nothing") {
  Song song;
  const auto before = shapeOf(song.session);
  const auto mixer = song.run("mixer");
  for (const auto& command : std::vector<std::string>{
           "track volume Keys 6.5", "track volume Keys loud", "track volume Keys nan",
           "track volume Keys inf", "track volume Keys", "track volume Drums -3",
           "track pan Keys 1.5", "track pan Keys -2", "track pan Keys left",
           "track mute Keys maybe", "track solo Keys on off", "mixer all"}) {
    CAPTURE(command);
    CHECK(song.session.run(command).rfind("error: ", 0) == 0);
    CHECK(shapeOf(song.session) == before);
    CHECK(song.run("mixer") == mixer);
  }
}

TEST_CASE("track volume and track pan take each end of their range, an exponent form "
          "and extra digits, and refuse the rest in their own words") {
  Song song;
  for (const auto& [command, said] : std::vector<std::pair<std::string, std::string>>{
           {"track volume Keys 6", "Keys volume 6 dB\n"},
           {"track volume Keys -inf", "Keys volume -inf dB\n"},
           {"track volume Keys -1e1", "Keys volume -10 dB\n"},
           {"track volume Keys 6.0000000000000000001", "Keys volume 6 dB\n"},
           {"track pan Keys -1", "Keys pan -1\n"},
           {"track pan Keys 1", "Keys pan 1\n"},
           {"track pan Keys -5e-1", "Keys pan -0.5\n"},
           {"track pan Keys -1.0000000000000000001", "Keys pan -1\n"},
       }) {
    CAPTURE(command);
    CHECK(song.run(command) == said);
  }

  const auto before = shapeOf(song.session);
  const auto mixer = song.run("mixer");
  const std::string volume = "error: volume: must be decibels up to 6, or -inf: ";
  const std::string pan = "error: pan: must be from -1, full left, to 1, full right: ";
  for (const auto& [command, said] : std::vector<std::pair<std::string, std::string>>{
           {"track volume Keys 6.001", volume + "6.001\n"},
           {"track volume Keys +1", volume + "+1\n"},
           {"track volume Keys -INF", volume + "-INF\n"},
           {"track volume Keys 1e400", volume + "1e400\n"},
           {"track volume Keys -6dB", volume + "-6dB\n"},
           {"track volume Keys .5", volume + ".5\n"},
           {"track volume Keys -", volume + "-\n"},
           {"track pan Keys 1.001", pan + "1.001\n"},
           {"track pan Keys -1.001", pan + "-1.001\n"},
           {"track pan Keys -inf", pan + "-inf\n"},
           {"track pan Keys 1e400", pan + "1e400\n"},
           {"track pan Keys 0.5x", pan + "0.5x\n"},
       }) {
    CAPTURE(command);
    CHECK(song.session.run(command) == said);
    CHECK(shapeOf(song.session) == before);
    CHECK(song.run("mixer") == mixer);
  }
}

// --- what is heard -------------------------------------------------------------

TEST_CASE("-6 dB halves the samples") {
  Song song;
  const auto full = rendered(song.session);
  song.run("track volume Bass -6");
  song.run("track volume Keys -6");
  const auto half = rendered(song.session);
  // The quieter ring-out is cut sooner, at -80 dBFS.
  REQUIRE(half.left.size() <= full.left.size());
  REQUIRE(anyNonZero(full.left));
  const float factor = std::pow(10.0f, -6.0f / 20.0f); // 0.501
  for (std::size_t i = 0; i < half.left.size(); ++i) {
    CHECK(half.left[i] == doctest::Approx(full.left[i] * factor).epsilon(1e-5));
    CHECK(half.right[i] == doctest::Approx(full.right[i] * factor).epsilon(1e-5));
  }
}

TEST_CASE("pan to one side silences the other channel and leaves the near one as it "
          "was") {
  Song song;
  song.run("track remove Keys");
  const auto centre = rendered(song.session);
  REQUIRE(anyNonZero(centre.left));
  REQUIRE(anyNonZero(centre.right));
  song.run("track pan Bass -1");
  const auto left = rendered(song.session);
  CHECK(left.left == centre.left);
  CHECK(allZero(left.right));
  song.run("track pan Bass 1");
  const auto right = rendered(song.session);
  CHECK(allZero(right.left));
  CHECK(right.right == centre.right);
  song.run("track pan Bass -0.5");
  const auto half = rendered(song.session);
  for (std::size_t i = 0; i < centre.right.size(); ++i)
    CHECK(half.right[i] == doctest::Approx(centre.right[i] * 0.5f).epsilon(1e-6));
}

TEST_CASE("mute silences a track and solo silences the others, leaving their mute "
          "settings alone") {
  Song song;
  const auto both = rendered(song.session);
  const auto bass = alone("Bass");
  const auto keys = alone("Keys");
  song.run("track mute Keys");
  CHECK(sameSound(rendered(song.session).left, bass.left));
  song.run("track mute Keys off");
  CHECK(rendered(song.session).left == both.left);

  song.run("track solo Keys");
  CHECK(sameSound(rendered(song.session).left, keys.left));
  CHECK(song.run("mixer").find("Bass: volume 0 dB, pan 0, mute off, solo off") !=
        std::string::npos);
  song.run("track mute Bass");
  song.run("track solo Bass");
  // Bass is soloed but muted: only Keys sounds, and Bass keeps its mute.
  CHECK(sameSound(rendered(song.session).left, keys.left));
  song.run("track solo Keys off");
  CHECK(allZero(rendered(song.session).left));
  song.run("track solo Bass off");
  CHECK(sameSound(rendered(song.session).left, keys.left));
  CHECK(song.run("mixer").find("Bass: volume 0 dB, pan 0, mute on, solo off") !=
        std::string::npos);
  song.run("track mute Bass off");
  CHECK(rendered(song.session).left == both.left);
}

TEST_CASE("the bounce uses the mix, and the mix survives save and reopen") {
  Song song;
  const auto plain = song.bounce("plain.wav");
  song.run("track volume Bass -3");
  song.run("track pan Keys 0.25");
  song.run("track solo Keys");
  song.run("track mute Bass");
  const auto mixed = song.bounce("mixed.wav");
  CHECK(mixed != plain);
  const auto mixer = song.run("mixer");
  const auto view = song.run("view");
  song.run("save " + song.folder.quoted("song.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("song.modular"));
  CHECK(runOk(reopened, "mixer") == mixer);
  CHECK(runOk(reopened, "view") == view);
  runOk(reopened, "bounce " + song.folder.quoted("again.wav"));
  CHECK(song.folder.read("again.wav") == mixed);
}

TEST_CASE("stripping every annotation still leaves the bounce identical, mix included") {
  Song song;
  song.run("track volume Bass -3");
  song.run("track pan Keys -0.75");
  song.run("track solo Bass");
  const auto annotated = song.bounce("annotated.wav");
  auto& workspace = song.session.workspace();
  std::vector<std::pair<GraphPath, NodeId>> nodes;
  const auto walk = [&](auto& self, const Graph& graph, GraphPath path) -> void {
    for (const auto id : graph.nodeIds()) {
      nodes.push_back({path, id});
      if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
        auto inner = path;
        inner.push_back(id);
        self(self, supernode->inner(), inner);
      }
    }
  };
  walk(walk, workspace.graph(), {});
  for (const auto& [path, node] : nodes)
    for (const auto& entry : workspace.annotations(path, node))
      workspace.removeAnnotation(path, node, entry.port, entry.key);
  CHECK(song.run("tracks").rfind("no tracks\n", 0) == 0);
  CHECK(song.bounce("stripped.wav") == annotated);
}

// --- undo, gestures and the value pathway -------------------------------------

TEST_CASE("each mixer command is one step: undo gives back the view, the saved bytes and "
          "the bounce") {
  Song song;
  for (const auto& command :
       std::vector<std::string>{"track volume Bass -12", "track pan Keys 0.5",
                                "track mute Keys", "track solo Bass"}) {
    CAPTURE(command);
    const auto view = song.run("view");
    song.run("save " + song.folder.quoted("before.modular"));
    const auto file = song.folder.read("before.modular");
    const auto sound = song.bounce("before.wav");
    song.run(command);
    CHECK(song.run("view") != view);
    CHECK(song.run("undo") == "undid " + command + '\n');
    CHECK(song.run("view") == view);
    song.run("save " + song.folder.quoted("after.modular"));
    CHECK(song.folder.read("after.modular") == file);
    CHECK(song.bounce("after.wav") == sound);
    song.run("redo");
  }
}

TEST_CASE("a value change sets its value source and changes no node, wire or port") {
  Song song;
  const auto shape = shapeOf(song.session);
  song.run("track volume Bass -6");
  song.run("track pan Bass 0.5");
  song.run("track mute Bass");
  song.run("track solo Bass");
  CHECK(shapeOf(song.session) == shape);
  // A value it already has is no step of undo.
  song.run("track volume Bass -6");
  CHECK(song.run("undo") == "undid track solo Bass\n");
}

TEST_CASE("a run of volume commands with one merge key is one undo") {
  Song song;
  song.run("track pan Keys 0.5");
  CHECK(song.run("gesture fader-1 track volume Keys -1") == "Keys volume -1 dB\n");
  song.run("gesture fader-1 track volume Keys -2");
  song.run("gesture fader-1 track volume Keys -3.5");
  CHECK(song.session.view().tracks[1].volume == doctest::Approx(-3.5).epsilon(1e-5));
  CHECK(song.run("undo") == "undid track volume Keys -3.5\n");
  CHECK(song.session.view().tracks[1].volume == 0.0);
  CHECK(song.run("undo") == "undid track pan Keys 0.5\n");
  CHECK(song.run("redo") == "redid track pan Keys 0.5\n");
  CHECK(song.run("redo") == "redid track volume Keys -3.5\n");
  CHECK(song.session.view().tracks[1].volume == doctest::Approx(-3.5).epsilon(1e-5));

  // Another key starts another step.
  song.run("gesture fader-2 track volume Keys -4");
  song.run("gesture fader-3 track volume Keys -5");
  CHECK(song.run("undo") == "undid track volume Keys -5\n");
  CHECK(song.session.view().tracks[1].volume == doctest::Approx(-4).epsilon(1e-5));

  for (const auto& refused : std::vector<std::string>{
           "gesture", "gesture k", "gesture k undo", "gesture k gesture j mixer",
           "gesture k save", "gesture \"a b\" mixer"}) {
    CAPTURE(refused);
    CHECK(song.session.run(refused).rfind("error: ", 0) == 0);
  }
}

// --- projects made before strips ----------------------------------------------

TEST_CASE("a project saved before strips opens with no strip, plays as it did, shows the "
          "defaults and gains its strips at its first mixer command") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  const auto file = folder.write("old.modular", std::string(kSavedBeforeStrips));
  Session old;
  CHECK(runOk(old, "open " + file).find("violation") == std::string::npos);
  CHECK(nodesOf<AnySetNode>(old.workspace().graph()).empty());
  // As opened: Save writes today's format version, so this, not the old file,
  // is what an undone mixer command must save again.
  runOk(old, "save " + folder.quoted("opened.modular"));
  const auto opened = folder.read("opened.modular");
  const auto view = old.view();
  REQUIRE(view.tracks.size() == 2);
  CHECK(view.tracks[1].volume == 0.0);
  CHECK(view.tracks[1].pan == 0.0);
  CHECK_FALSE(view.tracks[1].mute);
  CHECK_FALSE(view.tracks[1].solo);
  CHECK(runOk(old, "mixer").find("Keys: volume 0 dB, pan 0, mute off, solo off\n") !=
        std::string::npos);
  CHECK(runOk(old, "problems") == "no problems\n");
  runOk(old, "bounce " + folder.quoted("before.wav"));
  const auto before = folder.read("before.wav");
  REQUIRE(before.size() > 44);

  // The same song made today, with its strips at their defaults and its level
  // stages at a gain of 1, bounces the same bytes.
  {
    Session today;
    const auto font = folder.quoted("tone.sf2");
    runOk(today, "tempo 128");
    runOk(today, "track add Bass " + font + " 33");
    runOk(today, "track add Keys " + font);
    runOk(today, "clip import Bass " + folder.write("riff.mid", notes(4)));
    runOk(today,
          "clip import Keys " + folder.write("hook.mid", notes(3, 67)) + " 2 hook");
    for (const auto& track : today.view().tracks) {
      auto* level = levelSource(today, track.id);
      REQUIRE(level);
      level->setConstant(1.0f);
    }
    runOk(today, "bounce " + folder.quoted("today.wav"));
    CHECK(folder.read("today.wav") == before);
  }

  // The first mixer command gives every track a strip, in the same batch.
  const auto shape = shapeOf(old);
  CHECK(runOk(old, "track volume Keys 0") == "Keys volume 0 dB\n");
  CHECK(nodesOf<AnySetNode>(old.workspace().graph()).size() == 1);
  for (const auto& track : old.view().tracks)
    CHECK(nodesOf<LevelMeterNode>(trackAt(old, track.id).inner()).size() == 1);
  CHECK(runOk(old, "problems") == "no problems\n");
  runOk(old, "bounce " + folder.quoted("strips.wav"));
  CHECK(folder.read("strips.wav") == before);
  runOk(old, "track solo Bass");
  runOk(old, "bounce " + folder.quoted("solo.wav"));
  CHECK(folder.read("solo.wav") != before);

  // Undo takes both back: the strips go with the command that added them.
  CHECK(runOk(old, "undo") == "undid track solo Bass\n");
  CHECK(runOk(old, "undo") == "undid track volume Keys 0\n");
  CHECK(shapeOf(old) == shape);
  runOk(old, "save " + folder.quoted("resaved.modular"));
  const auto resaved = folder.read("resaved.modular");
  CHECK(resaved == opened);
}

// --- while playing --------------------------------------------------------------

namespace {

struct Heard {
  std::vector<float> left, right;
};

class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float> right) override {
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    heard_->right.insert(heard_->right.end(), right.begin(), right.end());
    return {};
  }

private:
  std::shared_ptr<Heard> heard_;
};

// A song played by hand, a block of 500 frames per step.
struct Player {
  std::shared_ptr<Heard> heard = std::make_shared<Heard>();
  Folder folder;
  Session session{Session::Options{
      500,
      [heard = heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  std::string font = folder.write("tone.sf2", toneFont());
  Player() {
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("riff.mid", notes(8)));
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
};

float peak(const std::vector<float>& samples, std::size_t from, std::size_t to) {
  float most = 0.0f;
  for (std::size_t i = from; i < to; ++i) most = std::max(most, std::abs(samples[i]));
  return most;
}

} // namespace

namespace {

// What the play loop sent, by block of 500 frames.
bool sameBlocks(const std::vector<float>& a, const std::vector<float>& b,
                std::size_t fromBlock, std::size_t toBlock, float factor = 1.0f) {
  REQUIRE(toBlock * 500 <= a.size());
  REQUIRE(toBlock * 500 <= b.size());
  for (std::size_t i = fromBlock * 500; i < toBlock * 500; ++i)
    if (a[i] != doctest::Approx(b[i] * factor).epsilon(1e-5)) return false;
  return true;
}

bool silentBlocks(const std::vector<float>& samples, std::size_t fromBlock,
                  std::size_t toBlock) {
  REQUIRE(toBlock * 500 <= samples.size());
  return peak(samples, fromBlock * 500, toBlock * 500) == 0.0f;
}

} // namespace

TEST_CASE("the mixer commands run while playing: each is heard from the next block, "
          "undo and redo included, and no Engine is built") {
  // The same song played twice: once left alone, once mixed while it plays.
  Player plain;
  plain.run("play");
  plain.steps(200);
  const auto& whole = *plain.heard;
  REQUIRE(peak(whole.left, 0, 100000) > 0.0f);

  Player player;
  player.run("play");
  const auto built = player.session.enginesBuilt();
  const auto shape = shapeOf(player.session);
  const auto& heard = *player.heard;
  const float half = std::pow(10.0f, -6.0f / 20.0f);
  // Each change is smoothed over 5 ms, inside its first block, so the blocks
  // after that one are compared.
  player.steps(20);
  CHECK(player.run("track volume Bass -6") == "Bass volume -6 dB\n");
  player.steps(20);
  CHECK(sameBlocks(heard.left, whole.left, 0, 20));
  CHECK(sameBlocks(heard.left, whole.left, 21, 40, half));
  CHECK(sameBlocks(heard.right, whole.right, 21, 40, half));
  CHECK(player.run("undo") == "undid track volume Bass -6\n");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 41, 50));
  CHECK(player.run("redo") == "redid track volume Bass -6\n");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 51, 60, half));
  player.run("undo");

  player.run("track pan Bass -1");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 61, 70));
  CHECK(silentBlocks(heard.right, 61, 70));
  player.run("undo");

  player.run("track mute Bass");
  player.steps(10);
  CHECK(silentBlocks(heard.left, 71, 80));
  player.run("undo");
  player.steps(10);
  // The instrument played on behind the gate.
  CHECK(sameBlocks(heard.left, whole.left, 81, 90));
  player.run("redo");
  player.steps(10);
  CHECK(silentBlocks(heard.left, 91, 100));
  player.run("track mute Bass off");

  // Keys has no clip, so alone it is silence.
  player.run("track solo Keys");
  player.steps(10);
  CHECK(silentBlocks(heard.left, 101, 110));
  player.run("track solo Keys off");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 111, 120));

  // A run of one gesture is one step of undo, playing as stopped.
  player.run("gesture g track volume Bass -3");
  player.run("gesture g track volume Bass -6");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 121, 130, half));
  CHECK(player.run("undo") == "undid track volume Bass -6\n");
  player.steps(10);
  CHECK(sameBlocks(heard.left, whole.left, 131, 140));

  CHECK(player.session.enginesBuilt() == built);
  CHECK(shapeOf(player.session) == shape);
  CHECK(player.run("mixer").find("Bass: volume 0 dB, pan 0, mute off, solo off") !=
        std::string::npos);
  player.run("stop");
}

TEST_CASE("the meters follow a track added and removed while playing") {
  Player player;
  player.run("play");
  player.steps(4);
  REQUIRE(player.session.view().transport.levels.size() == 2);
  player.run("track add Lead " + player.font);
  player.steps(2);
  auto view = player.session.view();
  REQUIRE(view.transport.levels.size() == 3);
  CHECK(view.transport.levels[2].track == view.tracks[2].id);
  CHECK(view.transport.levels[0].level > 0.0);
  player.run("track remove Bass");
  player.steps(2);
  view = player.session.view();
  REQUIRE(view.transport.levels.size() == 2);
  CHECK(view.transport.levels[0].track == view.tracks[0].id);
  REQUIRE(view.transport.level);
  CHECK(*view.transport.level == 0.0);
  player.run("undo");
  player.steps(2);
  CHECK(player.session.view().transport.levels.size() == 3);
  player.run("stop");
}

TEST_CASE("a track that cannot take a strip is left without one and does not stop the "
          "others' mixer") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  Session old;
  runOk(old, "open " + folder.write("old.modular", std::string(kSavedBeforeStrips)));
  // Bass, made before strips, loses the wire into its audio output, so a strip
  // would have nothing to follow.
  auto& workspace = old.workspace();
  const auto bass = old.view().tracks[0].id;
  const auto& inner = trackAt(old, bass).inner();
  for (const auto id : nodesOf<BoundaryNode>(inner)) {
    const auto& boundary = as<BoundaryNode>(inner, id);
    if (boundary.direction() == BoundaryDirection::Output)
      workspace.disconnect({bass}, id, boundary.port());
  }
  // The reply goes on with Bass's violation: it cannot be heard.
  CHECK(runOk(old, "track volume Keys -3").rfind("Keys volume -3 dB\n", 0) == 0);
  CHECK(nodesOf<LevelMeterNode>(trackAt(old, old.view().tracks[1].id).inner()).size() ==
        1);
  CHECK(nodesOf<LevelMeterNode>(inner).empty());
  CHECK(old.run("track volume Bass -3") == "error: track: it has no mixer strip\n");
}

TEST_CASE("the transport status carries each track's meter level and the song's while "
          "playing") {
  Player player;
  CHECK_FALSE(player.session.view().transport.level);
  CHECK(player.session.view().transport.levels.empty());
  player.run("play");
  player.steps(4);
  const auto view = player.session.view();
  REQUIRE(view.transport.level);
  CHECK(*view.transport.level > 0.0);
  CHECK(*view.transport.level ==
        doctest::Approx(std::max(peak(player.heard->left, 1500, 2000),
                                 peak(player.heard->right, 1500, 2000))));
  REQUIRE(view.transport.levels.size() == 2);
  CHECK(view.transport.levels[0].track == view.tracks[0].id);
  CHECK(view.transport.levels[0].level > 0.0);
  CHECK(view.transport.levels[1].track == view.tracks[1].id);
  CHECK(view.transport.levels[1].level == 0.0); // Keys has no clip
  const auto text = player.run("view");
  CHECK(text.find("meter track #" + std::to_string(view.tracks[1].id) + " level 0\n") !=
        std::string::npos);
  const auto transport = text.find("transport playing position ");
  REQUIRE(transport != std::string::npos);
  CHECK(text.substr(transport, text.find('\n', transport) - transport).find(" level ") !=
        std::string::npos);
  player.run("stop");
  CHECK_FALSE(player.session.view().transport.level);
  CHECK(player.session.view().transport.levels.empty());
  CHECK(player.run("view").find("meter") == std::string::npos);
}

TEST_CASE("help lists the mixer commands") {
  Session session;
  const auto help = runOk(session, "help");
  for (const auto* usage :
       {"track volume <track> <decibels>", "track pan <track> <pan>",
        "track mute <track> [on|off]", "track solo <track> [on|off]", "mixer",
        "gesture <key> <command>"})
    CHECK(help.find(usage) != std::string::npos);
}

// --- the instrument's level stage ------------------------------------------------

TEST_CASE("a level brings the preset's loudest note at velocity 127 to peak at -6 dBFS") {
  // A centred zone at half scale: 0.5, times 0.620 for CC7 held at 100
  // (41.5 cB), times 0.707 for its pan, is -13.2 dBFS.
  CHECK(levelOf({{steady(16384), {}}}) == 7.2);
  // Full left, that side loses nothing to the pan.
  CHECK(levelOf({{steady(16384), {set(gen::kPan, -500)}}}) == 4.2);
  // An initialAttenuation of 140 cB, FluidR3's piano's, is 14 dB more.
  CHECK(levelOf({{steady(16384), {set(gen::kInitialAttenuation, 140)}}}) == 21.2);
  // The default velocity modulator reads a zone's own velocity: 64 is 11.9 dB
  // down.
  CHECK(levelOf({{steady(16384), {set(gen::kVelocity, 64)}}}) == 19.1);
  // A resonance of 10 dB costs 5 dB at DC.
  CHECK(levelOf({{steady(16384), {set(gen::kInitialFilterQ, 100)}}}) == 12.2);
  // A level stage holds that level's gain.
  CHECK(daw::soundFontGain(levelFont({{steady(16384), {}}}), {0, 0}) == gainAt(7.2));
}

TEST_CASE("a level sums each side's zones on a key, and the loudest key decides") {
  // A stereo pair: each side has its own zone, as loud as a one-sided zone.
  CHECK(levelOf({{steady(16384), {set(gen::kPan, -500)}},
                 {steady(16384), {set(gen::kPan, 500)}}}) == 4.2);
  // Two centred layers add on both sides: 6 dB less.
  CHECK(levelOf({{steady(16384), {}}, {steady(16384), {}}}) == 1.2);
  // Zones on keys of their own never add.
  CHECK(levelOf({{steady(8192), {sf2test::range(gen::kKeyRange, 0, 59)}},
                 {steady(16384), {sf2test::range(gen::kKeyRange, 60, 127)}}}) == 7.2);
  CHECK(levelOf({{steady(8192), {sf2test::range(gen::kKeyRange, 0, 60)}},
                 {steady(16384), {sf2test::range(gen::kKeyRange, 60, 127)}}}) == 3.7);
}

TEST_CASE("a level counts what velocity 127 plays, over the points each zone plays") {
  // A louder layer below velocity 127 is not the loudest note at 127.
  CHECK(levelOf({{steady(32000), {sf2test::range(gen::kVelRange, 0, 126)}},
                 {steady(16384), {sf2test::range(gen::kVelRange, 127, 127)}}}) == 7.2);
  // A loud point is counted where the zone plays it, and not where it skips it.
  auto spiked = steady(16384);
  spiked[0] = 32767;
  CHECK(levelOf({{spiked, {}}}) == 1.2);
  CHECK(levelOf({{spiked, {set(gen::kStartAddrsOffset, 1)}}}) == 7.2);
}

TEST_CASE("a preset that sounds nothing keeps 0 dB, a near-silent one is raised 40 dB at "
          "most, and a preset the file lacks is refused") {
  CHECK(levelOf({{steady(0), {}}}) == 0.0);
  CHECK(levelOf({{steady(16384), {sf2test::range(gen::kVelRange, 0, 100)}}}) == 0.0);
  CHECK(levelOf({{steady(1), {}}}) == daw::kMostLevel); // 91.5 dB uncapped
  CHECK(levelOf({{steady(16384), {set(gen::kInitialAttenuation, 1440)}}}) ==
        daw::kMostLevel);
  CHECK_THROWS_AS(daw::soundFontLevel(levelFont({{steady(16384), {}}}), {0, 1}),
                  std::invalid_argument);
}

TEST_CASE("a new soundfont instrument holds a level stage at its preset's level, saved "
          "and opened byte for byte") {
  Song song;
  for (const auto& track : song.session.view().tracks) {
    CAPTURE(track.name);
    CHECK(levelStage(song.session, track.id) == gainAt(kToneLevel));
  }
  CHECK(song.run("problems") == "no problems\n");
  // Nothing visible names the level: the fader's 0 dB is the instrument's level.
  CHECK(song.run("mixer").find("Keys: volume 0 dB,") != std::string::npos);

  song.run("save " + song.folder.quoted("song.modular"));
  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("song.modular"));
  for (const auto& track : reopened.view().tracks)
    CHECK(levelStage(reopened, track.id) == gainAt(kToneLevel));
  runOk(reopened, "save " + song.folder.quoted("again.modular"));
  CHECK(song.folder.read("again.modular") == song.folder.read("song.modular"));
  runOk(reopened, "bounce " + song.folder.quoted("again.wav"));
  CHECK(song.folder.read("again.wav") == song.bounce());
}

TEST_CASE("track sound sets the level stage to its new preset's level, one step of "
          "undo") {
  Song song;
  const auto keys = trackNamed(song.session, "Keys");
  const auto* stage = levelSource(song.session, keys);
  REQUIRE(stage);
  const auto steadyFile = song.folder.write("steady.sf2", steadyFont(8000));
  song.run("track sound Keys " + steadyFile + " 0");
  // The same stage, at the new level.
  CHECK(levelSource(song.session, keys) == stage);
  CHECK(levelStage(song.session, keys) == gainAt(kSteadyLevel));
  CHECK(levelStage(song.session, trackNamed(song.session, "Bass")) == gainAt(kToneLevel));
  CHECK(song.run("undo").rfind("undid track sound Keys", 0) == 0);
  CHECK(levelStage(song.session, keys) == gainAt(kToneLevel));
  song.run("redo");
  CHECK(levelStage(song.session, keys) == gainAt(kSteadyLevel));
  // A file that lacks the preset changes nothing.
  CHECK(song.session.run("track sound Keys " + song.font + " 5").rfind("error: ", 0) ==
        0);
  CHECK(levelStage(song.session, keys) == gainAt(kSteadyLevel));
}

TEST_CASE("an instrument's loudest note at velocity 127 peaks at -6 dBFS with the fader "
          "at 0 dB") {
  Folder folder;
  Session session;
  runOk(session, "track add Steady " + folder.write("steady.sf2", steadyFont(8000)));
  runOk(session, "clip new Steady 1 1 c");
  runOk(session, "note add Steady c 1 2 60 127");
  runOk(session, "note add Steady c 1:3 2 60 100");
  const auto sound = rendered(session);
  CHECK(allZero(sound.right));
  const auto decibels = [&](std::size_t from, std::size_t to) {
    return 20 * std::log10(peak(sound.left, from, to));
  };
  // At 120 beats per minute, a beat is 24000 frames. The level is to a tenth.
  CHECK(std::abs(decibels(0, 48000) - daw::kInstrumentPeak) < 0.06);
  // Velocity 100 is 4.2 dB down, as the default velocity modulator has it; the
  // first note's 1 ms release is over by frame 49000.
  CHECK(std::abs(decibels(49000, 96000) - (daw::kInstrumentPeak - 4.15)) < 0.06);
}

TEST_CASE("an instrument saved without a level stage opens and plays as it was, and gets "
          "one when its sound is chosen again") {
  Folder folder;
  const auto font = folder.write("tone.sf2", toneFont());
  Session old;
  runOk(old, "open " + folder.write("old.modular", std::string(kSavedBeforeStrips)));
  const auto bass = trackNamed(old, "Bass"), keys = trackNamed(old, "Keys");
  CHECK_FALSE(levelStage(old, bass));
  CHECK_FALSE(levelStage(old, keys));
  CHECK(runOk(old, "problems") == "no problems\n");
  runOk(old, "save " + folder.quoted("opened.modular"));
  const auto opened = folder.read("opened.modular");
  const auto before = rendered(old);

  CHECK(runOk(old, "track sound Keys " + font) ==
        "Keys plays soundfont tone.sf2, preset 0:0\n");
  CHECK(levelStage(old, keys) == gainAt(kToneLevel));
  CHECK_FALSE(levelStage(old, bass));
  CHECK(runOk(old, "problems") == "no problems\n");
  // Keys is louder by its level; Bass, still without a stage, is as it was.
  {
    Session bassOnly;
    runOk(bassOnly, "open " + folder.quoted("old.modular"));
    runOk(bassOnly, "track remove Keys");
    Session keysOnly;
    runOk(keysOnly, "open " + folder.quoted("old.modular"));
    runOk(keysOnly, "track remove Bass");
    const auto bassSound = rendered(bassOnly), keysSound = rendered(keysOnly);
    const auto after = rendered(old);
    // Each ring-out is cut where it falls below -80 dBFS, 1e-4, later for a
    // louder sound: past its cut a render counts as silence, within that much.
    // Keys ends last, at beat 7 of 128 a minute.
    const auto end = std::min(after.left.size(), keysSound.left.size());
    REQUIRE(end > 157500);
    bool same = true;
    for (std::size_t i = 0; i < end; ++i) {
      const float b = i < bassSound.left.size() ? bassSound.left[i] : 0.0f;
      same = same && after.left[i] ==
                         doctest::Approx(b + keysSound.left[i] * gainAt(kToneLevel))
                             .epsilon(1e-5)
                             .scale(10);
    }
    CHECK(same);
    CHECK(after.left != before.left);
  }

  // Both shapes in one project save and open byte for byte.
  runOk(old, "save " + folder.quoted("both.modular"));
  Session reopened;
  runOk(reopened, "open " + folder.quoted("both.modular"));
  CHECK_FALSE(levelStage(reopened, trackNamed(reopened, "Bass")));
  CHECK(levelStage(reopened, trackNamed(reopened, "Keys")) == gainAt(kToneLevel));
  runOk(reopened, "save " + folder.quoted("again.modular"));
  CHECK(folder.read("again.modular") == folder.read("both.modular"));

  // Undo takes the stage back with the sound.
  CHECK(runOk(old, "undo") == "undid track sound Keys " + font + '\n');
  CHECK_FALSE(levelStage(old, keys));
  runOk(old, "save " + folder.quoted("undone.modular"));
  CHECK(folder.read("undone.modular") == opened);
  CHECK(rendered(old).left == before.left);
}

TEST_CASE("an instrument of another shape is given no level stage") {
  Folder folder;
  const auto font = folder.write("tone.sf2", toneFont());
  Session old;
  runOk(old, "open " + folder.write("old.modular", std::string(kSavedBeforeStrips)));
  const auto keys = trackNamed(old, "Keys");
  // Keys's soundfont node no longer feeds its audio output.
  auto& graph = instrumentGraph(old, keys);
  for (const auto id : nodesOf<BoundaryNode>(graph)) {
    const auto& boundary = as<BoundaryNode>(graph, id);
    if (boundary.direction() == BoundaryDirection::Output)
      graph.disconnect(id, boundary.port());
  }
  CHECK(runOk(old, "track sound Keys " + font) ==
        "Keys plays soundfont tone.sf2, preset 0:0\n");
  CHECK_FALSE(daw::levelPlaceOf(old.workspace(), keys));
  // No stage; only the input boundaries of its seven controls, which every
  // soundfont node track sound makes has (test_daw_instrument_controls.cpp).
  CHECK(instrumentGraph(old, keys).nodeCount() == 3 + 7);
  CHECK(daw::instrumentGainOf(old.workspace(), keys) == 1.0f);
  CHECK_FALSE(daw::addLevelStage(old.workspace(), keys, 2.0f));
  CHECK(instrumentGraph(old, keys).nodeCount() == 3 + 7);
}

TEST_CASE("an audition sounds at its track's level, with a level stage or without") {
  auto heard = std::make_shared<Heard>();
  Folder folder;
  const auto font = folder.write("tone.sf2", toneFont());
  Session session{Session::Options{
      500,
      [heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  runOk(session, "open " + folder.write("old.modular", std::string(kSavedBeforeStrips)));
  runOk(session, "audition Keys 57 127");
  const auto without = heard->left;
  REQUIRE(peak(without, 0, without.size()) > 0.0f);
  heard->left.clear();
  runOk(session, "track sound Keys " + font);
  runOk(session, "audition Keys 57 127");
  // The louder key's ring-out is cut later, where it falls below -80 dBFS, and
  // the device's last block is filled out with silence: compared up to where
  // the quieter key ends.
  REQUIRE(heard->left.size() >= without.size());
  auto sounded = without.size();
  while (sounded > 0 && without[sounded - 1] == 0.0f) --sounded;
  REQUIRE(sounded > 24000);
  bool scaled = true;
  for (std::size_t i = 0; i < sounded; ++i)
    scaled = scaled && heard->left[i] == doctest::Approx(without[i] * gainAt(kToneLevel))
                                             .epsilon(1e-5);
  CHECK(scaled);
}
