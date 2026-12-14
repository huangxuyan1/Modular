#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <vector>

#include "Playback.h"
#include "Project.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MidiFile.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The DAW's four rules and how trouble is shown: each rule is broken through
// the plain graph calls, as another tool or script would, and the session
// reports it and never refuses or repairs. Every soundfont and MIDI file is
// built here; the repository ships none.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;
namespace subtype = nodes::subtype;

namespace {

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-rules-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  // Writes the bytes, making folders on the way, and returns the file's path
  // quoted for a command.
  std::string write(const std::string& name,
                    const std::vector<std::uint8_t>& bytes) const {
    std::filesystem::create_directories((path / name).parent_path());
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return quoted(name);
  }
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
  }
  std::string text(const std::string& name) const {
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

// A looping sine under a short release, on presets 0:0 and 0:33.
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

bool failed(const std::string& reply) { return reply.rfind("error:", 0) == 0; }

std::string run(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(!failed(reply), command << " -> " << reply);
  return reply;
}

std::string bounce(Session& session, const Folder& folder, const std::string& name) {
  run(session, "bounce " + folder.quoted(name));
  return folder.text(name);
}

// A song of two tracks, each with one clip: Bass plays riff at bar 1 and Keys
// plays chorus at bar 3.
struct Song {
  Folder folder;
  std::string font = folder.write("tone.sf2", toneFont());
  std::string riff = folder.write("riff.mid", notes(8));
  Session session;
  Song() {
    run(session, "track add Bass " + font + " 33");
    run(session, "track add Keys " + font);
    run(session, "clip import Bass " + riff + " 1 riff");
    run(session, "clip import Keys " + riff + " 3 chorus");
  }
  Workspace& project() { return session.workspace(); }
  Graph& graph() { return project().graph(); }
};

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

// A top-level node by its name annotation, whatever else it is.
NodeId named(const Workspace& project, const std::string& name) {
  for (const auto id : project.graph().nodeIds())
    if (daw::nameOf(project, {}, id) == name) return id;
  throw std::logic_error("test: no node named " + name);
}

// The parts of a track as makeTrack builds it, found in its graph.
struct Parts {
  NodeId track = kNoNode;
  Graph* inner = nullptr;
  NodeId transportIn = kNoNode; // the transport input's boundary node
  NodeId audioOut = kNoNode;    // the audio output's boundary node
  PortId transport = kNoPort;   // the track's transport input port
  PortId audio = kNoPort;       // the track's audio output port
  NodeId merge = kNoNode;
  NodeId instrument = kNoNode;
  std::vector<NodeId> clips; // in the order they were added
};

Parts partsOf(Workspace& project, const std::string& name) {
  Parts parts;
  parts.track = named(project, name);
  auto& track = static_cast<Supernode&>(project.graph().node(parts.track));
  parts.inner = &track.inner();
  parts.transportIn = track.boundaryIds(BoundaryDirection::Input).at(0);
  parts.audioOut = track.boundaryIds(BoundaryDirection::Output).at(0);
  parts.transport = track.inputs()[0].id;
  parts.audio = track.outputs()[0].id;
  parts.merge = nodesOf<EventMergeNode>(*parts.inner).at(0);
  parts.instrument = nodesOf<Supernode>(*parts.inner).at(0);
  parts.clips = nodesOf<ClipNode>(*parts.inner);
  return parts;
}

Graph& instrumentGraph(const Parts& parts) {
  return static_cast<Supernode&>(parts.inner->node(parts.instrument)).inner();
}

// Every wire at the node, taken away: the plain graph calls a tool would make.
void unwire(Graph& graph, NodeId node) {
  for (const auto& wire : graph.connectionsOf(node))
    graph.disconnect(wire.dstNode, wire.dstPort);
}

void addBoundary(Graph& graph, BoundaryDirection direction, PortType type) {
  graph.addNode<BoundaryNode>(direction, type, "extra");
}

std::string problems(Session& session) { return run(session, "problems"); }

// The top-level supernode declaring the transport role, and its inner graph.
NodeId transportNode(const Workspace& project) {
  for (const auto id : nodesOf<Supernode>(project.graph()))
    if (project.annotation(id, daw::kRoleKey) == daw::kTransportRole) return id;
  throw std::logic_error("test: no transport supernode");
}

Graph& transportGraph(Song& song) {
  auto& graph = song.graph();
  return static_cast<Supernode&>(graph.node(transportNode(song.project()))).inner();
}

// A view's text with each "#12 " id taken out.
std::string withoutIds(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '#' && i + 1 < text.size() && std::isdigit(
            static_cast<unsigned char>(text[i + 1]))) {
      while (i + 1 < text.size() && text[i + 1] != ' ') ++i;
      ++i; // the space after it
      continue;
    }
    out += text[i];
  }
  return out;
}

} // namespace

