#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <typeinfo>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "Bounce.h"
#include "Project.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The DAW's transport, driven by command text: the transport supernode, the
// loop commands, and projects saved before either. Every soundfont and MIDI
// file is built here; the one project file kept is a fixture saved by the
// walking skeleton (tests/fixtures/README.md).

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-transport-" + std::to_string(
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

// A looping sine under a short release, on two presets: 0:0 and 0:33. The
// same bytes as the session tests' tone font.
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

// The commands that built the fixture's song, run on a session.
void buildSong(Session& session, const Folder& folder) {
  const auto font = folder.write("tone.sf2", toneFont());
  const auto riff = folder.write("riff.mid", notes(16));
  const auto hook = folder.write("hook.mid", notes(6, 67));
  for (const auto& line :
       {std::string("tempo 128"), "track add Bass " + font + " 33",
        "track add Keys " + font, "clip import Bass " + riff,
        "clip import Bass " + riff + " 9", "clip import Keys " + hook + " 5:3 chorus"}) {
    const auto reply = session.run(line);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, line << " -> " << reply);
  }
}

// --- graph inspection ------------------------------------------------------

template <class T>
std::vector<NodeId> nodesOf(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

bool wired(const Graph& graph, NodeId src, PortId srcPort, NodeId dst, PortId dstPort) {
  for (const auto& c : graph.connections())
    if (c.srcNode == src && c.srcPort == srcPort && c.dstNode == dst &&
        c.dstPort == dstPort)
      return true;
  return false;
}

// The top-level supernode declaring the transport role; it must be the only one.
NodeId transportNode(const Workspace& project) {
  NodeId found = kNoNode;
  for (const auto id : nodesOf<Supernode>(project.graph()))
    if (project.annotation(id, "daw.role") == "transport") {
      REQUIRE(found == kNoNode);
      found = id;
    }
  REQUIRE(found != kNoNode);
  return found;
}

const Graph& transportGraph(const Workspace& project) {
  return static_cast<const Supernode&>(project.graph().node(transportNode(project)))
      .inner();
}

TimerNode& timerIn(Session& session) {
  auto& inner = static_cast<Supernode&>(
                    session.workspace().graph().node(transportNode(session.workspace())))
                    .inner();
  return static_cast<TimerNode&>(inner.node(nodesOf<TimerNode>(inner).at(0)));
}

const LoopNode& loopIn(const Session& session) {
  const auto& inner = transportGraph(session.workspace());
  return static_cast<const LoopNode&>(inner.node(nodesOf<LoopNode>(inner).at(0)));
}

std::string run(Session& session, const std::string& line) {
  const auto reply = session.run(line);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, line << " -> " << reply);
  return reply;
}

// --- bounce and play -----------------------------------------------------------

std::vector<std::uint8_t> bounceBytes(Session& session, const Folder& folder,
                                      const std::string& name) {
  const auto reply = session.run("bounce " + folder.quoted(name));
  REQUIRE_MESSAGE(reply.rfind("bounced ", 0) == 0, reply);
  return folder.read(name);
}

// A bounce's rendering of the session's song, one channel.
std::vector<float> bounced(Session& session, int channel) {
  const auto rendering = daw::renderSong(session.workspace());
  std::vector<float> samples;
  for (std::size_t i = 0; i < rendering.frames; ++i)
    samples.push_back(rendering.interleaved[2 * i + channel]);
  return samples;
}

