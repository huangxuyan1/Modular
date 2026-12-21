#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

#include "Script.h"
#include "Bounce.h"
#include "Playback.h"
#include "Project.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"
#include "WavTestFiles.h"

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#include <stdlib.h>
#endif

// The DAW session, driven by command text as the prompt drives it, with no
// sound card. Every soundfont and MIDI file is built here and written to a
// folder of the test's own; the repository ships none.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

#if defined(_MSC_VER) && defined(_DEBUG)
// A Debug build's runtime reports, such as a heap corruption found at a free,
// go to stderr and end the run, instead of a dialog that waits for a click:
// the play tests run threads, and a crash there must fail at once.
const bool kReportsToStderr = [] {
  for (const int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
    _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
  }
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  return true;
}();
#endif

// --- files ---------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  // Writes the bytes and returns the file's path, quoted for a command.
  std::string write(const std::string& name,
                    const std::vector<std::uint8_t>& bytes) const {
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return quoted(name);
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

// A looping sine under a short release, on two presets: 0:0 and 0:33.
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

// One zone looping a steady sample of `value`, full left. At velocity 127 a
// note leaves value / 32768 * 0.617 on the left and zeros on the right, from
// a near-instant attack. `release` is the release envelope in timecents.
sf2test::Bytes steadyFont(std::int16_t value, int release) {
  sf2test::File file;
  sf2test::Sample sample{"steady", std::vector<std::int16_t>(400, value)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"steady", {{{set(gen::kReleaseVolEnv, release), set(gen::kPan, -500),
                    set(gen::kSampleModes, 1), set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// 480 ticks to a beat: one note per beat for `beats` beats, the file ending
// there.
sf2test::Bytes notes(int beats, int key = 60, int velocity = 100) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, velocity));
    events.push_back(miditest::noteOff(480 * beat + 240, key));
  }
  return miditest::midiFile(events, 480 * beats);
}

// --- graph inspection ------------------------------------------------------

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

std::vector<NodeId> boundaries(const Graph& graph, BoundaryDirection direction) {
  std::vector<NodeId> found;
  for (const auto id : nodesOf<BoundaryNode>(graph))
    if (static_cast<const BoundaryNode&>(graph.node(id)).direction() == direction)
      found.push_back(id);
  return found;
}

bool wired(const Graph& graph, NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
  for (const auto& c : graph.connections())
    if (c.srcNode == src && c.srcPort == srcPort && c.dstNode == dst &&
        c.dstPort == dstPort)
      return true;
  return false;
}

// Everything a command could change, at every depth: ids, kinds, ports,
// wires, id histories and annotations. Equal text means nothing changed.
void describe(const Workspace& workspace, const Graph& graph, const GraphPath& path,
              std::ostream& out) {
  out << "next " << graph.nextIdentity() << '\n';
  for (const auto id : graph.nodeIds()) {
    const auto& node = graph.node(id);
    out << "node " << id << ' ' << typeid(node).name();
    for (const auto& port : node.inputs())
      out << " in" << port.id << ':' << port.type.sub;
    for (const auto& port : node.outputs())
      out << " out" << port.id << ':' << port.type.sub;
    out << '\n';
    for (const auto& entry : workspace.annotations(path, id))
      out << "  " << entry.port << ' ' << entry.key << '=' << entry.value << '\n';
    if (const auto* clip = dynamic_cast<const ClipNode*>(&node))
      out << "  clip " << clip->start() << ' ' << clip->length() << ' '
          << clip->offset() << ' ' << clip->entries().size() << '\n';
    if (const auto* timer = dynamic_cast<const TimerNode*>(&node))
      out << "  timer " << timer->tempo() << ' ' << timer->position() << '\n';
    if (const auto* supernode = dynamic_cast<const Supernode*>(&node)) {
      auto inner = path;
      inner.push_back(id);
      describe(workspace, supernode->inner(), inner, out);
    }
  }
  for (const auto& c : graph.connections())
    out << "wire " << c.srcNode << ':' << c.srcPort << ' ' << c.dstNode << ':'
        << c.dstPort << '\n';
}

// The top-level supernode holding the timer: the transport (Transport.h).
NodeId transportNode(const Graph& graph) {
  for (const auto id : nodesOf<Supernode>(graph)) {
    const auto& inner = static_cast<const Supernode&>(graph.node(id)).inner();
    if (!nodesOf<TimerNode>(inner).empty()) return id;
  }
  throw std::logic_error("no transport supernode");
}

// Its one output, which feeds every track.
PortId transportOut(const Graph& graph) {
  return static_cast<const Supernode&>(graph.node(transportNode(graph))).outputs()[0].id;
}

TimerNode& timerIn(Graph& graph) {
  auto& inner = static_cast<Supernode&>(graph.node(transportNode(graph))).inner();
  return static_cast<TimerNode&>(inner.node(nodesOf<TimerNode>(inner).at(0)));
}

// The top-level supernodes but the transport: the tracks, in the order added.
std::vector<NodeId> trackNodes(const Graph& graph) {
  auto found = nodesOf<Supernode>(graph);
  std::erase(found, transportNode(graph));
  return found;
}

std::string fingerprint(const Session& session) {
  std::ostringstream out;
  describe(session.workspace(), session.workspace().graph(), {}, out);
  return out.str();
}

// A session holding two tracks on the tone font and three clips.
struct Song {
  Folder folder;
  Session session;
  std::string font = folder.write("tone.sf2", toneFont());
  std::string riff = folder.write("riff.mid", notes(16));
  std::string hook = folder.write("hook.mid", notes(6, 67));
  Song() {
    run("new");
    run("tempo 128");
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + riff);
    run("clip import Bass " + riff + " 9");
    run("clip import Keys " + hook + " 5:3 chorus");
  }
  std::string run(const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    return reply;
  }
};

} // namespace

// --- the project's shape ---------------------------------------------------

TEST_CASE("a new project holds a transport, a mix node and a main output, wired mix to "
          "output") {
  Session session;
  CHECK(session.run("new") == "new project\n");
  const auto& graph = session.workspace().graph();
  REQUIRE(graph.nodeCount() == 3);
  // The transport is a supernode holding the timer (daw_transport_tests).
  CHECK(nodesOf<Supernode>(graph) == std::vector<NodeId>{transportNode(graph)});
  const auto mix = nodesOf<MixNode>(graph);
  const auto output = nodesOf<MainOutputNode>(graph);
  REQUIRE(mix.size() == 1);
  REQUIRE(output.size() == 1);
  const auto& mixNode = static_cast<const MixNode&>(graph.node(mix[0]));
  CHECK(mixNode.inputCount() == 1);
  CHECK(mixNode.channels() == 2);
  REQUIRE(graph.connections().size() == 1);
  CHECK(wired(graph, mix[0], mixNode.out(), output[0],
              static_cast<const MainOutputNode&>(graph.node(output[0])).in()));
}

TEST_CASE("track add makes a supernode with a transport input, a merge, an instrument "
          "and an audio output, wired transport to track to mix") {
  Song song;
  const auto& workspace = song.session.workspace();
  const auto& graph = workspace.graph();
  const auto transport = transportNode(graph);
  const auto mix = nodesOf<MixNode>(graph).at(0);
  const auto& mixNode = static_cast<const MixNode&>(graph.node(mix));
  const auto tracks = trackNodes(graph);
  REQUIRE(tracks.size() == 2);
  CHECK(mixNode.inputCount() == 2); // the first took the free input, the second added one

  for (std::size_t t = 0; t < tracks.size(); ++t) {
    const auto track = tracks[t];
    CAPTURE(t);
    CHECK(workspace.annotation(track, "daw.role") == "track");
    CHECK(workspace.annotation(track, "daw.name") == (t == 0 ? "Bass" : "Keys"));
    CHECK(workspace.annotation(track, "daw.order") == std::to_string(t + 1));

    // Its face: the transport in and the audio out, then the strip's any-solo
    // flag in and solo flag out (test_daw_mixer.cpp).
    const auto& face = static_cast<const Supernode&>(graph.node(track));
    REQUIRE(face.inputs().size() == 2);
    REQUIRE(face.outputs().size() == 2);
    CHECK(face.inputs()[0].type == PortType::event(subtype::Transport));
    CHECK(face.outputs()[0].type == PortType::audio(2));
    CHECK(face.inputs()[1].type == PortType::value(subtype::Float));
    CHECK(face.outputs()[1].type == PortType::value(subtype::Float));
    CHECK(wired(graph, transport, transportOut(graph), track, face.inputs()[0].id));
    CHECK(wired(graph, track, face.outputs()[0].id, mix, mixNode.in(std::uint32_t(t))));

    const auto& inner = face.inner();
    const auto merges = nodesOf<EventMergeNode>(inner);
    const auto instruments = nodesOf<Supernode>(inner);
    REQUIRE(merges.size() == 1);
    REQUIRE(instruments.size() == 1);
    CHECK(boundaries(inner, BoundaryDirection::Input).size() == 2);
    CHECK(boundaries(inner, BoundaryDirection::Output).size() == 2);
    const auto& merge = static_cast<const EventMergeNode&>(inner.node(merges[0]));
    CHECK(merge.eventSubtype() == subtype::Midi);
    // An input for each clip, and the first for the live notes
    // (test_daw_playback.cpp).
    CHECK(merge.inputCount() == nodesOf<ClipNode>(inner).size() + 1);

    // The instrument: a supernode declaring its role, one MIDI input, its seven
    // control inputs and one audio output, around one linked soundfont node
    // with control inputs and its level stage, a gain node and its value source
    // (test_daw_mixer.cpp), and an input boundary for each control
    // (test_daw_instrument_controls.cpp).
    const auto instrument = instruments[0];
    CHECK(workspace.annotation({track}, instrument, kNoPort, "daw.role") == "instrument");
    const auto& wrapper = static_cast<const Supernode&>(inner.node(instrument));
    REQUIRE(wrapper.inputs().size() == 8);
    REQUIRE(wrapper.outputs().size() == 1);
    CHECK(wrapper.inputs()[0].type == PortType::event(subtype::Midi));
    const std::vector<std::string> controls{"sustain",    "mod-wheel",  "volume", "pan",
                                            "expression", "pitch-bend", "pressure"};
    for (std::size_t c = 0; c < controls.size(); ++c) {
      CHECK(wrapper.inputs()[c + 1].name == controls[c]);
      CHECK(wrapper.inputs()[c + 1].type == PortType::value(subtype::Float));
    }
    CHECK(wrapper.outputs()[0].type == PortType::audio(2));
    CHECK(wired(inner, merges[0], merge.out(), instrument, wrapper.inputs()[0].id));
    // The instrument feeds the strip's volume gain.
    const auto gains = nodesOf<GainNode>(inner);
    REQUIRE(gains.size() == 2);
    CHECK(wired(inner, instrument, wrapper.outputs()[0].id, gains[0],
                static_cast<const GainNode&>(inner.node(gains[0])).in()));
    const auto fonts = nodesOf<SoundFontNode>(wrapper.inner());
    REQUIRE(fonts.size() == 1);
    CHECK(wrapper.inner().nodeCount() == 12);
    const auto& font = static_cast<const SoundFontNode&>(wrapper.inner().node(fonts[0]));
    CHECK(font.hasControlInputs());
    CHECK(font.linked());
    CHECK(font.linkedFile() == song.folder.path / "tone.sf2");
    CHECK(font.program() == (t == 0 ? 33 : 0));
  }
}

TEST_CASE("clip import adds one named clip inside the track, transport input to a new "
          "merge input") {
  Song song;
  const auto& workspace = song.session.workspace();
  const auto& graph = workspace.graph();
  const auto bass = trackNodes(graph).at(0);
  const auto& inner = static_cast<const Supernode&>(graph.node(bass)).inner();
  const auto clips = nodesOf<ClipNode>(inner);
  REQUIRE(clips.size() == 2);
  const auto transport = boundaries(inner, BoundaryDirection::Input).at(0);
  const auto transportPort =
      static_cast<const BoundaryNode&>(inner.node(transport)).port();
  const auto merge = nodesOf<EventMergeNode>(inner).at(0);
  const auto& mergeNode = static_cast<const EventMergeNode&>(inner.node(merge));
  // The first input is the live notes' (test_daw_playback.cpp).
  REQUIRE(mergeNode.inputCount() == 3);
  for (std::uint32_t i = 0; i < 2; ++i) {
    const auto& clip = static_cast<const ClipNode&>(inner.node(clips[i]));
    CHECK(wired(inner, transport, transportPort, clips[i], clip.transport()));
    CHECK(wired(inner, clips[i], clip.midi(), merge, mergeNode.in(i + 1)));
    CHECK(workspace.annotation({bass}, clips[i], kNoPort, "daw.name") == "riff");
    CHECK(clip.length() == 16.0);
    CHECK(clip.entries().size() == 32);
  }
  CHECK(static_cast<const ClipNode&>(inner.node(clips[0])).start() == 0.0);
  CHECK(static_cast<const ClipNode&>(inner.node(clips[1])).start() == 32.0);

  const auto keys = trackNodes(graph).at(1);
  const auto& keysInner = static_cast<const Supernode&>(graph.node(keys)).inner();
  const auto chorus = nodesOf<ClipNode>(keysInner).at(0);
  CHECK(static_cast<const ClipNode&>(keysInner.node(chorus)).start() == 18.0);
  CHECK(workspace.annotation({keys}, chorus, kNoPort, "daw.name") == "chorus");
}

// --- the views -------------------------------------------------------------

TEST_CASE("tracks lists each track's number, name, instrument and clip count") {
  Song song;
  CHECK(song.run("tracks") ==
        "1. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  Session empty;
  CHECK(empty.run("tracks") == "no tracks\n");
}

TEST_CASE("arrangement prints the tempo, each track and each clip with its start, "
          "length and seconds") {
  Song song;
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. #7 Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. #167 riff: bar 1:1 at 0.000 s, 4 bars\n"
        "   2. #171 riff: bar 9:1 at 15.000 s, 4 bars\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. #167 chorus: bar 5:3 at 8.438 s, 1.5 bars\n");
  song.run("track add Empty " + song.font);
  CHECK(song.run("arrangement").ends_with("3. #15 Empty: soundfont tone.sf2, preset 0:0\n"
                                          "   no clips\n"));
  Session empty;
  CHECK(empty.run("arrangement") == "tempo 120\nno tracks\n");
}

TEST_CASE("a clip at bar 9 reads 15 seconds at tempo 128 and 30 at tempo 64, and no clip "
          "data changes") {
  Song song;
  CHECK(song.run("arrangement").find("   2. #171 riff: bar 9:1 at 15.000 s, 4 bars\n") !=
        std::string::npos);
  const auto before = fingerprint(song.session);
  CHECK(song.run("tempo 64") == "tempo 64\n");
  CHECK(song.run("arrangement").find("   2. #171 riff: bar 9:1 at 30.000 s, 4 bars\n") !=
        std::string::npos);
  CHECK(song.run("tempo 128") == "tempo 128\n");
  CHECK(fingerprint(song.session) == before);
}

