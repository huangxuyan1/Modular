#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "Script.h"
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

// The DAW session, driven by command text as the prompt drives it, with no
// sound card. Every soundfont and MIDI file is built here and written to a
// folder of the test's own; the repository ships none.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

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
          << clip->entries().size() << '\n';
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

TEST_CASE("a new project holds a timer, a mix node and a main output, wired mix to "
          "output") {
  Session session;
  CHECK(session.run("new") == "new project\n");
  const auto& graph = session.workspace().graph();
  REQUIRE(graph.nodeCount() == 3);
  REQUIRE(nodesOf<TimerNode>(graph).size() == 1);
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
          "and an audio output, wired timer to track to mix") {
  Song song;
  const auto& workspace = song.session.workspace();
  const auto& graph = workspace.graph();
  const auto timer = nodesOf<TimerNode>(graph).at(0);
  const auto mix = nodesOf<MixNode>(graph).at(0);
  const auto& mixNode = static_cast<const MixNode&>(graph.node(mix));
  const auto tracks = nodesOf<Supernode>(graph);
  REQUIRE(tracks.size() == 2);
  CHECK(mixNode.inputCount() == 2); // the first took the free input, the second added one

  for (std::size_t t = 0; t < tracks.size(); ++t) {
    const auto track = tracks[t];
    CAPTURE(t);
    CHECK(workspace.annotation(track, "daw.role") == "track");
    CHECK(workspace.annotation(track, "daw.name") == (t == 0 ? "Bass" : "Keys"));
    CHECK(workspace.annotation(track, "daw.order") == std::to_string(t + 1));

    const auto& face = static_cast<const Supernode&>(graph.node(track));
    REQUIRE(face.inputs().size() == 1);
    REQUIRE(face.outputs().size() == 1);
    CHECK(face.inputs()[0].type == PortType::event(subtype::Transport));
    CHECK(face.outputs()[0].type == PortType::audio(2));
    const auto transport = static_cast<const TimerNode&>(graph.node(timer)).transport();
    CHECK(wired(graph, timer, transport, track, face.inputs()[0].id));
    CHECK(wired(graph, track, face.outputs()[0].id, mix, mixNode.in(std::uint32_t(t))));

    const auto& inner = face.inner();
    const auto merges = nodesOf<EventMergeNode>(inner);
    const auto instruments = nodesOf<Supernode>(inner);
    REQUIRE(merges.size() == 1);
    REQUIRE(instruments.size() == 1);
    CHECK(boundaries(inner, BoundaryDirection::Input).size() == 1);
    CHECK(boundaries(inner, BoundaryDirection::Output).size() == 1);
    const auto& merge = static_cast<const EventMergeNode&>(inner.node(merges[0]));
    CHECK(merge.eventSubtype() == subtype::Midi);
    CHECK(merge.inputCount() == nodesOf<ClipNode>(inner).size());

    // The instrument: a supernode declaring its role, one MIDI input and one
    // audio output, around one linked soundfont node.
    const auto instrument = instruments[0];
    CHECK(workspace.annotation({track}, instrument, kNoPort, "daw.role") == "instrument");
    const auto& wrapper = static_cast<const Supernode&>(inner.node(instrument));
    REQUIRE(wrapper.inputs().size() == 1);
    REQUIRE(wrapper.outputs().size() == 1);
    CHECK(wrapper.inputs()[0].type == PortType::event(subtype::Midi));
    CHECK(wrapper.outputs()[0].type == PortType::audio(2));
    CHECK(wired(inner, merges[0], merge.out(), instrument, wrapper.inputs()[0].id));
    const auto out = boundaries(inner, BoundaryDirection::Output)[0];
    CHECK(wired(inner, instrument, wrapper.outputs()[0].id, out,
                static_cast<const BoundaryNode&>(inner.node(out)).port()));
    const auto fonts = nodesOf<SoundFontNode>(wrapper.inner());
    REQUIRE(fonts.size() == 1);
    CHECK(wrapper.inner().nodeCount() == 3);
    const auto& font = static_cast<const SoundFontNode&>(wrapper.inner().node(fonts[0]));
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
  const auto bass = nodesOf<Supernode>(graph).at(0);
  const auto& inner = static_cast<const Supernode&>(graph.node(bass)).inner();
  const auto clips = nodesOf<ClipNode>(inner);
  REQUIRE(clips.size() == 2);
  const auto transport = boundaries(inner, BoundaryDirection::Input).at(0);
  const auto transportPort =
      static_cast<const BoundaryNode&>(inner.node(transport)).port();
  const auto merge = nodesOf<EventMergeNode>(inner).at(0);
  const auto& mergeNode = static_cast<const EventMergeNode&>(inner.node(merge));
  REQUIRE(mergeNode.inputCount() == 2);
  for (std::uint32_t i = 0; i < 2; ++i) {
    const auto& clip = static_cast<const ClipNode&>(inner.node(clips[i]));
    CHECK(wired(inner, transport, transportPort, clips[i], clip.transport()));
    CHECK(wired(inner, clips[i], clip.midi(), merge, mergeNode.in(i)));
    CHECK(workspace.annotation({bass}, clips[i], kNoPort, "daw.name") == "riff");
    CHECK(clip.length() == 16.0);
    CHECK(clip.entries().size() == 32);
  }
  CHECK(static_cast<const ClipNode&>(inner.node(clips[0])).start() == 0.0);
  CHECK(static_cast<const ClipNode&>(inner.node(clips[1])).start() == 32.0);

  const auto keys = nodesOf<Supernode>(graph).at(1);
  const auto& keysInner = static_cast<const Supernode&>(graph.node(keys)).inner();
  const auto chorus = nodesOf<ClipNode>(keysInner).at(0);
  CHECK(static_cast<const ClipNode&>(keysInner.node(chorus)).start() == 18.0);
  CHECK(workspace.annotation({keys}, chorus, kNoPort, "daw.name") == "chorus");
}

// --- the views -------------------------------------------------------------

TEST_CASE("tracks lists each track's number, name, instrument and clip count") {
  Song song;
  CHECK(song.run("tracks") ==
        "1. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  Session empty;
  CHECK(empty.run("tracks") == "no tracks\n");
}

TEST_CASE("arrangement prints the tempo, each track and each clip with its start, "
          "length and seconds") {
  Song song;
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. riff: bar 1:1 at 0.000 s, 4 bars\n"
        "   2. riff: bar 9:1 at 15.000 s, 4 bars\n"
        "2. Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. chorus: bar 5:3 at 8.438 s, 1.5 bars\n");
  song.run("track add Empty " + song.font);
  CHECK(song.run("arrangement").ends_with("3. Empty: soundfont tone.sf2, preset 0:0\n"
                                          "   no clips\n"));
  Session empty;
  CHECK(empty.run("arrangement") == "tempo 120\nno tracks\n");
}

TEST_CASE("a clip at bar 9 reads 15 seconds at tempo 128 and 30 at tempo 64, and no clip "
          "data changes") {
  Song song;
  CHECK(song.run("arrangement").find("   2. riff: bar 9:1 at 15.000 s, 4 bars\n") !=
        std::string::npos);
  const auto before = fingerprint(song.session);
  CHECK(song.run("tempo 64") == "tempo 64\n");
  CHECK(song.run("arrangement").find("   2. riff: bar 9:1 at 30.000 s, 4 bars\n") !=
        std::string::npos);
  CHECK(song.run("tempo 128") == "tempo 128\n");
  CHECK(fingerprint(song.session) == before);
}

TEST_CASE("tracks are read from the graph each time and sorted by their own order") {
  Song song;
  song.run("track add Pad " + song.font);
  auto& workspace = song.session.workspace();
  const auto tracks = nodesOf<Supernode>(workspace.graph());
  REQUIRE(tracks.size() == 3);
  // Bass, Keys, Pad as added; reorder through the annotations alone.
  workspace.setAnnotation(tracks[0], "daw.order", "7");
  workspace.setAnnotation(tracks[1], "daw.order", "-2");
  workspace.setAnnotation(tracks[2], "daw.order", "7");
  CHECK(song.run("tracks") ==
        "1. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "2. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "3. Pad: soundfont tone.sf2, preset 0:0, 0 clips\n");
  // Equal numbers keep the order the nodes were added; missing or unreadable
  // ones go last, in that order too.
  workspace.removeAnnotation(tracks[1], "daw.order");
  workspace.setAnnotation(tracks[2], "daw.order", "first");
  CHECK(song.run("tracks") ==
        "1. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "3. Pad: soundfont tone.sf2, preset 0:0, 0 clips\n");
  // A new track goes after the highest number.
  workspace.setAnnotation(tracks[0], "daw.order", "41");
  song.run("track add Lead " + song.font);
  const auto lead = nodesOf<Supernode>(workspace.graph()).at(3);
  CHECK(workspace.annotation(lead, "daw.order") == "42");
}

TEST_CASE("a track deleted through the plain graph calls is gone from the views") {
  Song song;
  auto& workspace = song.session.workspace();
  workspace.deleteNodeWithConnections(nodesOf<Supernode>(workspace.graph()).at(0));
  CHECK(song.run("tracks") == "1. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
}

// --- naming and positions ------------------------------------------------

TEST_CASE("a track is named by its name or its number") {
  Song song;
  song.run("clip import 2 " + song.riff + " 3 by-number");
  CHECK(song.run("tracks").find("2. Keys: soundfont tone.sf2, preset 0:0, 2 clips\n") !=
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
      "3. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"));
}

TEST_CASE("a position is a bar or bar:beat, counted from 1, the beat with a fraction") {
  Song song;
  song.run("clip import Keys " + song.hook + " 1");
  song.run("clip import Keys " + song.hook + " 2:4");
  song.run("clip import Keys " + song.hook + " 3:1.5");
  song.run("clip import Keys " + song.hook + " \"12:4.25\"");
  CHECK(song.run("arrangement").ends_with(
        "2. Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. hook: bar 1:1 at 0.000 s, 1.5 bars\n"
        "   2. hook: bar 2:4 at 3.281 s, 1.5 bars\n"
        "   3. hook: bar 3:1.5 at 3.984 s, 1.5 bars\n"
        "   4. chorus: bar 5:3 at 8.438 s, 1.5 bars\n"
        "   5. hook: bar 12:4.25 at 22.148 s, 1.5 bars\n"));
  const auto before = fingerprint(song.session);
  for (const auto* bad :
       {"0", "-1", "2:0", "2:5", "2:", ":3", "x", "1.5", "2:1:1", "nan"}) {
    CAPTURE(bad);
    CHECK(song.session.run("clip import Keys " + song.hook + ' ' + bad) ==
          "error: position: must be a bar, or bar:beat, counted from 1: " +
              std::string(bad) + '\n');
  }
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
  const auto& graph = session.workspace().graph();
  const auto timer = nodesOf<TimerNode>(graph).at(0);
  CHECK(static_cast<const TimerNode&>(graph.node(timer)).tempo() == 97.5);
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
  auto& timer = static_cast<TimerNode&>(graph.node(nodesOf<TimerNode>(graph).at(0)));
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
  return static_cast<const Supernode&>(graph.node(nodesOf<Supernode>(graph).at(index)))
      .inner();
}

SoundFontNode& fontOf(Session& session, std::size_t track) {
  auto& graph = session.workspace().graph();
  auto& inner =
      static_cast<Supernode&>(graph.node(nodesOf<Supernode>(graph).at(track))).inner();
  auto& wrapper = static_cast<Supernode&>(inner.node(nodesOf<Supernode>(inner).at(0)));
  return static_cast<SoundFontNode&>(
      wrapper.inner().node(nodesOf<SoundFontNode>(wrapper.inner()).at(0)));
}

std::string saved(Song& song) {
  std::vector<NodeCodec> codecs;
  for (const auto list : {primitiveCodecs(), eventMergeCodecs(), timelineCodecs(),
                          mainOutputCodecs()})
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

TEST_CASE("track rename changes the name annotation and nothing heard") {
  Song song;
  const auto before = fingerprint(song.session);
  const auto sound = bounced(song, "before.wav");
  CHECK(song.run("track rename Bass Low") == "renamed track Bass to Low\n");
  CHECK_FALSE(song.session.failed());
  CHECK(song.run("tracks") ==
        "1. Low: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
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
        "1. Pad: soundfont tone.sf2, preset 0:0, 0 clips\n"
        "2. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "3. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(song.run("track move 2 3") == "moved track Bass to 3\n");
  CHECK(song.run("tracks") ==
        "1. Pad: soundfont tone.sf2, preset 0:0, 0 clips\n"
        "2. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "3. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n");
  // No list is made: the same nodes, each track's own order annotation.
  auto& workspace = song.session.workspace();
  CHECK(workspace.graph().nodeIds() == nodes);
  const auto tracks = nodesOf<Supernode>(workspace.graph());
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
  CHECK(song.run("tracks") == "1. Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(nodesOf<Supernode>(graph).size() == 1);
  // Bass held the first input: it is free, and the next track takes it.
  REQUIRE(mixNode.inputCount() == 2);
  CHECK(graph.connectionsOf(mix, mixNode.in(0)).empty());
  CHECK(graph.connections().size() == 3); // timer, Keys to mix, mix to output
  const auto text = saved(song);
  CHECK(text.find("Bass") == std::string::npos);
  CHECK(text.find("riff") == std::string::npos); // Bass's clips' names
  CHECK(text.find("chorus") != std::string::npos);
  CHECK(text.find("Keys") != std::string::npos);
  CHECK(annotationsOf(song.session).size() == 5); // Keys: 3, its instrument and clip

  song.run("track add Lead " + song.font);
  CHECK(mixNode.inputCount() == 2);
  CHECK_FALSE(graph.connectionsOf(mix, mixNode.in(0)).empty());
  CHECK(song.run("track remove Lead") == "removed track Lead\n");
  // The last input goes once free; the first stays, as a new project has it.
  CHECK(song.run("track remove Keys") == "removed track Keys\n");
  CHECK(mixNode.inputCount() == 1);
  CHECK(graph.nodeCount() == 3);
  CHECK(graph.connections().size() == 1);
  CHECK(annotationsOf(song.session).empty());
  CHECK(nodesOf<Supernode>(graph).empty());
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
        "1. Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. Keys: soundfont other.sf2, preset 0:0, 1 clip\n");
  CHECK(fontOf(song.session, 1).linkedFile() == song.folder.path / "other.sf2");

  // A track whose file went missing: silent, with a warning, until repaired.
  auto& bass = fontOf(song.session, 0);
  bass.restoreLink(song.folder.path / "lost.sf2", std::nullopt, 0, 33);
  CHECK_FALSE(bass.ready());
  CHECK(bass.warnings().size() == 1);
  CHECK(song.run("track sound Bass " + song.font) ==
        "Bass plays soundfont tone.sf2, preset 0:33\n");
  CHECK(bass.ready());
  CHECK(bass.warnings().empty());
  CHECK(bass.linkedFile() == song.folder.path / "tone.sf2");

  song.folder.write("not-a-font.sf2", {'R', 'I', 'F', 'F', 0, 0, 0, 0});
  checkRefused(song, {"track sound", "track sound Bass",
                      "track sound Bass " + song.font + " 0 extra",
                      "track sound Bass " + song.font + " 5:9",
                      "track sound Bass " + song.font + " x",
                      "track sound Bass " + song.folder.quoted("missing.sf2"),
                      "track sound Bass " + song.folder.quoted("not-a-font.sf2"),
                      "track sound Drums " + song.font});
  CHECK(bass.linkedFile() == song.folder.path / "tone.sf2");
  CHECK(bass.program() == 33);
  CHECK(bass.ready());
}

TEST_CASE("clip move changes the clip's start and nothing else") {
  Song song;
  const auto before = fingerprint(song.session);
  CHECK(song.run("clip move Bass 2 3:2") == "moved clip riff on Bass to 3:2\n");
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. riff: bar 1:1 at 0.000 s, 4 bars\n"
        "   2. riff: bar 3:2 at 4.219 s, 4 bars\n"
        "2. Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. chorus: bar 5:3 at 8.438 s, 1.5 bars\n");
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
  CHECK(merge.inputCount() == 1);
  // In to the clip, the clip to the merge, the merge to the instrument, out.
  CHECK(inner.connections().size() == 4);
  CHECK(annotationsOf(song.session).size() == 10); // 5 a track, one clip each
  CHECK(song.run("arrangement") ==
        "tempo 128\n"
        "1. Bass: soundfont tone.sf2, preset 0:33\n"
        "   1. riff: bar 9:1 at 15.000 s, 4 bars\n"
        "2. Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. chorus: bar 5:3 at 8.438 s, 1.5 bars\n");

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
    CHECK(Session().run(command).find("unknown command") == std::string::npos);
  }
  for (const auto* expected :
       {"new", "open", "save", "quit", "tempo", "track add", "track rename",
        "track move", "track remove", "track sound", "clip import", "clip move", "clip remove", "tracks",
        "arrangement", "bounce", "help"}) {
    CAPTURE(expected);
    CHECK(std::count(commands.begin(), commands.end(), expected) == 1);
  }
  CHECK(session.run("help me") == "error: usage: help\n");
}

TEST_CASE("track and clip list their commands when the second word is not one") {
  Session session;
  CHECK(session.run("track fly") ==
        "error: usage: track add|rename|move|remove|sound ...\n");
  CHECK(session.run("clip") == "error: usage: clip import|move|remove ...\n");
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
                     "1. Bass: soundfont tone.sf2, preset 0:0, 0 clips\n");

  std::istringstream good("tempo 100\ntracks");
  std::ostringstream quiet;
  CHECK(daw::runScript(session, good, quiet));
  CHECK(quiet.str() == "tempo 100\n1. Bass: soundfont tone.sf2, preset 0:0, 0 clips\n");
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