// One zone looping a steady sample of `value`, full left, under a release of
// about a millisecond: a note sounds the same wherever it starts.
sf2test::Bytes steadyFont() {
  sf2test::File file;
  sf2test::Sample sample{"steady", std::vector<std::int16_t>(400, 8000)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"steady", {{{set(gen::kReleaseVolEnv, -12000), set(gen::kPan, -500),
                    set(gen::kSampleModes, 1), set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// Where a test's Play sends its blocks: it keeps every frame of the left
// channel.
class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<std::vector<float>> heard)
      : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    heard_->insert(heard_->end(), left.begin(), left.end());
    return {};
  }

private:
  std::shared_ptr<std::vector<float>> heard_;
};

// A session whose Play the test steps by hand, one block of 500 frames at a
// time. At tempo 125 a beat is 23040 frames, so a beat's frames are whole and
// a wrap falls inside a block.
struct Player {
  static constexpr std::size_t kBeat = 23040;
  Folder folder;
  std::shared_ptr<std::vector<float>> heard = std::make_shared<std::vector<float>>();
  Session session;
  // One track on the steady font playing the MIDI file as one clip at bar 1,
  // stepped in blocks of `block` frames.
  explicit Player(const std::vector<std::uint8_t>& midi, std::uint32_t block = 500,
                  const std::string& tempo = "125")
      : session(Session::Options{
            block,
            [heard = heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
              return std::make_unique<TestDevice>(heard);
            },
            true}) {
    run(session, "tempo " + tempo);
    run(session, "track add Steady " + folder.write("steady.sf2", steadyFont()));
    run(session, "clip import Steady " + folder.write("song.mid", midi));
  }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
};

// Whether heard[at, at + count) is the bounce's [from, from + count).
bool same(const std::vector<float>& heard, std::size_t at,
          const std::vector<float>& bounce, std::size_t from, std::size_t count) {
  REQUIRE(at + count <= heard.size());
  REQUIRE(from + count <= bounce.size());
  return std::equal(heard.begin() + static_cast<std::ptrdiff_t>(at),
                    heard.begin() + static_cast<std::ptrdiff_t>(at + count),
                    bounce.begin() + static_cast<std::ptrdiff_t>(from));
}

// The project saved by the walking skeleton (tests/fixtures/README.md).
std::vector<std::uint8_t> fixtureBytes() {
  std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) /
                       "daw-project-before-transport.modular",
                   std::ios::binary);
  REQUIRE(in);
  return {std::istreambuf_iterator<char>(in), {}};
}

// The fixture copied into the folder, with the tone font it links beside it.
// Returns the copy's path, quoted.
std::string oldProject(const Folder& folder) {
  folder.write("tone.sf2", toneFont());
  return folder.write("old.mg", fixtureBytes());
}

} // namespace

// --- the transport supernode ---------------------------------------------------

TEST_CASE("a new project's transport is a supernode holding a timer and a loop node, "
          "with one transport output") {
  Session session;
  const auto& project = session.workspace();
  const auto& graph = project.graph();
  REQUIRE(graph.nodeCount() == 3);
  CHECK(nodesOf<TimerNode>(graph).empty());
  REQUIRE(nodesOf<MixNode>(graph).size() == 1);
  REQUIRE(nodesOf<MainOutputNode>(graph).size() == 1);
  const auto transport = transportNode(project);
  const auto& supernode = static_cast<const Supernode&>(graph.node(transport));
  CHECK(supernode.inputs().empty());
  REQUIRE(supernode.outputs().size() == 1);
  CHECK(supernode.outputs()[0].type == PortType::event(subtype::Transport));

  // Inside: timer to loop node to the transport output, and nothing else.
  const auto& inner = supernode.inner();
  CHECK(inner.nodeCount() == 3);
  const auto timer = nodesOf<TimerNode>(inner);
  const auto loop = nodesOf<LoopNode>(inner);
  const auto out = nodesOf<BoundaryNode>(inner);
  REQUIRE(timer.size() == 1);
  REQUIRE(loop.size() == 1);
  REQUIRE(out.size() == 1);
  const auto& timerNode = static_cast<const TimerNode&>(inner.node(timer[0]));
  const auto& loopNode = static_cast<const LoopNode&>(inner.node(loop[0]));
  const auto& boundary = static_cast<const BoundaryNode&>(inner.node(out[0]));
  CHECK(timerNode.tempo() == 120.0);
  CHECK(timerNode.position() == 0.0);
  CHECK_FALSE(loopNode.on());
  CHECK(loopNode.start() == 0.0);
  CHECK(loopNode.end() == 16.0);
  CHECK(boundary.direction() == BoundaryDirection::Output);
  CHECK(inner.connections().size() == 2);
  CHECK(wired(inner, timer[0], timerNode.transport(), loop[0], loopNode.transportIn()));
  CHECK(wired(inner, loop[0], loopNode.transportOut(), out[0], boundary.port()));
  CHECK(run(session, "problems") == "no problems\n");
}

