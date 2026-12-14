#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Bounce.h"
#include "Controls.h"
#include "Lanes.h"
#include "Mixer.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/LineNode.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/ValueNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// A control's lane (Lanes.h) and the commands on it, `lane`, `points` and
// `point`, driven by command text as the prompt drives it: what is heard, at
// which frame, at every block size; the hand on a control overriding its
// lane; the views, undo, save and reopen; editing while playing; and the
// project saved before automation (tests/fixtures). Every frame a step is
// expected on is worked out here from the tempo. Every soundfont and MIDI file
// is built here or by the test helpers; every name is made up.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-lanes-" + std::to_string(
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
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
  }
  std::vector<std::uint8_t> read(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

std::vector<std::uint8_t> fixture(const std::string& name) {
  std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) / name, std::ios::binary);
  REQUIRE(in);
  return {std::istreambuf_iterator<char>(in), {}};
}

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

// 480 ticks to a beat: one note per beat for `beats` beats, each `share` of a
// beat long.
sf2test::Bytes notes(int beats, int key = 60, double share = 0.5) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, 100));
    events.push_back(
        miditest::noteOff(480 * beat + static_cast<int>(480 * share), key));
  }
  return miditest::midiFile(events, 480 * beats);
}

std::string runOk(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
  return reply;
}

double perBeat(double tempo) { return 48000.0 * 60.0 / tempo; }

// What `controls` lists after a new soundfont track's strip: its instrument's
// seven controls, each carrying its controller (test_daw_instrument_controls.cpp).
constexpr char kInstrumentControls[] =
    "instrument.sustain: off, lane none, modulators mod1 controller cc64\n"
    "instrument.sustain.mod1.depth: 1, lane none, modulators none\n"
    "instrument.mod-wheel: 0, lane none, modulators mod1 controller cc1\n"
    "instrument.mod-wheel.mod1.depth: 127, lane none, modulators none\n"
    "instrument.volume: 100, lane none, modulators mod1 controller cc7\n"
    "instrument.volume.mod1.depth: 127, lane none, modulators none\n"
    "instrument.pan: 64, lane none, modulators mod1 controller cc10\n"
    "instrument.pan.mod1.depth: 127, lane none, modulators none\n"
    "instrument.expression: 127, lane none, modulators mod1 controller cc11\n"
    "instrument.expression.mod1.depth: 127, lane none, modulators none\n"
    "instrument.pitch-bend: 0, lane none, modulators mod1 controller pitch-bend\n"
    "instrument.pitch-bend.mod1.depth: 8192, lane none, modulators none\n"
    "instrument.pressure: 0, lane none, modulators mod1 controller pressure\n"
    "instrument.pressure.mod1.depth: 127, lane none, modulators none\n";

// The frame a beat falls on from Play at beat 0, as a clip rounds it.
std::uint64_t frameOf(double beat, double tempo) {
  return static_cast<std::uint64_t>(std::llround(beat * perBeat(tempo)));
}

// Two tracks on the tone font, each a note on every beat for eight beats,
// Keys' notes long enough that a step inside one is heard.
struct Song {
  Folder folder;
  Session session;
  double tempo;
  std::string font = folder.write("tone.sf2", toneFont());
  explicit Song(double tempo = 127.0) : tempo(tempo) {
    run("tempo " + daw::formatNumber(tempo));
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("low.mid", notes(8, 48)));
    run("clip import Keys " + folder.write("high.mid", notes(8, 72, 0.875)));
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  std::string refused(const std::string& command) { return session.run(command); }
  Workspace& project() { return session.workspace(); }
  NodeId track(std::size_t index) { return session.view().tracks.at(index).id; }
  std::vector<float> render(std::uint32_t block = daw::kBounceBlockFrames) {
    return daw::renderSong(project(), block).interleaved;
  }
};

const std::array<std::uint32_t, 5> kBlocks{17, 64, 97, 509, 512};

// The song's render, the same at every block size.
std::vector<float> renderAtEveryBlock(Song& song) {
  const auto first = song.render(kBlocks[0]);
  REQUIRE(!first.empty());
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(song.render(block) == first);
  }
  return first;
}

// The first frame on which two renders differ, or none.
std::optional<std::uint64_t> firstDifference(const std::vector<float>& a,
                                             const std::vector<float>& b) {
  const auto size = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < size; ++i)
    if (a[i] != b[i]) return i / 2;
  if (a.size() != b.size()) return size / 2;
  return std::nullopt;
}

// Every annotation at every depth, taken off.
void stripAnnotations(Workspace& workspace, const Graph& graph, const GraphPath& path) {
  for (const auto id : graph.nodeIds()) {
    for (const auto& entry : workspace.annotations(path, id))
      workspace.removeAnnotation(path, id, entry.port, entry.key);
    if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
      auto inner = path;
      inner.push_back(id);
      stripAnnotations(workspace, supernode->inner(), inner);
    }
  }
}

const daw::ControlKind& kindNamed(const char* name) {
  const auto* kind = daw::controlKindNamed(name);
  REQUIRE(kind);
  return *kind;
}

const SelectNode& selectOf(Workspace& project, NodeId track, const char* name) {
  const auto control = daw::controlOf(project, track, kindNamed(name));
  REQUIRE(control.select != kNoNode);
  const auto& inner = static_cast<const Supernode&>(project.graph().node(track)).inner();
  return static_cast<const SelectNode&>(inner.node(control.select));
}

