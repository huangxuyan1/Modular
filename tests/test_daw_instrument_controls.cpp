#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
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
#include <utility>
#include <vector>

#include "Bounce.h"
#include "Controls.h"
#include "Modulators.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/ControllerNode.h"

#include "SoundFontTestFiles.h"

// A soundfont instrument's seven controls and the clips' controllers they carry
// (InstrumentControls.h): a clip's sustain pedal holding notes, each of the six
// other controllers heard as MIDI means it, a seek and a loop's wrap hearing
// what was set before them, a controller mapped onto another control, and an
// older soundfont track ignoring its clip's controllers until `track sound`.
// Driven by command text as the prompt drives it: what the views print, the
// bounce's samples, Play's, the saved project, undo and redo. Every soundfont
// and clip is made here; every name is made up.

using namespace modular;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-instrument-controls-" + std::to_string(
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

// A looping sine of 480 Hz at its own key under a release of about 10 ms, so a
// pitch, a level and a place are each heard, and a released note is silent
// within a few tens of milliseconds.
sf2test::Bytes toneFont() {
  std::vector<std::int16_t> tone(1000);
  for (std::size_t i = 0; i < tone.size(); ++i)
    tone[i] = static_cast<std::int16_t>(
        std::lround(9000 * std::sin(0.02 * 3.14159265358979 * static_cast<double>(i))));
  sf2test::File file;
  sf2test::Sample sample{"tone", tone, 48000, 60};
  sample.loop = sf2test::Loop{100, 900};
  file.samples = {sample};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{set(gen::kReleaseVolEnv, -8000), set(gen::kSampleModes, 1),
                               set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"tone", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

std::string runOk(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
  return reply;
}

// What a test's Play sends: every frame, both channels, interleaved.
class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<std::vector<float>> heard)
      : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float> right) override {
    for (std::size_t i = 0; i < left.size(); ++i) {
      heard_->push_back(left[i]);
      heard_->push_back(right[i]);
    }
    return {};
  }

private:
  std::shared_ptr<std::vector<float>> heard_;
};

constexpr std::array<std::uint32_t, 4> kBlocks{17, 64, 97, 509};
// At 120 beats a minute and 48 kHz, a beat is a whole number of frames.
constexpr std::size_t kBeat = 24000;

// Keys plays the tone font at 120 beats a minute, with an empty clip `part`
// of one bar at bar 1. Play is stepped by hand in blocks of `block`.
struct Song {
  Folder folder;
  std::shared_ptr<std::vector<float>> heard = std::make_shared<std::vector<float>>();
  Session session;
  explicit Song(std::uint32_t block = 500)
      : session(Session::Options{
            block,
            [heard = heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
              return std::make_unique<TestDevice>(heard);
            },
            true}) {
    run("tempo 120");
    run("track add Keys " + folder.write("tone.sf2", toneFont()));
    run("clip new Keys 1 1 part");
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  std::string refused(const std::string& command) { return session.run(command); }
  Workspace& project() { return session.workspace(); }
  NodeId keys() { return session.view().tracks.at(0).id; }
  std::vector<float> render(std::uint32_t block = daw::kBounceBlockFrames) {
    return daw::renderSong(project(), block).interleaved;
  }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
  // Steps Play until it has sent at least `frames` frames.
  void playTo(std::size_t frames) {
    while (heard->size() < 2 * frames) steps(1);
  }
};

// The same rendering at every block size, returned.
template <class Render>
std::vector<float> sameAtEveryBlockSize(Render render) {
  const auto first = render(kBlocks[0]);
  REQUIRE_FALSE(first.empty());
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(render(block) == first);
  }
  return first;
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

bool silent(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 0.0f; });
}

// Frames [from, from + count) of an interleaved rendering, both channels.
std::vector<float> frames(const std::vector<float>& samples, std::size_t from,
                          std::size_t count) {
  REQUIRE(samples.size() >= 2 * (from + count));
  const auto begin = samples.begin() + static_cast<std::ptrdiff_t>(2 * from);
  return {begin, begin + static_cast<std::ptrdiff_t>(2 * count)};
}

// What `controls` lists for the seven controls of a new soundfont track.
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