TEST_CASE("problems says so when there are none") {
  Session session;
  CHECK(session.run("problems") == "no problems\n");
  CHECK(failed(session.run("problems now")));
  Song song;
  CHECK(problems(song.session) == "no problems\n");
}

TEST_CASE("names, orders, an unknown role, a role on a primitive and a track with no "
          "clips are not violations") {
  Song song;
  run(song.session, "track add Empty " + song.font);
  auto& project = song.project();
  const auto bass = named(project, "Bass");
  const auto keys = named(project, "Keys");
  project.setAnnotation(keys, daw::kNameKey, "Bass");
  project.setAnnotation(keys, daw::kOrderKey, "1");
  project.setAnnotation(bass, daw::kOrderKey, "1");
  project.removeAnnotation(named(project, "Empty"), daw::kOrderKey);
  const auto group = song.graph().addNode<Supernode>();
  project.setAnnotation(group, daw::kRoleKey, "return");
  const auto gain = song.graph().addNode<GainNode>(2u);
  project.setAnnotation(gain, daw::kRoleKey, daw::kTrackRole);
  CHECK(problems(song.session) == "no problems\n");
}

TEST_CASE("a track with other than one transport input or one audio output breaks the "
          "track rule, and bounces what the graph plays") {
  Song song;
  const auto before = bounce(song.session, song.folder, "before.wav");
  REQUIRE(before.size() > 44);
  const auto bass = partsOf(song.project(), "Bass");

  // Other ports are not checked.
  addBoundary(*bass.inner, BoundaryDirection::Input, PortType::event(subtype::Midi));
  addBoundary(*bass.inner, BoundaryDirection::Output, PortType::value(subtype::Float));
  CHECK(problems(song.session) == "no problems\n");

  addBoundary(*bass.inner, BoundaryDirection::Input, PortType::event(subtype::Transport));
  CHECK(problems(song.session) ==
        "violation: Bass: track: needs exactly one transport input, has 2\n");
  addBoundary(*bass.inner, BoundaryDirection::Output, PortType::audio(1));
  CHECK(problems(song.session) ==
        "violation: Bass: track: needs exactly one transport input, has 2\n"
        "violation: Bass: track: needs exactly one audio output, has 2\n");

  // It is not a track, so the views print it as a generic line.
  const auto id = std::to_string(bass.track);
  CHECK(run(song.session, "tracks") ==
        "1. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
        "other: node " + id + ", a supernode named Bass\n");
  CHECK(run(song.session, "arrangement") ==
        "tempo 120\n"
        "1. #12 Keys: soundfont tone.sf2, preset 0:0\n"
        "   1. #164 chorus: bar 3:1 at 4.000 s, 2 bars\n"
        "other: node " + id + ", a supernode named Bass\n");

  // Nothing heard changed, and bounce renders it.
  CHECK(bounce(song.session, song.folder, "after.wav") == before);
}