// The song played from beat 0 in blocks of 48 frames, the grid's spacing at 48
// kHz, with the control's hand-set value set before each block to `level` at
// its first frame: a lane's steps on the grid, set between blocks instead.
std::vector<float> driven(Workspace& project, NodeId track, const char* name,
                          const std::function<float(std::uint64_t)>& level,
                          std::uint64_t frames) {
  const auto control = daw::controlOf(project, track, kindNamed(name));
  REQUIRE(control.shape == daw::Control::Shape::Chained);
  auto& inner = static_cast<Supernode&>(project.graph().node(track)).inner();
  auto& source = static_cast<ConstFloatNode&>(inner.node(control.source));
  auto& timer = daw::timerAt(project, *daw::transportOf(project));
  const auto output = daw::mainOutputOf(project);
  REQUIRE(output);
  const auto& out = static_cast<const MainOutputNode&>(project.graph().node(*output));
  timer.stop();
  timer.setPosition(0.0);
  timer.play();
  std::vector<float> heard;
  {
    Engine engine(project.graph(), 48000.0, 48);
    for (std::uint64_t g = 0; g < frames; g += 48) {
      source.setConstant(level(g));
      engine.process(48);
      for (std::uint32_t i = 0; i < out.frames(); ++i) {
        heard.push_back(out.left()[i]);
        heard.push_back(out.right()[i]);
      }
    }
  }
  timer.stop();
  timer.setPosition(0.0);
  return heard;
}

std::vector<float> head(const std::vector<float>& samples, std::uint64_t frames) {
  REQUIRE(samples.size() >= 2 * frames);
  return {samples.begin(), samples.begin() + static_cast<std::ptrdiff_t>(2 * frames)};
}

} // namespace

// --- a new lane ------------------------------------------------------------------

TEST_CASE("lane add opens a lane on any control at its hand-set value, and no sample "
          "changes") {
  Song song;
  song.run("set Keys volume -4.5");
  song.run("set Keys pan -0.25");
  song.run("set Bass volume -inf");
  const auto before = renderAtEveryBlock(song);
  const auto mixer = song.run("mixer");

  CHECK(song.run("lane add Keys volume") == "added a lane to Keys volume\n");
  CHECK(song.run("lane add Keys pan") == "added a lane to Keys pan\n");
  CHECK(song.run("lane add Keys mute") == "added a lane to Keys mute\n");
  CHECK(song.run("lane add Bass volume") == "added a lane to Bass volume\n");
  CHECK(song.run("controls Keys") ==
        "volume: -4.5 dB, lane on with 1 point, modulators none\n"
        "pan: -0.25, lane on with 1 point, modulators none\n"
        "mute: off, lane on with 1 point, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(song.run("controls Bass") ==
        "volume: -inf dB, lane on with 1 point, modulators none\n"
        "pan: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(song.run("points Keys volume") == "1. bar 1:1, -4.5 dB, straight\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, -0.25, straight\n");
  CHECK(song.run("points Keys mute") == "1. bar 1:1, off, hold\n");
  CHECK(song.run("points Bass volume") == "1. bar 1:1, -inf dB, straight\n");
  for (const auto* name : {"volume", "pan", "mute"})
    CHECK(selectOf(song.project(), song.track(1), name).pick() ==
          SelectNode::Pick::Second);
  CHECK(song.run("mixer") == mixer);
  CHECK(renderAtEveryBlock(song) == before);
}

TEST_CASE("every control the table lists takes a lane and its points through the same "
          "commands") {
  for (const auto& kind : daw::controlTable()) {
    const std::string name = kind.name;
    CAPTURE(name);
    Song song;
    const auto before = song.render(97);
    song.run("lane add Keys " + name);
    CHECK(song.render(97) == before);
    // A value from the table alone: on for a flag, or its far end from its
    // resting value, the high end unless it rests there.
    const auto farEnd = kind.high != kind.resting ? kind.high : kind.low;
    const auto value = kind.flag ? std::string("on") : daw::formatNumber(farEnd);
    song.run("point add Keys " + name + " 1:3.5 " + value);
    CHECK(song.run("points Keys " + name).find("2. bar 1:3.5, ") != std::string::npos);
    const auto after = song.render(97);
    CHECK(after != before);
    CHECK(song.render(509) == after);
    CHECK(song.run("controls Keys").find(name + ": ") != std::string::npos);
  }
}

// --- what is heard -------------------------------------------------------------

TEST_CASE("a point's step is heard from its own beat's frame, worked out from the "
          "tempo, at every block size") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point shape Keys volume 1 hold");
  const auto flat = renderAtEveryBlock(song);
  CHECK(song.run("point add Keys volume 2:2.25 -6") ==
        "added point 2 to Keys volume at bar 2:2.25, -6 dB\n");
  const auto stepped = renderAtEveryBlock(song);
  const auto frame = frameOf(5.25, song.tempo);
  CHECK(frame % 2 == 1);
  CHECK(firstDifference(flat, stepped) == frame);

  // A flag steps on its frame too: Bass muted from a beat on.
  song.run("lane add Bass mute");
  CHECK(song.run("point add Bass mute 2:3.125 on") ==
        "added point 2 to Bass mute at bar 2:3.125, on\n");
  const auto muted = renderAtEveryBlock(song);
  CHECK(firstDifference(stepped, muted) == frameOf(6.125, song.tempo));
}

