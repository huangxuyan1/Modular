#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

#include "Bounce.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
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

// --- play and stop -----------------------------------------------------------

namespace {

// Where a test's Play sends its blocks: it keeps every frame, and can fail
// after a number of blocks the way a device does.
struct Heard {
  std::vector<float> left, right;
  std::atomic<std::size_t> blocks{0};
  std::size_t finished = 0; // Stops that let the device play out its queue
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

private:
  std::shared_ptr<Heard> heard_;
};

daw::OpenDevice testDevice(const std::shared_ptr<Heard>& heard) {
  return [heard](double rate,
                 std::uint32_t maxBlock) -> std::unique_ptr<daw::SoundDevice> {
    heard->rate = rate;
    heard->maxBlock = maxBlock;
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
  // One track on a steady font that releases within a millisecond, playing
  // the MIDI file as one clip at bar 1.
  void song(const std::vector<std::uint8_t>& midi) {
    run("track add Steady " + folder.write("steady.sf2", steadyFont(8000, -12000)));
    run("clip import Steady " + folder.write("song.mid", midi));
  }
};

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
  CHECK(player.heard->finished == 1);
  // Stopped, nothing more is heard.
  CHECK_FALSE(player.session.step());
  CHECK(player.run("status") == "bar 1:3.708, tempo 120, stopped\n");
  // The position after Stop is where the next Play starts.
  CHECK(player.run("play") == "playing from bar 1:3.708\n");
  player.steps(200);
  player.run("stop");
  CHECK(player.heard->rate == 48000);
  CHECK(player.heard->maxBlock == 500);

  const auto left = bounced(player.session, 0), right = bounced(player.session, 1);
  REQUIRE(player.heard->left.size() == 165000);
  REQUIRE(left.size() > 165000);
  CHECK(sounding(player.heard->left, 100, 12000));
  const auto& heard = *player.heard;
  CHECK(std::equal(heard.left.begin(), heard.left.end(), left.begin()));
  CHECK(std::equal(heard.right.begin(), heard.right.end(), right.begin()));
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

TEST_CASE("while playing, the timeline commands and views work and an edit answers "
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
  for (const auto& edit : std::vector<std::string>{
           "track add Other " + font, "clip import Steady " + midi, "new",
           "bounce " + player.folder.quoted("song.wav"), "track", "frobnicate"}) {
    CAPTURE(edit);
    CHECK(player.session.run(edit) == "error: stop before editing\n");
    CHECK(fingerprint(player.session) == before);
  }
  CHECK_FALSE(std::filesystem::exists(player.folder.path / "song.wav"));
  CHECK(player.run("tracks") == tracks);
  CHECK(player.run("arrangement") == arrangement);
  CHECK(player.run("tempo") == "tempo 120\n");
  CHECK(player.run("seek 2") == "at bar 2:1\n");
  CHECK(player.run("tempo 90") == "tempo 90\n");
  CHECK(player.run("status") == "bar 2:1, tempo 90, playing\n");
  player.steps(3);
  player.run("stop");
  CHECK(player.run("track add Other " + font).rfind("added", 0) == 0);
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
  player.heard->failAfter = std::numeric_limits<std::size_t>::max();
  CHECK(player.run("play") == "playing from bar 1:1.083\n");
  player.steps(2);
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
  CHECK(session.run("play") == "playing from bar 1:1\n");
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (heard->blocks < 20 && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(heard->blocks >= 20);
  CHECK(session.run("status").ends_with(", tempo 120, playing\n"));
  CHECK(session.run("stop").rfind("stopped at bar ", 0) == 0);
  const std::size_t blocks = heard->blocks;
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  CHECK(heard->blocks == blocks);
  CHECK(heard->left.size() == 256 * blocks);
  CHECK(session.run("status").ends_with(", tempo 120, stopped\n"));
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