TEST_CASE("an instrument with other than one MIDI input or one audio output breaks the "
          "instrument rule") {
  Song song;
  const auto before = bounce(song.session, song.folder, "before.wav");
  const auto keys = partsOf(song.project(), "Keys");
  auto& instrument = instrumentGraph(keys);
  addBoundary(instrument, BoundaryDirection::Input, PortType::event(subtype::Transport));
  CHECK(problems(song.session) == "no problems\n");
  addBoundary(instrument, BoundaryDirection::Input, PortType::event(subtype::Midi));
  CHECK(problems(song.session) ==
        "violation: Keys: instrument: needs exactly one MIDI input, has 2\n");
  addBoundary(instrument, BoundaryDirection::Output, PortType::audio(2));
  CHECK(problems(song.session) ==
        "violation: Keys: instrument: needs exactly one MIDI input, has 2\n"
        "violation: Keys: instrument: needs exactly one audio output, has 2\n");
  CHECK(bounce(song.session, song.folder, "after.wav") == before);
}

TEST_CASE("the top level holds exactly one transport and one main output, or bounce "
          "does not run") {
  const std::string refused =
      "error: bounce: the project needs exactly one timer and one main output\n";
  SUBCASE("a transport supernode and a bare timer") {
    Song song;
    song.graph().addNode<TimerNode>(90.0);
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one transport, has 2\n");
    CHECK(song.session.run("bounce " + song.folder.quoted("out.wav")) == refused);
    CHECK(song.session.run("tempo 90") ==
          "error: tempo: the project needs exactly one transport\n");
  }
  SUBCASE("two transport supernodes") {
    Song song;
    const auto second = daw::addTransport(song.graph(), 90.0);
    song.project().setAnnotation(second, daw::kRoleKey, daw::kTransportRole);
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one transport, has 2\n");
    CHECK(song.session.run("bounce " + song.folder.quoted("out.wav")) == refused);
  }
  SUBCASE("no transport") {
    Song song;
    const auto transport = transportNode(song.project());
    unwire(song.graph(), transport);
    song.graph().removeNode(transport);
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one transport, has 0\n");
    CHECK(song.session.run("bounce " + song.folder.quoted("out.wav")) == refused);
    CHECK(song.session.run("loop on") ==
          "error: loop: the project needs exactly one transport\n");
  }
  SUBCASE("no main output, and then two") {
    Song song;
    const auto output = nodesOf<MainOutputNode>(song.graph()).at(0);
    unwire(song.graph(), output);
    song.graph().removeNode(output);
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one main output, has 0\n");
    CHECK(song.session.run("bounce " + song.folder.quoted("out.wav")) == refused);
    song.graph().addNode<MainOutputNode>();
    song.graph().addNode<MainOutputNode>();
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one main output, has 2\n");
    CHECK(song.session.run("bounce " + song.folder.quoted("out.wav")) == refused);
  }
}

TEST_CASE("a bare timer is the transport, as projects saved before the transport "
          "supernode have it") {
  Song song;
  auto& graph = song.graph();
  const auto before = bounce(song.session, song.folder, "before.wav");
  const auto tracks = run(song.session, "tracks");
  // The supernode replaced by a bare timer on its wires, through the plain
  // graph calls.
  const auto transport = transportNode(song.project());
  const auto out = static_cast<const Supernode&>(graph.node(transport)).outputs()[0].id;
  std::vector<Connection> fed;
  for (const auto& wire : graph.connectionsOf(transport)) fed.push_back(wire);
  unwire(graph, transport);
  graph.removeNode(transport);
  const auto timer = graph.addNode<TimerNode>(120.0);
  for (const auto& wire : fed) {
    REQUIRE(wire.srcPort == out);
    graph.connect(timer, static_cast<TimerNode&>(graph.node(timer)).transport(),
                  wire.dstNode, wire.dstPort);
  }
  CHECK(problems(song.session) == "no problems\n");
  CHECK(run(song.session, "tracks") == tracks);
  CHECK(bounce(song.session, song.folder, "bare.wav") == before);
  graph.addNode<TimerNode>(90.0);
  CHECK(problems(song.session) ==
        "violation: project: needs exactly one transport, has 2\n");
}