TEST_CASE("a straight segment of a volume lane steps in decibels on the grid, as the "
          "same levels set between blocks of the grid's size") {
  Song song(120.0);
  song.run("lane add Keys volume");
  song.run("point add Keys volume 2 -12");
  const auto ramp = renderAtEveryBlock(song);
  // At 120 beats per minute beat 4 is frame 96000, on the grid.
  CHECK(frameOf(4.0, 120.0) == 96000);
  const auto level = [](std::uint64_t g) {
    if (g >= 96000) return -12.0f;
    return static_cast<float>(0.0 + (-12.0 - 0.0) * ((g / 24000.0 - 0.0) / 4.0));
  };
  song.run("lane remove Keys volume"); // the chain stays, at 0 dB
  const auto frames = std::uint64_t{120000};
  CHECK(driven(song.project(), song.track(1), "volume", level, frames) ==
        head(ramp, frames));
}

TEST_CASE("a volume lane's point at -inf is silence on its own frame and counts as "
          "-96 dB inside a ramp") {
  Song song(120.0);
  song.run("lane add Keys volume");
  CHECK(song.run("point add Keys volume 2 -inf") ==
        "added point 2 to Keys volume at bar 2:1, -inf dB\n");
  CHECK(song.run("points Keys volume") ==
        "1. bar 1:1, 0 dB, straight\n2. bar 2:1, -inf dB, straight\n");
  const auto fade = renderAtEveryBlock(song);
  const auto level = [](std::uint64_t g) {
    if (g >= 96000) return std::numeric_limits<float>::lowest(); // silence
    return static_cast<float>(0.0 + (-96.0 - 0.0) * ((g / 24000.0 - 0.0) / 4.0));
  };
  song.run("lane remove Keys volume");
  const auto frames = std::uint64_t{120000};
  CHECK(driven(song.project(), song.track(1), "volume", level, frames) ==
        head(fade, frames));
}

TEST_CASE("held and curved segments: a hold adds no step and a curve bends the ramp") {
  Song song(120.0);
  song.run("lane add Keys volume");
  song.run("point add Keys volume 2 -12");
  const auto straight = renderAtEveryBlock(song);
  CHECK(song.run("point shape Keys volume 1 curve 0.5") ==
        "set point 1 of Keys volume to curve 0.5\n");
  CHECK(song.run("points Keys volume") ==
        "1. bar 1:1, 0 dB, curve 0.5\n2. bar 2:1, -12 dB, straight\n");
  const auto curved = renderAtEveryBlock(song);
  CHECK(curved != straight);
  // The curve as Line.h writes it: (1 - e^(-3 x)) / (1 - e^(-3)).
  const auto level = [](std::uint64_t g) {
    if (g >= 96000) return -12.0f;
    const double x = g / 96000.0;
    return static_cast<float>(-12.0 * (1.0 - std::exp(-3.0 * x)) /
                              (1.0 - std::exp(-3.0)));
  };
  song.run("lane remove Keys volume");
  const auto frames = std::uint64_t{120000};
  const auto heard = driven(song.project(), song.track(1), "volume", level, frames);
  for (std::uint64_t i = 0; i < 2 * frames; ++i)
    REQUIRE(heard[i] == doctest::Approx(curved[i]).epsilon(1e-4));
  song.run("undo");

  // Held: the level stays until the next point, then steps on its frame.
  song.run("point shape Keys volume 1 hold");
  song.run("point move Keys volume 2 2:1.5");
  const auto held = renderAtEveryBlock(song);
  song.run("point remove Keys volume 2");
  CHECK(firstDifference(song.render(), held) == 108000);
}

TEST_CASE("a flag's lane takes on and off and only held segments") {
  Song song;
  song.run("lane add Keys mute");
  CHECK(song.run("point add Keys mute 2 on") ==
        "added point 2 to Keys mute at bar 2:1, on\n");
  CHECK(song.run("point add Keys mute 3 off hold") ==
        "added point 3 to Keys mute at bar 3:1, off\n");
  CHECK(song.run("points Keys mute") ==
        "1. bar 1:1, off, hold\n2. bar 2:1, on, hold\n3. bar 3:1, off, hold\n");
  const auto snapshot = daw::projectSnapshot(song.project());
  const auto flagOnly = "error: point: Keys mute is a flag: its lane holds only held "
                        "segments\n";
  CHECK(song.refused("point add Keys mute 4 on straight") == flagOnly);
  CHECK(song.refused("point add Keys mute 4 on curve") == flagOnly);
  CHECK(song.refused("point shape Keys mute 1 straight") == flagOnly);
  CHECK(song.refused("point shape Keys mute 2 curve -0.5") == flagOnly);
  CHECK(song.refused("point add Keys mute 4 1") == "error: mute: must be on or off: 1\n");
  CHECK(daw::projectSnapshot(song.project()) == snapshot);

  // Moved with a value, the others keep their distance: equal stays equal.
  CHECK(song.run("point move Keys mute 2,3 2:3 off") ==
        "moved 2 points of Keys mute to bar 2:3, off\n");
  CHECK(song.run("points Keys mute") ==
        "1. bar 1:1, off, hold\n2. bar 2:3, off, hold\n3. bar 3:3, on, hold\n");
  const auto heard = renderAtEveryBlock(song);
  CHECK(firstDifference(heard, song.render()) == std::nullopt);
}

// --- the commands --------------------------------------------------------------