TEST_CASE("tracks are read from the graph each time and sorted by their own order") {
  Song song;
  song.run("track add Pad " + song.font);
  auto& workspace = song.session.workspace();
  const auto tracks = trackNodes(workspace.graph());
  REQUIRE(tracks.size() == 3);
  // Bass, Keys, Pad as added; reorder through the annotations alone.
  workspace.setAnnotation(tracks[0], "daw.order", "7");
  workspace.setAnnotation(tracks[1], "daw.order", "-2");
  workspace.setAnnotation(tracks[2], "daw.order", "7");
  CHECK(song.run("tracks") ==
        "1. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "2. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "3. #15 Pad: soundfont tone.sf2, preset 0:0, 0 clips\n");
  // Equal numbers keep the order the nodes were added; missing or unreadable
  // ones go last, in that order too.
  workspace.removeAnnotation(tracks[1], "daw.order");
  workspace.setAnnotation(tracks[2], "daw.order", "first");
  CHECK(song.run("tracks") ==
        "1. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "3. #15 Pad: soundfont tone.sf2, preset 0:0, 0 clips\n");
  // A new track goes after the highest number.
  workspace.setAnnotation(tracks[0], "daw.order", "41");
  song.run("track add Lead " + song.font);
  const auto lead = trackNodes(workspace.graph()).at(3);
  CHECK(workspace.annotation(lead, "daw.order") == "42");
}

TEST_CASE("a track deleted through the plain graph calls is gone from the views") {
  Song song;
  auto& workspace = song.session.workspace();
  workspace.deleteNodeWithConnections(trackNodes(workspace.graph()).at(0));
  CHECK(song.run("tracks") == "1. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
}

// --- naming and positions ------------------------------------------------

TEST_CASE("a track is named by its name or its number") {
  Song song;
  song.run("clip import 2 " + song.riff + " 3 by-number");
  CHECK(song.run("tracks").find(
            "2. #12 Keys: soundfont tone.sf2, preset 0:0, 2 clips\n") !=
        std::string::npos);
  song.run("track add Keys " + song.font);
  const auto before = fingerprint(song.session);
  CHECK(song.session.run("clip import Keys " + song.riff) ==
        "error: track: 2 tracks are named Keys: 2, 3\n");
  CHECK(song.session.run("clip import 4 " + song.riff) == "error: track: no track 4\n");
  CHECK(song.session.run("clip import Drums " + song.riff) ==
        "error: track: no track named Drums\n");
  CHECK(fingerprint(song.session) == before);
  song.run("clip import 3 " + song.riff);
  CHECK(song.run("tracks").ends_with(
      "3. #15 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"));
}

TEST_CASE("a position is a bar or bar:beat, counted from 1, the beat with a fraction") {
  Song song;
  song.run("clip import Keys " + song.hook + " 1");
  song.run("clip import Keys " + song.hook + " 2:4");
  song.run("clip import Keys " + song.hook + " 3:1.5");
  song.run("clip import Keys " + song.hook + " \"12:4.25\"");
  CHECK(song.run("arrangement").ends_with(
        "2. #12 Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. #171 hook: bar 1:1 at 0.000 s, 1.5 bars\n"
        "   2. #175 hook: bar 2:4 at 3.281 s, 1.5 bars\n"
        "   3. #179 hook: bar 3:1.5 at 3.984 s, 1.5 bars\n"
        "   4. #167 chorus: bar 5:3 at 8.438 s, 1.5 bars\n"
        "   5. #183 hook: bar 12:4.25 at 22.148 s, 1.5 bars\n"));
  const auto before = fingerprint(song.session);
  for (const auto* bad :
       {"0", "-1", "2:0", "2:", ":3", "x", "1.5", "2:1:1", "nan"}) {
    CAPTURE(bad);
    CHECK(song.session.run("clip import Keys " + song.hook + ' ' + bad) ==
          "error: position: must be a bar, or bar:beat, counted from 1: " +
              std::string(bad) + '\n');
  }
  // A beat past its bar's end says how many beats the bar holds.
  CHECK(song.session.run("clip import Keys " + song.hook + " 2:5") ==
        "error: position: bar 2 holds beats from 1 to below 5: 2:5\n");
  CHECK(fingerprint(song.session) == before);
}

// --- failures ------------------------------------------------------------

TEST_CASE("a failed command prints one error line and changes nothing") {
  Song song;
  song.folder.write("not-a-font.sf2", {'R', 'I', 'F', 'F', 0, 0, 0, 0});
  song.folder.write("not-midi.mid", {'M', 'T', 'h', 'd'});
  const auto before = fingerprint(song.session);
  const std::vector<std::string> failing{
      "track add Lead " + song.folder.quoted("missing.sf2"),
      "track add Lead " + song.folder.quoted("not-a-font.sf2"),
      "track add Lead " + song.font + " 5:9",
      "track add Lead " + song.font + " seven",
      "track add Lead",
      "track add Lead " + song.font + " 0 extra",
      "track",
      "track fly",
      "clip import Bass " + song.folder.quoted("missing.mid"),
      "clip import Bass " + song.folder.quoted("not-midi.mid"),
      "clip import Bass",
      "clip import Bass " + song.riff + " 1 name extra",
      "clip",
      "tempo 0",
      "tempo -5",
      "tempo fast",
      "tempo 120 130",
      "bounce",
      "bounce " + song.folder.quoted(""),
      "dance",
      "track add \"Lead",
  };
  for (const auto& command : failing) {
    CAPTURE(command);
    const auto reply = song.session.run(command);
    CHECK(reply.rfind("error: ", 0) == 0);
    CHECK(reply.find('\n') == reply.size() - 1);
  }
  CHECK(fingerprint(song.session) == before);
  CHECK(song.session.run("dance") == "error: unknown command: dance\n");
  // A folder where the WAV file should be.
  CHECK(song.session.run("bounce " + song.folder.quoted("")) ==
        "error: bounce: cannot write " + (song.folder.path / "").string() + '\n');
  CHECK(song.session.run("track add Lead " + song.font + " 5:9") ==
        "error: soundfont: no preset at bank 5 program 9\n");
  CHECK(song.session.run("") == "");
  CHECK(song.session.run("   ") == "");
}

TEST_CASE("tempo prints the tempo and sets it") {
  Session session;
  CHECK(session.run("tempo") == "tempo 120\n");
  CHECK(session.run("tempo 97.5") == "tempo 97.5\n");
  CHECK(session.run("tempo") == "tempo 97.5\n");
  CHECK(timerIn(session.workspace().graph()).tempo() == 97.5);
}

TEST_CASE("new replaces the project with an empty one") {
  Song song;
  // The song is unsaved, so the first new only says so (test_daw_project_file).
  CHECK(song.run("new").rfind("notice:", 0) == 0);
  CHECK(song.run("new") == "new project\n");
  CHECK(song.run("tracks") == "no tracks\n");
  CHECK(song.run("tempo") == "tempo 120\n");
}

// --- bounce ----------------------------------------------------------------

TEST_CASE("bounce writes a stereo 16-bit WAV at 48 kHz to the end of the last clip "
          "plus the ring-out") {
  Folder folder;
  Session session;
  const auto font = folder.write("steady.sf2", steadyFont(8000, 0));
  // A clip from bar 2 lasting a bar, its one note on its last beat: the song
  // is two bars, four seconds at tempo 120, and the note starts at 3.5.
  folder.write("late.mid", miditest::midiFile({miditest::noteOn(1440, 60, 127),
                                              miditest::noteOff(1680, 60)},
                                             480 * 4));
  session.run("track add Steady " + font);
  REQUIRE(session.run("clip import Steady " + folder.quoted("late.mid") + " 2") ==
          "imported late onto Steady at 2:1\n");
  const auto reply = session.run("bounce " + folder.quoted("song.wav"));
  REQUIRE(reply.rfind("bounced ", 0) == 0);
  const auto wav = readTestWav(folder.path / "song.wav");
  CHECK(wav.channels == 2);
  CHECK(wav.sampleRate == 48000);
  const std::size_t frames = wav.samples.size() / 2;
  constexpr std::size_t song = 4 * 48000;
  // The note sounds for half a beat, then releases over about a second, past
  // the song's end: the tail is cut once it is below -80 dBFS, well short of
  // two seconds.
  CHECK(frames > song);
  CHECK(frames < song + 96000);
  constexpr std::size_t note = 168000;
  for (std::size_t i = 0; i < note; ++i) REQUIRE(wav.samples[2 * i] == 0);
  bool sounded = false;
  for (std::size_t i = note; i < note + 100; ++i)
    sounded = sounded || wav.samples[2 * i] != 0;
  CHECK(sounded);
  for (std::size_t i = 0; i < frames; ++i) REQUIRE(wav.samples[2 * i + 1] == 0);
  // Seconds to the nearest millisecond, half away from zero.
  const auto ms = std::llround(frames / 48.0);
  const auto fraction = std::to_string(1000 + ms % 1000).substr(1);
  CHECK(reply == "bounced " + std::to_string(frames) + " frames (" +
                     std::to_string(ms / 1000) + '.' + fraction + " s) to " +
                     (folder.path / "song.wav").string() + '\n');
}

TEST_CASE("bounce keeps at most two seconds of ring-out") {
  Folder folder;
  Session session;
  // A release far longer than two seconds.
  const auto font = folder.write("long.sf2", steadyFont(8000, 2400));
  session.run("track add Long " + font);
  session.run("clip import Long " + folder.write("one.mid", notes(1)));
  session.run("bounce " + folder.quoted("song.wav"));
  const auto wav = readTestWav(folder.path / "song.wav");
  CHECK(wav.samples.size() / 2 == 24000 + 96000);
}

TEST_CASE("bounce gives the same bytes at several engine block sizes") {
  std::vector<std::vector<std::uint8_t>> bounces;
  for (const std::uint32_t block : {512u, 64u, 97u, 1u << 12}) {
    CAPTURE(block);
    Song song;
    Session session(Session::Options{block});
    for (const auto& command : std::vector<std::string>{
             "tempo 133", "track add Bass " + song.font + " 33",
             "track add Keys " + song.font,
          "clip import Bass " + song.riff + " 1:2.37",
          "clip import Keys " + song.hook + " 2:3.1"})
      REQUIRE(session.run(command).rfind("error:", 0) != 0);
    REQUIRE(session.run("bounce " + song.folder.quoted("song.wav")).rfind("bounced", 0) ==
            0);
    bounces.push_back(song.folder.read("song.wav"));
  }
  REQUIRE(bounces[0].size() > 44 + 4 * 48000);
  for (std::size_t i = 1; i < bounces.size(); ++i) CHECK(bounces[i] == bounces[0]);
}

TEST_CASE("the bounced graph is the authored graph, and the playhead stays where it "
          "was") {
  Song song;
  auto& graph = song.session.workspace().graph();
  auto& timer = timerIn(graph);
  timer.setPosition(13.25);
  const auto before = fingerprint(song.session);
  song.run("bounce " + song.folder.quoted("song.wav"));
  CHECK(fingerprint(song.session) == before);
  CHECK(timer.position() == 13.25);
  CHECK_FALSE(timer.playing());
}

TEST_CASE("bounce prints how many samples it clipped") {
  Folder folder;
  Session session;
  const auto font = folder.write("loud.sf2", steadyFont(30000, -1200));
  session.run("track add Loud " + font);
  // Three notes at once: three times 30000 / 32768 * 0.617 is above full scale.
  folder.write("chord.mid", miditest::midiFile(
      {miditest::noteOn(0, 60, 127), miditest::noteOn(0, 64, 127),
       miditest::noteOn(0, 67, 127), miditest::noteOff(480, 60),
       miditest::noteOff(480, 64), miditest::noteOff(480, 67)},
      480));
  session.run("clip import Loud " + folder.quoted("chord.mid"));
  const auto reply = session.run("bounce " + folder.quoted("song.wav"));
  const auto line = reply.find("\nclipped ");
  REQUIRE(line != std::string::npos);
  const auto count = std::stoul(reply.substr(line + 9));
  CHECK(count > 20000);
  CHECK(count < 24000 + 96000);
  CHECK(reply.ends_with(" samples\n"));
  CHECK(std::count(reply.begin(), reply.end(), '\n') == 2);

  // Nothing clipped, nothing said.
  Song quiet;
  CHECK(quiet.run("bounce " + quiet.folder.quoted("song.wav")).find("clipped") ==
        std::string::npos);
}

TEST_CASE("an empty project bounces to an empty WAV with a valid header") {
  Folder folder;
  Session session;
  CHECK(session.run("bounce " + folder.quoted("empty.wav")) ==
        "bounced 0 frames (0.000 s) to " + (folder.path / "empty.wav").string() + '\n');
  const auto wav = readTestWav(folder.path / "empty.wav");
  CHECK(wav.channels == 2);
  CHECK(wav.sampleRate == 48000);
  CHECK(wav.samples.empty());
  // A track with no clips is still an empty song.
  session.run("track add Bare " + folder.write("tone.sf2", toneFont()));
  session.run("bounce " + folder.quoted("bare.wav"));
  CHECK(readTestWav(folder.path / "bare.wav").samples.empty());
}

TEST_CASE("bounce refuses a project with no timer or no main output") {
  Song song;
  auto& workspace = song.session.workspace();
  workspace.deleteNodeWithConnections(nodesOf<MainOutputNode>(workspace.graph()).at(0));
  CHECK(song.session.run("bounce " + song.folder.quoted("song.wav")) ==
        "error: bounce: the project needs exactly one timer and one main output\n");
  CHECK_FALSE(std::filesystem::exists(song.folder.path / "song.wav"));
}

// --- the remaining commands (ticket 11) -----------------------------------

namespace {

std::vector<std::uint8_t> bounced(Song& song, const std::string& name) {
  const auto reply = song.run("bounce " + song.folder.quoted(name));
  REQUIRE(reply.rfind("bounced ", 0) == 0);
  return song.folder.read(name);
}

// Every annotation at any depth, as "path node key=value" lines.
void listAnnotations(const Workspace& workspace, const Graph& graph,
                     const GraphPath& path, std::vector<std::string>& out) {
  for (const auto id : graph.nodeIds()) {
    for (const auto& entry : workspace.annotations(path, id))
      out.push_back(std::to_string(path.size()) + ' ' + std::to_string(id) + ' ' +
                    entry.key + '=' + entry.value);
    if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
      auto inner = path;
      inner.push_back(id);
      listAnnotations(workspace, supernode->inner(), inner, out);
    }
  }
}

std::vector<std::string> annotationsOf(const Session& session) {
  std::vector<std::string> out;
  listAnnotations(session.workspace(), session.workspace().graph(), {}, out);
  return out;
}

const Graph& trackGraph(const Session& session, std::size_t index) {
  const auto& graph = session.workspace().graph();
  return static_cast<const Supernode&>(graph.node(trackNodes(graph).at(index)))
      .inner();
}

SoundFontNode& fontOf(Session& session, std::size_t track) {
  auto& graph = session.workspace().graph();
  auto& inner =
      static_cast<Supernode&>(graph.node(trackNodes(graph).at(track))).inner();
  auto& wrapper = static_cast<Supernode&>(inner.node(nodesOf<Supernode>(inner).at(0)));
  return static_cast<SoundFontNode&>(
      wrapper.inner().node(nodesOf<SoundFontNode>(wrapper.inner()).at(0)));
}

std::string saved(Song& song) {
  std::vector<NodeCodec> codecs;
  for (const auto list : {primitiveCodecs(), eventMergeCodecs(), timelineCodecs(),
                          mainOutputCodecs(), mixerCodecs(), valueCodecs(),
                          modulatorCodecs(), controllerCodecs(), liveEventCodecs()})
    codecs.insert(codecs.end(), list.begin(), list.end());
  const auto links = soundFontLinkCodecs(linkedFilesBeside(song.folder.path / "song.mg"));
  codecs.insert(codecs.end(), links.begin(), links.end());
  std::ostringstream out;
  saveGraph(song.session.workspace(), out, codecs);
  return out.str();
}

void checkRefused(Song& song, const std::vector<std::string>& commands) {
  const auto before = fingerprint(song.session);
  for (const auto& command : commands) {
    CAPTURE(command);
    const auto reply = song.session.run(command);
    CHECK(reply.rfind("error: ", 0) == 0);
    CHECK(reply.find('\n') == reply.size() - 1);
    CHECK(song.session.failed());
  }
  CHECK(fingerprint(song.session) == before);
}

} // namespace

// --- play and stop -----------------------------------------------------------

namespace {

// Where a test's Play sends its blocks: it keeps every frame, and can fail
// after a number of blocks the way a device does. It holds the last `queued`
// blocks it was given unplayed, and dropping them takes them out of what was
// heard.
struct Heard {
  std::vector<float> left, right;
  std::atomic<std::size_t> blocks{0};
  std::size_t finished = 0; // closes that let the device play out its queue
  std::size_t opened = 0;   // times the device was opened
  std::size_t dropped = 0;  // times it dropped what it held
  std::atomic<std::size_t> queued{0}; // blocks the device says it still holds
  std::atomic<bool> running{true};    // whether it plays what it is given yet
  std::size_t failAfter = std::numeric_limits<std::size_t>::max();
  double rate = 0;
  std::uint32_t maxBlock = 0;
};

class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float> right) override {
    if (heard_->blocks >= heard_->failAfter) return "test device: unplugged";
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    heard_->right.insert(heard_->right.end(), right.begin(), right.end());
    ++heard_->blocks;
    return {};
  }
  void finish() override { ++heard_->finished; }
  std::size_t queued() const override { return heard_->queued; }
  bool running() const override { return heard_->running; }
  void drop() override {
    const std::size_t held = std::min<std::size_t>(heard_->queued, heard_->blocks);
    const auto frames = held * heard_->maxBlock;
    heard_->left.resize(heard_->left.size() - frames);
    heard_->right.resize(heard_->right.size() - frames);
    heard_->blocks -= held;
    ++heard_->dropped;
  }

private:
  std::shared_ptr<Heard> heard_;
};

daw::OpenDevice testDevice(const std::shared_ptr<Heard>& heard) {
  return [heard](double rate,
                 std::uint32_t maxBlock) -> std::unique_ptr<daw::SoundDevice> {
    heard->rate = rate;
    heard->maxBlock = maxBlock;
    ++heard->opened;
    return std::make_unique<TestDevice>(heard);
  };
}

// A session whose Play the test steps by hand, one block of 500 frames at a
// time, into a device it reads. At tempo 120 a beat is 24000 frames.
struct Player {
  Folder folder;
  std::shared_ptr<Heard> heard = std::make_shared<Heard>();
  Session session{Session::Options{500, testDevice(heard), true}};
  std::string run(const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    return reply;
  }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
  // Steps while stopped: the device's thread runs the project on.
  void stoppedSteps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE_FALSE(session.step());
  }
  // One track on a steady font that releases within a millisecond, playing
  // the MIDI file as one clip at bar 1.
  void song(const std::vector<std::uint8_t>& midi) {
    run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
    run("clip import Steady " + folder.write("song.mid", midi));
  }
};

// Steps a stopped session until its device closes, `most` steps at most, and
// returns how many it took: the last, which finds the device closing, makes
// no block.
std::size_t stepsUntilClosed(Player& player, std::size_t most = 20) {
  const auto closed = player.heard->finished;
  std::size_t steps = 0;
  while (steps < most && player.heard->finished == closed) {
    player.session.step();
    ++steps;
  }
  return steps;
}

// A bounce's rendering of the session's song, one channel.
std::vector<float> bounced(Session& session, int channel) {
  const auto rendering = daw::renderSong(session.workspace());
  std::vector<float> samples;
  for (std::size_t i = 0; i < rendering.frames; ++i)
    samples.push_back(rendering.interleaved[2 * i + channel]);
  return samples;
}

bool silent(const std::vector<float>& samples, std::size_t from, std::size_t to) {
  return std::all_of(samples.begin() + from, samples.begin() + to,
                     [](float sample) { return sample == 0.0f; });
}

bool sounding(const std::vector<float>& samples, std::size_t from, std::size_t to) {
  return std::none_of(samples.begin() + from, samples.begin() + to,
                      [](float sample) { return sample == 0.0f; });
}

} // namespace

