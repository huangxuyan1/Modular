#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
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
#include "Mixer.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/ValueNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// A track's controls (Controls.h) and the commands on them, `controls` and
// `set`, driven by command text as the prompt drives it, and a control's chain
// built through the library call the lane, modulator and controller commands
// will make; then the project saved before automation (tests/fixtures). Every
// soundfont and MIDI file is built here or by the test helpers; every name is
// made up.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-controls-" + std::to_string(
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

// A looping sine under a short release, on two presets: 0:0 and 0:33. The
// same font the session tests and the fixtures were made with.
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

std::string runOk(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
  return reply;
}

// Two tracks on the tone font, both playing, so a change to either is heard.
struct Song {
  Folder folder;
  Session session;
  std::string font = folder.write("tone.sf2", toneFont());
  Song() {
    run("tempo 150");
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("low.mid", notes(6, 48)));
    run("clip import Keys " + folder.write("high.mid", notes(5, 72)) + " 1:2");
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  Workspace& project() { return session.workspace(); }
  NodeId track(std::size_t index) { return session.view().tracks.at(index).id; }
  // The song rendered whole at a block size, both channels interleaved.
  std::vector<float> render(std::uint32_t block = daw::kBounceBlockFrames) {
    return daw::renderSong(project(), block).interleaved;
  }
};

// Builds the chain of every control of every track, as one batch.
// A chain on every control the track lists, a modulator's depth included, as
// it lists them.
void chainEverything(Workspace& project, const std::vector<NodeId>& tracks) {
  project.beginBatch("chain");
  for (const auto track : tracks)
    for (const auto& listed : daw::controlsOf(project, track))
      daw::buildChain(project, track, *daw::controlNamed(project, track, listed.name));
  project.commitBatch();
}

std::vector<NodeId> trackIds(Session& session) {
  std::vector<NodeId> ids;
  for (const auto& track : session.view().tracks) ids.push_back(track.id);
  return ids;
}

const std::array<std::uint32_t, 4> kBlocks{17, 64, 97, 512};

// A new soundfont track's strip, then its instrument's controls, each with the
// controller it carries (test_daw_instrument_controls.cpp).
constexpr char kStripResting[] =
    "volume: 0 dB, lane none, modulators none\n"
    "pan: 0, lane none, modulators none\n"
    "mute: off, lane none, modulators none\n";
constexpr char kInstrumentResting[] =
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
const std::string kResting = std::string(kStripResting) + kInstrumentResting;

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

} // namespace

// --- controls and set ----------------------------------------------------------

TEST_CASE("controls lists a new track's volume, pan and mute at their resting values, "
          "then its instrument's") {
  Song song;
  CHECK(song.run("controls Bass") == kResting);
  CHECK(song.run("controls 2") == kResting);
  CHECK(song.session.run("controls") == "error: usage: controls <track>\n");
  CHECK(song.session.run("controls Bass Keys") == "error: usage: controls <track>\n");
  CHECK(song.session.run("controls Drums") == "error: track: no track named Drums\n");

  const auto data = song.session.view();
  const auto& view = data.tracks.at(0).controls;
  REQUIRE(view.size() == 17);
  CHECK(view[0].name == "volume");
  CHECK(view[0].units == "dB");
  CHECK_FALSE(view[0].flag);
  CHECK(view[0].value == 0.0);
  CHECK(view[1].name == "pan");
  CHECK(view[1].units.empty());
  CHECK(view[2].name == "mute");
  CHECK(view[2].units == "flag");
  CHECK(view[2].flag);
  CHECK(view[2].value == 0.0);
}

TEST_CASE("view prints each track's controls as new records after its own") {
  Song song;
  song.run("set Keys volume -inf");
  song.run("set Keys pan -0.25");
  song.run("set Keys mute on");
  const auto text = song.run("view");
  CHECK(text.find("volume -inf pan -0.25 mute on solo off\n"
                  "  control name \"volume\" units \"dB\" value -inf low -inf high 6\n"
                  "  control name \"pan\" units \"\" value -0.25 low -1 high 1\n"
                  "  control name \"mute\" units \"flag\" value on low off high on\n"
                  "  control name \"instrument.sustain\" units \"flag\" value off"
                  " low off high on\n") != std::string::npos);
  CHECK(text.find("  control name \"instrument.pressure.mod1.depth\" units \"\" "
                  "value 127 low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
                  "  clip ") != std::string::npos);
  CHECK(text.find("volume 0 pan 0 mute off solo off\n"
                  "  control name \"volume\" units \"dB\" value 0 low -inf high 6\n"
                  "  control name \"pan\" units \"\" value 0 low -1 high 1\n"
                  "  control name \"mute\" units \"flag\" value off low off high on\n") !=
        std::string::npos);
}