TEST_CASE("point add, move, shape and remove edit the lane's points by number") {
  Song song;
  song.run("lane add Keys pan");
  CHECK(song.run("point add Keys pan 3 0.5") ==
        "added point 2 to Keys pan at bar 3:1, 0.5\n");
  CHECK(song.run("point add Keys pan 2 -1 curve") ==
        "added point 2 to Keys pan at bar 2:1, -1\n");
  CHECK(song.run("point add Keys pan 2:3 1 hold") ==
        "added point 3 to Keys pan at bar 2:3, 1\n");
  // A point on a beat a point already has goes after it, and holds there.
  CHECK(song.run("point add Keys pan 3 -0.5") ==
        "added point 5 to Keys pan at bar 3:1, -0.5\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, 0, straight\n"
                                       "2. bar 2:1, -1, curve 0.5\n"
                                       "3. bar 2:3, 1, hold\n"
                                       "4. bar 3:1, 0.5, straight\n"
                                       "5. bar 3:1, -0.5, straight\n");
  // The first by number leads; the others keep their distance in time and value.
  CHECK(song.run("point move Keys pan 2,4 1:3 -0.75") ==
        "moved 2 points of Keys pan to bar 1:3, -0.75\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, 0, straight\n"
                                       "2. bar 1:3, -0.75, curve 0.5\n"
                                       "3. bar 2:3, 1, hold\n"
                                       "4. bar 2:3, 0.75, straight\n"
                                       "5. bar 3:1, -0.5, straight\n");
  CHECK(song.run("point move Keys pan 5 1") == "moved point 5 of Keys pan to bar 1:1\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, 0, straight\n"
                                       "2. bar 1:1, -0.5, straight\n"
                                       "3. bar 1:3, -0.75, curve 0.5\n"
                                       "4. bar 2:3, 1, hold\n"
                                       "5. bar 2:3, 0.75, straight\n");
  CHECK(song.run("point shape Keys pan 1-2,5 curve -0.25") ==
        "set 3 points of Keys pan to curve -0.25\n");
  CHECK(song.run("point shape Keys pan 3 straight") ==
        "set point 3 of Keys pan to straight\n");
  CHECK(song.run("point shape Keys pan 4 hold") == "set point 4 of Keys pan to hold\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, 0, curve -0.25\n"
                                       "2. bar 1:1, -0.5, curve -0.25\n"
                                       "3. bar 1:3, -0.75, straight\n"
                                       "4. bar 2:3, 1, hold\n"
                                       "5. bar 2:3, 0.75, curve -0.25\n");
  CHECK(song.run("point remove Keys pan 1,4") == "removed 2 points from Keys pan\n");
  CHECK(song.run("point remove Keys pan 2") == "removed point 2 from Keys pan\n");
  CHECK(song.run("points Keys pan") == "1. bar 1:1, -0.5, curve -0.25\n"
                                       "2. bar 2:3, 0.75, curve -0.25\n");
  CHECK(song.run("controls Keys").find("pan: 0, lane on with 2 points, ") !=
        std::string::npos);
  CHECK(renderAtEveryBlock(song).size() > 0);
}

TEST_CASE("points are typed and printed in bars through the time signatures, and a "
          "signature moves no point") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point add Keys volume 3 -6"); // beat 8 in 4/4
  const auto before = song.render(97);
  // Bars of 3 beats from bar 2, at beat 4: bar 3 starts at beat 7, bar 4 at 10.
  song.run("signature 2 3/4");
  CHECK(song.render(97) == before);
  CHECK(song.run("points Keys volume") ==
        "1. bar 1:1, 0 dB, straight\n2. bar 3:2, -6 dB, straight\n");
  CHECK(song.run("view").find("      point number 2 beat 8 value -6 ") !=
        std::string::npos);
  CHECK(song.run("point add Keys volume 4 -12") ==
        "added point 3 to Keys volume at bar 4:1, -12 dB\n");
  CHECK(song.run("point move Keys volume 3 3:3 -9") ==
        "moved point 3 of Keys volume to bar 3:3, -9 dB\n");
  CHECK(song.run("view").find("      point number 3 beat 9 value -9 ") !=
        std::string::npos);
  CHECK(song.run("points Keys volume") == "1. bar 1:1, 0 dB, straight\n"
                                          "2. bar 3:2, -6 dB, straight\n"
                                          "3. bar 3:3, -9 dB, straight\n");
}