TEST_CASE("track rename changes the name annotation and nothing heard") {
  Song song;
  const auto before = fingerprint(song.session);
  const auto sound = bounced(song, "before.wav");
  CHECK(song.run("track rename Bass Low") == "renamed track Bass to Low\n");
  CHECK_FALSE(song.session.failed());
  CHECK(song.run("tracks") ==
        "1. #7 Low: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(bounced(song, "after.wav") == sound);
  CHECK(song.run("track rename 1 \"Bass\"") == "renamed track Low to Bass\n");
  CHECK(fingerprint(song.session) == before);
  checkRefused(song, {"track rename", "track rename Bass", "track rename Bass A B",
                      "track rename Drums Kit"});
  CHECK(song.session.run("track rename Drums Kit") ==
        "error: track: no track named Drums\n");
}

TEST_CASE("track move rewrites the order annotations, and the bounce is identical") {
  Song song;
  song.run("track add Pad " + song.font);
  const auto nodes = song.session.workspace().graph().nodeIds();
  const auto sound = bounced(song, "before.wav");
  CHECK(song.run("track move Pad 1") == "moved track Pad to 1\n");
  CHECK(song.run("tracks") ==
        "1. #15 Pad: soundfont tone.sf2, preset 0:0, 0 clips\n"
        "2. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "3. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(song.run("track move 2 3") == "moved track Bass to 3\n");
  CHECK(song.run("tracks") ==
        "1. #15 Pad: soundfont tone.sf2, preset 0:0, 0 clips\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "3. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n");
  // No list is made: the same nodes, each track's own order annotation.
  auto& workspace = song.session.workspace();
  CHECK(workspace.graph().nodeIds() == nodes);
  const auto tracks = trackNodes(workspace.graph());
  CHECK(workspace.annotation(tracks[0], "daw.order") == "3");
  CHECK(workspace.annotation(tracks[1], "daw.order") == "2");
  CHECK(workspace.annotation(tracks[2], "daw.order") == "1");
  CHECK(bounced(song, "after.wav") == sound);
  // A track that had no order number gets one.
  workspace.removeAnnotation(tracks[1], "daw.order");
  CHECK(song.run("track move Keys 1") == "moved track Keys to 1\n");
  CHECK(workspace.annotation(tracks[1], "daw.order") == "1");
  CHECK(song.run("track move Keys 1") == "moved track Keys to 1\n");
  checkRefused(song, {"track move", "track move Keys", "track move Keys 0",
                      "track move Keys 4", "track move Keys x", "track move Keys 1 2",
                      "track move Drums 1"});
  CHECK(song.session.run("track move Keys 4") ==
        "error: track: a place must be from 1 to 3: 4\n");
}

TEST_CASE("track remove takes the track, its wires and annotations, and frees its mix "
          "input") {
  Song song;
  const auto& graph = song.session.workspace().graph();
  const auto mix = nodesOf<MixNode>(graph).at(0);
  const auto& mixNode = static_cast<const MixNode&>(graph.node(mix));
  CHECK(song.run("track remove Bass") == "removed track Bass\n");
  CHECK(song.run("tracks") == "1. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(trackNodes(graph).size() == 1);
  // Bass held the first input: it is free, and the next track takes it.
  REQUIRE(mixNode.inputCount() == 2);
  CHECK(graph.connectionsOf(mix, mixNode.in(0)).empty());
  // transport, Keys to mix, mix to output, and Keys's solo to the solo node
  // and back
  CHECK(graph.connections().size() == 5);
  const auto text = saved(song);
  CHECK(text.find("Bass") == std::string::npos);
  CHECK(text.find("riff") == std::string::npos); // Bass's clips' names
  CHECK(text.find("chorus") != std::string::npos);
  CHECK(text.find("Keys") != std::string::npos);
  CHECK(annotationsOf(song.session).size() == 6); // the transport, Keys: 3, 2 inside

  song.run("track add Lead " + song.font);
  CHECK(mixNode.inputCount() == 2);
  CHECK_FALSE(graph.connectionsOf(mix, mixNode.in(0)).empty());
  CHECK(song.run("track remove Lead") == "removed track Lead\n");
  // The last input goes once free; the first stays, as a new project has it.
  CHECK(song.run("track remove Keys") == "removed track Keys\n");
  CHECK(mixNode.inputCount() == 1);
  CHECK(graph.nodeCount() == 3);
  CHECK(graph.connections().size() == 1);
  CHECK(annotationsOf(song.session) ==
        std::vector<std::string>{"0 1 daw.role=transport"});
  CHECK(trackNodes(graph).empty());
  CHECK(song.run("tracks") == "no tracks\n");
  Song again;
  checkRefused(again, {"track remove", "track remove Bass Keys", "track remove 3",
                       "track remove Drums"});
}

TEST_CASE("track sound points the soundfont at another file or preset and repairs a "
          "missing file") {
  Song song;
  const auto other = song.folder.write("other.sf2", steadyFont(8000, 0));
  CHECK(song.run("track sound Keys " + song.font + " 33") ==
        "Keys plays soundfont tone.sf2, preset 0:33\n");
  CHECK(song.session.run("track sound Keys " + other) ==
        "error: soundfont: no preset at bank 0 program 33\n");
  CHECK(fontOf(song.session, 1).linkedFile() == song.folder.path / "tone.sf2");
  CHECK(fontOf(song.session, 1).program() == 33);
  CHECK(song.run("track sound Keys " + other + " 0") ==
        "Keys plays soundfont other.sf2, preset 0:0\n");
  CHECK(song.run("tracks") ==
        "1. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #12 Keys: soundfont other.sf2, preset 0:0, 1 clip\n");
  CHECK(fontOf(song.session, 1).linkedFile() == song.folder.path / "other.sf2");

  // A track whose file went missing: silent, with a warning, until repaired.
  auto& bass = fontOf(song.session, 0);
  bass.restoreLink(song.folder.path / "lost.sf2", std::nullopt, 0, 33);
  CHECK_FALSE(bass.ready());
  CHECK(bass.warnings().size() == 1);
  CHECK(song.run("track sound Bass " + song.font) ==
        "Bass plays soundfont tone.sf2, preset 0:33\n");
  // A new node took the old one's place (Edits.h), so an undo gives it back.
  auto& repaired = fontOf(song.session, 0);
  CHECK(repaired.ready());
  CHECK(repaired.warnings().empty());
  CHECK(repaired.linkedFile() == song.folder.path / "tone.sf2");

  song.folder.write("not-a-font.sf2", {'R', 'I', 'F', 'F', 0, 0, 0, 0});
  checkRefused(song, {"track sound", "track sound Bass",
                      "track sound Bass " + song.font + " 0 extra",
                      "track sound Bass " + song.font + " 5:9",
                      "track sound Bass " + song.font + " x",
                      "track sound Bass " + song.folder.quoted("missing.sf2"),
                      "track sound Bass " + song.folder.quoted("not-a-font.sf2"),
                      "track sound Drums " + song.font});
  CHECK(&fontOf(song.session, 0) == &repaired);
  CHECK(repaired.linkedFile() == song.folder.path / "tone.sf2");
  CHECK(repaired.program() == 33);
  CHECK(repaired.ready());
}

TEST_CASE("clip move changes the clip's start and nothing else") {
  Song song;
  const auto before = fingerprint(song.session);
  CHECK(song.run("clip move Bass 2 3:2") == "moved clip riff on Bass to 3:2\n");
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. #7 Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. #167 riff: bar 1:1 at 0.000 s, 4 bars\n"
        "   2. #171 riff: bar 3:2 at 4.219 s, 4 bars\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. #167 chorus: bar 5:3 at 8.438 s, 1.5 bars\n");
  CHECK(song.run("clip move Keys chorus 1") == "moved clip chorus on Keys to 1:1\n");
  CHECK(song.run("clip move Keys 1 5:3") == "moved clip chorus on Keys to 5:3\n");
  CHECK(song.run("clip move Bass 2 9") == "moved clip riff on Bass to 9:1\n");
  CHECK(fingerprint(song.session) == before);
  checkRefused(song, {"clip move", "clip move Bass", "clip move Bass 1",
                      "clip move Bass 1 0", "clip move Bass 1 x", "clip move Bass 3 1",
                      "clip move Bass riff 1", "clip move Bass 1 1 1",
                      "clip move Drums 1 1"});
}

TEST_CASE("clip remove takes the clip node, its wires, its merge input and its "
          "annotations") {
  Song song;
  CHECK(song.run("clip remove Bass 1") == "removed clip riff from Bass\n");
  const auto& inner = trackGraph(song.session, 0);
  CHECK(nodesOf<ClipNode>(inner).size() == 1);
  const auto mergeId = nodesOf<EventMergeNode>(inner).at(0);
  const auto& merge = static_cast<const EventMergeNode&>(inner.node(mergeId));
  CHECK(merge.inputCount() == 2); // the other is the live notes'
  // In to the clip, the clip and the live notes to the merge, the merge to the
  // instrument, and the strip's twelve from the instrument to the outputs; then the
  // instrument's seven controls, each its value source to a select to a sum to
  // the instrument, and a product of its controller and its depth into the
  // sum, and the controller node's two inputs (test_daw_instrument_controls.cpp).
  CHECK(inner.connections().size() == 16 + 7 * 6 + 2);
  CHECK(annotationsOf(song.session).size() == 11); // the transport, 5 a track
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. #7 Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. #171 riff: bar 9:1 at 15.000 s, 4 bars\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. #167 chorus: bar 5:3 at 8.438 s, 1.5 bars\n");

  // It sounds as a song that never had the clip.
  Song without;
  without.run("clip remove Bass 1");
  Song made;
  made.run("new"); // the unsaved-changes notice
  REQUIRE(made.run("new") == "new project\n");
  made.run("tempo 128");
  made.run("track add Bass " + made.font + " 33");
  made.run("track add Keys " + made.font);
  made.run("clip import Bass " + made.riff + " 9");
  made.run("clip import Keys " + made.hook + " 5:3 chorus");
  CHECK(bounced(without, "song.wav") == bounced(made, "song.wav"));

  CHECK(song.run("clip remove Keys chorus") == "removed clip chorus from Keys\n");
  CHECK(nodesOf<ClipNode>(trackGraph(song.session, 1)).empty());
  checkRefused(song, {"clip remove", "clip remove Bass", "clip remove Bass 2",
                      "clip remove Bass 1 2", "clip remove Keys 1",
                      "clip remove Drums 1"});
}

TEST_CASE("a clip is named by its name or its number, and a shared name lists the "
          "numbers") {
  Song song;
  checkRefused(song, {"clip move Bass riff 1"});
  CHECK(song.session.run("clip move Bass riff 1") ==
        "error: clip: 2 clips on Bass are named riff: 1, 2\n");
  CHECK(song.session.run("clip remove Bass 3") == "error: clip: Bass has no clip 3\n");
  CHECK(song.session.run("clip remove Bass verse") ==
        "error: clip: Bass has no clip named verse\n");
  song.run("clip import Bass " + song.hook + " 2 1");
  // A name comes first: clip "1" is the one named so, now second by start.
  CHECK(song.run("clip remove Bass 1") == "removed clip 1 from Bass\n");
  CHECK(song.run("clip remove Bass 1") == "removed clip riff from Bass\n");
  CHECK(song.run("clip remove Bass riff") == "removed clip riff from Bass\n");
}

// --- ids and the view data ---------------------------------------------------

namespace {

// "#4": a node's id as a command and the views write it.
std::string hashed(NodeId id) { return '#' + std::to_string(id); }

// The ids of the Song's tracks, Bass then Keys, and of their clips by start.
struct SongIds {
  std::string bass, keys, riff, late, chorus;
  explicit SongIds(const Session& session) {
    const auto tracks = trackNodes(session.workspace().graph());
    bass = hashed(tracks.at(0));
    keys = hashed(tracks.at(1));
    const auto bassClips = nodesOf<ClipNode>(trackGraph(session, 0));
    riff = hashed(bassClips.at(0));
    late = hashed(bassClips.at(1));
    chorus = hashed(nodesOf<ClipNode>(trackGraph(session, 1)).at(0));
  }
};

} // namespace

TEST_CASE("tracks and arrangement print each track's and each clip's id") {
  Song song;
  const SongIds ids(song.session);
  CHECK(song.run("tracks") ==
        "1. " + ids.bass + " Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. " + ids.keys + " Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. " + ids.bass + " Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. " + ids.riff + " riff: bar 1:1 at 0.000 s, 4 bars\n"
        "   2. " + ids.late + " riff: bar 9:1 at 15.000 s, 4 bars\n"
        "2. " + ids.keys + " Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. " + ids.chorus + " chorus: bar 5:3 at 8.438 s, 1.5 bars\n");
}

TEST_CASE("every command that takes a track or a clip accepts its id") {
  Song song;
  const SongIds ids(song.session);
  CHECK(song.run("track rename " + ids.bass + " Low") == "renamed track Bass to Low\n");
  CHECK(song.run("track move " + ids.keys + " 1") == "moved track Keys to 1\n");
  CHECK(song.run("track sound " + ids.bass + ' ' + song.font + " 0") ==
        "Low plays soundfont tone.sf2, preset 0:0\n");
  CHECK(song.run("clip move " + ids.bass + ' ' + ids.late + " 3") ==
        "moved clip riff on Low to 3:1\n");
  CHECK(song.run("clip import " + ids.keys + ' ' + song.riff + " 2 verse") ==
        "imported verse onto Keys at 2:1\n");
  CHECK(song.run("clip remove " + ids.keys + ' ' + ids.chorus) ==
        "removed clip chorus from Keys\n");
  // A name and a number still work beside an id.
  CHECK(song.run("clip remove Keys 1") == "removed clip verse from Keys\n");
  CHECK(song.run("track remove " + ids.bass) == "removed track Low\n");
  CHECK(song.run("tracks") == "1. " + ids.keys + " Keys: soundfont tone.sf2, preset "
                                                 "0:0, 0 clips\n");
}

TEST_CASE("an id never shifts when other tracks or clips are added, renamed, moved or "
          "removed") {
  Song song;
  const SongIds ids(song.session);
  song.run("track add Pad " + song.font);
  song.run("track rename Bass Low");
  song.run("track move Pad 1");
  song.run("clip import Low " + song.hook + " 1:2 early");
  song.run("clip remove Low 1"); // riff, the first by start
  song.run("clip remove Low early");
  CHECK(song.run("clip move " + ids.keys + ' ' + ids.chorus + " 7") ==
        "moved clip chorus on Keys to 7:1\n");
  CHECK(song.run("clip move Low " + ids.late + " 2") ==
        "moved clip riff on Low to 2:1\n");
  song.run("track remove Pad");
  CHECK(song.run("track rename " + ids.keys + " Lead") == "renamed track Keys to Lead\n");
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. " + ids.bass + " Low: soundfont tone.sf2, preset 0:33\n"
        "   1. " + ids.late + " riff: bar 2:1 at 1.875 s, 4 bars\n"
        "2. " + ids.keys + " Lead: soundfont tone.sf2, preset 0:0\n"
        "   1. " + ids.chorus + " chorus: bar 7:1 at 11.250 s, 1.5 bars\n");
}

TEST_CASE("an id that names nothing is an error that changes nothing") {
  Song song;
  const SongIds ids(song.session);
  const auto& graph = song.session.workspace().graph();
  const auto transport = hashed(transportNode(graph));
  const auto merge = hashed(nodesOf<EventMergeNode>(trackGraph(song.session, 0)).at(0));
  // A clip's id is its id inside its track's graph, so it means nothing
  // beside another track, or as a track.
  checkRefused(song, {"track rename #99 X", "track rename " + transport + " X",
                      "track rename # X", "track rename #x X", "track rename #-1 X",
                      "clip remove Bass #99", "clip remove Bass " + merge,
                      "clip move Keys " + ids.late + " 2",
                      "clip import #99 " + song.riff});
  CHECK(song.session.run("track rename #99 X") == "error: track: no track #99\n");
  // Only # and digits is an id; anything else is looked for as a name.
  CHECK(song.session.run("track rename #x X") == "error: track: no track named #x\n");
  CHECK(song.session.run("clip remove Bass " + merge) ==
        "error: clip: Bass has no clip " + merge + '\n');
}

TEST_CASE("a name of the id form is refused, so an id always means an id") {
  Song song;
  checkRefused(song, {"track add #7 " + song.font, "track rename Bass #7",
                      "clip import Bass " + song.riff + " 1 #3"});
  CHECK(song.session.run("track rename Bass #7") ==
        "error: track: #7 is an id, not a name\n");
  CHECK(song.session.run("clip import Bass " + song.riff + " 1 #3") ==
        "error: clip: #3 is an id, not a name\n");
  // A # with more than digits after it is a name, and names the track.
  CHECK(song.run("track rename Bass #1-bass") == "renamed track Bass to #1-bass\n");
  CHECK(song.run("track rename #1-bass Bass") == "renamed track #1-bass to Bass\n");
}

TEST_CASE("the session's view data holds what every view shows") {
  Song song;
  const auto tracks = trackNodes(song.session.workspace().graph());
  const auto view = song.session.view();
  REQUIRE(view.tempo);
  CHECK(*view.tempo == 128);
  CHECK_FALSE(view.transport.playing);
  REQUIRE(view.transport.position);
  CHECK(*view.transport.position == 0);
  REQUIRE(view.tracks.size() == 2);
  const auto& bass = view.tracks[0];
  CHECK(bass.id == tracks[0]);
  CHECK(bass.number == 1);
  CHECK(bass.name == "Bass");
  CHECK(bass.instrument == "soundfont tone.sf2, preset 0:33");
  REQUIRE(bass.clips.size() == 2);
  CHECK(bass.clips[1].id == nodesOf<ClipNode>(trackGraph(song.session, 0)).at(1));
  CHECK(bass.clips[1].number == 2);
  CHECK(bass.clips[1].name == "riff");
  CHECK(bass.clips[1].start == 32);
  CHECK(bass.clips[1].length == 16);
  CHECK(view.tracks[1].clips.at(0).start == 18);
  CHECK(view.tracks[1].clips.at(0).length == 6);
  CHECK(view.others.empty());
  CHECK(view.problems.empty());

  // A node the DAW does not know and a broken rule are in it too.
  auto& workspace = song.session.workspace();
  const auto stray =
      workspace.graph().addNode<ClipNode>(0.0, 4.0, std::vector<ClipNode::Entry>{});
  workspace.setAnnotation(stray, "daw.name", "stray");
  const auto broken = song.session.view();
  REQUIRE(broken.others.size() == 1);
  CHECK(broken.others[0].id == stray);
  CHECK(broken.others[0].kind == "clip");
  CHECK(broken.others[0].name == "stray");
  REQUIRE(broken.problems.size() == 1);
  CHECK(broken.problems[0].kind == daw::ProblemView::Kind::Violation);
  CHECK(broken.problems[0].track == kNoNode);
  CHECK(broken.problems[0].text == "clip stray: outside any track");
  CHECK(song.run("problems") == "violation: clip stray: outside any track\n");
  CHECK(song.run("tracks").ends_with("other: node " + std::to_string(stray) +
                                     ", a clip named stray\n"));
}

TEST_CASE("view prints the view data in one stable form") {
  Song song;
  const SongIds ids(song.session);
  // One note a beat, half a beat long, as notes() writes them.
  const auto noteLines = [](int count, int key) {
    std::string lines;
    for (int i = 0; i < count; ++i)
      lines += "    note number " + std::to_string(i + 1) + " start " +
               std::to_string(i) + " length 0.5 key " + std::to_string(key) +
               " velocity 100 channel 1\n";
    return lines;
  };
  // A track's controls at their resting values, its instrument's each with
  // the controller it carries.
  const std::string depthRange =
      " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n";
  std::string controls = "  control name \"volume\" units \"dB\" value 0"
                         " low -inf high 6\n"
                         "  control name \"pan\" units \"\" value 0 low -1 high 1\n"
                         "  control name \"mute\" units \"flag\" value off"
                         " low off high on\n";
  for (const auto& [name, units, value, range, controller, depth] :
       std::vector<std::array<std::string, 6>>{
           {"sustain", "flag", "off", "low off high on", "cc64", "1"},
           {"mod-wheel", "", "0", "low 0 high 127", "cc1", "127"},
           {"volume", "", "100", "low 0 high 127", "cc7", "127"},
           {"pan", "", "64", "low 0 high 127", "cc10", "127"},
           {"expression", "", "127", "low 0 high 127", "cc11", "127"},
           {"pitch-bend", "", "0", "low -8192 high 8191", "pitch-bend", "8192"},
           {"pressure", "", "0", "low 0 high 127", "pressure", "127"}})
    controls += "  control name \"instrument." + name + "\" units \"" + units +
                "\" value " + value + " " + range +
                "\n    modulator number 1 kind controller "
                "controller " + controller + " depth \"instrument." + name +
                ".mod1.depth\"\n  control name \"instrument." + name +
                ".mod1.depth\" units \"\" value " + depth + depthRange;
  CHECK(song.run("view") ==
        "tempo 128\n"
        "transport stopped position 0 loop off start 0 end 16\n"
        "signature bar 1 beat 0 numerator 4 denominator 4\n"
        "track " + ids.bass + " number 1 name \"Bass\" instrument \"soundfont tone.sf2, "
        "preset 0:33\" volume 0 pan 0 mute off solo off\n" + controls +
        "  clip " + ids.riff + " number 1 name \"riff\" start 0 length 16 offset 0 "
        "others 0\n" + noteLines(16, 60) +
        "  clip " + ids.late + " number 2 name \"riff\" start 32 length 16 offset 0 "
        "others 0\n" + noteLines(16, 60) +
        "track " + ids.keys + " number 2 name \"Keys\" instrument \"soundfont tone.sf2, "
        "preset 0:0\" volume 0 pan 0 mute off solo off\n" + controls +
        "  clip " + ids.chorus +
            " number 1 name \"chorus\" start 18 length 6 offset 0 others 0\n" +
        noteLines(6, 67));
  song.run("seek 2:2.5");
  auto& workspace = song.session.workspace();
  const auto stray =
      workspace.graph().addNode<ClipNode>(0.0, 4.0, std::vector<ClipNode::Entry>{});
  workspace.setAnnotation(stray, "daw.name", "a \"b\" \\c");
  const auto text = song.run("view");
  CHECK(text.find("transport stopped position 5.5 loop off start 0 end 16\n") !=
        std::string::npos);
  CHECK(text.find("other " + hashed(stray) + " kind clip name \"a \\\"b\\\" \\\\c\"\n") !=
        std::string::npos);
  CHECK(text.ends_with("violation text \"clip a \\\"b\\\" \\\\c: outside any track\"\n"));
  CHECK(song.run("view") == text);
  CHECK(song.session.run("view all") == "error: usage: view\n");

  Session empty;
  CHECK(empty.run("view") ==
        "tempo 120\ntransport stopped position 0 loop off start 0 end 16\n"
        "signature bar 1 beat 0 numerator 4 denominator 4\n");
}

TEST_CASE("the same commands on a new project mint the same ids") {
  Song first;
  Song second;
  CHECK(first.run("view") == second.run("view"));
  first.run("track add Pad " + first.font);
  second.run("track add Pad " + second.font);
  CHECK(first.run("tracks") == second.run("tracks"));
}

TEST_CASE("help lists every command with one line each") {
  Session session;
  const auto text = session.run("help");
  CHECK_FALSE(session.failed());
  std::istringstream lines(text);
  std::string line;
  std::vector<std::string> commands;
  while (std::getline(lines, line)) {
    CAPTURE(line);
    REQUIRE_FALSE(line.empty());
    // "track add <name> ...   what it does": the usage, two spaces, and what
    // it does. The command is the usage's words before the first argument.
    const auto gap = line.find("  ");
    REQUIRE(gap != std::string::npos);
    CHECK(line.find_first_not_of(' ', gap) != std::string::npos);
    std::istringstream words(line.substr(0, gap));
    std::string word, command;
    while (words >> word && word[0] != '<' && word[0] != '[') {
      if (!command.empty()) command += ' ';
      command += word;
    }
    commands.push_back(command);
    // Each one is a command the session knows.
    // With no sound device, so `play` opens none.
    Session::Options silent;
    silent.device = {};
    CHECK(Session(silent).run(command).find("unknown command") == std::string::npos);
  }
  for (const auto* expected :
       {"new", "open", "save", "quit", "play", "stop", "seek", "status", "tempo",
        "track add", "track rename",
        "track move", "track remove", "track sound", "track volume", "track pan",
        "track mute", "track solo", "clip import", "clip move", "clip remove",
        "clip new", "clip rename", "clip copy", "clip split", "clip trim", "tracks",
        "arrangement", "mixer", "problems", "view", "bounce", "help", "undo", "redo",
        "gesture", "notes", "note add", "note move", "note resize",
        "note velocity", "note remove", "audition"}) {
    CAPTURE(expected);
    CHECK(std::count(commands.begin(), commands.end(), expected) == 1);
  }
  CHECK(session.run("help me") == "error: usage: help\n");
}

TEST_CASE("track and clip list their commands when the second word is not one") {
  Session session;
  CHECK(session.run("track fly") ==
        "error: usage: track add|rename|move|remove|sound|volume|pan|mute|solo ...\n");
  CHECK(session.run("clip") ==
        "error: usage: clip import|new|move|rename|copy|split|trim|remove ...\n");
}

// --- undo and redo -------------------------------------------------------------

namespace {

// What undo must give back: everything the views show, the saved bytes and
// the bounce.
struct State {
  std::string view, file;
  std::vector<std::uint8_t> sound;
  bool operator==(const State&) const = default;
};

State stateOf(Song& song) {
  return {song.run("view"), saved(song), bounced(song, "state.wav")};
}

} // namespace

TEST_CASE("undo gives back the views, the saved bytes and the bounce from before each "
          "command, and redo those from after it") {
  Song song;
  const auto other = song.folder.write("other.sf2", steadyFont(8000, 0));
  for (const auto& command : std::vector<std::string>{
           "tempo 140", "track add Pad " + song.font + " 33", "track rename Bass Low",
           "track move Keys 1", "clip import Keys " + song.riff + " 3 verse",
           "clip move Low 2 7", "clip remove Low 1", "track sound Keys " + other + " 0",
           "track sound Low " + song.font + " 0", "track remove Pad", "track remove Low",
           "track remove Keys"}) {
    CAPTURE(command);
    const auto before = stateOf(song);
    song.run(command);
    const auto after = stateOf(song);
    CHECK(after != before);
    CHECK(song.run("undo") == "undid " + command + '\n');
    CHECK(stateOf(song) == before);
    CHECK(song.run("redo") == "redid " + command + '\n');
    CHECK(stateOf(song) == after);
  }
  // All the way back to the song, and forwards again.
  for (int i = 0; i < 12; ++i) song.run("undo");
  CHECK(song.run("tracks") ==
        "1. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  for (int i = 0; i < 12; ++i) song.run("redo");
  CHECK(song.run("tracks") == "no tracks\n");
}

TEST_CASE("an undone track remove gives the track back with the same ids, and its "
          "soundfont is not read again") {
  Song song;
  const auto before = stateOf(song);
  const auto* font = &fontOf(song.session, 0);
  CHECK(song.run("track remove Bass") == "removed track Bass\n");
  // Neither track could read its file again now.
  std::filesystem::remove(song.folder.path / "tone.sf2");
  CHECK(song.run("undo") == "undid track remove Bass\n");
  CHECK(stateOf(song) == before);
  CHECK(&fontOf(song.session, 0) == font);
  CHECK(fontOf(song.session, 0).ready());
  CHECK(song.run("problems") == "no problems\n");
}

TEST_CASE("clip remove takes several clips, on one track or several, as one step of "
          "undo") {
  Song song;
  const SongIds ids(song.session);
  const auto before = stateOf(song);
  // Every clip is named as the arrangement printed it before the command: Bass's
  // clip 2 is the late riff, though it is the first left once clip 1 goes.
  CHECK(song.run("clip remove Bass 1 Keys chorus Bass 2") ==
        "removed clip riff from Bass\n"
        "removed clip chorus from Keys\n"
        "removed clip riff from Bass\n");
  CHECK(song.run("tracks") ==
        "1. " + ids.bass + " Bass: soundfont tone.sf2, preset 0:33, 0 clips\n"
        "2. " + ids.keys + " Keys: soundfont tone.sf2, preset 0:0, 0 clips\n");
  const auto after = stateOf(song);
  CHECK(song.run("undo") == "undid clip remove Bass 1 Keys chorus Bass 2\n");
  CHECK(stateOf(song) == before);
  CHECK(song.run("redo") == "redid clip remove Bass 1 Keys chorus Bass 2\n");
  CHECK(stateOf(song) == after);
  song.run("undo");

  // By id, as the window sends it; the reply is the single remove's, once a clip.
  CHECK(song.run("clip remove " + ids.bass + ' ' + ids.late + ' ' + ids.keys + ' ' +
                 ids.chorus) ==
        "removed clip riff from Bass\nremoved clip chorus from Keys\n");
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. " + ids.bass + " Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. " + ids.riff + " riff: bar 1:1 at 0.000 s, 4 bars\n"
        "2. " + ids.keys + " Keys: soundfont tone.sf2, preset 0:0\n"
        "   no clips\n");
  song.run("undo");
  CHECK(stateOf(song) == before);

  // A refusal removes none of them: a clip short of its track, one not there,
  // and one named twice, by its number and its id.
  checkRefused(song, {"clip remove Bass 1 Keys", "clip remove Bass 1 Keys 2",
                      "clip remove Bass 1 Drums 1", "clip remove Bass 1 Bass 1",
                      "clip remove Bass 1 " + ids.bass + ' ' + ids.riff});
  CHECK(song.session.run("clip remove Bass 1 Keys") ==
        "error: usage: clip remove <track> <clip> [<track> <clip>]...\n");
  CHECK(song.session.run("clip remove Bass 2 Keys 1 Bass " + ids.late) ==
        "error: clip: riff on Bass is named twice\n");
  CHECK(stateOf(song) == before);
}

TEST_CASE("a redone track add or track sound gives back the same soundfont node, and "
          "its file is not read again") {
  Song song;
  const auto other = song.folder.write("other.sf2", steadyFont(8000, 0));
  song.run("track add Pad " + other);
  song.run("track sound Keys " + other);
  const auto after = stateOf(song);
  const auto* pad = &fontOf(song.session, 2);
  const auto* keys = &fontOf(song.session, 1);
  song.run("undo");
  song.run("undo");
  std::filesystem::remove(song.folder.path / "other.sf2");
  CHECK(song.run("redo") == "redid track add Pad " + other + '\n');
  CHECK(song.run("redo") == "redid track sound Keys " + other + '\n');
  CHECK(&fontOf(song.session, 2) == pad);
  CHECK(&fontOf(song.session, 1) == keys);
  CHECK(stateOf(song) == after);
  CHECK(song.run("problems") == "no problems\n");
}

TEST_CASE("undo and redo say what they undid and redid, or that there is nothing") {
  Session session;
  CHECK(session.run("undo") == "nothing to undo\n");
  CHECK_FALSE(session.failed());
  CHECK(session.run("redo") == "nothing to redo\n");
  CHECK_FALSE(session.failed());
  // Neither a view, a tempo set to the tempo it was, nor the playhead is a step.
  session.run("tempo 120");
  session.run("seek 3");
  session.run("tracks");
  CHECK(session.run("undo") == "nothing to undo\n");

  CHECK(session.run("tempo 90") == "tempo 90\n");
  CHECK(session.run("tempo   100 ") == "tempo 100\n");
  CHECK(session.run("undo") == "undid tempo   100\n");
  CHECK(session.run("tempo") == "tempo 90\n");
  CHECK(session.run("undo") == "undid tempo 90\n");
  CHECK(session.run("undo") == "nothing to undo\n");
  CHECK(session.run("redo") == "redid tempo 90\n");
  // A view and a failed command leave what can be redone.
  session.run("tracks");
  CHECK(session.run("tempo 0").rfind("error: ", 0) == 0);
  CHECK(session.run("redo") == "redid tempo   100\n");
  CHECK(session.run("redo") == "nothing to redo\n");
  // A new command drops it.
  session.run("undo");
  session.run("tempo 60");
  CHECK(session.run("redo") == "nothing to redo\n");
  CHECK(session.run("tempo") == "tempo 60\n");
  // The playhead stays where the user put it.
  CHECK(session.run("status") == "bar 3:1, tempo 60, stopped\n");

  CHECK(session.run("undo now") == "error: usage: undo\n");
  CHECK(session.run("redo now") == "error: usage: redo\n");
}

TEST_CASE("a command that fails halfway leaves the saved bytes and the journal as they "
          "were") {
  Song song;
  song.folder.write("not-a-font.sf2", {'R', 'I', 'F', 'F', 0, 0, 0, 0});
  song.run("track rename Bass Low");
  const auto before = stateOf(song);
  const auto shape = fingerprint(song.session);
  // track sound takes the old soundfont node out before the new one reads its
  // file; the batch puts it back.
  CHECK(song.session.run("track sound Low " + song.folder.quoted("not-a-font.sf2"))
            .rfind("error: ", 0) == 0);
  CHECK(song.session.run("track sound Low " + song.font + " 5:9") ==
        "error: soundfont: no preset at bank 5 program 9\n");
  CHECK(stateOf(song) == before);
  CHECK(fingerprint(song.session) == shape);
  CHECK(song.run("undo") == "undid track rename Bass Low\n");
  CHECK(song.session.run("track rename Drums X") ==
        "error: track: no track named Drums\n");
  CHECK(song.run("redo") == "redid track rename Bass Low\n");
}

TEST_CASE("new and open start with nothing to undo") {
  Song song;
  song.run("save " + song.folder.quoted("song.modular"));
  CHECK(song.run("new") == "new project\n");
  CHECK(song.run("undo") == "nothing to undo\n");
  song.run("tempo 99");
  song.run("open " + song.folder.quoted("song.modular")); // the notice
  CHECK(song.run("open " + song.folder.quoted("song.modular")) ==
        "opened " + (song.folder.path / "song.modular").string() + '\n');
  CHECK(song.run("undo") == "nothing to undo\n");
  CHECK(song.run("redo") == "nothing to redo\n");
}

TEST_CASE("undoing back to the saved state reads as saved") {
  Song song;
  song.run("save " + song.folder.quoted("song.modular"));
  song.run("tempo 140");
  song.run("track rename Bass Low");
  song.run("undo");
  song.run("undo");
  CHECK(song.run("new") == "new project\n");

  Song past;
  past.run("save " + past.folder.quoted("song.modular"));
  past.run("undo"); // takes the last clip import back, past the save
  CHECK(past.run("new").rfind("notice: unsaved changes", 0) == 0);
  past.run("redo");
  CHECK(past.run("new") == "new project\n");

  // The same from the state Open gave.
  Song opened;
  opened.run("save " + opened.folder.quoted("song.modular"));
  opened.run("open " + opened.folder.quoted("song.modular"));
  opened.run("track remove Keys");
  opened.run("undo");
  CHECK(opened.run("new") == "new project\n");
}

TEST_CASE("the violations and warnings print after undo and redo") {
  Song song;
  // A stray clip added around the journal, as another tool would; the edit
  // outside a batch empties the journal, so the steps below start after it.
  auto& workspace = song.session.workspace();
  const auto stray =
      workspace.graph().addNode<ClipNode>(0.0, 4.0, std::vector<ClipNode::Entry>{});
  workspace.setAnnotation(stray, "daw.name", "stray");
  const std::string problem = "violation: clip stray: outside any track\n";
  CHECK(song.run("tempo 140") == "tempo 140\n" + problem);
  CHECK(song.run("undo") == "undid tempo 140\n" + problem);
  CHECK(song.run("redo") == "redid tempo 140\n" + problem);
  CHECK(song.run("redo") == "nothing to redo\n");
}

// --- scripts -----------------------------------------------------------------

TEST_CASE("a script runs each line, skips blanks and comments, and goes on after a "
          "failure") {
  Folder folder;
  const auto font = folder.write("tone.sf2", toneFont());
  std::istringstream script("# a song\n"
                            "\n"
                            "tempo 90\r\n"
                            "   # indented comment\n"
                            "track add Bass " + font + "\n"
                            "dance\n"
                            "   \t\n"
                            "tracks\n");
  std::ostringstream out;
  Session session;
  CHECK_FALSE(daw::runScript(session, script, out));
  CHECK(out.str() == "tempo 90\n"
                     "added track Bass\n"
                     "error: unknown command: dance\n"
                     "1. #7 Bass: soundfont tone.sf2, preset 0:0, 0 clips\n");

  std::istringstream good("tempo 100\ntracks");
  std::ostringstream quiet;
  CHECK(daw::runScript(session, good, quiet));
  CHECK(quiet.str() ==
        "tempo 100\n1. #7 Bass: soundfont tone.sf2, preset 0:0, 0 clips\n");
  std::istringstream empty("");
  CHECK(daw::runScript(session, empty, quiet));
}

TEST_CASE("the session says whether the last command failed") {
  Session session;
  session.run("dance");
  CHECK(session.failed());
  session.run("tempo");
  CHECK_FALSE(session.failed());
  session.run("tempo 0");
  CHECK(session.failed());
  session.run("");
  CHECK_FALSE(session.failed());
}


TEST_CASE("a byte order mark before a script's first line does not reach the command") {
  Session session;
  std::istringstream script("\xEF\xBB\xBFtempo 90\n");
  std::ostringstream out;
  CHECK(daw::runScript(session, script, out));
  CHECK(out.str() == "tempo 90\n");
  // Before a comment, too; and only at the very start.
  std::istringstream commented("\xEF\xBB\xBF# a song\ntempo 91\n\xEF\xBB\xBFtempo 92\n");
  std::ostringstream again;
  CHECK_FALSE(daw::runScript(session, commented, again));
  CHECK(again.str().rfind("tempo 91\nerror: unknown command: ", 0) == 0);

  std::string line = "\xEF\xBB\xBF";
  daw::dropByteOrderMark(line);
  CHECK(line.empty());
  line = "tempo \xEF\xBB\xBF";
  daw::dropByteOrderMark(line);
  CHECK(line == "tempo \xEF\xBB\xBF");
}

TEST_CASE("quit ends a script, also with unsaved changes, after the notice") {
  Session session;
  std::istringstream script("tempo 90\nquit\ntempo 50\n");
  std::ostringstream out;
  CHECK(daw::runScript(session, script, out));
  CHECK(out.str() ==
        "tempo 90\nnotice: unsaved changes; repeat quit to quit without saving\n");
  CHECK(session.quitting());
  CHECK(session.run("tempo") == "tempo 90\n");

  Session saved;
  std::istringstream clean("quit\ntempo 50\n");
  std::ostringstream quiet;
  CHECK(daw::runScript(saved, clean, quiet));
  CHECK(quiet.str().empty());
  CHECK(saved.quitting());
  CHECK(saved.run("tempo") == "tempo 120\n");
}

TEST_CASE("status says where the playhead is, the tempo, and playing or stopped") {
  Player player;
  CHECK(player.run("status") == "bar 1:1, tempo 120, stopped\n");
  CHECK(player.run("seek 9:3") == "at bar 9:3\n");
  CHECK(player.run("tempo 128") == "tempo 128\n");
  CHECK(player.run("status") == "bar 9:3, tempo 128, stopped\n");
  CHECK(player.session.run("seek 0") ==
        "error: position: must be a bar, or bar:beat, counted from 1: 0\n");
  CHECK(player.session.run("seek") == "error: usage: seek <position>\n");
  CHECK(player.run("play") == "playing from bar 9:3\n");
  CHECK(player.run("status") == "bar 9:3, tempo 128, playing\n");
  CHECK(player.run("play") == "already playing\n");
}

TEST_CASE("play, stop and play again sound as the bounce of the same passages") {
  Player player;
  // One note per beat, each half a beat long. After 65000 frames the third
  // note has ended and released, so playing on from there is the bounce.
  player.song(notes(8));
  CHECK(player.run("play") == "playing from bar 1:1\n");
  player.steps(130);
  CHECK(player.run("stop") == "stopped at bar 1:3.708\n");
  // The device stays on: Stop does not close it, nor Play open it again.
  CHECK(player.heard->finished == 0);
  // Stopped, the project runs on and the song does not: nothing rings, so a
  // block of silence is heard.
  CHECK_FALSE(player.session.step());
  CHECK(player.run("status") == "bar 1:3.708, tempo 120, stopped\n");
  // The position after Stop is where the next Play starts.
  CHECK(player.run("play") == "playing from bar 1:3.708\n");
  player.steps(200);
  player.run("stop");
  CHECK(player.heard->rate == 48000);
  CHECK(player.heard->maxBlock == 500);
  CHECK(player.heard->opened == 1);

  const auto left = bounced(player.session, 0), right = bounced(player.session, 1);
  REQUIRE(player.heard->left.size() == 165500);
  REQUIRE(left.size() > 165000);
  CHECK(sounding(player.heard->left, 100, 12000));
  const auto& heard = *player.heard;
  for (const auto& [played, song] :
       {std::pair{&heard.left, &left}, {&heard.right, &right}}) {
    CHECK(std::equal(played->begin(), played->begin() + 65000, song->begin()));
    CHECK(silent(*played, 65000, 65500));
    CHECK(std::equal(played->begin() + 65500, played->end(), song->begin() + 65000));
  }
}

TEST_CASE("a seek while playing releases the held note and plays on from the new beat") {
  Player player;
  // A note held for eight beats, and one at beat 16.
  player.song(miditest::midiFile(
      {miditest::noteOn(0, 60, 127), miditest::noteOff(3840, 60),
       miditest::noteOn(7680, 64, 127), miditest::noteOff(7920, 64)},
      480 * 17));
  player.run("play");
  player.steps(50);
  REQUIRE(sounding(player.heard->left, 100, 25000));
  // Bar 4:2.5 is beat 13.5, two and a half beats, 60000 frames, before the
  // second note.
  CHECK(player.run("seek 4:2.5") == "at bar 4:2.5\n");
  CHECK(player.run("status") == "bar 4:2.5, tempo 120, playing\n");
  player.steps(200);
  const auto& heard = player.heard->left;
  CHECK(silent(heard, 25000 + 2000, 25000 + 60000));
  const auto left = bounced(player.session, 0);
  // The second note and its release, as the bounce plays them.
  REQUIRE(left.size() > 16 * 24000 + 20000);
  CHECK(std::equal(heard.begin() + 85000, heard.begin() + 105000,
                   left.begin() + 16 * 24000));
  CHECK(sounding(heard, 85000 + 100, 85000 + 5000));
}

TEST_CASE("a tempo change while playing moves later notes by the anchor's beat and cuts "
          "no held note") {
  Player player;
  player.song(notes(4, 60, 127));
  player.run("play");
  // 5000 frames in, beat 0.2083, the first note is held until beat 0.5.
  player.steps(10);
  CHECK(player.run("tempo 60") == "tempo 60\n");
  player.steps(100);
  // From the tempo anchor at frame 5000 a beat is 48000 frames: the note
  // ends at 5000 + 0.2917 * 48000 = 19000 and the next starts at
  // 5000 + 0.7917 * 48000 = 43000.
  const auto& heard = player.heard->left;
  CHECK(sounding(heard, 100, 19000));
  CHECK(silent(heard, 21000, 43000));
  CHECK(heard[43000 + 50] != 0.0f);
  CHECK(player.run("status") == "bar 1:2.25, tempo 60, playing\n");
}

TEST_CASE("while playing, every command runs but new, open and bounce, which answer "
          "stop before editing") {
  Player player;
  player.song(notes(4));
  const auto font = player.folder.quoted("steady.sf2");
  const auto midi = player.folder.quoted("song.mid");
  const auto tracks = player.run("tracks");
  const auto arrangement = player.run("arrangement");
  player.run("play");
  player.steps(3);
  const auto before = fingerprint(player.session);
  for (const auto& refused : std::vector<std::string>{
           "new", "open " + player.folder.quoted("song.modular"),
           "bounce " + player.folder.quoted("song.wav")}) {
    CAPTURE(refused);
    CHECK(player.session.run(refused) == "error: stop before editing\n");
    CHECK(fingerprint(player.session) == before);
  }
  CHECK_FALSE(std::filesystem::exists(player.folder.path / "song.wav"));
  // A command that is not one fails as it does when stopped.
  CHECK(player.session.run("frobnicate") == "error: unknown command: frobnicate\n");
  CHECK(player.session.run("track").rfind("error: usage: track ", 0) == 0);
  CHECK(fingerprint(player.session) == before);
  CHECK(player.run("tracks") == tracks);
  CHECK(player.run("arrangement") == arrangement);
  CHECK(player.run("tempo") == "tempo 120\n");
  CHECK(player.run("seek 2") == "at bar 2:1\n");
  CHECK(player.run("tempo 90") == "tempo 90\n");
  CHECK(player.run("status") == "bar 2:1, tempo 90, playing\n");
  CHECK(player.run("view").find("tempo 90\n"
                                "transport playing position 4 loop off start 0 end 16 "
                                "level ") == 0);
  CHECK(player.session.view().transport.playing);
  player.steps(3);
  // Every edit runs, and says what it says when stopped.
  CHECK(player.run("track add Other " + font) == "added track Other\n");
  CHECK(player.run("clip import Other " + midi + " 3 second") ==
        "imported second onto Other at 3:1\n");
  CHECK(player.run("track rename Other Keys") == "renamed track Other to Keys\n");
  CHECK(player.run("track move Keys 1") == "moved track Keys to 1\n");
  CHECK(player.run("clip move Keys second 5") == "moved clip second on Keys to 5:1\n");
  CHECK(player.run("track sound Keys " + font) ==
        "Keys plays soundfont steady.sf2, preset 0:0\n");
  CHECK(player.run("undo") == "undid track sound Keys " + font + "\n");
  CHECK(player.run("redo") == "redid track sound Keys " + font + "\n");
  CHECK(player.run("clip remove Keys second") == "removed clip second from Keys\n");
  CHECK(player.run("track remove Keys") == "removed track Keys\n");
  player.steps(3);
  CHECK(player.run("status").ends_with(", tempo 90, playing\n"));
  CHECK(player.run("tracks") == tracks);
  player.run("stop");
}

TEST_CASE("the project graph gains no node from playing") {
  Player player;
  player.song(notes(4));
  const auto before = fingerprint(player.session);
  player.run("play");
  player.steps(20);
  player.run("stop");
  player.run("seek 1");
  CHECK(fingerprint(player.session) == before);
}

TEST_CASE("play refuses a project with no timer or no main output, and says why") {
  Player player;
  auto& workspace = player.session.workspace();
  workspace.deleteNodeWithConnections(nodesOf<MainOutputNode>(workspace.graph()).at(0));
  CHECK(player.session.run("play") ==
        "error: play: the project needs exactly one timer and one main output\n");
  CHECK(player.run("status") == "bar 1:1, tempo 120, stopped\n");
  CHECK(player.heard->rate == 0);
}

TEST_CASE("play without a sound device says so") {
  Session session(Session::Options{512, {}, true});
  CHECK(session.run("play") == "error: play: there is no sound device\n");
  CHECK(session.run("status") == "bar 1:1, tempo 120, stopped\n");
#ifndef _WIN32
  // Real sound is Windows only.
  Session plain;
  CHECK(plain.run("play") == "error: play: there is no sound device\n");
#endif
}

TEST_CASE("a device that cannot open leaves the session stopped") {
  Session session(Session::Options{
      512,
      [](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        throw std::runtime_error("audio output: open failed");
      },
      true});
  CHECK(session.run("play") == "error: audio output: open failed\n");
  CHECK(session.run("status") == "bar 1:1, tempo 120, stopped\n");
}

TEST_CASE("a device failure stops playback and the next reply prints its message") {
  Player player;
  player.song(notes(4));
  player.heard->failAfter = 3;
  player.run("play");
  player.steps(3);
  CHECK_FALSE(player.session.step());
  CHECK(player.run("status") ==
        "playback stopped: test device: unplugged\nbar 1:1.083, tempo 120, stopped\n");
  CHECK(player.run("status") == "bar 1:1.083, tempo 120, stopped\n");
  // A failed device has nothing to play out.
  CHECK(player.heard->finished == 0);
  // Nothing is held: Play can start again, and edits work.
  CHECK(player.run("tempo 100") == "tempo 100\n");
  // The failed device closed; the next Play opens it again.
  CHECK(player.run("device") ==
        "sound device always on, closed: test device: unplugged\n");
  player.heard->failAfter = std::numeric_limits<std::size_t>::max();
  CHECK(player.run("play") == "playing from bar 1:1.083\n");
  CHECK(player.heard->opened == 2);
  player.steps(2);
}

TEST_CASE("the sound device stays on: Play and Stop neither open nor close it") {
  Player player;
  player.song(notes(8));
  CHECK(player.run("device") == "sound device always on, closed\n");
  // A program opens it as it starts.
  player.session.openDevice();
  CHECK(player.heard->opened == 1);
  CHECK(player.run("device") == "sound device always on, open\n");
  for (int i = 0; i < 3; ++i) {
    player.run("play");
    player.steps(4);
    player.run("stop");
  }
  CHECK(player.heard->opened == 1);
  CHECK(player.heard->finished == 0);
  CHECK(player.run("device") == "sound device always on, open\n");
  // quit closes it, once what it queued has played out.
  player.run("save " + player.folder.quoted("song.modular"));
  CHECK(player.run("quit").empty());
  CHECK(player.heard->finished == 1);
}

TEST_CASE("a sound device set to open at play opens at each Play and closes once quiet "
          "after Stop") {
  Player player;
  player.song(notes(8));
  CHECK(player.run("device always-on off") == "sound device opens at play, closed\n");
  // Off, a program's start opens nothing.
  player.session.openDevice();
  CHECK(player.heard->opened == 0);
  player.run("play");
  CHECK(player.run("device") == "sound device opens at play, open\n");
  player.steps(4);
  player.run("stop");
  // The held note is released at the next block and rings for a millisecond;
  // once the main output has been quiet for a tenth of a second, ten blocks
  // after that one, the device closes.
  CHECK(player.run("device") == "sound device opens at play, open\n");
  CHECK(stepsUntilClosed(player) == 12);
  CHECK(player.heard->finished == 1);
  CHECK(player.heard->left.size() == 2000 + 11 * 500);
  CHECK(player.run("device") == "sound device opens at play, closed\n");
  player.run("play");
  player.steps(4);
  CHECK(player.heard->opened == 2);
  // Turned on while playing, it stays open at Stop.
  CHECK(player.run("device always-on on") == "sound device always on, open\n");
  player.run("stop");
  CHECK(stepsUntilClosed(player) == 20);
  CHECK(player.heard->finished == 1);
  CHECK(player.run("device") == "sound device always on, open\n");
  // Turned off while stopped and quiet, it closes at once; on again, it opens.
  CHECK(player.run("device always-on off") == "sound device opens at play, closed\n");
  CHECK(player.heard->finished == 2);
  CHECK(player.run("device always-on on") == "sound device always on, open\n");
  CHECK(player.heard->opened == 3);
  CHECK(player.session.run("device always-on") ==
        "error: usage: device [always-on on|off]\n");
  // The setting is the session's, not the project's: undo passes it by.
  CHECK(player.run("undo").rfind("undid clip import ", 0) == 0);
}

TEST_CASE("the song waits for a device not yet running, and starts at the playhead") {
  Player player;
  player.song(notes(8));
  player.heard->running = false;
  CHECK(player.run("play") == "playing from bar 1:1\n");
  player.steps(3);
  // Silence while the device starts, and the playhead has not moved.
  CHECK(player.heard->left.size() == 1500);
  CHECK(silent(player.heard->left, 0, 1500));
  CHECK(player.run("status") == "bar 1:1, tempo 120, playing\n");
  player.heard->running = true;
  player.steps(130);
  CHECK(player.run("stop") == "stopped at bar 1:3.708\n");
  // After the silence, the song from its first sample: the first note whole.
  const auto left = bounced(player.session, 0);
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 1500 + 65000);
  CHECK(sounding(heard, 1600, 12000));
  CHECK(std::equal(heard.begin() + 1500, heard.end(), left.begin()));
}

TEST_CASE("while playing, the playhead is the beat heard, behind the device's queue") {
  Player player;
  player.song(notes(8));
  player.heard->queued = 4;
  player.run("play");
  player.steps(10);
  // Ten blocks of 500 frames made, four still queued: the device plays the
  // seventh, which began 3000 frames in, an eighth of a beat.
  CHECK(player.run("status") == "bar 1:1.125, tempo 120, playing\n");
  CHECK(player.session.view().transport.position == 0.125);
  // Stop halts the timeline at the beat made. The device plays out what it
  // holds, the song up to that beat, and the playhead goes on with it.
  CHECK(player.run("stop") == "stopped at bar 1:1.208\n");
  CHECK(player.run("status") == "bar 1:1.125, tempo 120, stopped\n");
  CHECK(player.session.view().transport.position == 0.125);
  CHECK_FALSE(player.session.view().transport.playing);
  player.stoppedSteps(1);
  CHECK(player.run("status") == "bar 1:1.146, tempo 120, stopped\n");
  // Once the device plays a block made after Stop, the playhead is where the
  // timeline stopped, and stays.
  player.stoppedSteps(3);
  CHECK(player.run("status") == "bar 1:1.208, tempo 120, stopped\n");
  player.stoppedSteps(3);
  CHECK(player.run("status") == "bar 1:1.208, tempo 120, stopped\n");
  CHECK(player.heard->dropped == 0);
  // With nothing queued, the beat heard is the beat made.
  player.heard->queued = 0;
  CHECK(player.run("play") == "playing from bar 1:1.208\n");
  player.steps(2);
  CHECK(player.run("status") == "bar 1:1.25, tempo 120, playing\n");
}

TEST_CASE("a seek while playing drops what the device holds: the beat sought is heard "
          "next, and the playhead is there at once") {
  Player player;
  player.song(notes(8));
  player.heard->queued = 4;
  player.run("play");
  player.steps(10);
  CHECK(player.run("status") == "bar 1:1.125, tempo 120, playing\n");
  // Ten blocks of 500 frames made, four still held: the device drops those
  // four at the seek, as at Stop, so the first 3000 frames are all of the
  // song before it that is heard.
  CHECK(player.run("seek 2") == "at bar 2:1\n");
  CHECK(player.heard->dropped == 1);
  const auto& heard = player.heard->left;
  CHECK(heard.size() == 3000);
  // The playhead is the beat sought at once, and stays there until the device
  // plays the first block made from it, then goes on from there.
  CHECK(player.run("status") == "bar 2:1, tempo 120, playing\n");
  CHECK(player.session.view().transport.position == 4);
  player.steps(4);
  CHECK(player.run("status") == "bar 2:1, tempo 120, playing\n");
  player.steps(2);
  CHECK(player.run("status") == "bar 2:1.042, tempo 120, playing\n");
  // What is heard after the seek is the song from bar 2, as the bounce plays
  // it, once the note the seek released has ended, within a millisecond.
  player.steps(40);
  REQUIRE(heard.size() == 3000 + 46 * 500);
  const auto left = bounced(player.session, 0);
  CHECK(std::equal(heard.begin(), heard.begin() + 3000, left.begin()));
  CHECK(std::equal(heard.begin() + 3000 + 100, heard.end(),
                   left.begin() + 4 * 24000 + 100));
  // Stop halts the timeline at the beat made, and drops nothing more.
  CHECK(player.run("stop") == "stopped at bar 2:1.958\n");
  CHECK(player.heard->dropped == 1);
  // Stopped before the first block after a seek is heard, the playhead is the
  // beat sought until the device plays it, then goes on to where the timeline
  // stopped.
  player.run("play");
  player.steps(10);
  player.run("seek 3");
  player.steps(2);
  CHECK(player.run("stop") == "stopped at bar 3:1.042\n");
  CHECK(player.run("status") == "bar 3:1, tempo 120, stopped\n");
  player.stoppedSteps(4);
  CHECK(player.run("status") == "bar 3:1.042, tempo 120, stopped\n");
  // A seek while stopped moves the playhead at once, whatever the device holds.
  player.run("play");
  player.steps(10);
  player.run("stop");
  CHECK(player.run("seek 5") == "at bar 5:1\n");
  CHECK(player.run("status") == "bar 5:1, tempo 120, stopped\n");
}

TEST_CASE("stop plays out what the device holds, and the next play starts at the beat "
          "made") {
  Player player;
  player.song(notes(8));
  const auto left = bounced(player.session, 0);
  player.heard->queued = 4;
  CHECK(player.run("play") == "playing from bar 1:1\n");
  // 52 blocks made, four still held: the device plays the 49th, which begins
  // at beat 1, on the second note.
  player.steps(52);
  CHECK(player.run("status") == "bar 1:2, tempo 120, playing\n");
  // The timeline stops at the beat made, 26000 frames in. What the device
  // holds is the song up to there: nothing is dropped, and the playhead goes
  // on with what is heard.
  CHECK(player.run("stop") == "stopped at bar 1:2.083\n");
  CHECK(player.run("status") == "bar 1:2, tempo 120, stopped\n");
  CHECK(player.heard->dropped == 0);
  CHECK(player.heard->finished == 0);
  CHECK(player.run("device") == "sound device always on, open\n");
  player.stoppedSteps(4);
  CHECK(player.run("status") == "bar 1:2.083, tempo 120, stopped\n");

  // The song to the stop, then the second note's release, which rings out
  // within a millisecond.
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 28000);
  CHECK(std::equal(heard.begin(), heard.begin() + 26000, left.begin()));
  CHECK(sounding(heard, 26000, 26010));
  CHECK(silent(heard, 26100, 28000));

  // The next Play starts at the beat made: the second note began before it,
  // so nothing sounds until the third, heard as the bounce plays it.
  player.heard->queued = 0;
  CHECK(player.run("play") == "playing from bar 1:2.083\n");
  player.steps(50);
  REQUIRE(heard.size() == 28000 + 25000);
  CHECK(silent(heard, 28000, 50000));
  CHECK(std::equal(heard.begin() + 50000, heard.end(), left.begin() + 48000));
  CHECK(sounding(heard, 50100, 53000));
}