TEST_CASE("the transport output feeds every track, and the views read the timer inside") {
  Folder folder;
  Session session;
  const auto font = folder.write("tone.sf2", toneFont());
  run(session, "track add Bass " + font + " 33");
  run(session, "track add Keys " + font);
  const auto& graph = session.workspace().graph();
  const auto transport = transportNode(session.workspace());
  const auto out = static_cast<const Supernode&>(graph.node(transport)).outputs()[0].id;
  std::size_t fed = 0;
  for (const auto& wire : graph.connections())
    if (wire.srcNode == transport) {
      CHECK(wire.srcPort == out);
      CHECK(session.workspace().annotation(wire.dstNode, "daw.role") == "track");
      ++fed;
    }
  CHECK(fed == 2);
  CHECK(run(session, "problems") == "no problems\n");
  CHECK(run(session, "tempo 97") == "tempo 97\n");
  CHECK(timerIn(session).tempo() == 97.0);
  CHECK(run(session, "seek 3:2") == "at bar 3:2\n");
  CHECK(timerIn(session).position() == 9.0);
  CHECK(run(session, "status") == "bar 3:2, tempo 97, stopped\n");
  CHECK(session.view().tempo == 97.0);
  CHECK(session.view().transport.position == 9.0);
  CHECK(session.view().others.empty());
}

// --- the loop command ------------------------------------------------------------