TEST_CASE("the lane and point commands refuse what they cannot do and change nothing") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point add Keys volume 2 -6");
  song.run("lane add Keys pan");
  song.run("point add Keys pan 2 0.5");
  const auto snapshot = daw::projectSnapshot(song.project());
  const auto view = song.run("view");
  for (const auto& [command, said] : std::vector<std::pair<std::string, std::string>>{
           {"lane", "usage: lane add|remove|enable ..."},
           {"lane fold Keys volume", "usage: lane add|remove|enable ..."},
           {"lane add Keys", "usage: lane add <track> <control>"},
           {"lane add Keys volume now", "usage: lane add <track> <control>"},
           {"lane add Drums volume", "track: no track named Drums"},
           {"lane add Keys loudness", "control: Keys has no control named loudness"},
           {"lane add Keys volume", "lane: Keys volume already has a lane"},
           {"lane remove Keys mute", "lane: Keys mute has no lane"},
           {"lane remove Keys", "usage: lane remove <track> <control>"},
           {"lane enable Keys mute", "lane: Keys mute has no lane"},
           {"lane enable", "usage: lane enable <track> <control>"},
           {"lane enable Keys volume now", "usage: lane enable <track> <control>"},
           {"points Keys", "usage: points <track> <control>"},
           {"points Keys mute", "lane: Keys mute has no lane"},
           {"points Keys loudness", "control: Keys has no control named loudness"},
           {"point", "usage: point add|move|shape|remove ..."},
           {"point bend Keys volume 1", "usage: point add|move|shape|remove ..."},
           {"point add Keys volume 3",
            "usage: point add <track> <control> <position> <value> "
            "[straight|hold|curve [tension]]"},
           {"point add Keys volume 3 -6 curve 0.5 more",
            "usage: point add <track> <control> <position> <value> "
            "[straight|hold|curve [tension]]"},
           {"point add Keys mute 3 on", "lane: Keys mute has no lane"},
           {"point add Keys volume 3 7", "volume: must be decibels up to 6, or -inf: 7"},
           {"point add Keys pan 3 -inf", "pan: must be from -1 to 1: -inf"},
           {"point add Keys volume 3 -6 wavy",
            "point: a shape is straight, hold or curve: wavy"},
           {"point add Keys volume 3 -6 straight 0.5",
            "point: only a curve takes a tension"},
           {"point add Keys volume 3 -6 curve 1.5", "tension: must be from -1 to 1: 1.5"},
           {"point add Keys volume 3 -6 curve nan", "tension: must be from -1 to 1: nan"},
           {"point add Keys volume 3 -6 curve 1e999",
            "tension: must be from -1 to 1: 1e999"},
           {"point move Keys volume 3 2", "point: Keys volume has no point 3"},
           {"point move Keys volume 0 2", "point: Keys volume has no point 0"},
           {"point move Keys volume x 2",
            "point: points are numbers such as 3, 1,4 or 2-5: x"},
           {"point move Keys volume 1,1 2", "point: point 1 is named twice"},
           {"point move Keys volume 2-1 2",
            "point: points are numbers such as 3, 1,4 or 2-5: 2-1"},
           {"point move Keys pan 2,1 2 1",
            "point: the move would put a value outside Keys pan's range"},
           {"point move Keys pan 1 2 -1.5", "pan: must be from -1 to 1: -1.5"},
           {"point move Keys volume 1", "usage: point move <track> <control> <points> "
                                        "<position> [value]"},
           {"point shape Keys volume 1",
            "usage: point shape <track> <control> <points> straight|hold|curve "
            "[tension]"},
           {"point shape Keys volume 1 hold 0", "point: only a curve takes a tension"},
           {"point remove Keys volume 1,2",
            "point: a lane keeps at least one point: Keys volume"},
           {"point remove Keys pan 2,1",
            "point: a lane keeps at least one point: Keys pan"},
           {"point remove Keys volume", "usage: point remove <track> <control> <points>"},
       }) {
    CAPTURE(command);
    CHECK(song.refused(command) == "error: " + said + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshot);
  }
  CHECK(song.run("view") == view);
  CHECK(song.run("undo") == "undid point add Keys pan 2 0.5\n");
}

TEST_CASE("a curve's tension is taken at either end, in an exponent form and with extra "
          "digits, and refused with a plus, as -inf or past an end") {
  Song song;
  song.run("lane add Keys volume");
  for (const auto& [tension, said] : std::vector<std::pair<std::string, std::string>>{
           {"-1", "-1"},
           {"1", "1"},
           {"-5e-1", "-0.5"},
           {"0.25000000000000000001", "0.25"},
       }) {
    CAPTURE(tension);
    CHECK(song.run("point shape Keys volume 1 curve " + tension) ==
          "set point 1 of Keys volume to curve " + said + '\n');
  }
  const auto snapshot = daw::projectSnapshot(song.project());
  for (const std::string tension : {"+0.5", "-inf", "1.0000001", "-", "0.5x"}) {
    CAPTURE(tension);
    CHECK(song.refused("point shape Keys volume 1 curve " + tension) ==
          "error: tension: must be from -1 to 1: " + tension + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshot);
  }
}

TEST_CASE("each lane and point command is one step of undo and redo, and one that "
          "changes nothing is none") {
  Song song;
  const auto start = daw::projectSnapshot(song.project());
  std::vector<std::string> snapshots{start};
  const std::vector<std::string> commands{
      "lane add Keys volume",
      "point add Keys volume 2 -6",
      "point add Keys volume 3 -12 curve -0.5",
      "point move Keys volume 2,3 2:2 -3",
      "point shape Keys volume 1 hold",
      "point remove Keys volume 2",
      "set Keys volume -2",
      "lane enable Keys volume",
      "lane add Bass pan",
      "track pan Bass 0.5",
      "lane enable all",
      "lane remove Keys volume",
  };
  for (const auto& command : commands) {
    song.run(command);
    snapshots.push_back(daw::projectSnapshot(song.project()));
    CHECK(snapshots.back() != snapshots[snapshots.size() - 2]);
  }
  // Nothing changes, so no step of undo.
  for (const auto& same : {"lane enable all", "lane enable Bass pan",
                           "point move Bass pan 1 1",
                           "point shape Bass pan 1 straight"}) {
    CAPTURE(same);
    song.run(same);
    CHECK(daw::projectSnapshot(song.project()) == snapshots.back());
  }
  for (std::size_t i = commands.size(); i-- > 0;) {
    CAPTURE(commands[i]);
    CHECK(song.run("undo") == "undid " + commands[i] + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i]);
  }
  CHECK(song.run("undo") == "undid clip import Keys " + song.folder.quoted("high.mid") +
                                '\n');
  song.run("redo");
  for (std::size_t i = 0; i < commands.size(); ++i) {
    CAPTURE(commands[i]);
    CHECK(song.run("redo") == "redid " + commands[i] + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i + 1]);
  }
}