TEST_CASE("with the loop on, stop halts on the lap the beat made is on, and the playhead "
          "goes round the wrap with what is heard") {
  Player player;
  player.song(notes(8));
  const auto left = bounced(player.session, 0);
  CHECK(player.run("loop 1 2 on") == "loop bar 1:1 to bar 2:1, on\n");
  player.heard->queued = 4;
  player.run("play");
  // 194 blocks made: the beat made wrapped at beat 4, frame 96000, to beat
  // 0.042, but the device plays the 191st, at beat 3.958.
  player.steps(194);
  CHECK(player.run("status") == "bar 1:4.958, tempo 120, playing\n");
  CHECK(player.run("stop") == "stopped at bar 1:1.042\n");
  CHECK(player.run("status") == "bar 1:4.958, tempo 120, stopped\n");
  player.stoppedSteps(2);
  CHECK(player.run("status") == "bar 1:1, tempo 120, stopped\n");
  player.stoppedSteps(2);
  CHECK(player.run("status") == "bar 1:1.042, tempo 120, stopped\n");
  // Everything made was heard: the lap, the wrap, then the first note's
  // release.
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 99000);
  CHECK(std::equal(heard.begin(), heard.begin() + 96000, left.begin()));
  CHECK(std::equal(heard.begin() + 96000, heard.begin() + 97000, left.begin()));
  CHECK(sounding(heard, 97000, 97010));
  CHECK(silent(heard, 97100, 99000));

  // The next Play goes on from the new lap.
  player.heard->queued = 0;
  CHECK(player.run("play") == "playing from bar 1:1.042\n");
  player.steps(4);
  CHECK(player.run("status") == "bar 1:1.125, tempo 120, playing\n");
}