TEST_CASE("loop prints the loop, sets its range and switches it, each one step of undo") {
  Session session;
  CHECK(run(session, "loop") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(run(session, "loop 5 9") == "loop bar 5:1 to bar 9:1, off\n");
  CHECK(loopIn(session).start() == 16.0);
  CHECK(loopIn(session).end() == 32.0);
  CHECK_FALSE(loopIn(session).on());
  CHECK(run(session, "loop on") == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(loopIn(session).on());
  CHECK(run(session, "loop 2:3 3 off") == "loop bar 2:3 to bar 3:1, off\n");
  CHECK(loopIn(session).start() == 6.0);
  CHECK(loopIn(session).end() == 8.0);
  CHECK(session.view().transport.loop.has_value());
  CHECK(session.view().transport.loop->start == 6.0);
  CHECK(session.view().transport.loop->end == 8.0);
  CHECK_FALSE(session.view().transport.loop->on);

  CHECK(run(session, "undo") == "undid loop 2:3 3 off\n");
  CHECK(run(session, "loop") == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(run(session, "undo") == "undid loop on\n");
  CHECK(run(session, "undo") == "undid loop 5 9\n");
  CHECK(run(session, "loop") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(run(session, "redo") == "redid loop 5 9\n");
  CHECK(run(session, "loop") == "loop bar 5:1 to bar 9:1, off\n");

  // What the loop already holds is no change and no step.
  Session fresh;
  CHECK(run(fresh, "loop off") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(run(fresh, "loop 1 5") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(run(fresh, "loop") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(run(fresh, "undo") == "nothing to undo\n");
}

TEST_CASE("a loop command that is not one of its forms changes nothing") {
  Session session;
  run(session, "loop 5 9 on");
  const auto before = session.run("view");
  for (const auto& line : {"loop 5", "loop maybe", "loop on off", "loop 9 5", "loop 5 5",
                           "loop 0 3", "loop 5 9 maybe", "loop 5 9 on off", "loop on 9",
                           "loop 5 5:1.03"}) {
    CAPTURE(line);
    const auto reply = session.run(line);
    CHECK(reply.rfind("error: ", 0) == 0);
    CHECK(reply.find('\n') == reply.size() - 1);
    CHECK(session.run("view") == before);
  }
  CHECK(session.run("loop 5") == "error: usage: loop [<start> <end>] [on|off]\n");
  CHECK(session.run("loop 9 5") ==
        "error: loop: the end must be at least 1/16 beat after the start: 9 to 5\n");
  CHECK(session.run("loop 0 3") ==
        "error: position: must be a bar, or bar:beat, counted from 1: 0\n");
  // A 1/16 beat is the shortest range.
  CHECK(run(session, "loop 5 5:1.0625") == "loop bar 5:1 to bar 5:1.063, on\n");
  CHECK(run(session, "undo") == "undid loop 5 5:1.0625\n");
  CHECK(run(session, "undo") == "undid loop 5 9 on\n");
  CHECK(run(session, "undo") == "nothing to undo\n");
}

TEST_CASE("the loop's range and switch are saved with the project and printed by view") {
  Folder folder;
  Session session;
  CHECK(run(session, "loop 3 7:2.5 on") == "loop bar 3:1 to bar 7:2.5, on\n");
  const auto printed = run(session, "view");
  CHECK(printed.find("transport stopped position 0 loop on start 8 end 25.5\n") !=
        std::string::npos);
  run(session, "save " + folder.quoted("song.mg"));

  Session reopened;
  run(reopened, "open " + folder.quoted("song.mg"));
  CHECK(run(reopened, "view") == printed);
  CHECK(run(reopened, "loop") == "loop bar 3:1 to bar 7:2.5, on\n");
  CHECK(run(reopened, "loop off") == "loop bar 3:1 to bar 7:2.5, off\n");
  run(reopened, "save");
  Session again;
  run(again, "open " + folder.quoted("song.mg"));
  CHECK(run(again, "loop") == "loop bar 3:1 to bar 7:2.5, off\n");
}

TEST_CASE("bounce ignores the loop and leaves it as it was") {
  Folder folder;
  Session session;
  buildSong(session, folder);
  const auto off = bounceBytes(session, folder, "off.wav");
  CHECK(run(session, "loop 2 3 on") == "loop bar 2:1 to bar 3:1, on\n");
  CHECK(run(session, "seek 2:3") == "at bar 2:3\n");
  CHECK(bounceBytes(session, folder, "on.wav") == off);
  CHECK(run(session, "loop") == "loop bar 2:1 to bar 3:1, on\n");
  CHECK(run(session, "status") == "bar 2:3, tempo 128, stopped\n");
  CHECK(run(session, "undo") == "undid loop 2 3 on\n");
  CHECK(bounceBytes(session, folder, "undone.wav") == off);
}

// --- playing round the loop ------------------------------------------------------

TEST_CASE("playing round the loop sounds as the bounce's passages laid end to end, and "
          "stop inside it continues from what was heard") {
  // One note per beat, each half a beat long, for twelve beats.
  Player player(notes(12, 60, 127));
  auto& session = player.session;
  const auto beat = Player::kBeat;
  CHECK(run(session, "loop 2 3 on") == "loop bar 2:1 to bar 3:1, on\n");
  const auto bounce = bounced(session, 0);
  REQUIRE(bounce.size() >= 12 * beat);

  // From bar 1 to the loop's end, then round bar 2 three times and more: the
  // wraps fall at frames 184320, 276480 and 368640, inside blocks.
  CHECK(run(session, "play") == "playing from bar 1:1\n");
  player.steps(1000);
  const auto& heard = *player.heard;
  REQUIRE(heard.size() == 500000);
  CHECK(same(heard, 0, bounce, 0, 8 * beat));
  for (std::size_t pass = 0; pass < 3; ++pass)
    CHECK(same(heard, 8 * beat + pass * 4 * beat, bounce, 4 * beat, 4 * beat));
  CHECK(same(heard, 20 * beat, bounce, 4 * beat, 500000 - 20 * beat));

  // Heard: 39200 frames into the fourth pass, beat 5.701.
  CHECK(run(session, "status") == "bar 2:2.701, tempo 125, playing\n");
  CHECK(run(session, "stop") == "stopped at bar 2:2.701\n");
  CHECK(run(session, "status") == "bar 2:2.701, tempo 125, stopped\n");
  CHECK(run(session, "play") == "playing from bar 2:2.701\n");
  player.steps(200);
  // From frame 131360 of the bounce to the loop's end, then round again.
  const std::size_t from = 4 * beat + (500000 - 20 * beat);
  CHECK(from == 131360);
  CHECK(same(heard, 500000, bounce, from, 8 * beat - from));
  CHECK(same(heard, 500000 + 8 * beat - from, bounce, 4 * beat,
             600000 - (500000 + 8 * beat - from)));
  run(session, "stop");
}

TEST_CASE("playing round the loop is the same at several block sizes and tempos") {
  // A tempo whose beat is not a whole number of frames, and one whose is.
  for (const std::string tempo : {"97", "125"}) {
    CAPTURE(tempo);
    std::vector<float> first;
    for (const std::uint32_t block : {500u, 7u, 441u, 4096u}) {
      CAPTURE(block);
      Player player(notes(12, 60, 127), block, tempo);
      run(player.session, "loop 2 3:2.5 on");
      run(player.session, "play");
      while (player.heard->size() < 400000) player.steps(1);
      player.heard->resize(400000);
      if (first.empty()) first = *player.heard;
      else CHECK(*player.heard == first);
      run(player.session, "stop");
    }
  }
}

TEST_CASE("a note held at the loop's end is released at the wrap") {
  // A note held from beat 0 to beat 6, across the loop's end at beat 4.
  Player player(miditest::midiFile(
      {miditest::noteOn(0, 60, 127), miditest::noteOff(480 * 6, 60)}, 480 * 8));
  auto& session = player.session;
  const auto beat = Player::kBeat;
  run(session, "loop 1 2 on");
  const auto bounce = bounced(session, 0);
  run(session, "play");
  player.steps(300);
  const auto& heard = *player.heard;
  CHECK(same(heard, 0, bounce, 0, 4 * beat));
  // The note starts again at the wrap; the old voice's millisecond of release
  // is over 200 frames later, and the two do not sum.
  CHECK(same(heard, 4 * beat + 200, bounce, 200, 50000));
  run(session, "stop");
}

TEST_CASE("a seek while playing with the loop on works inside and outside the range") {
  Player player(notes(16));
  auto& session = player.session;
  run(session, "loop 2 3 on");
  run(session, "play");
  player.steps(10);
  // Inside the range: on to its end and round. 50000 frames are 2.170 beats.
  CHECK(run(session, "seek 2:3") == "at bar 2:3\n");
  CHECK(run(session, "status") == "bar 2:3, tempo 125, playing\n");
  player.steps(100);
  CHECK(run(session, "status") == "bar 2:1.17, tempo 125, playing\n");
  // Beyond its end: plays on without looping.
  CHECK(run(session, "seek 4") == "at bar 4:1\n");
  CHECK(run(session, "status") == "bar 4:1, tempo 125, playing\n");
  player.steps(100);
  CHECK(run(session, "status") == "bar 4:3.17, tempo 125, playing\n");
  // Before its start: plays into it and round. 250000 frames are 10.851 beats.
  CHECK(run(session, "seek 1") == "at bar 1:1\n");
  player.steps(500);
  CHECK(run(session, "status") == "bar 2:3.851, tempo 125, playing\n");
  // A tempo change inside the range keeps the place: 50000 frames at 250 are
  // 4.340 beats, round the four-beat range once.
  CHECK(run(session, "tempo 250") == "tempo 250\n");
  player.steps(100);
  CHECK(run(session, "status") == "bar 2:4.191, tempo 250, playing\n");
  CHECK(run(session, "stop") == "stopped at bar 2:4.191\n");
}

TEST_CASE("the loop is switched and moved while playing, undo and redo included, and "
          "no Engine is built") {
  // One note per beat, each half a beat long, for twelve beats.
  Player player(notes(12, 60, 127));
  auto& session = player.session;
  const auto beat = Player::kBeat;
  run(session, "loop 2 3");
  const auto bounce = bounced(session, 0);
  run(session, "play");
  const auto built = session.enginesBuilt();
  CHECK(run(session, "loop") == "loop bar 2:1 to bar 3:1, off\n");
  player.steps(100); // beat 2.17, before the range's end
  CHECK(run(session, "loop on") == "loop bar 2:1 to bar 3:1, on\n");
  player.steps(900);
  // As when the loop was on from the start: to its end, then round bar 2.
  const auto& heard = *player.heard;
  REQUIRE(heard.size() == 500000);
  CHECK(same(heard, 0, bounce, 0, 8 * beat));
  for (std::size_t pass = 0; pass < 3; ++pass)
    CHECK(same(heard, 8 * beat + pass * 4 * beat, bounce, 4 * beat, 4 * beat));
  CHECK(same(heard, 20 * beat, bounce, 4 * beat, 500000 - 20 * beat));
  CHECK(run(session, "status") == "bar 2:2.701, tempo 125, playing\n");

  // Undo switches it off: the song plays on from the beat heard, past the end.
  CHECK(run(session, "undo") == "undid loop on\n");
  player.steps(200);
  CHECK(same(heard, 500000, bounce, 4 * beat + 39200, 100000));
  CHECK(run(session, "status") == "bar 3:3.042, tempo 125, playing\n");
  // Redo switches it on beyond its end: no wrap.
  CHECK(run(session, "redo") == "redid loop on\n");
  player.steps(100);
  CHECK(run(session, "status") == "bar 4:1.212, tempo 125, playing\n");
  // The range moved round the beat heard: the next wrap is at its new end,
  // 87280 frames on.
  CHECK(run(session, "loop 4 5") == "loop bar 4:1 to bar 5:1, on\n");
  player.steps(200);
  CHECK(run(session, "status") == "bar 4:1.552, tempo 125, playing\n");
  CHECK(run(session, "loop 1 2 off") == "loop bar 1:1 to bar 2:1, off\n");
  player.steps(10);
  CHECK(run(session, "status") == "bar 4:1.769, tempo 125, playing\n");
  CHECK(session.enginesBuilt() == built);
  run(session, "stop");
}

TEST_CASE("the first loop command on a project saved before it runs while playing: the "
          "song plays on from the beat heard, and undo gives the timer back the same "
          "way") {
  Folder folder;
  const auto file = oldProject(folder);
  const auto heard = std::make_shared<std::vector<float>>();
  Session player{Session::Options{
      500,
      [heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  run(player, "open " + file);
  const auto bounce = bounced(player, 0);
  // At tempo 128 a beat is 22500 frames.
  constexpr std::size_t beat = 22500;
  run(player, "play");
  for (int i = 0; i < 100; ++i) REQUIRE(player.step());
  const auto built = player.enginesBuilt();
  const auto before = run(player, "status");
  CHECK(before == "bar 1:3.222, tempo 128, playing\n");
  CHECK(run(player, "loop 2 3 on") == "loop bar 2:1 to bar 3:1, on\n");
  CHECK(player.enginesBuilt() == built + 1);
  CHECK(nodesOf<TimerNode>(player.workspace().graph()).empty());
  CHECK(run(player, "status") == before);
  for (int i = 0; i < 800; ++i) REQUIRE(player.step());
  REQUIRE(heard->size() == 450000);
  // Untouched up to the command; then to the loop's end and round bar 2 three
  // times, each pass as the bounce's.
  CHECK(same(*heard, 0, bounce, 0, 50000));
  for (std::size_t pass = 0; pass < 3; ++pass)
    CHECK(same(*heard, 8 * beat + pass * 4 * beat, bounce, 4 * beat, 4 * beat));
  CHECK(run(player, "status") == "bar 2:1, tempo 128, playing\n");

  CHECK(run(player, "undo") == "undid loop 2 3 on\n");
  CHECK(player.enginesBuilt() == built + 2);
  CHECK(run(player, "loop") == "no loop\n");
  CHECK(nodesOf<TimerNode>(player.workspace().graph()).size() == 1);
  CHECK(run(player, "status") == "bar 2:1, tempo 128, playing\n");
  for (int i = 0; i < 100; ++i) REQUIRE(player.step());
  // The bare timer went on from bar 2: the bounce's bar 2, with no wrap.
  CHECK(same(*heard, 450000 + 200, bounce, 4 * beat + 200, 50000 - 200));
  CHECK(run(player, "status") == "bar 2:3.222, tempo 128, playing\n");
  CHECK(run(player, "redo") == "redid loop 2 3 on\n");
  CHECK(player.enginesBuilt() == built + 3);
  for (int i = 0; i < 100; ++i) REQUIRE(player.step());
  // 50000 frames from beat 6.222 pass the end at beat 8 and wrap to beat 4.
  CHECK(run(player, "status") == "bar 2:1.444, tempo 128, playing\n");
  CHECK(run(player, "stop") == "stopped at bar 2:1.444\n");
}

// --- a project saved before the transport supernode --------------------------------

TEST_CASE("a project saved by the walking skeleton opens, plays and bounces as before") {
  Folder folder;
  const auto file = oldProject(folder);
  Session session;
  CHECK(run(session, "open " + file) ==
        "opened " + file.substr(1, file.size() - 2) + '\n');
  // As opened: Save writes today's format, which has moved on since the
  // fixture (the clip's window), so this is what an undone edit saves again.
  run(session, "save " + folder.quoted("opened.mg"));
  const auto opened = folder.read("opened.mg");
  CHECK(nodesOf<TimerNode>(session.workspace().graph()).size() == 1);
  CHECK(run(session, "problems") == "no problems\n");
  CHECK(run(session, "tracks") ==
        "1. #8 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
        "2. #10 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n");
  CHECK(run(session, "status") == "bar 1:1, tempo 128, stopped\n");
  CHECK(run(session, "loop") == "no loop\n");
  CHECK(run(session, "view").find("transport stopped position 0 loop none\n") !=
        std::string::npos);
  CHECK(session.view().others.empty());
  CHECK_FALSE(session.view().transport.loop.has_value());

  // It bounces the bytes the same song built today bounces, once its level
  // stages, which the old instruments lack, are at a gain of 1: a transport
  // with its loop off sounds as a bare timer.
  Folder built;
  Session today;
  buildSong(today, built);
  for (const auto& track : today.view().tracks) {
    const auto stage = daw::levelPlaceOf(today.workspace(), track.id);
    REQUIRE(stage);
    auto& graph = today.workspace().graphAt(stage->path);
    static_cast<ConstFloatNode&>(graph.node(stage->source)).setConstant(1.0f);
  }
  const auto bytes = bounceBytes(today, built, "today.wav");
  CHECK(bounceBytes(session, folder, "old.wav") == bytes);

  // A track added to it is fed by the bare timer, and the timeline works.
  run(session, "track add Pad " + folder.quoted("tone.sf2"));
  CHECK(run(session, "problems") == "no problems\n");
  CHECK(run(session, "tempo 90") == "tempo 90\n");
  CHECK(run(session, "seek 2") == "at bar 2:1\n");
  CHECK(run(session, "status") == "bar 2:1, tempo 90, stopped\n");
  // Undone and saved again, it is the bytes it saved as opened: still a bare
  // timer.
  CHECK(run(session, "undo").rfind("undid tempo 90", 0) == 0);
  CHECK(run(session, "undo").rfind("undid track add Pad", 0) == 0);
  CHECK(run(session, "undo").rfind("nothing to undo", 0) == 0);
  run(session, "save " + folder.quoted("again.mg"));
  CHECK(folder.read("again.mg") == opened);
}

TEST_CASE("a project saved by the walking skeleton plays as its bounce") {
  Folder folder;
  const auto file = oldProject(folder);
  const auto heard = std::make_shared<std::vector<float>>();
  Session player{Session::Options{
      500,
      [heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  run(player, "open " + file);
  const auto bounce = bounced(player, 0);
  CHECK(run(player, "play") == "playing from bar 1:1\n");
  for (int i = 0; i < 400; ++i) REQUIRE(player.step());
  CHECK(run(player, "stop") == "stopped at bar 3:1.889\n");
  CHECK(same(*heard, 0, bounce, 0, 200000));
}

TEST_CASE("the first loop command upgrades a project saved before it, in one step of "
          "undo, and it bounces the same bytes") {
  Folder folder;
  const auto file = oldProject(folder);
  Session session;
  run(session, "open " + file);
  const auto before = bounceBytes(session, folder, "before.wav");
  const auto tracksBefore = run(session, "tracks");
  CHECK(run(session, "seek 3:2") == "at bar 3:2\n");
  run(session, "save " + folder.quoted("opened.mg"));
  const auto opened = folder.read("opened.mg");

  CHECK(run(session, "loop 5 9") == "loop bar 5:1 to bar 9:1, off\n");
  const auto& graph = session.workspace().graph();
  CHECK(nodesOf<TimerNode>(graph).empty());
  const auto transport = transportNode(session.workspace());
  CHECK(timerIn(session).tempo() == 128.0);
  CHECK(run(session, "status") == "bar 3:2, tempo 128, stopped\n");
  std::size_t fed = 0;
  for (const auto& wire : graph.connections())
    if (wire.srcNode == transport) ++fed;
  CHECK(fed == 2);
  CHECK(run(session, "problems") == "no problems\n");
  CHECK(run(session, "tracks") == tracksBefore);
  CHECK(bounceBytes(session, folder, "upgraded.wav") == before);
  CHECK(run(session, "loop on") == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(bounceBytes(session, folder, "on.wav") == before);

  // Saved and reopened, it is a project with a transport supernode.
  run(session, "save " + folder.quoted("new.mg"));
  Session reopened;
  run(reopened, "open " + folder.quoted("new.mg"));
  CHECK(run(reopened, "loop") == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(run(reopened, "problems") == "no problems\n");
  CHECK(bounceBytes(reopened, folder, "reopened.wav") == before);

  // Undo takes the switch back, then the upgrade: the same timer returns and
  // the project saves as it did before the upgrade.
  CHECK(run(session, "undo") == "undid loop on\n");
  const auto* timer = &timerIn(session);
  CHECK(run(session, "undo") == "undid loop 5 9\n");
  CHECK(run(session, "loop") == "no loop\n");
  REQUIRE(nodesOf<TimerNode>(graph).size() == 1);
  CHECK(run(session, "status") == "bar 3:2, tempo 128, stopped\n");
  run(session, "save " + folder.quoted("undone.mg"));
  CHECK(folder.read("undone.mg") == opened);
  CHECK(run(session, "redo") == "redid loop 5 9\n");
  CHECK(&timerIn(session) == timer);
  CHECK(run(session, "loop") == "loop bar 5:1 to bar 9:1, off\n");
  CHECK(bounceBytes(session, folder, "redone.wav") == before);
}

TEST_CASE("a loop that only prints does not upgrade, and every loop that sets something "
          "does") {
  for (const std::string line : {"loop on", "loop off", "loop 1 5", "loop 2 3 on"}) {
    CAPTURE(line);
    Folder folder;
    const auto file = oldProject(folder);
    Session session;
    run(session, "open " + file);
    run(session, "loop");
    CHECK(nodesOf<TimerNode>(session.workspace().graph()).size() == 1);
    run(session, line);
    CHECK(nodesOf<TimerNode>(session.workspace().graph()).empty());
    CHECK(transportGraph(session.workspace()).nodeCount() == 3);
    CHECK(run(session, "undo") == "undid " + line + "\n");
    CHECK(nodesOf<TimerNode>(session.workspace().graph()).size() == 1);
  }
}

TEST_CASE("a project saved by the walking skeleton, upgraded with the loop on, plays "
          "round it as the bounce's passages laid end to end") {
  Folder folder;
  const auto file = oldProject(folder);
  const auto heard = std::make_shared<std::vector<float>>();
  Session player{Session::Options{
      500,
      [heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  run(player, "open " + file);
  CHECK(run(player, "loop 2 3 on") == "loop bar 2:1 to bar 3:1, on\n");
  const auto bounce = bounced(player, 0);
  // At tempo 128 a beat is 22500 frames: bar 1 and 2, then bar 2 three times.
  constexpr std::size_t beat = 22500;
  run(player, "play");
  for (int i = 0; i < 900; ++i) REQUIRE(player.step());
  REQUIRE(heard->size() == 450000);
  CHECK(same(*heard, 0, bounce, 0, 8 * beat));
  for (std::size_t pass = 0; pass < 3; ++pass)
    CHECK(same(*heard, 8 * beat + pass * 4 * beat, bounce, 4 * beat, 4 * beat));
  run(player, "stop");
}

TEST_CASE("a project saved before the transport and the strips gains each at its first "
          "command, each one step of undo, in either order") {
  for (const bool mixerFirst : {true, false}) {
    CAPTURE(mixerFirst);
    Folder folder;
    const auto file = oldProject(folder);
    Session session;
    run(session, "open " + file);
    // As opened: what an undone pair of upgrades must save again.
    run(session, "save " + folder.quoted("opened.mg"));
    const auto opened = folder.read("opened.mg");
    const auto before = bounceBytes(session, folder, "before.wav");
    const auto& graph = session.workspace().graph();
    const auto bareTimer = [&] { return nodesOf<TimerNode>(graph).size() == 1; };
    const auto strips = [&] { return nodesOf<AnySetNode>(graph).size() == 1; };
    REQUIRE(bareTimer());
    REQUIRE_FALSE(strips());

    const std::string mixer = "track volume Keys 0", loop = "loop 5 9";
    const auto& first = mixerFirst ? mixer : loop;
    const auto& second = mixerFirst ? loop : mixer;
    run(session, first);
    CHECK(bareTimer() == mixerFirst);
    CHECK(strips() == mixerFirst);
    run(session, second);
    CHECK_FALSE(bareTimer());
    CHECK(strips());
    CHECK(run(session, "problems") == "no problems\n");
    CHECK(run(session, "loop") == "loop bar 5:1 to bar 9:1, off\n");
    CHECK(bounceBytes(session, folder, "both.wav") == before);

    // Each upgrade goes with the command that made it.
    CHECK(run(session, "undo") == "undid " + second + "\n");
    CHECK(bareTimer() == mixerFirst);
    CHECK(strips() == mixerFirst);
    CHECK(run(session, "undo") == "undid " + first + "\n");
    CHECK(bareTimer());
    CHECK_FALSE(strips());
    run(session, "save " + folder.quoted("undone.mg"));
    CHECK(folder.read("undone.mg") == opened);
    run(session, "redo");
    run(session, "redo");
    CHECK_FALSE(bareTimer());
    CHECK(strips());
    CHECK(bounceBytes(session, folder, "redone.wav") == before);
  }
}