TEST_CASE("lane remove gives the control its hand-set value back and leaves the chain") {
  Song plain, laned;
  laned.run("set Keys volume -3");
  plain.run("set Keys volume -3");
  laned.run("lane add Keys volume");
  laned.run("point add Keys volume 1:2 -20 hold");
  CHECK(laned.render(97) != plain.render(97));
  CHECK(laned.run("lane remove Keys volume") == "removed the lane from Keys volume\n");
  CHECK(laned.run("controls Keys").rfind("volume: -3 dB, lane none, ", 0) == 0);
  const auto control =
      daw::controlOf(laned.project(), laned.track(1), kindNamed("volume"));
  CHECK(control.shape == daw::Control::Shape::Chained);
  CHECK(control.lane == kNoNode);
  CHECK(selectOf(laned.project(), laned.track(1), "volume").pick() ==
        SelectNode::Pick::First);
  CHECK(laned.render(97) == plain.render(97));
  CHECK(laned.run("view") == plain.run("view"));
}

// --- override ------------------------------------------------------------------

TEST_CASE("moving a control by hand overrides its lane until it is enabled again") {
  Song song, plain;
  song.run("lane add Keys volume");
  song.run("point shape Keys volume 1 hold");
  song.run("point add Keys volume 1:3 -12");
  song.run("lane add Keys pan");
  song.run("point add Keys pan 2 -1");
  song.run("lane add Keys mute");
  song.run("point add Keys mute 1:4 on");
  const auto laned = renderAtEveryBlock(song);

  CHECK(song.run("set Keys volume -3") == "Keys volume -3 dB\n");
  CHECK(song.run("track pan Keys 0.5") == "Keys pan 0.5\n");
  CHECK(song.run("track mute Keys off") == "Keys mute off\n");
  CHECK(song.run("controls Keys") ==
        "volume: -3 dB, lane overridden with 2 points, modulators none\n"
        "pan: 0.5, lane overridden with 2 points, modulators none\n"
        "mute: off, lane overridden with 2 points, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(song.run("mixer").find("Keys: volume -3 dB, pan 0.5, mute off, solo off") !=
        std::string::npos);
  plain.run("set Keys volume -3");
  plain.run("set Keys pan 0.5");
  CHECK(renderAtEveryBlock(song) == plain.render(kBlocks[0]));

  CHECK(song.run("lane enable Keys volume") == "Keys volume lane on\n");
  CHECK(song.run("controls Keys").rfind("volume: -3 dB, lane on with 2 points, ", 0) ==
        0);
  CHECK(song.run("lane enable all") == "enabled 2 lanes\n");
  CHECK(song.run("lane enable all") == "no lane is overridden\n");
  CHECK(renderAtEveryBlock(song) == laned);
  song.run("set Keys mute on");
  CHECK(song.run("lane enable all") == "enabled 1 lane\n");
  CHECK(song.run("track volume Keys -6") == "Keys volume -6 dB\n");
  CHECK(song.run("controls Keys").rfind("volume: -6 dB, lane overridden with 2 points, ",
                                        0) == 0);
  CHECK(song.run("lane enable all") == "enabled 1 lane\n");
}

TEST_CASE("Play does not enable an overridden lane again") {
  Folder folder;
  Session session{Session::Options{
      500, [](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        struct Silent : daw::SoundDevice {
          std::string write(std::span<const float>, std::span<const float>) override {
            return {};
          }
        };
        return std::make_unique<Silent>();
      },
      true}};
  runOk(session, "track add Keys " + folder.write("tone.sf2", toneFont()));
  runOk(session, "clip import Keys " + folder.write("high.mid", notes(4, 72)));
  runOk(session, "lane add Keys volume");
  runOk(session, "set Keys volume -6");
  for (int i = 0; i < 2; ++i) {
    runOk(session, "play");
    for (int s = 0; s < 5; ++s) REQUIRE(session.step());
    runOk(session, "stop");
    runOk(session, "seek 1");
  }
  CHECK(runOk(session, "controls Keys").rfind("volume: -6 dB, lane overridden ", 0) == 0);
}

TEST_CASE("lanes and an override survive save and reopen, and play the same with every "
          "annotation stripped") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point add Keys volume 1:3 -inf hold");
  song.run("point add Keys volume 2:2 -6 curve -0.75");
  song.run("point add Keys volume 3 0");
  song.run("lane add Bass pan");
  song.run("point add Bass pan 2 1");
  song.run("track pan Bass -0.5"); // overridden
  song.run("lane add Bass mute");
  song.run("point add Bass mute 1:2.5 on");
  const auto heard = renderAtEveryBlock(song);
  const auto view = song.run("view");
  const auto controls = song.run("controls Keys") + song.run("controls Bass");
  const auto points = song.run("points Keys volume") + song.run("points Bass pan");
  song.run("save " + song.folder.quoted("laned.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("laned.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(runOk(reopened, "controls Keys") + runOk(reopened, "controls Bass") == controls);
  CHECK(runOk(reopened, "points Keys volume") + runOk(reopened, "points Bass pan") ==
        points);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == heard);

  auto& bare = reopened.workspace();
  stripAnnotations(bare, bare.graph(), {});
  CHECK(daw::renderSong(bare, 509).interleaved == heard);
  // Found by nodes and wires alone.
  const auto tracks = daw::tracks(song.project());
  for (std::size_t t = 0; t < tracks.size(); ++t)
    for (const auto& kind : daw::controlTable()) {
      CAPTURE(kind.name);
      const auto authored = daw::controlOf(song.project(), tracks[t], kind);
      const auto found = daw::controlOf(bare, tracks[t], kind);
      CHECK(found.shape == authored.shape);
      CHECK((found.lane == kNoNode) == (authored.lane == kNoNode));
    }
}