TEST_CASE("off, the device plays out the song and what rings after Stop, then closes") {
  Player player;
  player.song(notes(8));
  player.run("device always-on off");
  player.heard->queued = 4;
  player.run("play");
  player.steps(52);
  CHECK(player.run("stop") == "stopped at bar 1:2.083\n");
  CHECK(player.heard->dropped == 0);
  CHECK(player.run("device") == "sound device opens at play, open\n");
  // The release, then a tenth of a second of quiet.
  CHECK(stepsUntilClosed(player) == 12);
  CHECK(player.heard->finished == 1);
  CHECK(player.run("device") == "sound device opens at play, closed\n");
  CHECK(player.heard->left.size() == 26000 + 11 * 500);
  // The next Play opens it again and starts at the beat made.
  CHECK(player.run("play") == "playing from bar 1:2.083\n");
  CHECK(player.heard->opened == 2);
}

TEST_CASE("a key auditioned while playing is no clip's: it sounds on after Stop") {
  Player player;
  player.song(notes(8));
  player.heard->queued = 4;
  player.run("play");
  player.steps(38);
  CHECK(player.run("audition Steady 72") == "sounded key 72 on Steady\n");
  player.steps(2);
  // The key is in the last two blocks, between the first two notes.
  CHECK(sounding(player.heard->left, 19100, 20000));
  CHECK(player.run("stop") == "stopped at bar 1:1.833\n");
  // Held for half a second from frame 19000, then released.
  player.stoppedSteps(50);
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 45000);
  CHECK(sounding(heard, 19100, 43000));
  CHECK(silent(heard, 43100, 45000));
}

TEST_CASE("bounce leaves the playhead where Stop left it") {
  Player player;
  player.song(notes(8));
  player.run("play");
  player.steps(130);
  player.run("stop");
  player.run("bounce " + player.folder.quoted("song.wav"));
  CHECK(player.run("status") == "bar 1:3.708, tempo 120, stopped\n");
  CHECK(player.run("play") == "playing from bar 1:3.708\n");
}