TEST_CASE("set moves each control as the mixer command does, sample for sample") {
  const std::vector<std::pair<std::string, std::string>> pairs{
      {"set Keys volume -6", "track volume Keys -6"},
      {"set Keys volume -4.37", "track volume Keys -4.37"},
      {"set Keys volume 6", "track volume Keys 6"},
      {"set Keys volume -inf", "track volume Keys -inf"},
      {"set Bass pan -0.5", "track pan Bass -0.5"},
      {"set Bass pan 1", "track pan Bass 1"},
      {"set Bass mute on", "track mute Bass on"},
      {"set Bass mute off", "track mute Bass off"},
  };
  Song bySet, byMixer;
  for (const auto& [set, mixer] : pairs) {
    CAPTURE(set);
    CHECK(bySet.run(set) == byMixer.run(mixer));
    CHECK(bySet.run("controls Keys") == byMixer.run("controls Keys"));
    CHECK(bySet.run("controls Bass") == byMixer.run("controls Bass"));
    CHECK(bySet.run("mixer") == byMixer.run("mixer"));
    CHECK(bySet.run("view") == byMixer.run("view"));
    CHECK(bySet.render(97) == byMixer.render(97));
  }
  CHECK(bySet.run("set Keys volume -6") == "Keys volume -6 dB\n");
  CHECK(bySet.run("set Keys pan 0.125") == "Keys pan 0.125\n");
  CHECK(bySet.run("set Keys mute on") == "Keys mute on\n");
  CHECK(bySet.run("controls Keys") ==
        "volume: -6 dB, lane none, modulators none\n"
        "pan: 0.125, lane none, modulators none\n"
        "mute: on, lane none, modulators none\n" +
            std::string(kInstrumentResting));
  CHECK(bySet.run("mixer").find(" Keys: volume -6 dB, pan 0.125, mute on, solo off\n") !=
        std::string::npos);
}