// --- the views -------------------------------------------------------------------

TEST_CASE("view prints each lane and its points as new records after its control, and "
          "the view data holds them") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point add Keys volume 2 -inf hold");
  song.run("point shape Keys volume 1 curve -0.25");
  song.run("lane add Keys mute");
  song.run("point add Keys mute 3 on");
  song.run("set Keys mute off");
  song.run("lane add Keys pan");
  const auto view = song.run("view");
  CHECK(view.find("  control name \"volume\" units \"dB\" value 0 low -inf high 6\n"
                  "    lane state on floor -96\n"
                  "      point number 1 beat 0 value 0 shape curve tension -0.25\n"
                  "      point number 2 beat 4 value -inf shape hold tension 0\n"
                  "  control name \"pan\" units \"\" value 0 low -1 high 1\n"
                  "    lane state on floor -1\n"
                  "      point number 1 beat 0 value 0 shape straight tension 0\n"
                  "  control name \"mute\" units \"flag\" value off low off high on\n"
                  "    lane state overridden floor 0\n"
                  "      point number 1 beat 0 value off shape hold tension 0\n"
                  "      point number 2 beat 8 value on shape hold tension 0\n"
                  "  control name \"instrument.sustain\" ") != std::string::npos);
  // Bass has none.
  CHECK(view.find("  control name \"volume\" units \"dB\" value 0 low -inf high 6\n"
                  "  control name \"pan\" units \"\" value 0"
                  " low -1 high 1\n") != std::string::npos);

  const auto data = song.session.view();
  const auto& keys = data.tracks.at(1).controls;
  REQUIRE(keys.at(0).lane);
  const auto& lane = *keys[0].lane;
  CHECK_FALSE(lane.overridden);
  CHECK(lane.floor == -96.0);
  REQUIRE(lane.points.size() == 2);
  CHECK(lane.points[0].number == 1);
  CHECK(lane.points[0].beat == 0.0);
  CHECK(lane.points[0].value == 0.0);
  CHECK(lane.points[0].shape == daw::LanePointView::Shape::Curve);
  CHECK(lane.points[0].tension == -0.25);
  CHECK(lane.points[1].value == -std::numeric_limits<double>::infinity());
  CHECK(lane.points[1].shape == daw::LanePointView::Shape::Hold);
  CHECK(keys.at(2).lane->overridden);
  CHECK_FALSE(data.tracks.at(0).controls.at(0).lane);
  // Its value at a beat, as the lane plays it: what a window draws.
  CHECK(daw::laneValueAt(lane, 0.0) == 0.0);
  CHECK(daw::laneValueAt(lane, 2.0) ==
        doctest::Approx(-96.0 * (1.0 - std::exp(1.5 * 0.5)) / (1.0 - std::exp(1.5))));
  CHECK(daw::laneValueAt(lane, 4.0) == -std::numeric_limits<double>::infinity());
  CHECK(daw::laneValueAt(*keys[2].lane, 9.0) == 1.0);
}

TEST_CASE("help lists the lane and point commands") {
  Session session;
  const auto help = session.run("help");
  for (const auto* usage :
       {"\nlane add <track> <control>  ", "\nlane remove <track> <control>  ",
        "\nlane enable <track> <control>  ", "\nlane enable all  ",
        "\npoints <track> <control>  ",
        "\npoint add <track> <control> <position> <value> [straight|hold|curve "
        "[tension]]  ",
        "\npoint move <track> <control> <points> <position> [value]  ",
        "\npoint shape <track> <control> <points> straight|hold|curve [tension]  ",
        "\npoint remove <track> <control> <points>  "}) {
    CAPTURE(usage);
    CHECK(help.find(usage) != std::string::npos);
  }
}

TEST_CASE("a lane wired in a way the DAW cannot read leaves its control unknown, and "
          "the lane commands refuse it") {
  Song song;
  song.run("lane add Keys volume");
  auto& project = song.project();
  const auto keys = song.track(1);
  const auto control = daw::controlOf(project, keys, kindNamed("volume"));
  // Another tool puts a value source where the lane was.
  project.beginBatch("rewire");
  const auto& inner = static_cast<const Supernode&>(project.graph().node(keys)).inner();
  const auto second = static_cast<const SelectNode&>(inner.node(control.select)).second();
  project.disconnect({keys}, control.select, second);
  const auto other = project.addNode<ConstFloatNode>({keys}, -1.0f);
  project.connect({keys}, other,
                  static_cast<const ConstFloatNode&>(inner.node(other)).value(),
                  control.select, second);
  project.commitBatch();
  CHECK(song.run("controls Keys").rfind("volume: unknown\n", 0) == 0);
  const auto unreadable =
      "error: control: Keys volume is wired in a way the DAW cannot read\n";
  CHECK(song.refused("lane add Keys volume") == unreadable);
  CHECK(song.refused("points Keys volume") == unreadable);
  CHECK(song.refused("point add Keys volume 2 -3") == unreadable);
  CHECK(song.refused("lane enable Keys volume") == unreadable);
  CHECK(song.run("lane enable all") == "no lane is overridden\n");

  // A lane that also feeds something else is no lane the DAW made, and removing
  // it would take that wire too.
  song.run("lane add Keys pan");
  const auto pan = daw::controlOf(project, keys, kindNamed("pan"));
  REQUIRE(pan.lane != kNoNode);
  project.beginBatch("share");
  const auto& lane = static_cast<const LineNode&>(inner.node(pan.lane));
  const auto extra = project.addNode<SumNode>({keys}, 1u);
  project.connect({keys}, pan.lane, lane.out(), extra,
                  static_cast<const SumNode&>(inner.node(extra)).in(0));
  project.commitBatch();
  CHECK(song.run("controls Keys").find("\npan: unknown\n") != std::string::npos);
  CHECK(song.refused("lane remove Keys pan") ==
        "error: control: Keys pan is wired in a way the DAW cannot read\n");
}