constexpr char kStripControls[] = "volume: 0 dB, lane none, modulators none\n"
                                  "pan: 0, lane none, modulators none\n"
                                  "mute: off, lane none, modulators none\n";

} // namespace

// --- the controls a soundfont track is built with -------------------------------

TEST_CASE("a new soundfont track lists its instrument's seven controls, each carrying "
          "its controller at the depth that passes it through") {
  Song song;
  CHECK(song.run("controls Keys") == std::string(kStripControls) + kInstrumentControls);

  const auto view = song.session.view();
  const auto& controls = view.tracks.at(0).controls;
  REQUIRE(controls.size() == 17);
  CHECK(controls[3].name == "instrument.sustain");
  CHECK(controls[3].flag);
  CHECK(controls[3].units == "flag");
  REQUIRE(controls[3].modulators.size() == 1);
  const auto& pedal = controls[3].modulators[0];
  CHECK(pedal.number == 1);
  CHECK(pedal.kind == "controller");
  CHECK(pedal.controller == "cc64");
  CHECK(pedal.depth == "instrument.sustain.mod1.depth");
  CHECK(pedal.rate.empty());
  CHECK(pedal.wave.empty());
  CHECK(controls[13].name == "instrument.pitch-bend");
  CHECK(controls[13].units.empty());
  CHECK(controls[14].value == 8192.0);

  CHECK(song.run("view").find(
            "  control name \"instrument.sustain\" units \"flag\" value off"
            " low off high on\n"
            "    modulator number 1 kind controller controller cc64 "
            "depth \"instrument.sustain.mod1.depth\"\n"
            "  control name \"instrument.sustain.mod1.depth\" units \"\" value 1"
            " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
            "  control name \"instrument.mod-wheel\" units \"\" value 0"
            " low 0 high 127\n") !=
        std::string::npos);
  // The instrument's role checks only MIDI in and audio out.
  CHECK(song.run("problems") == "no problems\n");
}

TEST_CASE("each instrument control rests where the controller it carries rests, so a "
          "controller passes through exactly") {
  using nodes::ControllerNode;
  const std::pair<const char*, ControllerNode::Controller> carried[]{
      {"instrument.sustain", ControllerNode::kSustain},
      {"instrument.mod-wheel", ControllerNode::kModWheel},
      {"instrument.volume", ControllerNode::kVolume},
      {"instrument.pan", ControllerNode::kPan},
      {"instrument.expression", ControllerNode::kExpression},
      {"instrument.pitch-bend", ControllerNode::kPitchBend},
      {"instrument.pressure", ControllerNode::kPressure}};
  for (const auto& [name, controller] : carried) {
    CAPTURE(name);
    const auto* kind = daw::controlKindNamed(name);
    REQUIRE(kind);
    CHECK(kind->resting == ControllerNode::restingValue(controller));
    // Every value the controller takes comes back whole from its signal times
    // its span, added to the control's resting value as the sum adds it.
    if (controller == ControllerNode::kSustain) continue;
    const int span = ControllerNode::spanOf(controller);
    for (int value = static_cast<int>(kind->low); value <= kind->high; ++value) {
      const float product = static_cast<float>(
          static_cast<double>(ControllerNode::signalOf(controller, value)) * span);
      if (static_cast<float>(kind->resting) + product != static_cast<float>(value)) {
        CAPTURE(value);
        FAIL_CHECK("not passed through exactly");
        break;
      }
    }
  }
}

// --- what is heard -------------------------------------------------------------

TEST_CASE("a clip's sustain pedal holds its notes as a piano does") {
  // A note of one beat under a pedal pressed after it starts and let go at
  // beat 2 sounds as a note of two beats with no pedal: its note-off runs on
  // the frame the pedal goes off.
  Song song;
  song.run("note add Keys part 1 1 60");
  song.run("note add Keys part 1:2.5 0.25 67");
  const auto dry = song.render();
  song.run("controller add Keys part cc64 1:1.5 127 1:3 0");
  const auto render = [&](std::uint32_t block) { return song.render(block); };
  const auto pedalled = sameAtEveryBlockSize(render);
  CHECK(pedalled != dry);
  song.run("controller remove Keys part cc64 1-2");
  CHECK(song.render() == dry);
  song.run("note resize Keys part 1 +1");
  song.run("note resize Keys part 2 +0.25");
  CHECK(song.render() == pedalled);
}