TEST_CASE("a transport supernode holds one timer and one loop node, the timer feeding "
          "the loop node and the loop node its one transport output") {
  Song song;
  auto& inner = transportGraph(song);
  const auto loop = nodesOf<LoopNode>(inner).at(0);
  const auto out = nodesOf<BoundaryNode>(inner).at(0);
  auto& loopNode = static_cast<LoopNode&>(inner.node(loop));
  const auto transport = std::to_string(transportNode(song.project()));
  SUBCASE("no loop node") {
    unwire(inner, loop);
    inner.removeNode(loop);
    CHECK(problems(song.session) ==
          "violation: transport: needs exactly one loop node, has 0\n");
    // It is not a transport, so the views print it as a generic line.
    CHECK(run(song.session, "tracks").ends_with("other: node " + transport +
                                                ", a supernode\n"));
    CHECK(song.session.run("status") ==
          "error: status: the project needs exactly one transport\n");
  }
  SUBCASE("two loop nodes and two timers") {
    inner.addNode<LoopNode>(0.0, 4.0);
    inner.addNode<TimerNode>(90.0);
    CHECK(problems(song.session) ==
          "violation: transport: needs exactly one timer, has 2\n"
          "violation: transport: needs exactly one loop node, has 2\n");
  }
  SUBCASE("two transport outputs") {
    addBoundary(inner, BoundaryDirection::Output, PortType::event(subtype::Transport));
    CHECK(problems(song.session) ==
          "violation: transport: needs exactly one transport output, has 2\n");
  }
  SUBCASE("the timer not feeding the loop node") {
    inner.disconnect(loop, loopNode.transportIn());
    CHECK(problems(song.session) ==
          "violation: transport: its timer does not feed its loop node\n");
  }
  SUBCASE("the loop node not feeding the output") {
    inner.disconnect(out, static_cast<const BoundaryNode&>(inner.node(out)).port());
    CHECK(problems(song.session) ==
          "violation: transport: its loop node does not feed its output\n");
  }
  SUBCASE("no role: a supernode is a transport only while it declares it") {
    const auto before = bounce(song.session, song.folder, "before.wav");
    song.project().removeAnnotation(transportNode(song.project()), daw::kRoleKey);
    CHECK(problems(song.session) ==
          "violation: project: needs exactly one transport, has 0\n");
    // No annotation changes what is heard: bounce finds the timer by its kind.
    CHECK(bounce(song.session, song.folder, "after.wav") == before);
  }
}

TEST_CASE("every clip is in the arrangement and can be heard") {
  Song song;
  auto& graph = song.graph();
  SUBCASE("a track not driven by the timer") {
    const auto bass = partsOf(song.project(), "Bass");
    graph.disconnect(bass.track, bass.transport);
    CHECK(problems(song.session) == "violation: Bass: track: not driven by the timer\n");
    // Bounce runs and plays what the graph plays: Keys alone.
    CHECK(bounce(song.session, song.folder, "keys.wav").size() > 44);
  }
  SUBCASE("a track not wired to the mix node") {
    const auto bass = partsOf(song.project(), "Bass");
    for (const auto& wire : graph.connectionsOf(bass.track, bass.audio))
      graph.disconnect(wire.dstNode, wire.dstPort);
    CHECK(problems(song.session) ==
          "violation: Bass: track: cannot be heard: its output does not reach the main "
          "output\n");
  }
  SUBCASE("a clip not wired from its track's transport input") {
    const auto bass = partsOf(song.project(), "Bass");
    const auto clip = bass.clips.at(0);
    bass.inner->disconnect(clip,
                           static_cast<ClipNode&>(bass.inner->node(clip)).transport());
    CHECK(problems(song.session) ==
          "violation: Bass: clip riff: not driven by the track's transport input\n");
  }
  SUBCASE("a clip not wired to its track's output") {
    const auto bass = partsOf(song.project(), "Bass");
    unwire(*bass.inner, bass.clips.at(0));
    CHECK(problems(song.session) ==
          "violation: Bass: clip riff: not driven by the track's transport input\n"
          "violation: Bass: clip riff: cannot be heard: its output does not reach the "
          "track's output\n");
  }
  SUBCASE("clips with no path to audio") {
    run(song.session, "clip import Keys " + song.riff + " 9 fill");
    const auto keys = partsOf(song.project(), "Keys");
    const auto wires = keys.inner->connectionsOf(keys.audioOut);
    REQUIRE(wires.size() == 1);
    keys.inner->disconnect(wires[0].dstNode, wires[0].dstPort);
    CHECK(problems(song.session) ==
          "violation: Keys: clip chorus: cannot be heard: its output does not reach the "
          "track's output\n"
          "violation: Keys: clip fill: cannot be heard: its output does not reach the "
          "track's output\n");
  }
  SUBCASE("a clip outside any track") {
    const auto file = MidiFile::parse(notes(4));
    const auto stray = graph.addNode<ClipNode>(0.0, file);
    const auto group = graph.addNode<Supernode>();
    static_cast<Supernode&>(graph.node(group)).inner().addNode<ClipNode>(4.0, file);
    song.project().setAnnotation(stray, daw::kNameKey, "stray");
    CHECK(problems(song.session) ==
          "violation: clip stray: outside any track\n"
          "violation: clip: outside any track\n");
    // Nothing sounds without a view showing it.
    CHECK(run(song.session, "tracks") ==
          "1. #7 Bass: soundfont tone.sf2, preset 0:33, 1 clip\n"
          "2. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
          "other: node " + std::to_string(stray) + ", a clip named stray\n"
          "other: node " + std::to_string(group) + ", a supernode\n");
  }
}