// --- editing while playing -------------------------------------------------------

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

// A song played by hand at 120 beats per minute, a block of 500 frames per
// step.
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
    run("clip import Bass " + folder.write("low.mid", notes(8, 48)));
    run("clip import Keys " + folder.write("high.mid", notes(8, 72, 0.875)));
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
};

} // namespace

TEST_CASE("while playing, a lane added builds one Engine and changes no sample, and a "
          "point edit builds none and is heard from its beat") {
  // Played with the lane and its point from the start, and played plain.
  Player laned, plain, edited;
  laned.run("lane add Keys volume");
  laned.run("point shape Keys volume 1 hold");
  laned.run("point add Keys volume 2 -12"); // beat 4, frame 96000
  laned.run("play");
  laned.steps(240);
  plain.run("play");
  plain.steps(240);

  edited.run("play");
  auto built = edited.session.enginesBuilt();
  edited.steps(37);
  CHECK(edited.run("lane add Keys volume") == "added a lane to Keys volume\n");
  CHECK(edited.session.enginesBuilt() == ++built);
  edited.steps(41);
  edited.run("point shape Keys volume 1 hold");
  edited.run("point add Keys volume 1:2 -40");
  edited.steps(3);
  CHECK(edited.run("point remove Keys volume 2") ==
        "removed point 2 from Keys volume\n");
  edited.run("point add Keys volume 2 -12");
  edited.run("set Keys volume 0");
  edited.run("lane enable Keys volume");
  CHECK(edited.session.enginesBuilt() == built);
  edited.steps(159);
  edited.run("stop");
  laned.run("stop");
  plain.run("stop");

  const auto& heard = edited.heard->left;
  REQUIRE(heard.size() == 240 * 500);
  // Untouched by the lane until the point at bar 1:2, behind the playhead, was
  // heard from the block after it was added; then, once its point was gone and
  // the gain's 5 ms ramp back had ended, as the song played with its lane from
  // the start.
  const std::vector<float> before(plain.heard->left.begin(),
                                  plain.heard->left.begin() + 78 * 500);
  CHECK(std::vector<float>(heard.begin(), heard.begin() + 78 * 500) == before);
  CHECK(std::vector<float>(heard.begin() + 78 * 500, heard.begin() + 81 * 500) !=
        std::vector<float>(plain.heard->left.begin() + 78 * 500,
                           plain.heard->left.begin() + 81 * 500));
  CHECK(std::vector<float>(heard.begin() + 82 * 500, heard.end()) ==
        std::vector<float>(laned.heard->left.begin() + 82 * 500,
                           laned.heard->left.end()));
  CHECK(edited.heard->right.size() == heard.size());
}

TEST_CASE("a song with lanes played from its start is heard as it bounces, sample for "
          "sample") {
  Player player;
  player.run("lane add Keys volume");
  player.run("point add Keys volume 1:3 -18 curve -0.6");
  player.run("point add Keys volume 2:2 -inf hold");
  player.run("lane add Bass pan");
  player.run("point add Bass pan 2 -1");
  player.run("lane add Bass mute");
  player.run("point add Bass mute 2:3.5 on");
  player.run("play");
  player.steps(300);
  player.run("stop");
  const auto bounce = daw::renderSong(player.session.workspace()).interleaved;
  const auto& heard = *player.heard;
  REQUIRE(heard.left.size() == 150000);
  REQUIRE(bounce.size() >= 2 * heard.left.size());
  for (std::size_t f = 0; f < heard.left.size(); ++f) {
    REQUIRE(heard.left[f] == bounce[2 * f]);
    REQUIRE(heard.right[f] == bounce[2 * f + 1]);
  }
}

// --- the project saved before automation -------------------------------------

TEST_CASE("the project saved before automation gains a chain at its first lane, bounces "
          "its bytes until a point changes, and saves its own bytes after undo") {
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  Session session;
  runOk(session, "open " + folder.quoted("project.modular"));
  CHECK(runOk(session, "lane add Piano volume") == "added a lane to Piano volume\n");
  CHECK(daw::controlOf(session.workspace(), session.view().tracks.at(0).id,
                       kindNamed("volume"))
            .shape == daw::Control::Shape::Chained);
  CHECK(runOk(session, "points Piano volume") == "1. bar 1:1, -4.5 dB, straight\n");
  runOk(session, "bounce " + folder.quoted("laned.wav"));
  CHECK(folder.read("laned.wav") == fixture("before-automation/bounce.wav"));
  runOk(session, "point add Piano volume 1:3 -20");
  runOk(session, "bounce " + folder.quoted("pointed.wav"));
  CHECK(folder.read("pointed.wav") != fixture("before-automation/bounce.wav"));
  CHECK(runOk(session, "undo") == "undid point add Piano volume 1:3 -20\n");
  CHECK(runOk(session, "undo") == "undid lane add Piano volume\n");
  runOk(session, "save");
  CHECK(folder.read("project.modular") == fixture("before-automation/project.modular"));
}