TEST_CASE("each of the six other controllers is heard as MIDI means it: from a clip "
          "as the same value set by hand") {
  struct Case {
    const char* controller;
    const char* value;
    const char* control;
  };
  for (const auto& each : {Case{"cc1", "100", "mod-wheel"}, Case{"cc7", "50", "volume"},
                           Case{"cc10", "20", "pan"}, Case{"cc11", "90", "expression"},
                           Case{"pitch-bend", "2000", "pitch-bend"},
                           Case{"pressure", "100", "pressure"}}) {
    CAPTURE(each.controller);
    Song song;
    song.run("note add Keys part 1 2 60");
    const auto plain = song.render();
    // On the note's own frame: the controller comes first, as by hand.
    song.run(std::string("controller add Keys part ") + each.controller + " 1 " +
             each.value);
    const auto fromClip =
        sameAtEveryBlockSize([&](std::uint32_t b) { return song.render(b); });
    CHECK(fromClip != plain);
    song.run(std::string("controller remove Keys part ") + each.controller + " 1");
    song.run(std::string("set Keys instrument.") + each.control + ' ' + each.value);
    CHECK(song.render() == fromClip);
  }
}

TEST_CASE("a controller in a clip moves its control as a lane on that control does, its "
          "modulation removed") {
  // The pedal, the volume and the pitch bend, each set inside the note.
  struct Case {
    const char* controller;
    const char* value;
    const char* control;
    const char* hand;
  };
  for (const auto& each : {Case{"cc64", "127", "sustain", "on"},
                           Case{"cc7", "30", "volume", "30"},
                           Case{"pitch-bend", "-5000", "pitch-bend", "-5000"}}) {
    CAPTURE(each.controller);
    Song song;
    song.run("note add Keys part 1 1.5 60");
    song.run("note add Keys part 1:2 0.5 64");
    song.run(std::string("controller add Keys part ") + each.controller + " 1:2.25 " +
             each.value);
    const auto fromClip =
        sameAtEveryBlockSize([&](std::uint32_t b) { return song.render(b); });
    song.run(std::string("controller remove Keys part ") + each.controller + " 1");
    const auto control = std::string("instrument.") + each.control;
    song.run("mod remove Keys " + control + " 1");
    song.run("lane add Keys " + control);
    song.run("point shape Keys " + control + " 1 hold");
    song.run("point add Keys " + control + " 1:2.25 " + each.hand + " hold");
    CHECK(sameAtEveryBlockSize([&](std::uint32_t b) { return song.render(b); }) ==
          fromClip);
  }
}

TEST_CASE("a passage reached by a seek hears the pedal and controllers set before it, as "
          "when played through") {
  // Before beat 2: the pedal on, the volume at 50 and the pitch bent up. A
  // note at beat 2.25 under the pedal, which goes off at beat 3.5; then the
  // volume and the bend are set back. Play starts after all that, at beat
  // 3.75, and is sent back to beat 2.
  for (const std::uint32_t block : {500u, 97u, 61u}) {
    CAPTURE(block);
    Song song(block);
    song.run("note add Keys part 1:3.25 0.25 60");
    song.run("controller add Keys part cc64 1:1.5 127 1:4.5 0");
    song.run("controller add Keys part cc7 1:1.25 50 1:4.75 110");
    song.run("controller add Keys part pitch-bend 1:1.75 3000 1:4.75 0");
    const auto bounce = song.render();
    REQUIRE(bounce.size() >= 2 * 4 * kBeat);
    song.run("seek 1:4.75");
    song.run("play");
    song.steps(20);
    const auto seekFrame = song.heard->size() / 2;
    song.run("seek 1:3");
    song.playTo(seekFrame + 2 * kBeat);
    song.run("stop");
    const auto& heard = *song.heard;
    // Silent before the seek; from it on, the bounce from beat 2 to beat 3.75.
    CHECK(silent(frames(heard, 0, seekFrame)));
    constexpr auto kPassage = 7 * kBeat / 4;
    CHECK(frames(heard, seekFrame, kPassage) == frames(bounce, 2 * kBeat, kPassage));
    CHECK_FALSE(silent(frames(heard, seekFrame, kBeat)));
  }
}