TEST_CASE("anything at the top level a view does not recognize prints a generic line") {
  Session session;
  const auto gain = session.workspace().graph().addNode<GainNode>(2u);
  CHECK(run(session, "tracks") ==
        "no tracks\nother: node " + std::to_string(gain) + '\n');
  session.workspace().setAnnotation(gain, daw::kNameKey, "level");
  CHECK(run(session, "arrangement") ==
        "tempo 120\nno tracks\nother: node " + std::to_string(gain) + ", named level\n");
}

TEST_CASE("violations and warnings print after each command that changes the project "
          "and before bounce") {
  Song song;
  const auto keys = partsOf(song.project(), "Keys");
  song.graph().disconnect(keys.track, keys.transport);
  const std::string violation = "violation: Keys: track: not driven by the timer\n";
  CHECK(run(song.session, "tempo 100") == "tempo 100\n" + violation);
  // Nothing changed: nothing more to say.
  CHECK(run(song.session, "tempo 100") == "tempo 100\n");
  CHECK(run(song.session, "tempo") == "tempo 100\n");
  CHECK(run(song.session, "tracks").find("violation") == std::string::npos);
  CHECK(run(song.session, "clip import Bass " + song.riff + " 5 again") ==
        "imported again onto Bass at 5:1\n" + violation);
  const auto bounced = run(song.session, "bounce " + song.folder.quoted("out.wav"));
  CHECK(bounced.rfind(violation + "bounced ", 0) == 0);
  CHECK(problems(song.session) == violation);
  // A failed command prints its one error line alone.
  CHECK(song.session.run("tempo fast") ==
        "error: tempo: must be from 1 to 1000 beats per minute: fast\n");
}

TEST_CASE("a broken project saved to a file opens and lists its violations") {
  Song song;
  const auto keys = partsOf(song.project(), "Keys");
  song.graph().disconnect(keys.track, keys.transport);
  const auto stray = song.graph().addNode<ClipNode>(0.0, MidiFile::parse(notes(4)));
  song.project().setAnnotation(stray, daw::kNameKey, "stray");
  run(song.session, "save " + song.folder.quoted("broken.modular"));

  Session reopened;
  const auto file = (song.folder.path / "broken.modular").string();
  CHECK(run(reopened, "open " + song.folder.quoted("broken.modular")) ==
        "opened " + file + "\n"
        "violation: Keys: track: not driven by the timer\n"
        "violation: clip stray: outside any track\n");
  // Nothing was repaired: saved again, it is the same file.
  run(reopened, "save " + song.folder.quoted("again.modular"));
  CHECK(song.folder.text("again.modular") == song.folder.text("broken.modular"));
}