TEST_CASE("set refuses what it cannot do and changes nothing") {
  Song song;
  song.run("track pan Keys 0.5");
  const auto before = daw::projectSnapshot(song.project());
  const std::vector<std::pair<std::string, std::string>> refused{
      {"set", "error: usage: set <track> <control> <value>\n"},
      {"set Keys volume", "error: usage: set <track> <control> <value>\n"},
      {"set Keys volume -6 now", "error: usage: set <track> <control> <value>\n"},
      {"set Drums volume -6", "error: track: no track named Drums\n"},
      {"set Keys solo on", "error: control: Keys has no control named solo\n"},
      {"set Keys loudness 3", "error: control: Keys has no control named loudness\n"},
      {"set Keys volume 7",
       "error: volume: must be decibels up to 6, or -inf: 7\n"},
      {"set Keys volume inf", "error: volume: must be decibels up to 6, or -inf: inf\n"},
      {"set Keys volume nan", "error: volume: must be decibels up to 6, or -inf: nan\n"},
      {"set Keys volume +1", "error: volume: must be decibels up to 6, or -inf: +1\n"},
      {"set Keys pan 1.5", "error: pan: must be from -1 to 1: 1.5\n"},
      {"set Keys pan -2", "error: pan: must be from -1 to 1: -2\n"},
      {"set Keys pan -inf", "error: pan: must be from -1 to 1: -inf\n"},
      {"set Keys mute 1", "error: mute: must be on or off: 1\n"},
      {"set Keys mute yes", "error: mute: must be on or off: yes\n"},
  };
  for (const auto& [command, reply] : refused) {
    CAPTURE(command);
    CHECK(song.session.run(command) == reply);
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // A value it already has changes nothing and is no step of undo.
  song.run("set Keys pan 0.5");
  CHECK(song.run("undo") == "undid track pan Keys 0.5\n");
}

TEST_CASE("undo and redo take a set back and make it again, and a gesture of set lines "
          "is one step") {
  Song song;
  const auto view = song.run("view");
  const auto sound = song.render();
  song.run("set Bass volume -9");
  const auto set = song.run("view");
  CHECK(set != view);
  CHECK(song.run("undo") == "undid set Bass volume -9\n");
  CHECK(song.run("view") == view);
  CHECK(song.render() == sound);
  CHECK(song.run("redo") == "redid set Bass volume -9\n");
  CHECK(song.run("view") == set);

  CHECK(song.run("gesture knob-1 set Keys pan -0.1") == "Keys pan -0.1\n");
  song.run("gesture knob-1 set Keys pan -0.2");
  song.run("gesture knob-1 set Keys pan -0.3");
  CHECK(song.session.view().tracks[1].pan == doctest::Approx(-0.3).epsilon(1e-6));
  CHECK(song.run("undo") == "undid set Keys pan -0.3\n");
  CHECK(song.run("view") == set);
  CHECK(song.run("undo") == "undid set Bass volume -9\n");
}

TEST_CASE("a track made before strips lists its strip's controls at the defaults, and "
          "set gives every track a strip in its step") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  const auto old =
      folder.write("old.mg", fixture("daw-project-before-transport.modular"));
  Session session;
  runOk(session, "open " + old);
  const auto bass = session.view().tracks.at(0).id;
  CHECK_FALSE(daw::stripOf(session.workspace(), bass));
  CHECK(runOk(session, "controls Bass") == kStripResting);
  CHECK(daw::controlsOf(session.workspace(), bass)[0].shape ==
        daw::Control::Shape::Absent);
  const auto opened = daw::projectSnapshot(session.workspace());
  const auto sound = daw::renderSong(session.workspace()).interleaved;

  CHECK(runOk(session, "set Bass volume -3").rfind("Bass volume -3 dB\n", 0) == 0);
  for (const auto& track : session.view().tracks) {
    CAPTURE(track.name);
    CHECK(daw::stripOf(session.workspace(), track.id));
  }
  CHECK(runOk(session, "controls Bass") ==
        "volume: -3 dB, lane none, modulators none\n"
        "pan: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n");
  CHECK(runOk(session, "controls Keys") == kStripResting);
  CHECK(runOk(session, "undo") == "undid set Bass volume -3\n");
  CHECK(daw::projectSnapshot(session.workspace()) == opened);
  CHECK(daw::renderSong(session.workspace()).interleaved == sound);
}

TEST_CASE("set on a track that cannot take a strip is refused and changes nothing") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  const auto old =
      folder.write("old.mg", fixture("daw-project-before-transport.modular"));
  Session session;
  runOk(session, "open " + old);
  // Bass, made before strips, loses the wire into its audio output, so a strip
  // would have nothing to follow.
  auto& project = session.workspace();
  const auto bass = session.view().tracks.at(0).id;
  const auto& inner = static_cast<const Supernode&>(project.graph().node(bass)).inner();
  for (const auto id : inner.nodeIds())
    if (const auto* boundary = dynamic_cast<const BoundaryNode*>(&inner.node(id));
        boundary && boundary->direction() == BoundaryDirection::Output)
      project.disconnect({bass}, id, boundary->port());
  const auto before = daw::projectSnapshot(project);
  CHECK(session.run("set Bass volume -3") == "error: track: it has no mixer strip\n");
  CHECK(daw::projectSnapshot(project) == before);
  CHECK(runOk(session, "controls Bass") == kStripResting);
  // The other track still takes one.
  CHECK(runOk(session, "set Keys pan 0.5").rfind("Keys pan 0.5\n", 0) == 0);
}