TEST_CASE("every pass of a loop hears the pedal and controllers set before its start, "
          "as when played through") {
  // The loop runs from beat 2 to beat 4; the pedal, the volume and the bend
  // are set before it and changed inside it after its note has ended.
  for (const std::uint32_t block : {500u, 97u, 61u}) {
    CAPTURE(block);
    Song song(block);
    song.run("note add Keys part 1:3.25 0.5 60");
    song.run("controller add Keys part cc64 1:1.5 127 1:4.5 0");
    song.run("controller add Keys part cc7 1:1.25 50 1:4.75 120");
    song.run("controller add Keys part pitch-bend 1:1.75 3000 1:4.75 -2000");
    song.run("loop 1:3 2 on");
    song.run("play");
    song.playTo(4 * kBeat + 3 * 2 * kBeat);
    song.run("stop");
    // The first time through beats 2 to 4, and each pass after it.
    const auto through = frames(*song.heard, 2 * kBeat, 2 * kBeat);
    for (std::size_t pass = 0; pass < 3; ++pass) {
      CAPTURE(pass);
      CHECK(frames(*song.heard, (4 + 2 * pass) * kBeat, 2 * kBeat) == through);
    }
    CHECK_FALSE(silent(frames(*song.heard, 2 * kBeat, kBeat)));
  }
}

// --- a controller onto another control -------------------------------------------

TEST_CASE("mod add maps a clip's controller onto any control at depth 0, and its depth "
          "moves the control as a hand would") {
  Song song;
  song.run("note add Keys part 1 2 60");
  song.run("controller add Keys part cc1 1 127");
  const auto before = song.render();
  CHECK(song.run("mod add Keys pan controller cc1") ==
        "added controller cc1 as pan.mod1 to Keys\n");
  CHECK(song.render() == before);
  CHECK(song.run("controls Keys").starts_with(
      "volume: 0 dB, lane none, modulators none\n"
      "pan: 0, lane none, modulators mod1 controller cc1\n"
      "pan.mod1.depth: 0, lane none, modulators none\n"
      "mute: off, lane none, modulators none\n"));
  song.run("set Keys pan.mod1.depth 0.5");
  const auto render = [&](std::uint32_t block) { return song.render(block); };
  const auto swayed = sameAtEveryBlockSize(render);
  CHECK(swayed != before);
  // The wheel at its top is a signal of 1: the pan at 0.5, as a hand sets it.
  song.run("mod remove Keys pan 1");
  song.run("set Keys pan 0.5");
  CHECK(song.render() == swayed);

  // A controller the track's controller node does not follow yet, onto the
  // track's mute, and another modulator's depth.
  CHECK(song.run("mod add Keys mute controller cc20") ==
        "added controller cc20 as mute.mod1 to Keys\n");
  CHECK(song.run("mod add Keys instrument.pan.mod1.depth controller pitch-bend") ==
        "added controller pitch-bend as instrument.pan.mod1.depth.mod1 to Keys\n");
  song.run("set Keys mute.mod1.depth 1");
  song.run("controller add Keys part cc20 1:2 100");
  CHECK(song.render() != swayed);
}

TEST_CASE("a controller modulation removed leaves its control at the hand-set value, and "
          "the controller node goes with the last") {
  Song song;
  song.run("note add Keys part 1 2 60");
  song.run("controller add Keys part cc7 1 20");
  song.run("set Keys instrument.volume 80");
  const auto render = [&](std::uint32_t block) { return song.render(block); };
  const auto heardBoth = sameAtEveryBlockSize(render);
  CHECK(song.run("mod remove Keys instrument.volume 1") ==
        "removed instrument.volume.mod1 from Keys\n");
  CHECK(song.run("controls Keys").find(
            "instrument.volume: 80, lane none, modulators none\n"
            "instrument.pan: 64, ") != std::string::npos);
  const auto byHand = sameAtEveryBlockSize(render);
  CHECK(byHand != heardBoth);
  song.run("controller remove Keys part cc7 1");
  CHECK(sameAtEveryBlockSize(render) == byHand);
  // The controller node no longer follows the volume's controller.
  CHECK(daw::projectSnapshot(song.project()).find(
            "SETTINGS \"cc64 cc1 cc10 cc11 pitch-bend pressure\"") != std::string::npos);
  for (const auto* control : {"sustain", "mod-wheel", "pan", "expression", "pitch-bend",
                              "pressure"})
    song.run(std::string("mod remove Keys instrument.") + control + " 1");
  CHECK(daw::projectSnapshot(song.project()).find("modular.controller/1") ==
        std::string::npos);
  // And comes back with the next.
  song.run("mod add Keys instrument.volume controller cc7");
  CHECK(daw::projectSnapshot(song.project()).find("SETTINGS \"cc7\"") !=
        std::string::npos);
}