TEST_CASE("play gives the prompt back at once and runs on a worker until stop") {
#ifdef __EMSCRIPTEN__
  // The web build has no threads: Play refuses and nothing is left playing.
  Session web(Session::Options{256, testDevice(std::make_shared<Heard>())});
  CHECK(web.run("play") == "error: play: cannot start a thread to play on\n");
  CHECK(web.run("status") == "bar 1:1, tempo 120, stopped\n");
  return;
#endif
  Folder folder;
  const auto heard = std::make_shared<Heard>();
  Session session(Session::Options{256, testDevice(heard)});
  session.run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
  session.run("clip import Steady " + folder.write("song.mid", notes(4)));
  // Off, the device closes after Stop, so what it heard can be read then.
  CHECK(session.run("device always-on off") == "sound device opens at play, closed\n");
  CHECK(session.run("play") == "playing from bar 1:1\n");
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (heard->blocks < 20 && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(heard->blocks >= 20);
  CHECK(session.run("status").ends_with(", tempo 120, playing\n"));
  CHECK(session.run("stop").rfind("stopped at bar ", 0) == 0);
  while (session.run("device") != "sound device opens at play, closed\n" &&
         std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(session.run("device") == "sound device opens at play, closed\n");
  CHECK(heard->finished == 1);
  const std::size_t blocks = heard->blocks;
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  CHECK(heard->blocks == blocks);
  CHECK(heard->left.size() == 256 * blocks);
  CHECK(session.run("status").ends_with(", tempo 120, stopped\n"));
}

// A device whose write can be held, as a real one waits while its queue is
// full: it counts opens, and whether any block after `quiet` was set sounded.
struct GateDevice : daw::SoundDevice {
  struct Shared {
    std::atomic<std::size_t> opened{0}, blocks{0};
    std::atomic<bool> held{false}, waiting{false}, quiet{false}, soundAfterQuiet{false};
  };
  explicit GateDevice(std::shared_ptr<Shared> shared) : shared(std::move(shared)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    // Held for three seconds at most, so a play loop that keeps its lock
    // across the write fails the test rather than hanging it.
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (shared->held && std::chrono::steady_clock::now() < until) {
      shared->waiting = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    shared->waiting = false;
    if (shared->quiet && std::any_of(left.begin(), left.end(),
                                     [](float sample) { return sample != 0.0f; }))
      shared->soundAfterQuiet = true;
    ++shared->blocks;
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    return {};
  }
  std::shared_ptr<Shared> shared;
};

TEST_CASE("on a real play thread, commands answer while the device's write waits, "
          "and the device plays silence after Stop") {
#ifdef __EMSCRIPTEN__
  return; // no threads to play on
#endif
  Folder folder;
  const auto shared = std::make_shared<GateDevice::Shared>();
  Session session(Session::Options{
      256, [shared](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        ++shared->opened;
        return std::make_unique<GateDevice>(shared);
      }});
  session.run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
  session.run("clip import Steady " + folder.write("song.mid", notes(4)));
  session.openDevice();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  auto waitFor = [&](auto done) {
    while (!done() && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return done();
  };
  const auto isOpen = [&] {
    return session.run("device") == "sound device always on, open\n";
  };
  REQUIRE(waitFor(isOpen));
  // Stopped, it plays silence: blocks go on.
  REQUIRE(waitFor([&] { return shared->blocks >= 5; }));
  CHECK(session.run("play") == "playing from bar 1:1\n");
  REQUIRE(waitFor([&] { return shared->blocks >= 40; }));

  shared->held = true;
  REQUIRE(waitFor([&] { return shared->waiting.load(); }));
  const auto asked = std::chrono::steady_clock::now();
  CHECK(session.run("status").ends_with(", tempo 120, playing\n"));
  CHECK(session.run("tempo 121") == "tempo 121\n");
  CHECK(session.run("audition Steady 60") == "sounded key 60 on Steady\n");
  CHECK(std::chrono::steady_clock::now() - asked < std::chrono::seconds(1));
  CHECK(shared->waiting);
  shared->held = false;

  CHECK(session.run("stop").rfind("stopped at bar ", 0) == 0);
  // The block it was writing is the song's; then the song's last note and the
  // key auditioned ring out, the key once its half second is held, and after
  // them, only silence.
  const std::size_t stopped = shared->blocks;
  REQUIRE(waitFor([&] { return shared->blocks >= stopped + 300; }));
  shared->quiet = true;
  const std::size_t quiet = shared->blocks;
  REQUIRE(waitFor([&] { return shared->blocks >= quiet + 20; }));
  CHECK_FALSE(shared->soundAfterQuiet);
  CHECK(session.run("play").rfind("playing from bar ", 0) == 0);
  session.run("stop");
  CHECK(shared->opened == 1);
}

// A device that holds the last eight blocks it was given, as a real one queues
// them, and plays the oldest only when a ninth comes. Its write can be held;
// it keeps what it played and notes when it dropped what it held.
struct QueueDevice : daw::SoundDevice {
  struct Shared {
    std::mutex mutex;
    std::deque<std::vector<float>> held;
    std::vector<std::vector<float>> played;
    std::size_t playedAtDrop = 0;
    std::atomic<std::size_t> drops{0};
    std::atomic<bool> gate{false}, waiting{false};
  };
  explicit QueueDevice(std::shared_ptr<Shared> shared) : shared(std::move(shared)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (shared->gate && std::chrono::steady_clock::now() < until) {
      shared->waiting = true;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    shared->waiting = false;
    {
      const std::lock_guard<std::mutex> lock(shared->mutex);
      shared->held.emplace_back(left.begin(), left.end());
      if (shared->held.size() > 8) {
        shared->played.push_back(std::move(shared->held.front()));
        shared->held.pop_front();
      }
    }
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    return {};
  }
  void drop() override {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    shared->held.clear();
    shared->playedAtDrop = shared->played.size();
    ++shared->drops;
  }
  std::size_t queued() const override {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    return shared->held.size();
  }
  std::shared_ptr<Shared> shared;
};

TEST_CASE("on a real play thread, Stop plays out what the device holds, then the ring, "
          "then only silence") {
#ifdef __EMSCRIPTEN__
  return; // no threads to play on
#endif
  Folder folder;
  const auto shared = std::make_shared<QueueDevice::Shared>();
  Session session(Session::Options{
      256, [shared](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<QueueDevice>(shared);
      }});
  // A note held for 64 beats: every block of the song sounds.
  session.run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
  const auto held = miditest::midiFile(
      {miditest::noteOn(0, 60, 127), miditest::noteOff(480 * 64, 60)}, 480 * 64);
  session.run("clip import Steady " + folder.write("song.mid", held));
  session.openDevice();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  auto waitFor = [&](auto done) {
    while (!done() && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return done();
  };
  auto played = [&] {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    return shared->played.size();
  };
  const auto isOpen = [&] {
    return session.run("device") == "sound device always on, open\n";
  };
  REQUIRE(waitFor(isOpen));
  CHECK(session.run("play") == "playing from bar 1:1\n");
  REQUIRE(waitFor([&] { return played() >= 40; }));

  // Held in its write, the device plays nothing more: the beat heard stands
  // still. Stop halts the timeline at the beat made, which is ahead of it by
  // what the device holds.
  shared->gate = true;
  REQUIRE(waitFor([&] { return shared->waiting.load(); }));
  const auto status = session.run("status");
  REQUIRE(status.ends_with(", tempo 120, playing\n"));
  CHECK(session.run("stop").rfind("stopped at bar ", 0) == 0);
  CHECK(session.run("status").ends_with(", tempo 120, stopped\n"));
  const std::size_t atStop = played();
  shared->gate = false;

  REQUIRE(waitFor([&] { return played() >= atStop + 40; }));
  const std::lock_guard<std::mutex> lock(shared->mutex);
  CHECK(shared->drops == 0);
  const auto& blocks = shared->played;
  // After Stop the device plays what it held and the block it was writing,
  // all the song's; then the note's release, which ends within its block;
  // then only silence.
  const auto zero = [](float sample) { return sample == 0.0f; };
  REQUIRE(atStop >= 40);
  std::size_t release = atStop;
  while (release < blocks.size() && std::none_of(blocks[release].begin(),
                                                 blocks[release].end(), zero))
    ++release;
  REQUIRE(release < blocks.size());
  CHECK(release >= atStop + 9);
  CHECK(blocks[release].front() != 0.0f);
  for (std::size_t i = release + 1; i < blocks.size(); ++i) {
    CAPTURE(i);
    CHECK(std::all_of(blocks[i].begin(), blocks[i].end(), zero));
  }
}

TEST_CASE("on a real play thread, a seek while playing drops what the device holds: "
          "the playhead is the beat sought at once, and after the drop the new place "
          "is heard") {
#ifdef __EMSCRIPTEN__
  return; // no threads to play on
#endif
  Folder folder;
  const auto shared = std::make_shared<QueueDevice::Shared>();
  Session session(Session::Options{
      256, [shared](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<QueueDevice>(shared);
      }});
  // A note held for the first 32 beats, and silence after them.
  session.run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
  const auto held = miditest::midiFile(
      {miditest::noteOn(0, 60, 127), miditest::noteOff(480 * 32, 60)}, 480 * 64);
  session.run("clip import Steady " + folder.write("song.mid", held));
  session.openDevice();
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  auto waitFor = [&](auto done) {
    while (!done() && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return done();
  };
  auto played = [&] {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    return shared->played.size();
  };
  const auto isOpen = [&] {
    return session.run("device") == "sound device always on, open\n";
  };
  REQUIRE(waitFor(isOpen));
  CHECK(session.run("play") == "playing from bar 1:1\n");
  REQUIRE(waitFor([&] { return played() >= 40; }));

  // Held in its write, the device's thread has not taken the drop yet, and the
  // device still holds blocks from before the seek: the playhead is the beat
  // sought all the same.
  shared->gate = true;
  REQUIRE(waitFor([&] { return shared->waiting.load(); }));
  CHECK(session.run("seek 11") == "at bar 11:1\n");
  CHECK(session.run("status") == "bar 11:1, tempo 120, playing\n");
  CHECK(shared->drops == 0);
  shared->gate = false;

  REQUIRE(waitFor([&] { return shared->drops >= 1; }));
  const std::size_t from = [&] {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    return shared->playedAtDrop;
  }();
  REQUIRE(waitFor([&] { return played() >= from + 20; }));
  {
    const std::lock_guard<std::mutex> lock(shared->mutex);
    CHECK(shared->drops == 1);
    const auto& blocks = shared->played;
    // Up to the drop, the note; after it, bar 11's silence, but for the note's
    // release, which ends within the first block.
    const auto zero = [](float sample) { return sample == 0.0f; };
    REQUIRE(from >= 40);
    CHECK(std::none_of(blocks[from - 1].begin(), blocks[from - 1].end(), zero));
    for (std::size_t i = from + 1; i < blocks.size(); ++i) {
      CAPTURE(i);
      CHECK(std::all_of(blocks[i].begin(), blocks[i].end(), zero));
    }
  }
  CHECK(session.run("stop").rfind("stopped at bar 11:", 0) == 0);
}

TEST_CASE("on a real play thread, a device turned on again as it closes stays open") {
#ifdef __EMSCRIPTEN__
  return; // no threads to play on
#endif
  const auto shared = std::make_shared<GateDevice::Shared>();
  Session session(Session::Options{
      256, [shared](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        ++shared->opened;
        return std::make_unique<GateDevice>(shared);
      }});
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  auto waitFor = [&](auto done) {
    while (!done() && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    return done();
  };
  const auto isOpen = [&] {
    return session.run("device") == "sound device always on, open\n";
  };
  for (int i = 0; i < 20; ++i) {
    CAPTURE(i);
    session.openDevice();
    REQUIRE(waitFor(isOpen));
    // Off, it starts to close; on at once, it must end open, not closed.
    session.run("device always-on off");
    session.run("device always-on on");
    REQUIRE(waitFor(isOpen));
    const std::size_t blocks = shared->blocks;
    REQUIRE(waitFor([&] { return shared->blocks > blocks + 2; }));
    CHECK(session.run("device") == "sound device always on, open\n");
  }
}

// Counts the blocks it is given and keeps none, so a play loop that runs as
// fast as it can for a while holds no growing memory.
struct CountingDevice : daw::SoundDevice {
  explicit CountingDevice(std::shared_ptr<std::atomic<std::size_t>> blocks)
      : blocks(std::move(blocks)) {}
  std::string write(std::span<const float>, std::span<const float>) override {
    ++*blocks;
    return {};
  }
  std::shared_ptr<std::atomic<std::size_t>> blocks;
};

TEST_CASE("the views read the project while the worker plays and meters it") {
#ifdef __EMSCRIPTEN__
  return; // no threads to play on
#endif
  Folder folder;
  const auto blocks = std::make_shared<std::atomic<std::size_t>>(0);
  Session session(Session::Options{
      64, [blocks](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<CountingDevice>(blocks);
      }});
  const auto font = folder.write("steady.sf2", steadyFont(8000, -12000));
  const auto song = folder.write("song.mid", notes(4));
  for (const char* name : {"One", "Two", "Three", "Four"}) {
    session.run(std::string("track add ") + name + " " + font);
    session.run(std::string("clip import ") + name + " " + song);
  }
  REQUIRE(session.run("play") == "playing from bar 1:1\n");
  // The device does not pace the loop: it meters block after block, reading
  // every track, while this thread reads the same tracks for its views.
  for (int i = 0; i < 400; ++i) {
    REQUIRE(session.run("status").ends_with(", playing\n"));
    REQUIRE(session.run("tracks").find("Four") != std::string::npos);
    REQUIRE(session.run("mixer").find("Four") != std::string::npos);
    REQUIRE(session.run("arrangement").find("Four") != std::string::npos);
  }
  session.run("stop");
  CHECK(*blocks > 0);
}

TEST_CASE("while playing, save runs and new and open, even repeated, are refused") {
  Player player;
  player.song(notes(4));
  const auto file = player.folder.quoted("song.modular");
  player.run("save " + file);
  player.run("tempo 100"); // unsaved again, so new and open would first say so
  player.run("play");
  player.steps(3);
  const auto before = fingerprint(player.session);
  for (const auto& edit : std::vector<std::string>{"new", "new", "open " + file,
                                                   "open " + file}) {
    CAPTURE(edit);
    CHECK(player.session.run(edit) == "error: stop before editing\n");
    CHECK(fingerprint(player.session) == before);
  }
  CHECK(player.run("save " + file).rfind("saved ", 0) == 0);
  CHECK(player.run("status") == "bar 1:1.052, tempo 100, playing\n");
  player.steps(1);
  player.run("stop");
  CHECK(player.run("open " + file).rfind("opened ", 0) == 0);
}

TEST_CASE("quit while playing stops the sound before the program ends") {
  Player player;
  player.song(notes(4));
  player.run("play");
  player.steps(3);
  // The song is unsaved: the first quit only says so, and the music plays on.
  CHECK(player.run("quit").rfind("notice: ", 0) == 0);
  CHECK(player.session.step());
  CHECK(player.run("quit").empty());
  CHECK(player.session.quitting());
  CHECK_FALSE(player.session.step());
  CHECK(player.heard->finished == 1);
}

// --- edits while playing (DAW GUI ticket 09) -----------------------------------

namespace {

// A note held for eight beats, and a short one at beat 16.
std::vector<std::uint8_t> heldNote() {
  return miditest::midiFile({miditest::noteOn(0, 60, 127), miditest::noteOff(3840, 60),
                             miditest::noteOn(7680, 64, 127),
                             miditest::noteOff(7920, 64)},
                            480 * 17);
}

} // namespace

TEST_CASE("a clip removed while playing is silent from the next block, and undo brings "
          "it back") {
  Player player;
  player.song(heldNote());
  player.run("play");
  player.steps(50);
  REQUIRE(sounding(player.heard->left, 100, 25000));
  // The clip holds key 60 when it goes: its note is released, not left to
  // sound on in the instrument.
  player.run("clip remove Steady 1");
  player.steps(50);
  CHECK(silent(player.heard->left, 25000 + 500, 50000));
  // Back at beat 2.08, inside the held note, which began earlier and is not
  // sounded; the note at beat 16 plays as the bounce plays it.
  CHECK(player.run("undo") == "undid clip remove Steady 1\n");
  player.steps(750);
  const auto& heard = player.heard->left;
  CHECK(silent(heard, 25000 + 500, 16 * 24000));
  const auto left = bounced(player.session, 0);
  REQUIRE(left.size() > 16 * 24000 + 20000);
  CHECK(sounding(heard, 16 * 24000 + 100, 16 * 24000 + 5000));
  CHECK(std::equal(heard.begin() + 16 * 24000, heard.begin() + 16 * 24000 + 20000,
                   left.begin() + 16 * 24000));
}

TEST_CASE("a track removed while playing is silent at once, and undo brings it back "
          "sounding") {
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  player.steps(50); // frame 25000, inside the second note
  player.run("track remove Steady");
  player.steps(10);
  CHECK(silent(player.heard->left, 25000, 30000));
  CHECK(player.run("undo") == "undid track remove Steady\n");
  player.steps(140);
  // The second note began before the track came back and is not sounded;
  // from the third on the track plays as the bounce does.
  const auto& heard = player.heard->left;
  CHECK(silent(heard, 25000, 48000));
  const auto left = bounced(player.session, 0);
  REQUIRE(heard.size() == 100000);
  CHECK(sounding(heard, 48000 + 100, 48000 + 11000));
  CHECK(std::equal(heard.begin() + 48000, heard.end(), left.begin() + 48000));
  CHECK(player.run("redo") == "redid track remove Steady\n");
  player.steps(4);
  CHECK(silent(player.heard->left, 100000, 102000));
}

TEST_CASE("a track added while playing sounds from the current place and no note that "
          "began earlier") {
  Player player;
  const auto font = player.folder.write("steady.sf2", steadyFont(8000, -12000));
  const auto midi = player.folder.write("song.mid", notes(8, 60, 127));
  player.run("play"); // an empty project plays silence
  player.steps(50);
  player.run("track add Late " + font);
  player.run("clip import Late " + midi);
  player.steps(150);
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 100000);
  CHECK(silent(heard, 0, 48000));
  CHECK(player.run("status") == "bar 2:1.167, tempo 120, playing\n");
  const auto left = bounced(player.session, 0);
  CHECK(sounding(heard, 48000 + 100, 48000 + 11000));
  CHECK(std::equal(heard.begin() + 48000, heard.end(), left.begin() + 48000));
}

TEST_CASE("a clip added between the same two blocks as a tempo change still plays") {
  Player player;
  const auto font = player.folder.write("steady.sf2", steadyFont(8000, -12000));
  const auto midi = player.folder.write("song.mid", notes(8, 60, 127));
  player.run("track add Late " + font);
  player.run("play");
  player.steps(50); // beat 1.0417 at frame 25000
  player.run("clip import Late " + midi);
  player.run("tempo 60"); // no block between: the timer has two things to say
  player.steps(150);
  // From the anchor a beat is 48000 frames: the note at beat 2 starts at
  // 25000 + 0.9583 * 48000 = 71000 and ends half a beat later.
  const auto& heard = player.heard->left;
  CHECK(silent(heard, 0, 71000));
  CHECK(sounding(heard, 71000 + 100, 95000));
  CHECK(silent(heard, 95000 + 500, 100000));
}

TEST_CASE("a track that is not touched plays through edits elsewhere exactly as an "
          "uninterrupted run") {
  const auto play = [](bool edited) {
    Player player;
    player.song(notes(8, 60, 127));
    const auto font = player.folder.quoted("steady.sf2");
    const auto late = player.folder.write("late.mid", notes(2, 67, 127));
    player.run("play");
    // Each edit falls between two blocks, at frames that are no beat's.
    const std::vector<std::string> edits{
        "track add Other " + font,
        "clip import Other " + late + " 90",
        "clip move Other 1 80",
        "undo",
        "redo",
        "track rename Other Pad",
        "clip import Pad " + late + " 95 again",
        "clip remove Pad 1",
        "track sound Pad " + font,
        "undo",
        "track move Pad 1",
        "track remove Pad",
        "undo",
        "redo",
    };
    for (const auto& edit : edits) {
      player.steps(13);
      if (edited) player.run(edit);
    }
    player.steps(100);
    player.run("stop");
    return std::pair{player.heard->left, player.heard->right};
  };
  const auto plain = play(false);
  const auto edited = play(true);
  REQUIRE(plain.first.size() == 500 * (14 * 13 + 100));
  CHECK(sounding(plain.first, 100, 11000));
  CHECK(edited.first == plain.first);
  CHECK(edited.second == plain.second);
}

TEST_CASE("a clip moved while it holds a note releases it and plays on, each note "
          "once") {
  Player player;
  player.song(heldNote());
  player.run("play");
  player.steps(50);
  REQUIRE(sounding(player.heard->left, 100, 25000));
  const auto built = player.session.enginesBuilt();
  // Four beats later: the held note is released at once and starts again at
  // beat 4, frame 96000, as the bounce of the moved song plays it.
  CHECK(player.run("clip move Steady 1 2") == "moved clip song on Steady to 2:1\n");
  player.steps(250);
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 150000);
  CHECK(silent(heard, 25000 + 500, 96000));
  const auto left = bounced(player.session, 0);
  CHECK(sounding(heard, 96000 + 100, 150000));
  CHECK(std::equal(heard.begin() + 96000, heard.end(), left.begin() + 96000));
  // Back where it was, at beat 6.25: the note held from beat 4 is released,
  // and it began before now in its old place, so it is not struck again.
  CHECK(player.run("undo") == "undid clip move Steady 1 2\n");
  player.steps(100);
  CHECK(silent(player.heard->left, 150000 + 500, 200000));
  CHECK(player.session.enginesBuilt() == built);
}

TEST_CASE("a value change while playing builds no Engine, and a structural edit builds "
          "one") {
  Player player;
  CHECK(player.session.enginesBuilt() == 0);
  player.song(notes(8));
  const auto font = player.folder.quoted("steady.sf2");
  const auto midi = player.folder.quoted("song.mid");
  CHECK(player.session.enginesBuilt() == 0); // never played: no Engine yet
  player.run("play");
  player.steps(3);
  auto built = player.session.enginesBuilt();
  CHECK(built == 1);
  for (const auto& value : std::vector<std::string>{
           "tempo 90", "clip move Steady 1 2", "seek 3", "track rename Steady Lead",
           "track move Lead 1", "undo", "redo", "status", "tracks",
           "arrangement", "problems", "view", "help"}) {
    CAPTURE(value);
    player.run(value);
    player.steps(1);
    CHECK(player.session.enginesBuilt() == built);
  }
  for (const auto& structural : std::vector<std::string>{
           "clip import Lead " + midi + " 5", "undo", "redo", "clip remove Lead 2",
           "track add Other " + font, "track sound Other " + font,
           "track remove Other"}) {
    CAPTURE(structural);
    player.run(structural);
    player.steps(1);
    CHECK(player.session.enginesBuilt() == ++built);
  }
  // A command that fails changes nothing and builds nothing.
  CHECK(player.session.run("clip remove Lead 9") == "error: clip: Lead has no clip 9\n");
  CHECK(player.session.enginesBuilt() == built);
  // Stopped, the Engine runs on and follows edits the same way.
  player.run("stop");
  player.run("tempo 100");
  player.stoppedSteps(1);
  CHECK(player.session.enginesBuilt() == built);
  player.run("track add Third " + font);
  player.stoppedSteps(1);
  CHECK(player.session.enginesBuilt() == ++built);
  // Play goes on with the running Engine.
  player.run("play");
  player.steps(1);
  CHECK(player.session.enginesBuilt() == built);
  player.run("stop");
  // bounce halts it; the next Play builds another.
  player.run("bounce " + player.folder.quoted("song.wav"));
  player.run("play");
  CHECK(player.session.enginesBuilt() == ++built);
}

namespace {

// A song of eight notes, one per beat and half a beat long, played alone for
// `blocks` blocks: what a test's edited run is compared with.
std::vector<float> playedAlone(std::size_t blocks) {
  Player plain;
  plain.song(notes(8, 60, 127));
  plain.run("play");
  plain.steps(blocks);
  return plain.heard->left;
}

// Whether heard[from, to) is whole[from - shift, to - shift).
bool sameAs(const std::vector<float>& heard, const std::vector<float>& whole,
            std::size_t from, std::size_t to, std::size_t shift = 0) {
  REQUIRE(to <= heard.size());
  REQUIRE(to - shift <= whole.size());
  return std::equal(heard.begin() + from, heard.begin() + to,
                    whole.begin() + (from - shift));
}

} // namespace

TEST_CASE("a clip trimmed while playing plays its window from the next block, undo and "
          "redo included, and no Engine is built") {
  const auto whole = playedAlone(300);
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  const auto built = player.session.enginesBuilt();
  const auto& heard = player.heard->left;
  player.steps(50); // frame 25000, inside the second note
  player.run("clip trim Steady 1 end 2"); // the window ends at beat 4, frame 96000
  player.steps(170);
  CHECK(sameAs(heard, whole, 0, 25000));
  // The clip found its place again: the held note is released, the third and
  // fourth play on their frames, and nothing sounds past the window's end.
  CHECK(silent(heard, 25100, 48000));
  CHECK(sameAs(heard, whole, 48000, 96000));
  CHECK(silent(heard, 96000, 110000));
  CHECK(player.run("undo") == "undid clip trim Steady 1 end 2\n");
  player.steps(40);
  // Frame 110000 is inside the fifth beat's rest; the sixth note is whole.
  CHECK(silent(heard, 110000, 120000));
  CHECK(sameAs(heard, whole, 120000, 130000));
  CHECK(player.run("redo") == "redid clip trim Steady 1 end 2\n");
  player.steps(40);
  // The window's end is behind: the sixth note is released and no more play.
  CHECK(silent(heard, 130100, 150000));
  CHECK(player.session.enginesBuilt() == built);
  player.run("stop");
}

TEST_CASE("a clip split while playing plays both parts on their frames, and undo joins "
          "them again") {
  const auto whole = playedAlone(300);
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  const auto built = player.session.enginesBuilt();
  const auto& heard = player.heard->left;
  player.steps(50);
  player.run("clip split Steady 1 2"); // at beat 4, frame 96000
  CHECK(player.session.enginesBuilt() == built + 1);
  CHECK(player.session.view().tracks.at(0).clips.size() == 2);
  player.steps(170);
  // The first part is a trimmed clip and releases what it held; from the
  // third note on, both parts play as the one clip did.
  CHECK(sameAs(heard, whole, 0, 25000));
  CHECK(silent(heard, 25100, 48000));
  CHECK(sameAs(heard, whole, 48000, 110000));
  CHECK(player.run("undo") == "undid clip split Steady 1 2\n");
  CHECK(player.session.enginesBuilt() == built + 2);
  CHECK(player.session.view().tracks.at(0).clips.size() == 1);
  player.steps(40);
  CHECK(sameAs(heard, whole, 120000, 130000));
  CHECK(player.run("redo") == "redid clip split Steady 1 2\n");
  CHECK(player.session.enginesBuilt() == built + 3);
  player.steps(40);
  // The second part came back while the sixth note sounded: it is cut, and
  // the seventh is whole.
  CHECK(sameAs(heard, whole, 144000, 150000));
  player.run("stop");
}

TEST_CASE("a clip copied, a clip made and a clip renamed while playing leave the playing "
          "clip untouched") {
  const auto whole = playedAlone(500);
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  auto built = player.session.enginesBuilt();
  const auto& heard = player.heard->left;
  player.steps(50);
  player.run("clip copy Steady 1 3"); // a copy at beat 8, frame 192000
  CHECK(player.session.enginesBuilt() == ++built);
  player.steps(10);
  player.run("clip new Steady 5 1 fill");
  CHECK(player.session.enginesBuilt() == ++built);
  player.steps(10);
  player.run("clip rename Steady fill gap");
  CHECK(player.session.enginesBuilt() == built);
  CHECK(player.run("undo") == "undid clip rename Steady fill gap\n");
  CHECK(player.run("redo") == "redid clip rename Steady fill gap\n");
  CHECK(player.session.enginesBuilt() == built);
  CHECK(player.run("undo") == "undid clip rename Steady fill gap\n");
  CHECK(player.run("undo") == "undid clip new Steady 5 1 fill\n");
  CHECK(player.session.enginesBuilt() == ++built);
  CHECK(player.run("redo") == "redid clip new Steady 5 1 fill\n");
  CHECK(player.session.enginesBuilt() == ++built);
  player.steps(430);
  REQUIRE(heard.size() == 250000);
  // The clip that was playing never noticed, and the copy plays the same
  // notes two bars later.
  CHECK(sameAs(heard, whole, 0, 192000));
  CHECK(sameAs(heard, whole, 192000, 250000, 192000));
  player.run("stop");
}

TEST_CASE("a gesture's commands run while playing and are one step of undo") {
  const auto whole = playedAlone(300);
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  const auto built = player.session.enginesBuilt();
  const auto& heard = player.heard->left;
  player.steps(50);
  player.run("gesture drag clip move Steady 1 2");
  player.steps(2);
  player.run("gesture drag clip move Steady 1 3");
  player.steps(48);
  // The clip now starts at beat 8: nothing sounds once the held note is cut.
  CHECK(silent(heard, 25100, 50000));
  CHECK(player.run("undo") == "undid clip move Steady 1 3\n");
  CHECK(player.run("undo") == "undid clip import Steady " +
                                  player.folder.quoted("song.mid") + "\n");
  CHECK(player.run("redo").rfind("redid clip import Steady ", 0) == 0);
  player.steps(100);
  // Back at bar 1 from frame 50000: the fourth note, at frame 72000, is whole.
  CHECK(sameAs(heard, whole, 72000, 100000));
  CHECK(player.session.enginesBuilt() == built + 2);
  CHECK(player.session.run("gesture drag undo") ==
        "error: gesture: undo is not one step\n");
  player.run("stop");
}

TEST_CASE("a transport replaced while playing plays on from the same place") {
  Player player;
  player.song(notes(8, 60, 127));
  player.run("play");
  player.steps(50);
  // What a command may do, as the loop's upgrade and its undo do, made here
  // through the workspace's edit calls: a bare timer in the transport
  // supernode's place, in one batch.
  auto& project = player.session.workspace();
  auto& graph = project.graph();
  const auto old = transportNode(graph);
  const auto track = trackNodes(graph).at(0);
  const auto wire = graph.connectionsOf(old).at(0);
  project.beginBatch("replace the timer");
  project.disconnect({}, wire.dstNode, wire.dstPort);
  project.removeNode({}, old);
  const auto fresh = project.addNode<TimerNode>({}, 120.0);
  project.connect({}, fresh, static_cast<TimerNode&>(graph.node(fresh)).transport(),
                  track, wire.dstPort);
  project.commitBatch();
  // The next command finds the project changed and follows it.
  player.run("tracks");
  CHECK(player.run("status") == "bar 1:2.042, tempo 120, playing\n");
  player.steps(100);
  CHECK(player.run("status") == "bar 1:4.125, tempo 120, playing\n");
  // The new timer's play-from releases the second note; the third and fourth
  // land on their frames.
  const auto left = bounced(player.session, 0);
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 75000);
  CHECK(std::equal(heard.begin() + 48000, heard.end(), left.begin() + 48000));
  CHECK(sounding(heard, 48000 + 100, 48000 + 11000));
  // And back: the old timer returns and goes on from where the new one was.
  CHECK(player.run("undo") == "undid replace the timer\n");
  player.steps(50);
  CHECK(player.run("stop") == "stopped at bar 2:1.167\n");
  CHECK(std::equal(heard.begin() + 96000, heard.end(), left.begin() + 96000));
}

TEST_CASE("a change the play loop cannot follow is refused; taken back, the song plays "
          "on") {
  auto heard = std::make_shared<Heard>();
  Workspace project = daw::newProject();
  daw::Playback playback(testDevice(heard), 500, true);
  playback.start(project);
  REQUIRE(playback.step());
  // A soundfont node never given a file refuses to prepare.
  project.beginBatch();
  project.addNode<SoundFontNode>({});
  CHECK_THROWS_AS(playback.follow(project), std::invalid_argument);
  project.rollbackBatch();
  playback.settle(project);
  CHECK(playback.step());
  CHECK(playback.reap().empty());
  CHECK(playback.enginesBuilt() == 2); // the one that failed built nothing
  playback.stop();
  CHECK(heard->blocks == 2);
}

TEST_CASE("a project the play loop cannot run stops playback with the reason") {
  Player player;
  player.song(notes(4));
  player.run("play");
  player.steps(2);
  // Around the session and its journal, so no command can take it back.
  player.session.workspace().addNode<SoundFontNode>({});
  const auto reply = player.session.run("tracks");
  CHECK(reply.rfind("error: soundfont: ", 0) == 0);
  CHECK_FALSE(player.session.step());
  CHECK(player.session.run("status").rfind("playback stopped: soundfont: ", 0) == 0);
  CHECK(player.run("status").ends_with(", stopped\n"));
}

namespace {

// A device that takes each block in about a fifth of a millisecond and keeps
// none of it: a real play thread runs against it for as long as a test likes.
class PacedDevice : public daw::SoundDevice {
public:
  explicit PacedDevice(std::shared_ptr<std::atomic<std::size_t>> blocks)
      : blocks_(std::move(blocks)) {}
  std::string write(std::span<const float>, std::span<const float>) override {
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    ++*blocks_;
    return {};
  }

private:
  std::shared_ptr<std::atomic<std::size_t>> blocks_;
};

} // namespace

TEST_CASE("commands run beside a real play thread, again and again, with no deadlock "
          "and no failure") {
#ifdef __EMSCRIPTEN__
  return; // the web build has no threads; Play refuses there (see above)
#endif
  Folder folder;
  const auto blocks = std::make_shared<std::atomic<std::size_t>>(0);
  Session session(Session::Options{
      256,
      [blocks](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<PacedDevice>(blocks);
      },
      false});
  const auto font = folder.write("steady.sf2", steadyFont(8000, -12000));
  const auto midi = folder.write("song.mid", notes(64, 60, 127));
  const auto run = [&](const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    REQUIRE_MESSAGE(reply.find("playback stopped") == std::string::npos,
                    command << " -> " << reply);
  };
  run("track add Steady " + font);
  run("clip import Steady " + midi);
  run("play");
  const auto tracks = session.run("tracks");
  for (int round = 0; round < 40; ++round) {
    CAPTURE(round);
    const std::size_t before = *blocks;
    run("track add Other " + font);
    run("clip import Other " + midi + " 2");
    run("clip move Other 1 3");
    run("tempo " + std::to_string(100 + round));
    run("undo");
    run("redo");
    run("seek 1");
    run("status");
    run("arrangement");
    run("view");
    run("track sound Other " + font);
    run("clip remove Other 1");
    run("undo");
    run("track remove Other");
    // The play thread reads the meters every block: the removed track's must
    // be gone from what it reads before it runs again.
    run("view");
    // The loop goes on between the commands.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (*blocks < before + 2 && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    REQUIRE(*blocks >= before + 2);
  }
  CHECK(session.enginesBuilt() == 1 + 40 * 6);
  CHECK(session.run("stop").rfind("stopped at bar ", 0) == 0);
  CHECK(session.run("tracks") == tracks);
  CHECK_FALSE(session.failed());
}

// --- ticket 11 with ticket 10: scripts while playing ---------------------------

TEST_CASE("play in a script starts playing and the script goes on; its end stops it") {
  // Stepped by hand, nothing plays between lines, so what the script prints is
  // the same on every machine.
  Player player;
  player.song(notes(4));
  std::istringstream script("play\nstatus\nseek 2\nstop\nstatus\nplay\n");
  std::ostringstream out;
  CHECK(daw::runScript(player.session, script, out));
  CHECK(out.str() == "playing from bar 1:1\n"
                     "bar 1:1, tempo 120, playing\n"
                     "at bar 2:1\n"
                     "stopped at bar 2:1\n"
                     "bar 2:1, tempo 120, stopped\n"
                     "playing from bar 2:1\n");
  // The script leaves Play running: whoever ran it ends the session, and Play
  // stops with it, as the next case shows on a real play thread.
  CHECK(player.session.run("status") == "bar 2:1, tempo 120, playing\n");
}

TEST_CASE("a script that ends while playing on a real play thread ends") {
  // A worker thread feeding a device that never blocks: the session made for
  // the script goes once the script ends, and Play stops with it.
#ifdef __EMSCRIPTEN__
  return; // the web build has no threads; Play refuses there (see above)
#endif
  auto heard = std::make_shared<Heard>();
  Folder folder;
  const auto font = folder.write("steady.sf2", steadyFont(8000, -12000));
  const auto midi = folder.write("song.mid", notes(4));
  {
    Session session{Session::Options{500, testDevice(heard), false}};
    std::istringstream script("track add Steady " + font + "\nclip import Steady " +
                              midi + "\nplay\n");
    std::ostringstream out;
    CHECK(daw::runScript(session, script, out));
    CHECK(out.str().ends_with("playing from bar 1:1\n"));
  }
  CHECK(heard->finished == 1);
}

TEST_CASE("quit in a script while playing stops Play and ends the script") {
  Player player;
  player.song(notes(4));
  std::istringstream script("play\nquit\nquit\nstatus\n");
  std::ostringstream out;
  CHECK(daw::runScript(player.session, script, out));
  CHECK(out.str() ==
        "playing from bar 1:1\n"
        "notice: unsaved changes; repeat quit to quit without saving\n");
  CHECK(player.session.quitting());
  CHECK(player.heard->finished == 1);
}

// --- clip editing: new, rename, copy, split and trim -----------------------------

namespace {

// The view after the song is saved and opened again in a fresh session.
std::string reopenedView(Song& song) {
  song.run("save " + song.folder.quoted("windows.mg"));
  Session fresh;
  const auto reply = fresh.run("open " + song.folder.quoted("windows.mg"));
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, reply);
  return fresh.run("view");
}

// The arrangement's lines for one track: its line, starting with `header`
// such as "2. ", and its clips' lines.
std::string trackLines(Song& song, const std::string& header) {
  const auto text = song.run("arrangement");
  const auto at = text.find('\n' + header);
  REQUIRE(at != std::string::npos);
  const auto from = at + 1;
  auto end = text.find('\n', from);
  while (end + 1 < text.size() && text[end + 1] == ' ') end = text.find('\n', end + 1);
  return text.substr(from, end + 1 - from);
}

// One note a beat for 16 beats, as notes(16) writes them, but the note at
// beat 4 ends at beat 4.25 instead of 4.5.
sf2test::Bytes riffCutAtSplit() {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < 16; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, 60, 100));
    events.push_back(miditest::noteOff(480 * beat + (beat == 4 ? 120 : 240), 60));
  }
  return miditest::midiFile(events, 480 * 16);
}

} // namespace

TEST_CASE("clip new makes an empty clip, four bars long unless told, that sounds "
          "nothing") {
  Song song;
  const auto before = bounced(song.session, 0);
  CHECK(song.run("clip new Keys 13") == "added clip clip to Keys at 13:1, 4 bars\n");
  CHECK(song.run("clip new Keys 2:3 2.5 pad") ==
        "added clip pad to Keys at 2:3, 2.5 bars\n");
  const auto keys = song.session.view().tracks.at(1);
  REQUIRE(keys.clips.size() == 3);
  CHECK(keys.clips[0].name == "pad");
  CHECK(keys.clips[0].start == 6);
  CHECK(keys.clips[0].length == 10);
  CHECK(keys.clips[0].offset == 0);
  CHECK(keys.clips[2].name == "clip");
  CHECK(keys.clips[2].start == 48);
  CHECK(keys.clips[2].length == 16);
  CHECK(trackLines(song, "2. ").find("   1. " + daw::idText(keys.clips[0].id) +
                                     " pad: bar 2:3 at 2.813 s, 2.5 bars\n") !=
        std::string::npos);
  CHECK(reopenedView(song) == song.run("view"));
  // The song now runs to the new clip's end, silent past what played before.
  const auto after = bounced(song.session, 0);
  REQUIRE(after.size() > before.size());
  CHECK(std::equal(before.begin(), before.end() - 96000, after.begin()));
  checkRefused(song, {"clip new", "clip new Keys", "clip new Keys 0", "clip new Keys 1 0",
                      "clip new Keys 1 -1", "clip new Keys 1 x", "clip new Keys 1 nan",
                      "clip new Keys 1 inf", "clip new Keys 1 4 #3",
                      "clip new Keys 1 4 a b", "clip new Drums 1",
                      "clip new Keys 1 1000001"});
}

TEST_CASE("clip rename renames the clip and nothing heard") {
  Song song;
  const auto sound = bounced(song, "before.wav");
  CHECK(song.run("clip rename Bass 2 late") == "renamed clip riff on Bass to late\n");
  CHECK(song.session.view().tracks.at(0).clips.at(1).name == "late");
  CHECK(song.run("clip rename Bass late \"last one\"") ==
        "renamed clip late on Bass to last one\n");
  CHECK(song.session.view().tracks.at(0).clips.at(1).name == "last one");
  CHECK(bounced(song, "after.wav") == sound);
  CHECK(reopenedView(song) == song.run("view"));
  checkRefused(song, {"clip rename", "clip rename Bass 1", "clip rename Bass 1 #4",
                      "clip rename Bass 3 x", "clip rename Bass 1 a b",
                      "clip rename Drums 1 x"});
}

TEST_CASE("clip copy puts an independent copy at a position on the same or another "
          "track") {
  Song song;
  CHECK(song.run("clip copy Keys chorus 13") ==
        "copied clip chorus on Keys to Keys at 13:1\n");
  CHECK(song.run("clip copy Bass 1 3 Keys") ==
        "copied clip riff on Bass to Keys at 3:1\n");
  // It sounds and reads as the same files imported there.
  Song made;
  made.run("clip import Keys " + made.hook + " 13 chorus");
  made.run("clip import Keys " + made.riff + " 3");
  CHECK(song.run("view") == made.run("view"));
  CHECK(bounced(song, "song.wav") == bounced(made, "song.wav"));
  CHECK(reopenedView(song) == song.run("view"));
  // Trimming one source and removing the other leaves the copies as they were.
  for (auto* each : {&song, &made}) {
    each->run("clip trim Keys 2 end 6:3");
    each->run("clip remove Bass 1");
  }
  const auto keys = song.session.view().tracks.at(1);
  REQUIRE(keys.clips.size() == 3);
  CHECK(keys.clips[0].length == 16);
  CHECK(keys.clips[1].length == 4);
  CHECK(keys.clips[2].length == 6);
  CHECK(bounced(song, "song.wav") == bounced(made, "song.wav"));
  checkRefused(song, {"clip copy", "clip copy Bass 1", "clip copy Bass 1 0",
                      "clip copy Bass 3 1", "clip copy Bass 1 1 Drums",
                      "clip copy Bass 1 1 Keys x", "clip copy Drums 1 1"});
}

TEST_CASE("clip trim moves either edge and keeps the notes outside, so trimming back "
          "gives the song back") {
  Song song;
  const auto original = stateOf(song);
  CHECK(song.run("clip trim Bass 1 start 2") ==
        "trimmed clip riff on Bass: 2:1 to 5:1\n");
  CHECK(song.run("clip trim Bass 1 end 3:3") ==
        "trimmed clip riff on Bass: 2:1 to 3:3\n");
  const auto clip = song.session.view().tracks.at(0).clips.at(0);
  CHECK(clip.start == 4);
  CHECK(clip.length == 6);
  CHECK(clip.offset == 4);
  CHECK(trackLines(song, "1. ").find("   1. " + daw::idText(clip.id) +
                                     " riff: bar 2:1 at 1.875 s, 1.5 bars, content from "
                                     "2:1\n") != std::string::npos);
  CHECK(song.run("view").find("start 4 length 6 offset 4 others 0\n") !=
        std::string::npos);
  CHECK(reopenedView(song) == song.run("view"));
  // It sounds as six of its notes imported at bar 2: the note on at the new
  // end is not sounded.
  Song made;
  made.run("clip remove Bass 1");
  made.run("clip import Bass " + made.folder.write("six.mid", notes(6)) + " 2");
  CHECK(bounced(song, "song.wav") == bounced(made, "song.wav"));
  // An end past the content's end plays on in silence.
  CHECK(song.run("clip trim Bass 2 end 15") ==
        "trimmed clip riff on Bass: 9:1 to 15:1\n");
  checkRefused(song, {"clip trim", "clip trim Bass 1", "clip trim Bass 1 start",
                      "clip trim Bass 1 middle 2", "clip trim Bass 1 start 3:3",
                      "clip trim Bass 1 start 4", "clip trim Bass 1 end 2",
                      "clip trim Bass 1 end 1", "clip trim Bass 2 start 8",
                      "clip trim Bass 1 end x", "clip trim Bass 1 end 2 3",
                      "clip trim Drums 1 end 2"});
  CHECK(song.session.run("clip trim Bass 2 start 8") ==
        "error: clip: the start edge must be from 9:1, where its content begins, and "
        "before 15:1: 8\n");
  CHECK(song.session.run("clip trim Bass 1 end 2") ==
        "error: clip: the end edge must be after 2:1: 2\n");
  // Back to where they were: the song as it was, to the byte.
  song.run("clip trim Bass 2 end 13");
  song.run("clip trim Bass 1 start 1");
  song.run("clip trim Bass 1 end 5");
  CHECK(stateOf(song) == original);
  // An edge moved to where it is changes nothing and is no step of undo.
  CHECK(song.run("clip trim Bass 1 end 5") == "trimmed clip riff on Bass: 1:1 to 5:1\n");
  CHECK(song.run("undo") == "undid clip trim Bass 1 end 5\n");
  CHECK(song.run("undo") == "undid clip trim Bass 1 start 1\n");
}

TEST_CASE("clip split cuts a clip in two that sound as the one, but for a note "
          "crossing the split, which ends there") {
  Song song;
  const auto whole = bounced(song, "whole.wav");
  CHECK(song.run("clip split Bass 1 3") == "split clip riff on Bass at 3:1\n");
  const auto bass = song.session.view().tracks.at(0);
  REQUIRE(bass.clips.size() == 3);
  CHECK(trackLines(song, "1. ") ==
        "1. #7 Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. #167 riff: bar 1:1 at 0.000 s, 2 bars\n"
        "   2. " + daw::idText(bass.clips[1].id) +
            " riff: bar 3:1 at 3.750 s, 2 bars, content from 3:1\n"
        "   3. #171 riff: bar 9:1 at 15.000 s, 4 bars\n");
  CHECK(bounced(song, "split.wav") == whole);
  CHECK(reopenedView(song) == song.run("view"));

  Song crossing;
  CHECK(crossing.run("clip split Bass 1 2:1.25") ==
        "split clip riff on Bass at 2:1.25\n");
  Song made;
  made.run("clip remove Bass 1");
  made.run("clip import Bass " + made.folder.write("cut.mid", riffCutAtSplit()) + " 1");
  CHECK(bounced(crossing, "song.wav") == bounced(made, "song.wav"));
  checkRefused(song, {"clip split", "clip split Bass 1", "clip split Bass 1 1",
                      "clip split Bass 1 3", "clip split Bass 1 7",
                      "clip split Bass 1 x", "clip split Bass 1 2 3",
                      "clip split Drums 1 2"});
  CHECK(song.session.run("clip split Bass 1 3") ==
        "error: clip: a split must fall inside the clip, after 1:1 and before 3:1: 3\n");
}

TEST_CASE("undo gives back the views, the saved bytes and the bounce from before each "
          "clip command, and redo those from after it") {
  Song song;
  for (const auto& command : std::vector<std::string>{
           "clip new Keys 13", "clip new Keys 2:3 2.5 pad", "clip rename Bass 2 late",
           "clip copy Keys chorus 15", "clip copy Bass 1 3 Keys", "clip split Bass 1 3",
           "clip trim Bass 2 start 3:3", "clip trim Bass 2 end 4:2"}) {
    CAPTURE(command);
    const auto before = stateOf(song);
    song.run(command);
    const auto after = stateOf(song);
    CHECK(after != before);
    CHECK(song.run("undo") == "undid " + command + '\n');
    CHECK(stateOf(song) == before);
    CHECK(song.run("redo") == "redid " + command + '\n');
    CHECK(stateOf(song) == after);
  }
}

// --- notes: the notes view, the note commands and audition -----------------------

namespace {

// A note as a test writes it into a MIDI file: beats, a key, a velocity and a
// channel counted from 1.
struct Written {
  double beat, length;
  int key, velocity = 100, channel = 1;
};

// The notes as a MIDI file `beats` long. At one tick the note-offs come before
// the note-ons, as the note commands write them.
sf2test::Bytes midiOf(const std::vector<Written>& notes, int beats) {
  std::vector<miditest::Event> offs, ons;
  const auto tick = [](double beat) { return static_cast<std::uint32_t>(beat * 480); };
  for (const auto& note : notes) {
    ons.push_back(miditest::noteOn(tick(note.beat), note.key, note.velocity,
                                   note.channel - 1));
    offs.push_back(
        miditest::noteOff(tick(note.beat + note.length), note.key, note.channel - 1));
  }
  offs.insert(offs.end(), ons.begin(), ons.end());
  return miditest::midiFile(offs, 480 * beats);
}

miditest::Event message(std::uint32_t tick, std::uint8_t status, std::uint8_t data1,
                        std::uint8_t data2) {
  return {tick, {status, data1, data2}};
}

// A played part with a pedal, a pitch bend, a note-on that never ends and a
// note-off that ends nothing, four beats long.
sf2test::Bytes performance() {
  return miditest::midiFile(
      {message(0, 0xb0, 64, 127), miditest::noteOn(0, 64, 90),
       miditest::noteOn(0, 60, 100), message(240, 0xe0, 0, 0x50),
       miditest::noteOff(480, 60), miditest::noteOff(720, 64),
       miditest::noteOn(960, 67, 80, 1), miditest::noteOff(1200, 67, 1),
       message(1440, 0xb0, 64, 0), miditest::noteOn(1440, 72, 70),
       miditest::noteOff(1680, 50)},
      480 * 4);
}

// The Song with the performance on Keys at bar 9, its second clip.
struct Performed : Song {
  Performed() {
    run("clip import Keys " + folder.write("perform.mid", performance()) + " 9");
  }
};

const ClipNode& clipNodeOf(const Session& session, std::size_t track, std::size_t clip) {
  const auto view = session.view();
  const auto& shown = view.tracks.at(track);
  const auto& inner =
      static_cast<const Supernode&>(session.workspace().graph().node(shown.id)).inner();
  return static_cast<const ClipNode&>(inner.node(shown.clips.at(clip).id));
}

// The clip's messages that are not note-ons or note-offs, as "beat status
// data1 data2" lines.
std::vector<std::string> nonNotes(const Session& session, std::size_t track,
                                  std::size_t clip) {
  std::vector<std::string> found;
  for (const auto& entry : clipNodeOf(session, track, clip).entries()) {
    const auto kind = entry.message.status & 0xf0;
    if (kind == 0x80 || kind == 0x90) continue;
    found.push_back(std::to_string(entry.beat) + ' ' +
                    std::to_string(entry.message.status) + ' ' +
                    std::to_string(entry.message.data1) + ' ' +
                    std::to_string(entry.message.data2));
  }
  return found;
}

// A Player with one track on the steady font and an empty clip `line`, one
// bar long at bar 2, or the given notes imported there as `line`.
struct Line : Player {
  explicit Line(const std::vector<Written>* imported = nullptr) {
    run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
    if (imported)
      run("clip import Steady " + folder.write("line.mid", midiOf(*imported, 4)) +
          " 2 line");
    else
      run("clip new Steady 2 1 line");
  }
};

} // namespace

TEST_CASE("notes lists a clip's notes by start and then key, and counts its other "
          "messages") {
  Performed song;
  CHECK(song.run("notes Keys perform") ==
        "1. bar 9:1, 1 beat, key 60, velocity 100, channel 1\n"
        "2. bar 9:1, 1.5 beats, key 64, velocity 90, channel 1\n"
        "3. bar 9:3, 0.5 beats, key 67, velocity 80, channel 2\n"
        "4. bar 9:4, 1 beat, key 72, velocity 70, channel 1\n"
        "4 other messages\n");
  // The view data carries the same, in the clip's content beats.
  const auto clip = song.session.view().tracks.at(1).clips.at(1);
  CHECK(clip.others == 4);
  REQUIRE(clip.notes.size() == 4);
  CHECK(clip.notes[1].number == 2);
  CHECK(clip.notes[1].start == 0);
  CHECK(clip.notes[1].length == 1.5);
  CHECK(clip.notes[1].key == 64);
  CHECK(clip.notes[1].velocity == 90);
  CHECK(clip.notes[2].channel == 2);
  // A note-on with no note-off ends at the content's end.
  CHECK(clip.notes[3].start == 3);
  CHECK(clip.notes[3].length == 1);
  CHECK(song.run("view").find(" name \"perform\" start 32 length 4 offset 0 others 4\n"
                              "    note number 1 start 0 length 1 key 60 velocity 100 "
                              "channel 1\n") != std::string::npos);
  // Notes outside the window are listed and marked; an empty clip has none.
  song.run("clip trim Keys perform start 9:2");
  CHECK(song.run("notes Keys perform").find(
            "2. bar 9:1, 1.5 beats, key 64, velocity 90, channel 1, not heard\n"
            "3. bar 9:3,") != std::string::npos);
  song.run("clip new Keys 13 1 empty");
  CHECK(song.run("notes Keys empty") == "no notes\nno other messages\n");
  // Two note-ons of one key before their note-offs pair oldest first.
  song.run("clip import Bass " +
           song.folder.write("overlap.mid", miditest::midiFile(
                                                {miditest::noteOn(0, 60, 100),
                                                 miditest::noteOn(480, 60, 90),
                                                 miditest::noteOff(960, 60),
                                                 miditest::noteOff(1440, 60)},
                                                480 * 4)) +
           " 17");
  CHECK(song.run("notes Bass overlap") ==
        "1. bar 17:1, 2 beats, key 60, velocity 100, channel 1\n"
        "2. bar 17:2, 2 beats, key 60, velocity 90, channel 1\n"
        "no other messages\n");
  checkRefused(song, {"notes", "notes Keys", "notes Keys perform x", "notes Keys 9",
                      "notes Drums 1"});
}

TEST_CASE("notes written into an empty clip bounce on the frames the clip formula "
          "gives") {
  Line written;
  CHECK(written.run("note add Steady line 2 1 60 127") ==
        "added a note to line on Steady at 2:1, key 60\n");
  CHECK(written.run("note add Steady line 2:3 0.5 64 90 2") ==
        "added a note to line on Steady at 2:3, key 64\n");
  CHECK(written.run("notes Steady line") ==
        "1. bar 2:1, 1 beat, key 60, velocity 127, channel 1\n"
        "2. bar 2:3, 0.5 beats, key 64, velocity 90, channel 2\n"
        "no other messages\n");
  // They read and sound as the same notes imported there.
  const std::vector<Written> notes{{0, 1, 60, 127}, {2, 0.5, 64, 90, 2}};
  Line made(&notes);
  CHECK(written.run("view") == made.run("view"));
  const auto left = bounced(written.session, 0);
  CHECK(left == bounced(made.session, 0));
  // Bar 2 at tempo 120 is beat 4, frame 96000; the second note is at beat 6.
  REQUIRE(left.size() > 156000);
  CHECK(silent(left, 0, 96000));
  CHECK(sounding(left, 96000 + 50, 120000));
  CHECK(silent(left, 120000 + 200, 144000));
  CHECK(sounding(left, 144000 + 50, 156000));
}

TEST_CASE("note move, resize, velocity and remove, of one note or several") {
  const auto editing = [](const std::vector<std::string>& commands,
                          const std::vector<Written>& expected) {
    CAPTURE(commands.back());
    Line written;
    for (const auto& command : {"note add Steady line 2 1 60 127",
                                "note add Steady line 2:2 0.5 62 127",
                                "note add Steady line 2:3 0.5 64 127"})
      written.run(command);
    for (const auto& command : commands) written.run(command);
    Line made(&expected);
    CHECK(written.run("notes Steady line") == made.run("notes Steady line"));
    CHECK(bounced(written.session, 0) == bounced(made.session, 0));
  };
  editing({"note move Steady line 1 2:4"},
          {{1, 0.5, 62, 127}, {2, 0.5, 64, 127}, {3, 1, 60, 127}});
  editing({"note move Steady line 2 2:2 67"},
          {{0, 1, 60, 127}, {1, 0.5, 67, 127}, {2, 0.5, 64, 127}});
  // Several together: the first to the position and key, the others with it.
  editing({"note move Steady line 2,3 2:1.5 63"},
          {{0, 1, 60, 127}, {0.5, 0.5, 63, 127}, {1.5, 0.5, 65, 127}});
  editing({"note resize Steady line 1 0.25"},
          {{0, 0.25, 60, 127}, {1, 0.5, 62, 127}, {2, 0.5, 64, 127}});
  editing({"note resize Steady line 2-3 +0.25"},
          {{0, 1, 60, 127}, {1, 0.75, 62, 127}, {2, 0.75, 64, 127}});
  editing({"note resize Steady line 1,3 -0.25"},
          {{0, 0.75, 60, 127}, {1, 0.5, 62, 127}, {2, 0.25, 64, 127}});
  editing({"note velocity Steady line 1,3 40"},
          {{0, 1, 60, 40}, {1, 0.5, 62, 127}, {2, 0.5, 64, 40}});
  editing({"note remove Steady line 2"}, {{0, 1, 60, 127}, {2, 0.5, 64, 127}});
  editing({"note remove Steady line 1-3"}, {});

  Line line;
  line.run("note add Steady line 2 1 60 127");
  line.run("note add Steady line 2:2 0.5 62 127");
  CHECK(line.run("note move Steady line 1,2 3 61") ==
        "moved 2 notes of line on Steady to 3:1, key 61\n");
  CHECK(line.run("note move Steady line 2 3:3") ==
        "moved note 2 of line on Steady to 3:3\n");
  CHECK(line.run("note resize Steady line 1 2") == "resized note 1 of line on Steady\n");
  CHECK(line.run("note velocity Steady line 1-2 64") ==
        "set velocity 64 on 2 notes of line on Steady\n");
  CHECK(line.run("note remove Steady line 2,1") ==
        "removed 2 notes from line on Steady\n");
}

TEST_CASE("an imported clip keeps every message that is not a note, in place, through "
          "each note command") {
  Performed song;
  const auto others = nonNotes(song.session, 1, 1);
  REQUIRE(others.size() == 3);
  for (const auto& command : std::vector<std::string>{
           "note add Keys perform 9:2.5 0.5 48", "note move Keys perform 1,2 9:1.5 59",
           "note resize Keys perform 3-4 +0.25", "note velocity Keys perform 1,5 33",
           "note remove Keys perform 2", "note move Keys perform 4 9:4 40",
           "note resize Keys perform 1 3"}) {
    CAPTURE(command);
    song.run(command);
    CHECK(nonNotes(song.session, 1, 1) == others);
    CHECK(song.session.view().tracks.at(1).clips.at(1).others == 4);
  }
}

TEST_CASE("a note past the content's end extends it, and the window follows only when "
          "it ended there") {
  Performed song;
  // The window ends at the content's end: it follows.
  CHECK(song.run("note add Keys perform 10:2 1 60") ==
        "added a note to perform on Keys at 10:2, key 60\n");
  auto keys = song.session.view().tracks.at(1);
  CHECK(keys.clips.at(1).length == 6);
  CHECK(song.run("note move Keys perform 5 11") ==
        "moved note 5 of perform on Keys to 11:1\n");
  CHECK(song.session.view().tracks.at(1).clips.at(1).length == 9);
  // A window trimmed short of its content stays where it ends.
  song.run("clip trim Keys perform end 9:3");
  song.run("note add Keys perform 12 1 62");
  CHECK(song.session.view().tracks.at(1).clips.at(1).length == 2);
  // An empty clip's content ends with its window, so its window follows.
  song.run("clip new Keys 13 1 empty");
  song.run("note add Keys empty 13:3 1 60");
  CHECK(song.session.view().tracks.at(1).clips.at(2).length == 4);
  song.run("note add Keys empty 14 2 60");
  CHECK(song.session.view().tracks.at(1).clips.at(2).length == 6);
  CHECK(reopenedView(song) == song.run("view"));
}

TEST_CASE("each note refusal changes nothing") {
  Performed song;
  checkRefused(
      song,
      {"note", "note fly", "note add", "note add Keys perform 9 1",
       "note add Keys perform 9 1 128",
       "note add Keys perform 9 1 -1", "note add Keys perform 9 1 60 0",
       "note add Keys perform 9 1 60 128", "note add Keys perform 9 1 60 100 0",
       "note add Keys perform 9 1 60 100 17", "note add Keys perform 9 0 60",
       "note add Keys perform 9 -1 60", "note add Keys perform 9 x 60",
       "note add Keys perform 9 nan 60", "note add Keys perform 8 1 60",
       "note add Keys perform 9 1 60 100 1 x", "note add Drums perform 9 1 60",
       "note add Keys nothing 9 1 60", "note move Keys perform 9 9",
       "note move Keys perform 0 9", "note move Keys perform 1,1 9",
       "note move Keys perform 1,2-1 9", "note move Keys perform 2-1 9",
       "note move Keys perform x 9", "note move Keys perform 1, 9",
       "note move Keys perform 4 9 128", "note move Keys perform 1,2 9 125",
       "note move Keys perform 4 8", "note move Keys perform 1",
       "note resize Keys perform 1 0",
       "note resize Keys perform 1 -1", "note resize Keys perform 1 x",
       "note resize Keys perform 1 +x", "note resize Keys perform 9 1",
       "note velocity Keys perform 1 0", "note velocity Keys perform 1 128",
       "note velocity Keys perform 9 64", "note remove Keys perform",
       "note remove Keys perform 9", "note remove Keys perform 1 2",
       "note add Keys perform 9:1.5 1 60", "note add Keys perform 9:4 0.5 72",
       "note move Keys perform 1 9:2 64", "note move Keys perform 1 9:4 72"});
  CHECK(song.session.run("note move Keys perform 9 9") ==
        "error: note: perform on Keys has no note 9\n");
  CHECK(song.session.run("note add Keys perform 9 1 128") ==
        "error: key: must be from 0 to 127: 128\n");
  CHECK(song.session.run("note add Keys perform 8 1 60") ==
        "error: note: a note must start from 9:1, where the clip's content begins: 8\n");
  CHECK(song.session.run("note move Keys perform 1,2 9 125") ==
        "error: note: a key must be from 0 to 127\n");
  CHECK(song.session.run("note resize Keys perform 1 -1") ==
        "error: note: a length must be more than 0 beats\n");
  // Overlapping a note of its key and channel would pair their messages anew.
  CHECK(song.session.run("note add Keys perform 9:1.5 1 60") ==
        "error: note: a note may not overlap another of its key and channel\n");
  CHECK(song.session.run("note fly") ==
        "error: usage: note add|move|resize|velocity|remove ...\n");
}

TEST_CASE("undo gives back the views, the saved bytes and the bounce from before each "
          "note command, and redo those from after it") {
  Performed song;
  for (const auto& command : std::vector<std::string>{
           "note add Keys perform 9:2 0.5 70", "note add Keys perform 11 1 60 20 3",
           "note move Keys perform 1,3 9:3 61", "note resize Keys perform 2 2",
           "note resize Keys perform 1-4 -0.25", "note velocity Keys perform 2,4 10",
           "note remove Keys perform 1", "note remove Keys perform 1-3"}) {
    CAPTURE(command);
    const auto before = stateOf(song);
    song.run(command);
    const auto after = stateOf(song);
    CHECK(after != before);
    CHECK(song.run("undo") == "undid " + command + '\n');
    CHECK(stateOf(song) == before);
    CHECK(song.run("redo") == "redid " + command + '\n');
    CHECK(stateOf(song) == after);
  }
  // A velocity a note already has changes nothing and is no step of undo.
  const auto velocity = song.session.view().tracks.at(1).clips.at(1).notes.at(0).velocity;
  song.run("note velocity Keys perform 1 " + std::to_string(velocity));
  CHECK(song.run("undo") == "undid note remove Keys perform 1-3\n");
}

TEST_CASE("audition sounds a key on a track as a one-note bounce, and changes nothing") {
  Line line;
  line.run("note add Steady line 2 1 60 127");
  const auto before = fingerprint(line.session);
  const auto view = line.run("view");
  // It sounds as a song of that one key, a beat long at tempo 120.
  Line key;
  key.run("clip remove Steady line");
  key.run("clip new Steady 1 0.25 key");
  key.run("note add Steady key 1 1 64 127");
  const auto expected = bounced(key.session, 0);
  REQUIRE(expected.size() > 24000);
  CHECK(line.run("audition Steady 64 127") == "sounded key 64 on Steady\n");
  CHECK(line.heard->rate == 48000);
  // Through the device Play uses, which stays on.
  CHECK(line.heard->opened == 1);
  CHECK(line.heard->finished == 0);
  CHECK(fingerprint(line.session) == before);
  CHECK(line.run("view") == view);
  // Stopped, the device runs the project on, and the key sounds from its next
  // block through the track's own instrument.
  line.stoppedSteps((expected.size() + 499) / 500);
  const auto& heard = line.heard->left;
  CHECK(std::equal(expected.begin(), expected.end(), heard.begin()));
  CHECK(std::all_of(heard.begin() + static_cast<std::ptrdiff_t>(expected.size()),
                    heard.end(), [](float sample) { return std::abs(sample) < 1e-4f; }));
  // It is no step of undo and drops nothing that could be redone.
  CHECK(line.run("undo") == "undid note add Steady line 2 1 60 127\n");
  line.run("audition Steady 60");
  CHECK(line.run("redo") == "redid note add Steady line 2 1 60 127\n");
  // Saved, an audition leaves nothing unsaved.
  line.run("save " + line.folder.quoted("line.mg"));
  line.run("audition Steady 62");
  CHECK_FALSE(line.session.unsaved());
  // It runs while playing, and Play goes on.
  line.run("play");
  line.steps(2);
  CHECK(line.run("audition 1 60") == "sounded key 60 on Steady\n");
  CHECK(line.run("notes Steady line").rfind("1. bar 2:1", 0) == 0);
  line.steps(2);
  line.run("stop");
  CHECK(line.heard->opened == 1);

  const auto unchanged = fingerprint(line.session);
  for (const auto* refused : {"audition", "audition Steady", "audition Steady 128",
                              "audition Steady 60 0", "audition Steady 60 128",
                              "audition Steady x", "audition Drums 60",
                              "audition Steady 60 100 1"}) {
    CAPTURE(refused);
    CHECK(line.session.run(refused).rfind("error: ", 0) == 0);
  }
  CHECK(fingerprint(line.session) == unchanged);
  Session::Options silentOptions;
  silentOptions.device = {};
  Session silentSession(silentOptions);
  silentSession.run("track add Steady " + line.folder.quoted("steady.sf2"));
  CHECK(silentSession.run("audition Steady 60") ==
        "error: audition: there is no sound device\n");
}

TEST_CASE("an audition while playing sounds through the track from the next block, and "
          "the song plays as before") {
  Line line;
  line.run("note add Steady line 2 2 60 127");
  const auto song = bounced(line.session, 0);
  Line key;
  key.run("clip remove Steady line");
  key.run("clip new Steady 1 0.25 key");
  key.run("note add Steady key 1 1 64 90");
  const auto alone = bounced(key.session, 0);

  line.run("play");
  line.steps(10);
  CHECK(line.run("audition Steady 64 90") == "sounded key 64 on Steady\n");
  // Nothing more was heard until the next block.
  CHECK(line.heard->left.size() == 5000);
  line.steps(210);
  line.run("stop");
  const auto& heard = line.heard->left;
  REQUIRE(heard.size() == 110000);
  REQUIRE(song.size() >= 110000);
  // The song's note, at bar 2, is in what was heard.
  CHECK(sounding(heard, 96100, 108000));
  // Each sample is the song's, with the key's from block eleven: the two never
  // sound at once, so the instrument plays each as it plays it alone.
  for (std::size_t i = 0; i < heard.size(); ++i) {
    const float added = i >= 5000 && i - 5000 < alone.size() ? alone[i - 5000] : 0.0f;
    // The key's release goes on below -80 dBFS, where the bounce cuts it.
    if (i >= 5000 + alone.size() && song[i] == 0.0f) {
      REQUIRE_MESSAGE(std::abs(heard[i]) < 1e-4f, "sample " << i);
      continue;
    }
    REQUIRE_MESSAGE(heard[i] == song[i] + added, "sample " << i);
  }
  CHECK(sounding(heard, 5100, 20000));
  CHECK(line.heard->opened == 1);
}

TEST_CASE("with the device off, an audition opens it and it closes once the key has rung "
          "out") {
  Line line;
  CHECK(line.run("device always-on off") == "sound device opens at play, closed\n");
  line.run("audition Steady 60");
  CHECK(line.heard->opened == 1);
  CHECK(line.run("device") == "sound device opens at play, open\n");
  // Held for 48 blocks, released in the 49th, then a tenth of a second quiet.
  CHECK(stepsUntilClosed(line, 100) == 60);
  CHECK(line.heard->finished == 1);
  CHECK(line.run("device") == "sound device opens at play, closed\n");
  const auto& heard = line.heard->left;
  REQUIRE(heard.size() == 59 * 500);
  CHECK(sounding(heard, 100, 24000));
  CHECK(silent(heard, 24100, heard.size()));
  // While playing, it is the open device's. A key still held at Stop is held
  // on, and the device closes once it has rung out.
  line.run("play");
  line.steps(2);
  line.run("audition Steady 62");
  line.steps(2);
  CHECK(line.heard->opened == 2);
  line.run("stop");
  // From frame 1000 the key is held to 25000: 46 blocks after Stop, the
  // release in the 47th, and ten quiet.
  CHECK(stepsUntilClosed(line, 100) == 58);
  CHECK(line.heard->finished == 2);
}

TEST_CASE("an audition on a device that does not run yet waits, and does not hang") {
  Line line;
  line.heard->running = false;
  CHECK(line.run("audition Steady 60") == "sounded key 60 on Steady\n");
  // A block of silence goes out; the key waits for the device.
  line.stoppedSteps(1);
  CHECK(line.heard->left.size() == 500);
  CHECK(silent(line.heard->left, 0, 500));
  line.heard->running = true;
  line.stoppedSteps(24);
  CHECK(sounding(line.heard->left, 600, 12000));
}

TEST_CASE("note commands run while playing and are heard from the next block, undo and "
          "redo included, and no Engine is built") {
  for (const auto* command :
       {"note add Steady line 2:1.5 1 67 127", "note move Steady line 1 2:2 62",
        "note move Steady line 1,2 2:1.5", "note resize Steady line 1 1.5",
        "note velocity Steady line 1 40", "note remove Steady line 1"}) {
    CAPTURE(command);
    Line line;
    line.run("note add Steady line 2 1 60 127");
    line.run("note add Steady line 2:3 0.5 64 127");
    const auto before = bounced(line.session, 0);
    line.run("play");
    // Frame 48000 is beat 2; the clip starts at beat 4.
    line.steps(96);
    const auto built = line.session.enginesBuilt();
    line.run(command);
    // To frame 140000, beat 5.83: heard as the edited song's bounce.
    line.steps(184);
    const auto edited = bounced(line.session, 0);
    CHECK(edited != before);
    CHECK(sameAs(line.heard->left, edited, 48000, 140000));
    // Undone at beat 5.83, the song plays on as it was: key 64 at beat 6.
    CHECK(line.run("undo") == std::string("undid ") + command + '\n');
    line.steps(120);
    CHECK(sameAs(line.heard->left, before, 142000, 190000));
    CHECK(line.run("redo") == std::string("redid ") + command + '\n');
    line.steps(2);
    CHECK(line.session.enginesBuilt() == built);
    line.run("stop");
  }
}

TEST_CASE("a note removed while it sounds is silent from the next block, and its clip "
          "plays on") {
  Line line;
  line.run("note add Steady line 2 1 60 127");
  line.run("note add Steady line 2:3 0.5 64 127");
  line.run("play");
  // Frame 108000 is beat 4.5, inside key 60.
  line.steps(216);
  REQUIRE(sounding(line.heard->left, 96000 + 100, 108000));
  CHECK(line.run("note remove Steady line 1") == "removed note 1 from line on Steady\n");
  line.steps(144);
  // Key 60 is released at once; key 64 plays at beat 6 as the edited song's bounce.
  const auto edited = bounced(line.session, 0);
  CHECK(silent(line.heard->left, 108000 + 500, 144000));
  CHECK(sounding(line.heard->left, 144000 + 100, 156000));
  CHECK(sameAs(line.heard->left, edited, 140000, 180000));
}