TEST_CASE("a control wired in a way the DAW cannot read is unknown, and set and the "
          "mixer command refuse it, changing nothing") {
  Song song;
  auto& project = song.project();
  const auto keys = song.track(1);
  // Another tool cuts the wire into Keys's volume input.
  const auto place = daw::stripOf(project, keys);
  REQUIRE(place);
  const auto& inner = static_cast<const Supernode&>(project.graph().node(keys)).inner();
  project.disconnect({keys}, place->volume,
                     static_cast<const GainNode&>(inner.node(place->volume)).gain());
  CHECK(song.run("controls Keys") ==
        "volume: unknown\n"
        "pan: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentResting));
  CHECK(song.run("view").find("  control name \"volume\" units \"dB\" value none"
                              " low -inf high 6\n") !=
        std::string::npos);
  // The mixer view, whose layout has no word for it, shows its resting value.
  CHECK(song.run("mixer").find(" Keys: volume 0 dB, pan 0, mute off, solo off\n") !=
        std::string::npos);
  const auto before = daw::projectSnapshot(project);
  const std::string refusal =
      "error: control: Keys volume is wired in a way the DAW cannot read\n";
  CHECK(song.session.run("set Keys volume -6") == refusal);
  CHECK(song.session.run("track volume Keys -6") == refusal);
  project.beginBatch("chain");
  CHECK_THROWS_WITH_AS(daw::buildChain(project, keys, *daw::controlKindNamed("volume")),
                       "control: Keys volume is wired in a way the DAW cannot read",
                       std::invalid_argument);
  project.rollbackBatch();
  CHECK(daw::projectSnapshot(project) == before);
  // Its other controls still move.
  CHECK(song.run("set Keys pan 0.5") == "Keys pan 0.5\n");
  CHECK(song.run("controls Bass") == kResting);
}

TEST_CASE("help lists controls and set") {
  Session session;
  const auto help = session.run("help");
  CHECK(help.find("\ncontrols <track>  ") != std::string::npos);
  CHECK(help.find("\nset <track> <control> <value>  ") != std::string::npos);
}

TEST_CASE("set while playing is a value change: it builds no Engine, with a chain or "
          "without") {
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
  runOk(session, "track add Bass " + folder.write("tone.sf2", toneFont()));
  runOk(session, "clip import Bass " + folder.write("low.mid", notes(8)));
  runOk(session, "play");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  const auto built = session.enginesBuilt();
  runOk(session, "set Bass volume -6");
  runOk(session, "set Bass pan 0.25");
  runOk(session, "set Bass mute on");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  CHECK(session.enginesBuilt() == built);
  runOk(session, "stop");

  chainEverything(session.workspace(), trackIds(session));
  runOk(session, "play");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  const auto chained = session.enginesBuilt();
  runOk(session, "set Bass volume -12");
  runOk(session, "track pan Bass -0.25");
  runOk(session, "set Bass mute off");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  CHECK(session.enginesBuilt() == chained);
  runOk(session, "stop");
}

// --- the chain -------------------------------------------------------------------

TEST_CASE("a chain built on every control leaves the bounce identical at every block "
          "size, survives save and reopen, is found with every annotation stripped, and "
          "undo takes it back") {
  Song song;
  song.run("set Bass volume -4.5");
  song.run("set Bass pan -0.25");
  song.run("set Keys volume -12");
  song.run("set Keys pan 0.75");
  auto& project = song.project();
  const auto tracks = trackIds(song.session);
  const auto snapshot = daw::projectSnapshot(project);
  const auto controls = song.run("controls Bass") + song.run("controls Keys");
  const auto mixer = song.run("mixer");
  const auto view = song.run("view");
  std::vector<std::vector<float>> sounds;
  for (const auto block : kBlocks) sounds.push_back(song.render(block));
  REQUIRE(sounds[0].size() > 0);

  chainEverything(project, tracks);
  for (const auto track : tracks)
    for (const auto& control : daw::controlsOf(project, track)) {
      CAPTURE(control.kind->name);
      CHECK(control.shape == daw::Control::Shape::Chained);
    }
  // The volume's value source now holds decibels.
  const auto volume =
      daw::controlOf(project, tracks[0], *daw::controlKindNamed("volume"));
  const auto& bassInner =
      static_cast<const Supernode&>(project.graph().node(tracks[0])).inner();
  CHECK(static_cast<const ConstFloatNode&>(bassInner.node(volume.source)).constant() ==
        -4.5f);
  CHECK(static_cast<const SelectNode&>(bassInner.node(volume.select)).pick() ==
        SelectNode::Pick::First);
  CHECK(static_cast<const SumNode&>(bassInner.node(volume.sum)).inputCount() == 1);
  CHECK(volume.unit != kNoNode);
  // Built again, it changes nothing.
  const auto chained = daw::projectSnapshot(project);
  chainEverything(project, tracks);
  CHECK(daw::projectSnapshot(project) == chained);
  CHECK(chained != snapshot);

  CHECK(song.run("controls Bass") + song.run("controls Keys") == controls);
  CHECK(song.run("mixer") == mixer);
  CHECK(song.run("view") == view);
  for (std::size_t i = 0; i < kBlocks.size(); ++i) {
    CAPTURE(kBlocks[i]);
    CHECK(song.render(kBlocks[i]) == sounds[i]);
  }

  // Saved and opened again.
  song.run("save " + song.folder.quoted("chained.modular"));
  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("chained.modular"));
  CHECK(runOk(reopened, "controls Bass") + runOk(reopened, "controls Keys") == controls);
  CHECK(runOk(reopened, "view") == view);
  for (const auto track : tracks)
    for (const auto& control : daw::controlsOf(reopened.workspace(), track))
      CHECK(control.shape == daw::Control::Shape::Chained);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == sounds[2]);

  // With every annotation stripped, the chains are found by their nodes and
  // wires alone, and play the same.
  auto& bare = reopened.workspace();
  stripAnnotations(bare, bare.graph(), {});
  for (const auto track : tracks) {
    const auto found = daw::controlsOf(bare, track);
    const auto shown = daw::controlsOf(project, track);
    REQUIRE(found.size() == shown.size());
    for (std::size_t i = 0; i < found.size(); ++i) {
      CAPTURE(found[i].kind->name);
      CHECK(found[i].shape == daw::Control::Shape::Chained);
      CHECK(found[i].value == shown[i].value);
    }
  }
  CHECK(daw::renderSong(bare, 64).interleaved == sounds[1]);

  // Undo takes the chains back whole.
  CHECK(song.run("undo") == "undid chain\n");
  CHECK(daw::projectSnapshot(project) == snapshot);
  CHECK(song.render(512) == sounds[3]);
}