// --- refusals, undo, redo, saving ---------------------------------------------------

TEST_CASE("an envelope follower is refused on the instrument's controls and on the "
          "depths and rates of their modulators, saying why and changing nothing") {
  Song song;
  song.run("mod add Keys instrument.pan lfo");
  const auto before = daw::projectSnapshot(song.project());
  for (const auto* control :
       {"instrument.sustain", "instrument.sustain.mod1.depth", "instrument.pitch-bend",
        "instrument.pan.mod2.depth", "instrument.pan.mod2.rate"}) {
    CAPTURE(control);
    CHECK(song.refused(std::string("mod add Keys ") + control + " follower") ==
          std::string("error: mod: a follower hears Keys's instrument, which ") +
              control + " feeds\n");
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // An LFO there is no follower.
  CHECK(song.run("mod add Keys instrument.sustain.mod1.depth lfo") ==
        "added lfo instrument.sustain.mod1.depth.mod1 to Keys\n");

  // With every annotation stripped, the instrument is found by its wires, and
  // the follower is refused alike.
  auto& bare = song.project();
  const auto keys = song.keys();
  stripAnnotations(bare, bare.graph(), {});
  const auto stripped = daw::projectSnapshot(bare);
  for (const auto* control : {"instrument.sustain", "instrument.sustain.mod1.depth"}) {
    CAPTURE(control);
    const auto found = daw::controlNamed(bare, keys, control);
    REQUIRE(found);
    CHECK(daw::leadsIntoInstrument(bare, keys, *found));
    bare.beginBatch("follower");
    CHECK_THROWS_AS(daw::addModulator(bare, keys, *found, daw::ModulatorKind::Follower),
                    std::invalid_argument);
    bare.rollbackBatch();
    CHECK(daw::projectSnapshot(bare) == stripped);
  }
}

TEST_CASE("the controller commands and set on the instrument's controls refuse what they "
          "cannot do and change nothing") {
  Song song;
  const auto before = daw::projectSnapshot(song.project());
  const std::vector<std::pair<std::string, std::string>> refused{
      {"mod add Keys pan controller",
       "error: usage: mod add <track> <control> lfo|follower|controller <controller>\n"},
      {"mod add Keys pan controller cc1 now",
       "error: usage: mod add <track> <control> lfo|follower|controller <controller>\n"},
      {"mod add Keys pan lfo cc1",
       "error: usage: mod add <track> <control> lfo|follower|controller <controller>\n"},
      {"mod add Keys pan controller cc128",
       "error: mod: a controller is cc0 to cc127, pitch-bend or pressure: cc128\n"},
      {"mod add Keys pan controller cc01",
       "error: mod: a controller is cc0 to cc127, pitch-bend or pressure: cc01\n"},
      {"mod add Keys solo controller cc1",
       "error: control: Keys has no control named solo\n"},
      {"mod wave Keys instrument.sustain 1 square",
       "error: mod: Keys instrument.sustain.mod1 is a controller, which has no wave\n"},
      {"mod attack Keys instrument.sustain 1 5",
       "error: mod: Keys instrument.sustain.mod1 is a controller, which has no attack\n"},
      {"mod release Keys instrument.pan 1 5",
       "error: mod: Keys instrument.pan.mod1 is a controller, which has no release\n"},
      {"mod remove Keys instrument.sustain 2",
       "error: mod: Keys instrument.sustain has no modulator 2\n"},
      {"set Keys instrument.sustain 1",
       "error: instrument.sustain: must be on or off: 1\n"},
      {"set Keys instrument.mod-wheel 128",
       "error: instrument.mod-wheel: must be from 0 to 127: 128\n"},
      {"set Keys instrument.volume -1",
       "error: instrument.volume: must be from 0 to 127: -1\n"},
      {"set Keys instrument.pitch-bend -8193",
       "error: instrument.pitch-bend: must be from -8192 to 8191: -8193\n"},
      {"set Keys instrument.pitch-bend 8192",
       "error: instrument.pitch-bend: must be from -8192 to 8191: 8192\n"},
      {"set Keys instrument.sustain.mod1.depth x",
       "error: instrument.sustain.mod1.depth: must be a number a float holds: x\n"},
  };
  for (const auto& [command, reply] : refused) {
    CAPTURE(command);
    CHECK(song.refused(command) == reply);
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // The ends of each range are taken.
  CHECK(song.run("set Keys instrument.pitch-bend -8192") ==
        "Keys instrument.pitch-bend -8192\n");
  CHECK(song.run("set Keys instrument.expression 0") == "Keys instrument.expression 0\n");
  CHECK(song.run("set Keys instrument.sustain on") == "Keys instrument.sustain on\n");
}

TEST_CASE("undo and redo take back and make again a track's controllers, a controller "
          "modulation added and one removed") {
  Song song;
  song.run("note add Keys part 1 2 60");
  song.run("controller add Keys part cc1 1 90");
  const auto start = daw::projectSnapshot(song.project());
  const auto sound = song.render();
  song.run("mod add Keys pan controller cc1");
  song.run("set Keys pan.mod1.depth -0.75");
  const auto mapped = daw::projectSnapshot(song.project());
  const auto mappedSound = song.render();
  song.run("mod remove Keys instrument.mod-wheel 1");
  const auto removed = daw::projectSnapshot(song.project());
  CHECK(song.run("undo") == "undid mod remove Keys instrument.mod-wheel 1\n");
  CHECK(daw::projectSnapshot(song.project()) == mapped);
  CHECK(song.render() == mappedSound);
  CHECK(song.run("undo") == "undid set Keys pan.mod1.depth -0.75\n");
  CHECK(song.run("undo") == "undid mod add Keys pan controller cc1\n");
  CHECK(daw::projectSnapshot(song.project()) == start);
  CHECK(song.render() == sound);
  song.run("redo");
  song.run("redo");
  CHECK(daw::projectSnapshot(song.project()) == mapped);
  song.run("redo");
  CHECK(daw::projectSnapshot(song.project()) == removed);

  // The track itself, with its controller node and modulations, is one step.
  Session session;
  Folder folder;
  const auto font = folder.write("tone.sf2", toneFont());
  const auto empty = daw::projectSnapshot(session.workspace());
  runOk(session, "track add Bass " + font);
  const auto added = daw::projectSnapshot(session.workspace());
  CHECK(runOk(session, "undo") == "undid track add Bass " + font + '\n');
  CHECK(daw::projectSnapshot(session.workspace()) == empty);
  runOk(session, "redo");
  CHECK(daw::projectSnapshot(session.workspace()) == added);
}

TEST_CASE("a track's controller modulations survive save and reopen, and bounce the same "
          "bytes") {
  Song song;
  for (const auto& command : std::vector<std::string>{
           "note add Keys part 1 1 60", "note add Keys part 1:2.5 1 64",
           "controller add Keys part cc64 1:1.5 127 1:4 0",
           "controller add Keys part cc1 1 40 1:3 110",
           "controller add Keys part cc10 1:2 10", "mod add Keys pan controller cc1",
           "set Keys pan.mod1.depth 0.5", "mod remove Keys instrument.expression 1",
           "set Keys instrument.expression 100",
           "mod add Keys instrument.volume.mod1.depth lfo"})
    song.run(command);
  const auto view = song.run("view");
  const auto controls = song.run("controls Keys");
  const auto sound = song.render(97);
  song.run("save " + song.folder.quoted("pedalled.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("pedalled.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(runOk(reopened, "controls Keys") == controls);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == sound);
  CHECK(daw::renderSong(reopened.workspace(), 17).interleaved == sound);
  CHECK(daw::projectSnapshot(reopened.workspace()) ==
        daw::projectSnapshot(song.project()));
}

TEST_CASE("a controller modulation added while playing builds one Engine, and the song "
          "plays on") {
  Song song;
  song.run("note add Keys part 1 4 60");
  song.run("controller add Keys part cc1 1 127");
  song.run("play");
  song.steps(10);
  const auto built = song.session.enginesBuilt();
  song.run("mod add Keys pan controller cc1");
  song.steps(2);
  CHECK(song.session.enginesBuilt() == built + 1);
  song.run("set Keys pan.mod1.depth 1");
  song.steps(2);
  CHECK(song.session.enginesBuilt() == built + 1);
  song.run("stop");
}

TEST_CASE("help lists the controller form of mod add") {
  Session session;
  const auto help = session.run("help");
  const auto line = help.find("\nmod add <track> <control> lfo|follower|controller "
                              "<controller>  ");
  REQUIRE(line != std::string::npos);
  const auto text = help.substr(line + 1, help.find('\n', line + 1) - line);
  CHECK(text.ends_with("  adds an LFO, an envelope follower or a clip's controller to "
                       "the control, at depth 0\n"));
}

// --- the project saved before automation -------------------------------------

TEST_CASE("the older project's soundfont track ignores its clip's controllers until "
          "track sound, then hears them") {
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  Session session;
  runOk(session, "open " + folder.quoted("project.modular"));
  const auto opened = daw::projectSnapshot(session.workspace());
  const auto bytes = fixture("before-automation/bounce.wav");
  const auto bounce = [&](const std::string& name) {
    runOk(session, "bounce " + folder.quoted(name));
    return folder.read(name);
  };
  CHECK(bounce("opened.wav") == bytes);
  // Its instrument has no control inputs: the track lists none of the seven,
  // and no controller of its clip changes what it plays.
  CHECK(runOk(session, "controls Piano") ==
        "volume: -4.5 dB, lane none, modulators none\n"
        "pan: -0.25, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n");
  CHECK(session.run("set Piano instrument.sustain on") ==
        "error: control: Piano has no control named instrument.sustain\n");
  for (const auto& command : std::vector<std::string>{
           "controller add Piano phrase cc7 1 0",
           "controller add Piano phrase pitch-bend 1 8191",
           "controller move Piano phrase cc1 1-3 1:2",
           "controller remove Piano phrase cc64 1-2"}) {
    CAPTURE(command);
    runOk(session, command);
    CHECK(bounce("ignored.wav") == bytes);
  }
  for (std::size_t i = 0; i < 4; ++i) runOk(session, "undo");
  CHECK(daw::projectSnapshot(session.workspace()) == opened);

  // track sound gives it the seven controls, each carrying its controller: the
  // pedal and the mod wheel in its clip are heard.
  CHECK(runOk(session, "track sound Piano " + folder.quoted("tone.sf2")) ==
        "Piano plays soundfont tone.sf2, preset 0:0\n");
  CHECK(runOk(session, "controls Piano") ==
        "volume: -4.5 dB, lane none, modulators none\n"
        "pan: -0.25, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(runOk(session, "controls Pad").find("instrument.") == std::string::npos);
  const auto heard = bounce("heard.wav");
  CHECK(heard != bytes);
  // Without its controllers, its clip plays what the older track played.
  runOk(session, "controller remove Piano phrase cc64 1-2");
  runOk(session, "controller remove Piano phrase cc1 1-3");
  CHECK(bounce("bare.wav") == bytes);
  runOk(session, "undo");
  runOk(session, "undo");
  CHECK(bounce("again.wav") == heard);
  CHECK(runOk(session, "problems") == "no problems\n");
  // Undone, it is the older track again.
  runOk(session, "undo");
  CHECK(daw::projectSnapshot(session.workspace()) == opened);
  CHECK(bounce("undone.wav") == bytes);

  // A second track sound keeps the controls and what was done to them.
  runOk(session, "track sound Piano " + folder.quoted("tone.sf2"));
  runOk(session, "mod remove Piano instrument.mod-wheel 1");
  runOk(session, "set Piano instrument.pan 30");
  const auto shaped = runOk(session, "controls Piano");
  runOk(session, "track sound Piano " + folder.quoted("tone.sf2"));
  CHECK(runOk(session, "controls Piano") == shaped);
}