TEST_CASE("a track deleted through the plain graph calls leaves no trace in any view, "
          "also after save and reopen") {
  Song song;
  run(song.session, "track add Drums " + song.font);
  run(song.session, "clip import Drums " + song.riff + " 5 beat");
  // The same song, never holding Keys.
  Song without;
  auto& graph = without.graph();
  const auto keys = named(without.project(), "Keys");
  unwire(graph, keys);
  graph.removeNode(keys);
  run(without.session, "track add Drums " + without.font);
  run(without.session, "clip import Drums " + without.riff + " 5 beat");
  Session reference;
  run(reference, "track add Bass " + song.font + " 33");
  run(reference, "track add Drums " + song.font);
  run(reference, "clip import Bass " + song.riff + " 1 riff");
  run(reference, "clip import Drums " + song.riff + " 5 beat");
  // Ids are never minted twice, so Drums's id tells that a node was there;
  // nothing else does.
  const auto tracks = withoutIds(run(reference, "tracks"));
  const auto arrangement = withoutIds(run(reference, "arrangement"));
  CHECK(tracks.find("Keys") == std::string::npos);

  const auto deleted = named(song.project(), "Keys");
  unwire(song.graph(), deleted);
  song.graph().removeNode(deleted);
  for (Session* session : {&song.session, &without.session}) {
    CHECK(withoutIds(run(*session, "tracks")) == tracks);
    CHECK(withoutIds(run(*session, "arrangement")) == arrangement);
    CHECK(problems(*session) == "no problems\n");
  }

  run(song.session, "save " + song.folder.quoted("song.modular"));
  CHECK(song.folder.text("song.modular").find("Keys") == std::string::npos);
  Session reopened;
  run(reopened, "open " + song.folder.quoted("song.modular"));
  CHECK(withoutIds(run(reopened, "tracks")) == tracks);
  CHECK(withoutIds(run(reopened, "arrangement")) == arrangement);
  CHECK(problems(reopened) == "no problems\n");
}

TEST_CASE("a missing soundfont's warning names it relative to the project file") {
  Folder folder;
  const auto lost = folder.write("sounds/lost.sf2", toneFont());
  {
    Session session;
    run(session, "track add Lead " + lost);
    run(session, "save " + folder.quoted("song.modular"));
  }
  std::filesystem::remove(folder.path / "sounds/lost.sf2");
  Session session;
  const auto warning = "warning: Lead: soundfont: cannot find sounds/lost.sf2\n";
  CHECK(run(session, "open " + folder.quoted("song.modular")) ==
        "opened " + (folder.path / "song.modular").string() + '\n' + warning);
  CHECK(problems(session) == warning);
  // Saved elsewhere, the project names it from there.
  std::filesystem::create_directory(folder.path / "copies");
  run(session, "save " + folder.quoted("copies/song.modular"));
  CHECK(problems(session) ==
        "warning: Lead: soundfont: cannot find ../sounds/lost.sf2\n");
}

namespace {

// A device that takes every block and keeps none: enough to play.
class QuietDevice : public daw::SoundDevice {
public:
  std::string write(std::span<const float>, std::span<const float>) override {
    return {};
  }
};

} // namespace

TEST_CASE("violations and warnings print before play, and problems runs while playing") {
  Song song;
  Session player{Session::Options{
      500,
      [](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<QuietDevice>();
      },
      true}};
  run(player, "track add Bass " + song.font);
  run(player, "track add Keys " + song.font);
  const auto keys = partsOf(player.workspace(), "Keys");
  player.workspace().graph().disconnect(keys.track, keys.transport);
  const std::string violation = "violation: Keys: track: not driven by the timer\n";
  CHECK(run(player, "play") == violation + "playing from bar 1:1\n");
  REQUIRE(player.step());
  CHECK(run(player, "problems") == violation);
  CHECK(run(player, "stop").rfind("stopped at bar ", 0) == 0);

  // Without one timer, play does not start, and its error line says why.
  const auto transport = transportNode(player.workspace());
  unwire(player.workspace().graph(), transport);
  player.workspace().graph().removeNode(transport);
  CHECK(failed(player.run("play")));
}