TEST_CASE("set and the mixer commands move a chained control as they move an unchained "
          "one, and put its switch back on the hand-set value") {
  Song plain, chained;
  chainEverything(chained.project(), trackIds(chained.session));
  for (const auto& command : std::vector<std::string>{
           "set Bass volume -7.25", "track pan Bass 0.75", "set Keys pan -1",
           "track volume Keys -3", "track mute Bass on", "set Bass mute off",
           "set Keys volume -0.1", "track volume Bass -inf", "set Bass volume 6",
           "set Keys volume -0.001", "track volume Bass 0.003",
           "gesture fader-1 set Keys volume -20", "track solo Keys"}) {
    CAPTURE(command);
    CHECK(chained.run(command) == plain.run(command));
    CHECK(chained.run("controls Bass") + chained.run("controls Keys") ==
          plain.run("controls Bass") + plain.run("controls Keys"));
    CHECK(chained.run("mixer") == plain.run("mixer"));
    CHECK(chained.run("view") == plain.run("view"));
    CHECK(chained.render(97) == plain.render(97));
  }

  // A switch on the second input, as a lane will leave it, goes back to the
  // hand-set value when the control is moved, in the same step.
  auto& project = chained.project();
  const auto keys = chained.track(1);
  const auto& kind = *daw::controlKindNamed("volume");
  const auto select = daw::controlOf(project, keys, kind).select;
  const auto pick = [&](SelectNode::Pick to) {
    return [to](Graph& graph, NodeId node) {
      static_cast<SelectNode&>(graph.node(node)).setPick(to);
    };
  };
  project.beginBatch("lane");
  project.changeSetting({keys}, select, pick(SelectNode::Pick::Second),
                        pick(SelectNode::Pick::First));
  project.commitBatch();
  const auto& inner = static_cast<const Supernode&>(project.graph().node(keys)).inner();
  const auto picked = [&] {
    return static_cast<const SelectNode&>(inner.node(select)).pick();
  };
  CHECK(chained.render(97) != plain.render(97));
  CHECK(chained.run("set Keys volume -20") == "Keys volume -20 dB\n");
  CHECK(picked() == SelectNode::Pick::First);
  CHECK(chained.render(97) == plain.render(97));
  CHECK(chained.run("undo") == "undid set Keys volume -20\n");
  CHECK(picked() == SelectNode::Pick::Second);
  CHECK(chained.run("track volume Keys -20") == "Keys volume -20 dB\n");
  CHECK(picked() == SelectNode::Pick::First);

  // A gesture of set lines on it is one step: its first line puts the switch
  // back, and one undo takes the switch and the value back together.
  project.beginBatch("lane again");
  project.changeSetting({keys}, select, pick(SelectNode::Pick::Second),
                        pick(SelectNode::Pick::First));
  project.commitBatch();
  const auto before = daw::projectSnapshot(project);
  chained.run("gesture fader-2 set Keys volume -21");
  chained.run("gesture fader-2 set Keys volume -22");
  chained.run("gesture fader-2 set Keys volume -23");
  CHECK(picked() == SelectNode::Pick::First);
  CHECK(chained.run("controls Keys").rfind("volume: -23 dB,", 0) == 0);
  CHECK(chained.run("undo") == "undid set Keys volume -23\n");
  CHECK(picked() == SelectNode::Pick::Second);
  CHECK(daw::projectSnapshot(project) == before);
}

TEST_CASE("a volume set by hand is found again in decibels when its chain is built") {
  // Every level typed to a hundredth from -90 dB to +6 dB: its factor turns
  // back into decibels whose factor is that one, the typed level itself when
  // it is a float.
  for (int hundredths = -9000; hundredths <= 600; hundredths += 37) {
    const double typed = hundredths / 100.0;
    CAPTURE(typed);
    const auto factor = DecibelsToGainNode::gainOf(static_cast<float>(typed));
    const auto decibels = daw::decibelsOfFactor(factor);
    CHECK(DecibelsToGainNode::gainOf(static_cast<float>(decibels)) == factor);
    CHECK(decibels == static_cast<float>(typed));
  }
  // Near 0 dB a factor is made by thousands of floats: the typed one still wins.
  for (int thousandths = -60; thousandths <= 60; ++thousandths) {
    const double typed = thousandths / 1000.0;
    CAPTURE(typed);
    const auto factor = DecibelsToGainNode::gainOf(static_cast<float>(typed));
    CHECK(daw::decibelsOfFactor(factor) == static_cast<float>(typed));
  }
  CHECK(daw::decibelsOfFactor(0.0f) == -std::numeric_limits<double>::infinity());
  CHECK(daw::decibelsOfFactor(-0.5f) == -std::numeric_limits<double>::infinity());
  CHECK(daw::decibelsOfFactor(1.0f) == 0.0);

  Song song;
  song.run("set Bass volume -0.1");
  chainEverything(song.project(), trackIds(song.session));
  CHECK(song.run("controls Bass").rfind("volume: -0.1 dB,", 0) == 0);
  CHECK(song.run("view").find("control name \"volume\" units \"dB\" value -0.1") !=
        std::string::npos);
}

// --- the project saved before automation -------------------------------------

TEST_CASE("the project saved before automation opens here and bounces the bytes it "
          "bounced") {
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  Session session;
  CHECK(runOk(session, "open " + folder.quoted("project.modular")) ==
        "opened " + (folder.path / "project.modular").string() + '\n');
  CHECK(runOk(session, "problems") == "no problems\n");
  CHECK(runOk(session, "status") == "bar 1:1, tempo 200, stopped\n");
  CHECK(runOk(session, "loop") == "loop bar 1:1 to bar 2:1, on\n");
  CHECK(runOk(session, "controls Piano") ==
        "volume: -4.5 dB, lane none, modulators none\n"
        "pan: -0.25, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n");
  CHECK(runOk(session, "controls Pad") ==
        "volume: -9 dB, lane none, modulators none\n"
        "pan: 0.5, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n");
  CHECK(runOk(session, "notes Piano phrase").ends_with("5 other messages\n"));
  runOk(session, "bounce " + folder.quoted("again.wav"));
  CHECK(folder.read("again.wav") == fixture("before-automation/bounce.wav"));
  // Saved again, it holds the live notes Open gave each track, so the keys sound
  // on it (test_daw_playback.cpp), and is otherwise what it was: it reads and
  // bounces the same, and saved once more it is the same bytes.
  const auto view = runOk(session, "view");
  runOk(session, "save");
  const auto saved = folder.read("project.modular");
  CHECK(saved != fixture("before-automation/project.modular"));
  runOk(session, "open " + folder.quoted("project.modular"));
  CHECK(runOk(session, "view") == view);
  runOk(session, "bounce " + folder.quoted("third.wav"));
  CHECK(folder.read("third.wav") == fixture("before-automation/bounce.wav"));
  runOk(session, "save");
  CHECK(folder.read("project.modular") == saved);
}
