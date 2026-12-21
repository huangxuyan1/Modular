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
#include "Mixer.h"
#include "Modulators.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/ModulatorNodes.h"
#include "modular/nodes/ValueNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// A control's modulators (Modulators.h) and the commands on them, `mod add`,
// `mod remove` and `mod wave`, with `set` on a modulator's depth and rate,
// driven by command text as the prompt drives it: what `controls` and `view`
// print, the bounce's samples, Play's, the saved project, undo and redo.
// Where a test says on which frame something is heard, it works the frame out
// from the tempo and the grid itself. Every soundfont and MIDI file is built
// here; every name is made up.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-modulators-" + std::to_string(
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

// A file of tests/fixtures, byte for byte.
std::vector<std::uint8_t> fixture(const std::string& name) {
  std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) / name, std::ios::binary);
  REQUIRE(in);
  return {std::istreambuf_iterator<char>(in), {}};
}

// One zone looping a steady sample of `value`, under a release of about a
// millisecond: a held note sounds one level on both channels from about a
// millisecond after it starts, so any change in what is heard is a gain's.
sf2test::Bytes steadyFont(std::int16_t value = 8000) {
  sf2test::File file;
  sf2test::Sample sample{"steady", std::vector<std::int16_t>(400, value)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"steady", {{{set(gen::kReleaseVolEnv, -12000), set(gen::kSampleModes, 1),
                    set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  file.presets.push_back({"steady low", 33, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// A looping sine of 480 Hz at its own key under a release of about 10 ms: a
// change of pitch is heard, as the steady font's is not.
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
      {"tone", {{{set(gen::kReleaseVolEnv, -8000), set(gen::kSampleModes, 1),
                  set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"tone", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// 480 ticks to a beat: one note of `key` held for `beats` beats from beat 0.
sf2test::Bytes held(int beats, int key = 60) {
  return miditest::midiFile(
      {miditest::noteOn(0, key, 100), miditest::noteOff(480 * beats, key)},
      480 * beats);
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

// Keys holds one steady note for `beats` beats, and Bass another, quieter,
// for as long, at `tempo`; Keys' note is the tone's where `pitched`. Play is
// stepped by hand in blocks of `block`.
struct Song {
  Folder folder;
  std::shared_ptr<std::vector<float>> heard = std::make_shared<std::vector<float>>();
  Session session;
  explicit Song(const std::string& tempo = "150", int beats = 8,
                std::uint32_t block = 500, bool pitched = false)
      : session(Session::Options{
            block,
            [heard = heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
              return std::make_unique<TestDevice>(heard);
            },
            true}) {
    run("tempo " + tempo);
    run("track add Keys " +
        (pitched ? folder.write("tone.sf2", toneFont())
                 : folder.write("steady.sf2", steadyFont())));
    run("track add Bass " + folder.write("quiet.sf2", steadyFont(3000)));
    run("clip import Keys " + folder.write("keys.mid", held(beats)));
    run("clip import Bass " + folder.write("bass.mid", held(beats, 40)));
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  std::string refused(const std::string& command) { return session.run(command); }
  Workspace& project() { return session.workspace(); }
  NodeId track(std::size_t index) { return session.view().tracks.at(index).id; }
  // The song rendered whole at a block size, both channels interleaved.
  std::vector<float> render(std::uint32_t block = daw::kBounceBlockFrames) {
    return daw::renderSong(project(), block).interleaved;
  }
  // Keys alone: Bass muted while it renders, and unmuted again.
  std::vector<float> keys(std::uint32_t block = daw::kBounceBlockFrames) {
    run("track mute Bass on");
    auto rendering = render(block);
    run("undo");
    return rendering;
  }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
};

constexpr std::array<std::uint32_t, 4> kBlocks{17, 64, 97, 512};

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

// One channel of an interleaved rendering.
std::vector<float> channel(const std::vector<float>& interleaved, int which) {
  std::vector<float> samples;
  for (std::size_t i = which; i < interleaved.size(); i += 2)
    samples.push_back(interleaved[i]);
  return samples;
}

// The same rendering of the song at every block size.
template <class Render>
void sameAtEveryBlockSize(Render render) {
  const auto first = render(kBlocks[0]);
  REQUIRE_FALSE(first.empty());
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(render(block) == first);
  }
}

constexpr std::uint32_t kGrid = 48; // a millisecond at 48 kHz
constexpr std::uint32_t kRamp = 240; // the gain's 5 ms at 48 kHz

double framesPerBeat(double tempo) { return 48000.0 * 60.0 / tempo; }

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

std::size_t nodesIn(Session& session, NodeId track) {
  return static_cast<const Supernode&>(session.workspace().graph().node(track))
      .inner()
      .nodeCount();
}

} // namespace

// --- adding modulators -----------------------------------------------------------

TEST_CASE("mod add puts an LFO or a follower on a control at depth 0, controls lists it "
          "and its own controls, and no sample changes") {
  Song song;
  std::vector<std::vector<float>> before;
  for (const auto block : kBlocks) before.push_back(song.render(block));

  CHECK(song.run("mod add Keys pan lfo") == "added lfo pan.mod1 to Keys\n");
  CHECK(song.run("mod add Keys volume follower") ==
        "added follower volume.mod1 to Keys\n");
  CHECK(song.run("mod add Keys pan follower") == "added follower pan.mod2 to Keys\n");
  CHECK(song.run("mod add Keys mute lfo") == "added lfo mute.mod1 to Keys\n");
  CHECK(song.run("controls Keys") ==
        "volume: 0 dB, lane none, modulators mod1 follower attack 10 ms release 150 ms\n"
        "volume.mod1.depth: 0 dB, lane none, modulators none\n"
        "pan: 0, lane none, modulators mod1 lfo sine length 1 beat phase 0 degrees, "
        "mod2 follower attack 10 ms release 150 ms\n"
        "pan.mod1.depth: 0, lane none, modulators none\n"
        "pan.mod1.rate: 1 per length, lane none, modulators none\n"
        "pan.mod2.depth: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators mod1 lfo sine length 1 beat phase 0 degrees\n"
        "mute.mod1.depth: 0, lane none, modulators none\n"
        "mute.mod1.rate: 1 per length, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(song.run("controls Bass") ==
        "volume: 0 dB, lane none, modulators none\n"
        "pan: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  for (std::size_t i = 0; i < kBlocks.size(); ++i) {
    CAPTURE(kBlocks[i]);
    CHECK(song.render(kBlocks[i]) == before[i]);
  }

  // The view data holds each modulator with its kind, its settings and its
  // own controls.
  const auto view = song.session.view();
  const auto& controls = view.tracks.at(0).controls;
  REQUIRE(controls.size() == 23);
  CHECK(controls[2].name == "pan");
  REQUIRE(controls[2].modulators.size() == 2);
  const auto& lfo = controls[2].modulators[0];
  CHECK(lfo.number == 1);
  CHECK(lfo.kind == "lfo");
  CHECK(lfo.wave == "sine");
  CHECK(lfo.depth == "pan.mod1.depth");
  CHECK(lfo.rate == "pan.mod1.rate");
  const auto& follower = controls[2].modulators[1];
  CHECK(follower.kind == "follower");
  CHECK(follower.wave.empty());
  CHECK(follower.attack == 10.0);
  CHECK(follower.release == 150.0);
  CHECK(follower.rate.empty());
  CHECK(controls[1].name == "volume.mod1.depth");
  CHECK(controls[1].units == "dB");
  CHECK(controls[4].name == "pan.mod1.rate");
  CHECK(controls[4].units == "per length");
  CHECK(controls[4].value == 1.0);
  CHECK(controls[7].name == "mute.mod1.depth");
  CHECK(controls[7].units.empty());
  CHECK_FALSE(controls[7].flag);

  const auto text = song.run("view");
  CHECK(text.find("  control name \"pan\" units \"\" value 0 low -1 high 1\n"
                  "    modulator number 1 kind lfo wave sine depth \"pan.mod1.depth\" "
                  "rate \"pan.mod1.rate\" length \"1\" unit beats amount 1 phase 0\n"
                  "    modulator number 2 kind follower attack 10 release 150 "
                  "depth \"pan.mod2.depth\"\n"
                  "  control name \"pan.mod1.depth\" units \"\" value 0"
                  " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
                  "  control name \"pan.mod1.rate\" units \"per length\" value 1"
                  " low 0.015625 high 16\n"
                  "  control name \"pan.mod2.depth\" units \"\" value 0"
                  " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
                  "  control name \"mute\" units \"flag\" value off low off high on\n") !=
        std::string::npos);
}

TEST_CASE("an LFO's square on mute is heard on the grid frames its phase works out to, "
          "at several tempos and rates, the same at every block size") {
  for (const double tempo : {150.0, 127.0, 93.0}) {
    for (const double rate : {1.0, 0.5, 3.0}) {
      CAPTURE(tempo);
      CAPTURE(rate);
      Song song(daw::formatNumber(tempo), 6);
      const auto reference = channel(song.keys(), 0);
      song.run("mod add Keys mute lfo");
      song.run("mod wave Keys mute 1 square");
      song.run("set Keys mute.mod1.depth 1");
      song.run("set Keys mute.mod1.rate " + daw::formatNumber(rate));
      const auto heard = channel(song.keys(), 0);
      REQUIRE(heard.size() == reference.size());

      // The square, sampled on the grid from frame 0: muted (+1 at depth 1)
      // over the first half of each cycle, and the gate's 5 ms ramp from
      // each grid frame where that changes.
      const double perBeat = framesPerBeat(tempo);
      const auto muted = [&](std::uint64_t grid) {
        const double phase = grid / perBeat * rate;
        return phase - std::floor(phase) < 0.5;
      };
      const auto end = static_cast<std::uint64_t>(6 * perBeat) - kRamp - 2;
      std::vector<std::uint64_t> edges;
      for (std::uint64_t g = kGrid; g < end; g += kGrid)
        if (muted(g) != muted(g - kGrid)) edges.push_back(g);
      REQUIRE(edges.size() >= 5);
      CHECK(muted(0));
      std::uint64_t settledFrom = 0;
      bool now = true;
      for (const auto edge : edges) {
        CAPTURE(edge);
        // Settled before the edge: silence, or the note as it is.
        for (auto frame = settledFrom; frame < edge; ++frame)
          if (heard[frame] != (now ? 0.0f : reference[frame])) {
            CAPTURE(frame);
            FAIL_CHECK("a frame moved before the edge it belongs to");
            break;
          }
        // The ramp starts on the edge's frame and ends 240 frames on.
        CHECK(heard[edge] != (now ? 0.0f : reference[edge]));
        now = !now;
        CHECK(heard[edge + kRamp - 2] != (now ? 0.0f : reference[edge + kRamp - 2]));
        CHECK(heard[edge + kRamp - 1] == (now ? 0.0f : reference[edge + kRamp - 1]));
        settledFrom = edge + kRamp - 1;
      }
      sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
    }
  }
}

TEST_CASE("a depth is typed in decibels on volume and in pan units on pan, and moves the "
          "control around its hand-set value, held at the control's range") {
  Song song("150", 4);
  const auto plain = song.keys();
  const auto left = channel(plain, 0), right = channel(plain, 1);
  const auto at = [&](const std::vector<float>& heard, int which, double beat) {
    return heard.at(2 * static_cast<std::size_t>(beat * 19200) + which);
  };

  // A square on volume at depth 6: +6 dB over each first half beat, -6 dB over
  // each second.
  song.run("mod add Keys volume lfo");
  song.run("mod wave Keys volume 1 square");
  CHECK(song.run("set Keys volume.mod1.depth 6") == "Keys volume.mod1.depth 6 dB\n");
  auto heard = song.keys();
  const auto louder = DecibelsToGainNode::gainOf(6.0f);
  const auto quieter = DecibelsToGainNode::gainOf(-6.0f);
  for (const double beat : {0.25, 1.25, 2.4}) {
    CHECK(at(heard, 0, beat) == left.at(std::size_t(beat * 19200)) * louder);
    CHECK(at(heard, 1, beat + 0.5) ==
          right.at(std::size_t((beat + 0.5) * 19200)) * quieter);
  }
  // Around a hand-set -3 dB: +3 dB and -9 dB.
  song.run("set Keys volume -3");
  heard = song.keys();
  CHECK(at(heard, 0, 1.25) == left.at(24000) * DecibelsToGainNode::gainOf(3.0f));
  CHECK(at(heard, 0, 1.75) == left.at(33600) * DecibelsToGainNode::gainOf(-9.0f));
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });

  // A square on pan at depth 0.5 around a hand-set 0.25: 0.75 and -0.25.
  song.run("set Keys volume 0");
  song.run("mod remove Keys volume 1");
  song.run("mod add Keys pan lfo");
  song.run("mod wave Keys pan 1 square");
  CHECK(song.run("set Keys pan.mod1.depth 0.5") == "Keys pan.mod1.depth 0.5\n");
  song.run("set Keys pan 0.25");
  heard = song.keys();
  CHECK(at(heard, 0, 1.25) == left.at(24000) * (1.0f - 0.75f));
  CHECK(at(heard, 1, 1.25) == right.at(24000));
  CHECK(at(heard, 0, 1.75) == left.at(33600));
  CHECK(at(heard, 1, 1.75) == right.at(33600) * (1.0f - 0.25f));
  // Past full right, the pan node holds it there.
  song.run("set Keys pan 0.75");
  heard = song.keys();
  CHECK(at(heard, 0, 1.25) == 0.0f);
  CHECK(at(heard, 1, 1.25) == right.at(24000));
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
}

TEST_CASE("a follower on volume hears the instrument before the strip, never its own "
          "result, and the same at every block size") {
  Song song("150", 4);
  const auto plain = song.keys();
  song.run("mod add Keys volume follower");
  song.run("set Keys volume.mod1.depth -24");
  const auto heard = song.keys();
  // Settled, the envelope is the note's own level, so the volume is that level
  // times -24 dB, below 0 dB. Had it heard the strip's output, it would settle
  // where its own result is its level.
  const auto level =
      std::max(std::abs(plain.at(2 * 40000)), std::abs(plain.at(2 * 40000 + 1)));
  REQUIRE(level > 0.05f);
  const auto expected = DecibelsToGainNode::gainOf(static_cast<float>(-24.0 * level));
  for (const std::size_t frame : {40000u, 50000u, 70001u}) {
    CAPTURE(frame);
    CHECK(heard.at(2 * frame) ==
          doctest::Approx(plain.at(2 * frame) * expected).epsilon(1e-5));
  }
  // Its attack: it ducks within tens of milliseconds, not at once.
  CHECK(std::abs(heard.at(2 * 100)) > std::abs(plain.at(2 * 40000) * expected));
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
}

TEST_CASE("a modulator modulates another modulator's depth and an LFO's rate, and a rate "
          "that steps changes the speed without a jump") {
  Song song("150", 8);
  song.run("mod add Keys pan lfo");
  song.run("set Keys pan.mod1.depth 0.5");
  const auto steady = song.keys();
  // A square on the rate: 1 cycle a beat, plus or minus 0.5, for two beats each.
  CHECK(song.run("mod add Keys pan.mod1.rate lfo") ==
        "added lfo pan.mod1.rate.mod1 to Keys\n");
  song.run("mod wave Keys pan.mod1.rate 1 square");
  song.run("set Keys pan.mod1.rate.mod1.depth 0.5");
  CHECK(song.run("set Keys pan.mod1.rate.mod1.rate 0.25") ==
        "Keys pan.mod1.rate.mod1.rate 0.25 per length\n");
  const auto stepping = song.keys();
  CHECK(stepping != steady);
  // The pan heard, from the two channels of a steady note: (right - left) /
  // the note's level.
  const auto level = channel(steady, 1).at(1000);
  const auto pan = [&](const std::vector<float>& heard, std::size_t frame) {
    return (heard[2 * frame + 1] - heard[2 * frame]) / level;
  };
  // No jump: frame to frame the pan moves little more than a sine at 1.5
  // cycles a beat moves it, smoothed; a jump in the wave, smoothed over 5 ms,
  // would move it ten times as far.
  const double most = 0.5 * 2 * 3.14159265 * 1.5 / 19200 * 1.5;
  double largest = 0;
  for (std::size_t frame = 500; frame < 8 * 19200 - 500; ++frame)
    largest = std::max(
        largest, double(std::abs(pan(stepping, frame) - pan(stepping, frame - 1))));
  CHECK(largest < most);
  CHECK(largest > 0.5 * 2 * 3.14159265 * 0.5 / 19200 * 0.5);

  // A modulator on a depth: the sway itself swells.
  CHECK(song.run("mod add Keys pan.mod1.depth lfo") ==
        "added lfo pan.mod1.depth.mod1 to Keys\n");
  song.run("set Keys pan.mod1.depth.mod1.depth 0.5");
  CHECK(song.keys() != stepping);
  CHECK(song.run("controls Keys").find(
            "pan: 0, lane none, modulators mod1 lfo sine length 1 beat phase 0 degrees\n"
            "pan.mod1.depth: 0.5, lane none, modulators mod1 lfo sine length 1 beat "
            "phase 0 degrees\n"
            "pan.mod1.depth.mod1.depth: 0.5, lane none, modulators none\n"
            "pan.mod1.depth.mod1.rate: 1 per length, lane none, modulators none\n"
            "pan.mod1.rate: 1 per length, lane none, modulators mod1 lfo square length 1 "
            "beat phase 0 degrees\n"
            "pan.mod1.rate.mod1.depth: 0.5 per length, lane none, modulators none\n"
            "pan.mod1.rate.mod1.rate: 0.25 per length, lane none, modulators none\n") !=
        std::string::npos);
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
}

TEST_CASE("a modulator's depth and rate take lanes through the same commands, a hand "
          "overrides them, and removing the modulator takes them with it") {
  Song song("150", 8);
  const auto keys = song.track(0);
  const auto plain = song.keys();
  song.run("mod add Keys pan lfo");
  song.run("mod wave Keys pan 1 square");
  const auto chainOnly = nodesIn(song.session, keys) - 3;
  // The depth held at 0 to bar 2, then 0.5: the sway starts on bar 2's frame.
  CHECK(song.run("lane add Keys pan.mod1.depth") ==
        "added a lane to Keys pan.mod1.depth\n");
  song.run("point shape Keys pan.mod1.depth 1 hold");
  CHECK(song.run("point add Keys pan.mod1.depth 2 0.5") ==
        "added point 2 to Keys pan.mod1.depth at bar 2:1, 0.5\n");
  // The rate doubles from bar 2's third beat.
  CHECK(song.run("lane add Keys pan.mod1.rate") ==
        "added a lane to Keys pan.mod1.rate\n");
  song.run("point shape Keys pan.mod1.rate 1 hold");
  CHECK(song.run("point add Keys pan.mod1.rate 2:3 2") ==
        "added point 2 to Keys pan.mod1.rate at bar 2:3, 2 per length\n");
  CHECK(song.run("points Keys pan.mod1.rate") ==
        "1. bar 1:1, 1 per length, hold\n"
        "2. bar 2:3, 2 per length, straight\n");
  CHECK(song.refused("point add Keys pan.mod1.rate 3 17") ==
        "error: pan.mod1.rate: must be from 0.015625 to 16: 17\n");
  CHECK(song.run("controls Keys").find(
            "pan: 0, lane none, modulators mod1 lfo square length 1 beat phase 0 "
            "degrees\n"
            "pan.mod1.depth: 0, lane on with 2 points, modulators none\n"
            "pan.mod1.rate: 1 per length, lane on with 2 points, modulators none\n") !=
        std::string::npos);

  const auto heard = song.keys();
  // Bar 2 is beat 4, frame 76800, a grid frame: before it, nothing moves; a
  // quarter beat on, the square's +1 at depth 0.5 holds the pan at 0.5. From
  // beat 6 the rate is 2: a quarter beat on is the second half of a cycle.
  const auto frame = [](double beat) {
    return 2 * std::size_t(std::llround(beat * 19200));
  };
  CHECK(std::equal(heard.begin(), heard.begin() + std::ptrdiff_t(frame(4)),
                   plain.begin()));
  CHECK(heard[frame(4.25)] == plain[frame(4.25)] * 0.5f);
  CHECK(heard[frame(4.25) + 1] == plain[frame(4.25) + 1]);
  CHECK(heard[frame(6.375)] == plain[frame(6.375)]);
  CHECK(heard[frame(6.375) + 1] == plain[frame(6.375) + 1] * 0.5f);
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });

  // A hand overrides a depth's lane, and enabling every lane reaches it.
  CHECK(song.run("set Keys pan.mod1.depth 0.25") == "Keys pan.mod1.depth 0.25\n");
  CHECK(song.run("controls Keys").find(
            "pan.mod1.depth: 0.25, lane overridden with 2 points, modulators none\n") !=
        std::string::npos);
  CHECK(song.run("lane enable all") == "enabled 1 lane\n");
  CHECK(song.keys() == heard);

  // Saved and opened again, the lanes on a modulator's controls come back.
  const auto view = song.run("view");
  CHECK(view.find("  control name \"pan.mod1.depth\" units \"\" value 0.25"
                  " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
                  "    lane state on floor -3.4028234663852886e+38\n"
                  "      point number 1 beat 0 value 0 shape hold tension 0\n"
                  "      point number 2 beat 4 value 0.5 shape straight tension 0\n") !=
        std::string::npos);
  song.run("save " + song.folder.quoted("swells.modular"));
  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("swells.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == song.render(97));

  // The modulator goes with its controls' lanes; undo brings them back.
  const auto before = daw::projectSnapshot(song.project());
  CHECK(song.run("mod remove Keys pan 1") == "removed pan.mod1 from Keys\n");
  CHECK(nodesIn(song.session, keys) == chainOnly);
  CHECK(song.run("controls Keys").find("pan: 0, lane none, modulators none\n") !=
        std::string::npos);
  CHECK(song.refused("points Keys pan.mod1.depth") ==
        "error: control: Keys has no control named pan.mod1.depth\n");
  CHECK(song.run("undo") == "undid mod remove Keys pan 1\n");
  CHECK(daw::projectSnapshot(song.project()) == before);
}

TEST_CASE("every control the views list takes a modulator through the same commands") {
  // Every control is heard moving here: Keys plays a tone, so a pitch is
  // heard; its clip sets every controller away from rest and holds a second
  // note under the pedal, so each controller's depth is heard; and the LFO
  // and the follower listed have depth, so their own depth and rate are
  // heard. Each control takes its LFO in a song of its own, so that no
  // control's square hides another's.
  const auto song = [] {
    auto made = std::make_unique<Song>("150", 2, 500, true);
    for (const auto* command :
         {"mod add Keys volume lfo", "set Keys volume.mod1.depth 3",
          "mod add Keys pan follower", "set Keys pan.mod1.depth 0.5",
          "note add Keys keys 1:1.5 0.25 64",
          "controller add Keys keys cc64 1:1.25 127 1:2.75 0",
          "controller add Keys keys cc1 1 100", "controller add Keys keys cc7 1 60",
          "controller add Keys keys cc10 1 30", "controller add Keys keys cc11 1 90",
          "controller add Keys keys pitch-bend 1 3000",
          "controller add Keys keys pressure 1 100"})
      made->run(command);
    return made;
  };
  // Every control listed, the modulators' own included, once over.
  std::vector<std::string> names;
  {
    const auto listed = song();
    const auto view = listed->session.view();
    for (const auto& control : view.tracks.at(0).controls) names.push_back(control.name);
  }
  CHECK(names.size() == 20);
  CHECK(std::find(names.begin(), names.end(), "volume.mod1.rate") != names.end());
  CHECK(std::find(names.begin(), names.end(), "instrument.pressure.mod1.depth") !=
        names.end());
  for (const auto& name : names) {
    CAPTURE(name);
    const auto made = song();
    const auto before = made->render(97);
    const auto reply = made->run("mod add Keys " + name + " lfo");
    const auto prefix = "added lfo " + name + ".mod";
    REQUIRE(reply.rfind(prefix, 0) == 0);
    const auto number = reply.substr(prefix.size(), reply.find(' ', prefix.size()) -
                                                        prefix.size());
    made->run("mod wave Keys " + name + " " + number + " square");
    // Far in every control's units, so the square swings it to its ends.
    made->run("set Keys " + name + ".mod" + number + ".depth 64");
    const auto after = made->render(97);
    CHECK(after != before);
    CHECK(made->render(17) == after);
  }
}

// --- loops, Play and editing while playing ----------------------------------------

TEST_CASE("an LFO moves alike on every pass of a loop, as the bounce moves there, at "
          "every block size") {
  // A note of two beats and a loop of 2.5 beats from bar 1, at 127 beats a
  // minute: no whole number of frames, and not a whole number of the LFO's
  // cycles at 0.75 a beat either, so an LFO that went on from where it was
  // would sway otherwise on each pass. Its rate sways too, so its phase at a
  // wrap is not the beat times the rate unless it starts again there.
  const auto pass = static_cast<std::size_t>(std::round(2.5 * framesPerBeat(127)));
  std::vector<float> first;
  for (const std::uint32_t block : {441u, 97u, 1024u}) {
    CAPTURE(block);
    Song song("127", 2, block);
    song.run("mod add Keys pan lfo");
    song.run("mod wave Keys pan 1 triangle");
    song.run("set Keys pan.mod1.depth 1");
    song.run("set Keys pan.mod1.rate 0.75");
    song.run("mod add Keys pan.mod1.rate lfo");
    song.run("set Keys pan.mod1.rate.mod1.depth 0.5");
    song.run("track mute Bass on");
    song.run("loop 1 1:3.5 on");
    const auto bounce = song.render();
    song.run("play");
    // Each wrap falls a pass on from the last: round(2.5 beats in frames).
    REQUIRE(bounce.size() < 2 * pass);
    while (song.heard->size() < 2 * 3 * pass) song.steps(1);
    song.run("stop");
    auto heard = *song.heard;
    heard.resize(2 * 3 * pass);
    // The first pass is the bounce.
    CHECK(std::equal(bounce.begin(), bounce.end(), heard.begin()));
    // Every pass after the first is the next, sample for sample: each starts
    // its LFO again at phase 0 on the wrap's frame.
    const auto at = [&](std::size_t k, std::size_t frame) {
      return heard.begin() + static_cast<std::ptrdiff_t>(2 * (k * pass + frame));
    };
    CHECK(std::equal(at(1, 0), at(2, 0), at(2, 0)));
    // The first pass started still; the others start with the pan node's 5 ms
    // ramps on their way from where the pass before left the pan. Its
    // smoothing forgets that within a fraction of a second, and from then on
    // the passes are the first, but for float rounding. An LFO that went on
    // from where it was would be most of a cycle off throughout.
    double apart = 0;
    for (std::size_t frame = 4800; frame < pass; ++frame)
      for (std::size_t c = 0; c < 2; ++c)
        apart = std::max(apart,
                         double(std::abs(*(at(0, frame) + c) - *(at(1, frame) + c))));
    CHECK(apart < 1e-6);
    CHECK_FALSE(std::equal(at(0, 0), at(0, kRamp), at(1, 0)));
    // The same at every block size.
    if (first.empty()) first = heard;
    else CHECK(heard == first);
  }
}

TEST_CASE("editing modulators while playing: a depth, rate or wave builds no Engine, a "
          "modulator added or removed builds one, and another track plays on sample for "
          "sample") {
  const auto play = [](bool edit) {
    Song song("150", 16);
    song.run("mod add Keys pan lfo");
    song.run("set Keys volume -inf");
    song.run("play");
    song.steps(40);
    const auto built = song.session.enginesBuilt();
    song.run("set Keys pan.mod1.depth 0.5");
    song.run("set Keys pan.mod1.rate 2");
    song.run("mod wave Keys pan 1 square");
    song.steps(5);
    CHECK(song.session.enginesBuilt() == built);
    if (edit) {
      CHECK(song.run("mod add Keys volume follower") ==
            "added follower volume.mod1 to Keys\n");
      song.steps(5);
      CHECK(song.session.enginesBuilt() == built + 1);
      song.run("mod add Keys pan.mod1.depth lfo");
      song.steps(5);
      CHECK(song.run("mod remove Keys pan 1") == "removed pan.mod1 from Keys\n");
      CHECK(song.session.enginesBuilt() == built + 3);
    } else {
      song.steps(10);
    }
    song.steps(40);
    song.run("stop");
    return *song.heard;
  };
  // Keys is silent throughout, so what is heard is Bass alone.
  const auto edited = play(true);
  const auto plain = play(false);
  REQUIRE(edited.size() == plain.size());
  CHECK(edited == plain);
  CHECK(std::any_of(plain.begin(), plain.end(), [](float s) { return s != 0.0f; }));
}

// --- removing ------------------------------------------------------------------------

TEST_CASE("mod remove takes modulators off, with anything on their own controls, and "
          "numbers those after them one lower; the chain stays") {
  Song song("150", 2);
  const auto keys = song.track(0);
  const auto sound = song.render(97);
  song.run("mod add Keys pan lfo");
  const auto chainOnly = nodesIn(song.session, keys) - 3; // the LFO and its two sources
  song.run("mod add Keys pan follower");
  song.run("mod add Keys pan lfo");
  song.run("mod wave Keys pan 3 triangle");
  song.run("mod add Keys pan.mod1.depth lfo");
  song.run("mod add Keys pan.mod1.depth.mod1.rate follower");
  song.run("set Keys pan.mod1.depth 0.5");
  song.run("set Keys pan.mod3.depth 0.25");
  CHECK(song.run("mod remove Keys pan 1") == "removed pan.mod1 from Keys\n");
  CHECK(song.run("controls Keys") ==
        "volume: 0 dB, lane none, modulators none\n"
        "pan: 0, lane none, modulators mod1 follower attack 10 ms release 150 ms, "
        "mod2 lfo triangle length 1 beat phase 0 degrees\n"
        "pan.mod1.depth: 0, lane none, modulators none\n"
        "pan.mod2.depth: 0.25, lane none, modulators none\n"
        "pan.mod2.rate: 1 per length, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(song.run("mod remove Keys pan 1-2") == "removed 2 modulators of pan from Keys\n");
  CHECK(song.run("controls Keys") ==
        "volume: 0 dB, lane none, modulators none\n"
        "pan: 0, lane none, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  CHECK(nodesIn(song.session, keys) == chainOnly);
  CHECK(daw::controlNamed(song.project(), keys, "pan")->shape ==
        daw::Control::Shape::Chained);
  CHECK(song.render(97) == sound);
}

// --- refusals, undo and redo ---------------------------------------------------------

TEST_CASE("the mod commands and set on a modulator's controls refuse what they cannot do "
          "and change nothing") {
  Song song("150", 2);
  song.run("mod add Keys pan lfo");
  song.run("mod add Keys volume follower");
  const auto before = daw::projectSnapshot(song.project());
  const std::vector<std::pair<std::string, std::string>> refused{
      {"mod", "error: usage: mod add|remove|wave|length|phase|attack|release ...\n"},
      {"mod move Keys pan 1",
       "error: usage: mod add|remove|wave|length|phase|attack|release ...\n"},
      {"mod add Keys pan",
       "error: usage: mod add <track> <control> lfo|follower|controller <controller>\n"},
      {"mod add Keys pan lfo now",
       "error: usage: mod add <track> <control> lfo|follower|controller <controller>\n"},
      {"mod add Drums pan lfo", "error: track: no track named Drums\n"},
      {"mod add Keys pan wobble",
       "error: mod: a modulator is lfo, follower or controller: wobble\n"},
      {"mod add Keys solo lfo", "error: control: Keys has no control named solo\n"},
      {"mod add Keys pan.mod2.depth lfo",
       "error: control: Keys has no control named pan.mod2.depth\n"},
      {"mod remove Keys pan",
       "error: usage: mod remove <track> <control> <modulators>\n"},
      {"mod remove Keys pan 2", "error: mod: Keys pan has no modulator 2\n"},
      {"mod remove Keys mute 1", "error: mod: Keys mute has no modulator 1\n"},
      {"mod remove Keys pan 0", "error: mod: Keys pan has no modulator 0\n"},
      {"mod remove Keys pan x",
       "error: mod: modulators are numbers such as 2, 1,3 or 2-4: x\n"},
      {"mod remove Keys pan 1,1", "error: mod: modulator 1 is named twice\n"},
      {"mod wave Keys pan 1",
       "error: usage: mod wave <track> <control> <modulator> <wave>\n"},
      {"mod wave Keys pan one sine",
       "error: mod: a modulator is a number such as 2: one\n"},
      {"mod wave Keys pan 2 sine", "error: mod: Keys pan has no modulator 2\n"},
      {"mod wave Keys pan 1 saw",
       "error: mod: a wave is sine, triangle, square, rising-saw or falling-saw: saw\n"},
      {"mod wave Keys volume 1 square",
       "error: mod: Keys volume.mod1 is a follower, which has no wave\n"},
      {"set Keys pan.mod1.depth x",
       "error: pan.mod1.depth: must be a number a float holds: x\n"},
      {"set Keys pan.mod1.depth inf",
       "error: pan.mod1.depth: must be a number a float holds: inf\n"},
      {"set Keys pan.mod1.depth 1e39",
       "error: pan.mod1.depth: must be a number a float holds: 1e39\n"},
      {"set Keys pan.mod1.rate 0.01",
       "error: pan.mod1.rate: must be from 0.015625 to 16: 0.01\n"},
      {"set Keys pan.mod1.rate 17",
       "error: pan.mod1.rate: must be from 0.015625 to 16: 17\n"},
      {"set Keys volume.mod1.rate 1",
       "error: control: Keys has no control named volume.mod1.rate\n"},
      {"set Keys pan.mod1 1", "error: control: Keys has no control named pan.mod1\n"},
  };
  for (const auto& [command, reply] : refused) {
    CAPTURE(command);
    CHECK(song.refused(command) == reply);
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // A wave the LFO already has changes nothing and is no step of undo.
  CHECK(song.run("mod wave Keys pan 1 sine") == "Keys pan.mod1 wave sine\n");
  CHECK(song.run("undo") == "undid mod add Keys volume follower\n");
  // Any depth a float holds, a negative one included, and the rate's two ends.
  CHECK(song.run("set Keys pan.mod1.depth -250.5") == "Keys pan.mod1.depth -250.5\n");
  CHECK(song.run("set Keys pan.mod1.rate 0.015625") ==
        "Keys pan.mod1.rate 0.016 per length\n");
  CHECK(song.run("set Keys pan.mod1.rate 16") == "Keys pan.mod1.rate 16 per length\n");
}

TEST_CASE("a control the DAW cannot read takes no modulator, and a sum fed by something "
          "else is one the DAW cannot read") {
  Song song("150", 2);
  auto& project = song.project();
  const auto keys = song.track(0);
  song.run("mod add Keys pan lfo");
  // Another tool wires a value source into the pan's sum.
  const auto pan = *daw::controlNamed(project, keys, "pan");
  project.beginBatch("tool");
  const auto input = project.addPorts({keys}, pan.sum, [](Graph& graph, NodeId sum) {
    static_cast<SumNode&>(graph.node(sum)).appendInput();
  }).at(0);
  const auto stray = project.addNode<ConstFloatNode>({keys}, 0.25f);
  project.connect({keys}, stray,
                  static_cast<const ConstFloatNode&>(project.graphAt({keys}).node(stray))
                      .value(),
                  pan.sum, input);
  project.commitBatch();
  CHECK(song.run("controls Keys") ==
        "volume: 0 dB, lane none, modulators none\n"
        "pan: unknown\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  const auto before = daw::projectSnapshot(project);
  const std::string refusal =
      "error: control: Keys pan is wired in a way the DAW cannot read\n";
  CHECK(song.refused("mod add Keys pan lfo") == refusal);
  CHECK(song.refused("mod remove Keys pan 1") ==
        "error: mod: Keys pan has no modulator 1\n");
  CHECK(song.refused("set Keys pan.mod1.depth 1") ==
        "error: control: Keys has no control named pan.mod1.depth\n");
  CHECK(daw::projectSnapshot(project) == before);
  CHECK(song.run("undo") == "undid tool\n");
  CHECK(song.run("controls Keys")
            .find("pan: 0, lane none, modulators mod1 lfo sine length 1 beat phase 0 "
                  "degrees\n") !=
        std::string::npos);
}

TEST_CASE("undo and redo take each mod command back and make it again") {
  Song song("150", 2);
  std::vector<std::string> views{song.run("view")};
  std::vector<std::string> snapshots{daw::projectSnapshot(song.project())};
  const std::vector<std::string> commands{
      "mod add Keys pan lfo",           "set Keys pan.mod1.depth 0.5",
      "mod wave Keys pan 1 falling-saw", "set Keys pan.mod1.rate 0.25",
      "mod add Keys pan.mod1.depth follower", "mod add Keys volume follower",
      "mod remove Keys pan 1"};
  for (const auto& command : commands) {
    song.run(command);
    views.push_back(song.run("view"));
    snapshots.push_back(daw::projectSnapshot(song.project()));
  }
  for (std::size_t i = commands.size(); i-- > 0;) {
    CAPTURE(commands[i]);
    CHECK(song.run("undo") == "undid " + commands[i] + '\n');
    CHECK(song.run("view") == views[i]);
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i]);
  }
  for (std::size_t i = 0; i < commands.size(); ++i) {
    CAPTURE(commands[i]);
    CHECK(song.run("redo") == "redid " + commands[i] + '\n');
    CHECK(song.run("view") == views[i + 1]);
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i + 1]);
  }
  // A gesture of depth lines is one step.
  song.run("undo");
  song.run("gesture knob-7 set Keys pan.mod1.depth 0.1");
  song.run("gesture knob-7 set Keys pan.mod1.depth 0.2");
  CHECK(song.run("undo") == "undid set Keys pan.mod1.depth 0.2\n");
  CHECK(song.run("view") == views[6]);
}

// --- saving -------------------------------------------------------------------------

TEST_CASE("modulators, their settings and their controls survive save and reopen, are "
          "found with every annotation stripped, and bounce the same bytes") {
  Song song("127", 4);
  for (const auto& command : std::vector<std::string>{
           "mod add Keys pan lfo", "mod wave Keys pan 1 rising-saw",
           "set Keys pan.mod1.depth 0.75", "set Keys pan.mod1.rate 0.25",
           "mod add Keys pan.mod1.depth lfo", "set Keys pan.mod1.depth.mod1.depth 0.125",
           "mod add Keys volume follower", "set Keys volume.mod1.depth -9",
           "mod add Bass mute lfo", "mod wave Bass mute 1 square",
           "set Bass mute.mod1.depth 1", "set Bass mute.mod1.rate 2"})
    song.run(command);
  const auto view = song.run("view");
  const auto controls = song.run("controls Keys") + song.run("controls Bass");
  const auto sound = song.render(97);
  song.run("save " + song.folder.quoted("swaying.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("swaying.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(runOk(reopened, "controls Keys") + runOk(reopened, "controls Bass") == controls);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == sound);
  CHECK(daw::renderSong(reopened.workspace(), 17).interleaved == sound);
  runOk(reopened, "save " + song.folder.quoted("again.modular"));
  CHECK(daw::projectSnapshot(reopened.workspace()) ==
        daw::projectSnapshot(song.project()));

  auto& bare = reopened.workspace();
  stripAnnotations(bare, bare.graph(), {});
  // Its tracks are no longer known by their role, but by their ids they are
  // found as they were.
  for (std::size_t t = 0; t < 2; ++t) {
    const auto found = daw::controlsOf(bare, song.track(t));
    const auto shown = daw::controlsOf(song.project(), song.track(t));
    REQUIRE(found.size() == shown.size());
    for (std::size_t i = 0; i < found.size(); ++i) {
      CAPTURE(found[i].name);
      CHECK(found[i].name == shown[i].name);
      CHECK(found[i].value == shown[i].value);
    }
  }
  CHECK(daw::renderSong(bare, 64).interleaved == sound);
}

// --- the follower and the instrument -------------------------------------------------

TEST_CASE("a follower is refused on a control whose wire leads into the instrument it "
          "hears, saying why and changing nothing") {
  // Here the rule is asked of a control as an instrument's input would read:
  // the instrument's own input, and a strip's control beside it. The
  // instrument's own controls are refused by command in
  // test_daw_instrument_controls.cpp.
  Song song("150", 2);
  auto& project = song.project();
  const auto keys = song.track(0);
  const auto instrument = daw::instrumentOf(project, keys);
  REQUIRE(instrument);
  daw::Control onInstrument;
  onInstrument.kind = daw::controlKindNamed("pan");
  onInstrument.name = "instrument.pan";
  onInstrument.shape = daw::Control::Shape::Direct;
  onInstrument.input = {{keys}, *instrument,
                        project.graphAt({keys}).node(*instrument).inputs()[0].id};
  CHECK(daw::leadsIntoInstrument(project, keys, onInstrument));
  CHECK_FALSE(daw::leadsIntoInstrument(project, keys,
                                       *daw::controlNamed(project, keys, "volume")));
  song.run("mod add Keys volume lfo");
  CHECK_FALSE(daw::leadsIntoInstrument(
      project, keys, *daw::controlNamed(project, keys, "volume.mod1.depth")));
  const auto before = daw::projectSnapshot(project);
  project.beginBatch("follower");
  CHECK_THROWS_WITH_AS(
      daw::addModulator(project, keys, onInstrument, daw::ModulatorKind::Follower),
      "mod: a follower hears Keys's instrument, which instrument.pan feeds",
      std::invalid_argument);
  project.rollbackBatch();
  CHECK(daw::projectSnapshot(project) == before);
}

TEST_CASE("help lists the mod commands") {
  Session session;
  const auto help = session.run("help");
  CHECK(help.find("\nmod add <track> <control> lfo|follower|controller <controller>  ") !=
        std::string::npos);
  CHECK(help.find("\nmod remove <track> <control> <modulators>  ") != std::string::npos);
  CHECK(help.find("\nmod wave <track> <control> <modulator> <wave>  ") !=
        std::string::npos);
  CHECK(help.find("\nmod length <track> <control> <modulator> <length>  ") !=
        std::string::npos);
  CHECK(help.find("\nmod phase <track> <control> <modulator> <degrees>  ") !=
        std::string::npos);
}

TEST_CASE("mod add on a track without a strip gives every track one, in its step") {
  // A project made before strips: the walking skeleton's (tests/fixtures).
  Folder folder;
  std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) /
                       "daw-project-before-transport.modular",
                   std::ios::binary);
  REQUIRE(in);
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(in), {}};
  // The font it links, by its name, made here.
  folder.write("tone.sf2", steadyFont());
  const auto old = folder.write("old.mg", bytes);
  Session session;
  runOk(session, "open " + old);
  const auto opened = daw::projectSnapshot(session.workspace());
  const auto bass = session.view().tracks.at(0).id;
  CHECK_FALSE(daw::stripOf(session.workspace(), bass));
  CHECK(runOk(session, "mod add Bass pan lfo") == "added lfo pan.mod1 to Bass\n");
  for (const auto& track : session.view().tracks)
    CHECK(daw::stripOf(session.workspace(), track.id));
  CHECK(runOk(session, "undo") == "undid mod add Bass pan lfo\n");
  CHECK(daw::projectSnapshot(session.workspace()) == opened);
}

// --- a follower's attack and release (ticket 17) -------------------------------------

TEST_CASE("mod attack sets a follower's attack: at 0 it ducks a note at once, where the "
          "default 10 ms rises, the same at every block size") {
  Song song("150", 4);
  const auto plain = song.keys();
  song.run("mod add Keys volume follower");
  song.run("set Keys volume.mod1.depth -24");
  const auto rising = song.keys();
  CHECK(song.run("mod attack Keys volume 1 0") == "Keys volume.mod1 attack 0 ms\n");
  const auto atOnce = song.keys();
  // The note's level, steady from a millisecond in; settled, the volume is that
  // level times -24 dB.
  const auto level =
      std::max(std::abs(plain.at(2 * 4000)), std::abs(plain.at(2 * 4000 + 1)));
  const auto ducked = DecibelsToGainNode::gainOf(static_cast<float>(-24.0 * level));
  // 400 frames in: at once, the gain has settled there; at 10 ms, the envelope
  // has come about half way and the note is ducked less.
  CHECK(atOnce.at(2 * 400) == doctest::Approx(plain.at(2 * 400) * ducked).epsilon(1e-5));
  CHECK(std::abs(rising.at(2 * 400)) > std::abs(plain.at(2 * 400) * ducked) * 1.1f);
  CHECK(song.run("controls Keys").rfind(
            "volume: 0 dB, lane none, modulators mod1 follower attack 0 ms release "
            "150 ms\n",
            0) == 0);
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
}

TEST_CASE("mod release sets a follower's release: a long one keeps it ducked through a "
          "gap between two notes, where 0 lets the second note start at full level") {
  // Two notes of one beat, at beats 0 and 2, under a slow 500 ms attack.
  const auto secondNote = [](const std::string& release) {
    Song song("150", 4);
    song.run("note resize Keys keys 1 1");
    song.run("note add Keys keys 1:3 1 60");
    const auto plain = song.keys();
    song.run("mod add Keys volume follower");
    song.run("set Keys volume.mod1.depth -24");
    song.run("mod attack Keys volume 1 500");
    CHECK(song.run("mod release Keys volume 1 " + release) ==
          "Keys volume.mod1 release " + release + " ms\n");
    const auto heard = song.keys();
    sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
    // 300 frames into the second note, beat 2's frame 38400.
    const std::size_t at = 2 * (38400 + 300);
    REQUIRE(std::abs(plain.at(at)) > 0.05f);
    return heard.at(at) / plain.at(at);
  };
  const auto held = secondNote("10000");
  const auto letGo = secondNote("0");
  CHECK(held < 0.9f);
  CHECK(letGo > 0.98f);
}

TEST_CASE("mod attack and mod release refuse what they cannot do, change nothing, "
          "are one step of undo each, and none when nothing changes") {
  Song song("150", 2);
  song.run("mod add Keys pan lfo");
  song.run("mod add Keys volume follower");
  const auto before = daw::projectSnapshot(song.project());
  const auto view = song.run("view");
  const std::vector<std::pair<std::string, std::string>> refused{
      {"mod attack Keys volume 1",
       "error: usage: mod attack <track> <control> <modulator> <milliseconds>\n"},
      {"mod release Keys volume 1 5 6",
       "error: usage: mod release <track> <control> <modulator> <milliseconds>\n"},
      {"mod attack Drums volume 1 5", "error: track: no track named Drums\n"},
      {"mod attack Keys mute 1 5", "error: mod: Keys mute has no modulator 1\n"},
      {"mod release Keys volume 2 5", "error: mod: Keys volume has no modulator 2\n"},
      {"mod attack Keys volume one 5",
       "error: mod: a modulator is a number such as 2: one\n"},
      {"mod attack Keys pan 1 5", "error: mod: Keys pan.mod1 is an lfo, which has no "
                                  "attack\n"},
      {"mod release Keys pan 1 5", "error: mod: Keys pan.mod1 is an lfo, which has no "
                                   "release\n"},
      {"mod attack Keys volume 1 -1", "error: mod: attack is from 0 to 10000 ms: -1\n"},
      {"mod release Keys volume 1 10000.5",
       "error: mod: release is from 0 to 10000 ms: 10000.5\n"},
      {"mod attack Keys volume 1 inf", "error: mod: attack is from 0 to 10000 ms: inf\n"},
      {"mod attack Keys volume 1 nan", "error: mod: attack is from 0 to 10000 ms: nan\n"},
      {"mod attack Keys volume 1 5ms", "error: mod: attack is from 0 to 10000 ms: 5ms\n"},
      {"mod attack Keys volume 1 1e3", "error: mod: attack is from 0 to 10000 ms: 1e3\n"},
      {"mod release Keys volume 1 1e400",
       "error: mod: release is from 0 to 10000 ms: 1e400\n"},
      {"mod release Keys volume 1 99999999999999999999999999999999999999999999",
       "error: mod: release is from 0 to 10000 ms: "
       "99999999999999999999999999999999999999999999\n"},
      {"mod attack Keys solo 1 5", "error: control: Keys has no control named solo\n"},
      {"mod attack Keys pan.mod1.depth 1 5",
       "error: mod: Keys pan.mod1.depth has no modulator 1\n"},
  };
  for (const auto& [command, reply] : refused) {
    CAPTURE(command);
    CHECK(song.refused(command) == reply);
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // A time it already holds changes nothing and is no step of undo.
  CHECK(song.run("mod attack Keys volume 1 10") == "Keys volume.mod1 attack 10 ms\n");
  CHECK(song.run("mod release Keys volume 1 150") == "Keys volume.mod1 release 150 ms\n");
  CHECK(daw::projectSnapshot(song.project()) == before);

  CHECK(song.run("mod attack Keys volume 1 2.5") == "Keys volume.mod1 attack 2.5 ms\n");
  const auto attacked = song.run("view");
  CHECK(attacked.find("    modulator number 1 kind follower attack 2.5 release 150 "
                      "depth \"volume.mod1.depth\"\n") != std::string::npos);
  CHECK(song.run("mod release Keys volume 1 10000") ==
        "Keys volume.mod1 release 10000 ms\n");
  const auto released = song.run("view");
  CHECK(song.run("undo") == "undid mod release Keys volume 1 10000\n");
  CHECK(song.run("view") == attacked);
  CHECK(song.run("undo") == "undid mod attack Keys volume 1 2.5\n");
  CHECK(song.run("view") == view);
  CHECK(daw::projectSnapshot(song.project()) == before);
  CHECK(song.run("redo") == "redid mod attack Keys volume 1 2.5\n");
  CHECK(song.run("redo") == "redid mod release Keys volume 1 10000\n");
  CHECK(song.run("view") == released);

  // Saved and opened again, the times come back.
  song.run("save " + song.folder.quoted("times.modular"));
  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("times.modular"));
  CHECK(runOk(reopened, "view") == released);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == song.render(97));

  const auto help = song.run("help");
  CHECK(help.find("\nmod attack <track> <control> <modulator> <milliseconds>  ") !=
        std::string::npos);
  CHECK(help.find("\nmod release <track> <control> <modulator> <milliseconds>  ") !=
        std::string::npos);
}

TEST_CASE("mod attack and mod release while playing are value changes: they build no "
          "Engine, and are heard from the next block") {
  // Two notes of one beat, at beats 0 and 2, under a slow attack. A release
  // made long during the first note keeps the follower ducked into the second.
  const auto play = [](bool lengthen) {
    Song song("150", 4);
    song.run("note resize Keys keys 1 1");
    song.run("note add Keys keys 1:3 1 60");
    song.run("mod add Keys volume follower");
    song.run("set Keys volume.mod1.depth -24");
    song.run("mod attack Keys volume 1 500");
    song.run("track mute Bass on");
    song.run("play");
    song.steps(20); // 10000 frames, inside the first note
    const auto built = song.session.enginesBuilt();
    if (lengthen) {
      song.run("mod release Keys volume 1 10000");
      song.run("mod attack Keys volume 1 400");
    }
    song.steps(70); // past the second note's start, frame 38400
    CHECK(song.session.enginesBuilt() == built);
    song.run("stop");
    return *song.heard;
  };
  const auto changed = play(true);
  const auto plain = play(false);
  REQUIRE(changed.size() == plain.size());
  // The same up to the block the change came before, and not after it.
  CHECK(std::equal(changed.begin(), changed.begin() + 2 * 10000, plain.begin()));
  const std::size_t second = 2 * (38400 + 300);
  CHECK(std::abs(changed.at(second)) < std::abs(plain.at(second)) * 0.9f);
}

// --- an LFO's length and phase (automation ticket 21) ------------------------------

namespace {

// Each length of a musician's list as `mod length` spells it, and the beats it
// lasts: straight, dotted half as long again, triplet two thirds as long.
struct ListedLength {
  std::string word;
  double beats;
};
std::vector<ListedLength> listedLengths() {
  std::vector<ListedLength> lengths;
  for (const auto& [straight, word] : std::vector<std::pair<double, std::string>>{
           {0.125, "1/8"}, {0.25, "1/4"}, {0.5, "1/2"}, {1.0, "1"},
           {2.0, "2"}, {4.0, "4"}, {8.0, "8"}, {16.0, "16"}}) {
    lengths.push_back({word, straight});
    lengths.push_back({word + '.', straight * 1.5});
    lengths.push_back({word + 't', straight * 2.0 / 3.0});
  }
  return lengths;
}

// The square on Keys' mute at depth 1, as `heard` against `reference`, Keys
// without it: muted while the square is high, from each grid frame on which
// `muted` changes, through the gate's 5 ms ramp, up to frame `end`.
template <class Muted>
void checkMuteSquare(const std::vector<float>& heard, const std::vector<float>& reference,
                     Muted muted, std::uint64_t end) {
  // A song that ends muted is heard for less of its tail.
  REQUIRE(end + kRamp < std::min(heard.size(), reference.size()));
  std::vector<std::uint64_t> edges;
  for (std::uint64_t g = kGrid; g < end; g += kGrid)
    if (muted(g) != muted(g - kGrid)) edges.push_back(g);
  REQUIRE(edges.size() >= 4);
  std::uint64_t settledFrom = 0;
  bool now = muted(0);
  // A gate that starts muted ramps there from the first frame.
  if (now) settledFrom = kRamp;
  for (const auto edge : edges) {
    CAPTURE(edge);
    for (auto frame = settledFrom; frame < edge; ++frame)
      if (heard[frame] != (now ? 0.0f : reference[frame])) {
        CAPTURE(frame);
        FAIL_CHECK("a frame moved before the edge it belongs to");
        break;
      }
    CHECK(heard[edge] != (now ? 0.0f : reference[edge]));
    now = !now;
    CHECK(heard[edge + kRamp - 1] == (now ? 0.0f : reference[edge + kRamp - 1]));
    settledFrom = edge + kRamp - 1;
  }
}

// The largest difference between `frames` frames of two renderings, from
// `fromA` in the one and `fromB` in the other, past the first 4800, where the
// pan node's smoothing has forgotten where it started.
double apart(const std::vector<float>& a, std::size_t fromA, const std::vector<float>& b,
             std::size_t fromB, std::size_t frames) {
  REQUIRE(2 * (fromA + frames) <= a.size());
  REQUIRE(2 * (fromB + frames) <= b.size());
  double most = 0;
  for (std::size_t i = 2 * 4800; i < 2 * frames; ++i)
    most = std::max(most, double(std::abs(a[2 * fromA + i] - b[2 * fromB + i])));
  return most;
}

// The view data of Keys' control named so's modulator numbered so.
daw::ModulatorView modulatorOf(Session& session, const std::string& control,
                               std::size_t number) {
  const auto view = session.view();
  for (const auto& each : view.tracks.at(0).controls)
    if (each.name == control) return each.modulators.at(number - 1);
  FAIL("no control named " << control);
  return {};
}

} // namespace

TEST_CASE("mod length sets an LFO's length in beats or in milliseconds and mod phase its "
          "phase, and controls and view print them") {
  Song song;
  song.run("mod add Keys pan lfo");
  CHECK(song.run("mod length Keys pan 1 1/2.") == "Keys pan.mod1 length 1/2. beat\n");
  CHECK(song.run("mod phase Keys pan 1 270") == "Keys pan.mod1 phase 270 degrees\n");
  CHECK(song.run("controls Keys")
            .find("pan: 0, lane none, modulators mod1 lfo sine length 1/2. beat phase "
                  "270 degrees\n"
                  "pan.mod1.depth: 0, lane none, modulators none\n"
                  "pan.mod1.rate: 1 per length, lane none, modulators none\n") !=
        std::string::npos);
  CHECK(song.run("view").find(
            "    modulator number 1 kind lfo wave sine depth \"pan.mod1.depth\" "
            "rate \"pan.mod1.rate\" length \"1/2.\" unit beats amount 0.75 phase "
            "270\n") !=
        std::string::npos);
  auto lfo = modulatorOf(song.session, "pan", 1);
  CHECK(lfo.lengthUnit == "beats");
  CHECK(lfo.length == 0.75);
  CHECK(lfo.lengthWord == "1/2.");
  CHECK(lfo.phase == 270.0);

  CHECK(song.run("mod length Keys pan 1 350ms") == "Keys pan.mod1 length 350 ms\n");
  CHECK(song.run("controls Keys")
            .find("modulators mod1 lfo sine length 350 ms phase 270 degrees\n") !=
        std::string::npos);
  CHECK(song.run("view").find("rate \"pan.mod1.rate\" length \"350ms\" unit ms "
                              "amount 350 phase 270\n") != std::string::npos);
  lfo = modulatorOf(song.session, "pan", 1);
  CHECK(lfo.lengthUnit == "ms");
  CHECK(lfo.length == 350.0);
  CHECK(lfo.lengthWord == "350ms");
  // A follower and a controller have no length.
  song.run("mod add Keys pan follower");
  const auto follower = modulatorOf(song.session, "pan", 2);
  CHECK(follower.lengthUnit.empty());
  CHECK(follower.lengthWord.empty());

  // Every length of the list, as many beats as the test works out.
  for (const auto& listed : listedLengths()) {
    CAPTURE(listed.word);
    CHECK(song.run("mod length Keys pan 1 " + listed.word) ==
          "Keys pan.mod1 length " + listed.word +
              (listed.beats > 1 ? " beats\n" : " beat\n"));
    lfo = modulatorOf(song.session, "pan", 1);
    CHECK(lfo.lengthUnit == "beats");
    CHECK(lfo.length == listed.beats);
    CHECK(lfo.lengthWord == listed.word);
  }
  // Milliseconds from 10 to 60000, a fraction too, and the phase's two ends.
  for (const auto& [word, reply] : std::vector<std::pair<std::string, std::string>>{
           {"10ms", "10 ms"}, {"60000ms", "60000 ms"}, {"123.25ms", "123.25 ms"},
           {"0350ms", "350 ms"}}) {
    CAPTURE(word);
    CHECK(song.run("mod length Keys pan 1 " + word) == "Keys pan.mod1 length " + reply +
                                                          '\n');
  }
  CHECK(song.run("mod phase Keys pan 1 0") == "Keys pan.mod1 phase 0 degrees\n");
  CHECK(song.run("mod phase Keys pan 1 360") == "Keys pan.mod1 phase 360 degrees\n");
  CHECK(song.run("mod phase Keys pan 1 12.5") == "Keys pan.mod1 phase 12.5 degrees\n");
}

TEST_CASE("mod length and mod phase refuse what they cannot do and change nothing, and "
          "are no step of undo when they change nothing") {
  Song song("150", 2);
  song.run("mod add Keys pan lfo");
  song.run("mod add Keys pan follower");
  song.run("mod add Keys pan controller cc1");
  song.run("mod length Keys pan 1 1/4");
  const auto before = daw::projectSnapshot(song.project());
  const std::string lengths =
      "error: mod: a length is 1/8, 1/4, 1/2, 1, 2, 4, 8 or 16 beats, straight, dotted "
      "(1/2.) or triplet (1/2t), or 10 to 60000 milliseconds (350ms): ";
  std::vector<std::pair<std::string, std::string>> refused{
      {"mod length Keys pan 1",
       "error: usage: mod length <track> <control> <modulator> <length>\n"},
      {"mod length Keys pan 1 350 ms",
       "error: usage: mod length <track> <control> <modulator> <length>\n"},
      {"mod length Drums pan 1 1", "error: track: no track named Drums\n"},
      {"mod length Keys tilt 1 1", "error: control: Keys has no control named tilt\n"},
      {"mod length Keys pan one 1",
       "error: mod: a modulator is a number such as 2: one\n"},
      {"mod length Keys pan 4 1", "error: mod: Keys pan has no modulator 4\n"},
      {"mod length Keys pan 2 1",
       "error: mod: Keys pan.mod2 is a follower, which has no length\n"},
      {"mod length Keys pan 3 1",
       "error: mod: Keys pan.mod3 is a controller, which has no length\n"},
      {"mod phase Keys pan 1",
       "error: usage: mod phase <track> <control> <modulator> <degrees>\n"},
      {"mod phase Keys pan 2 90",
       "error: mod: Keys pan.mod2 is a follower, which has no phase\n"},
      {"mod phase Keys pan 3 90",
       "error: mod: Keys pan.mod3 is a controller, which has no phase\n"},
      {"mod phase Keys pan 4 90", "error: mod: Keys pan has no modulator 4\n"},
  };
  for (const char* word :
       {"1/3", "1/16", "32", "0.5", "3", "1/2d", "1/2T", "1/2..", "1/2.t", "3/4", "350",
        "350MS", "350 ms", "9ms", "9.99ms", "60001ms", "1e3ms", "-5ms", "+5ms", "nanms",
        "infms", "ms", ".5ms", "350ms ", "beats"})
    if (std::string(word).find(' ') == std::string::npos)
      refused.push_back(
          {"mod length Keys pan 1 " + std::string(word), lengths + word + '\n'});
  for (const char* degrees : {"-1", "360.5", "nan", "inf", "1e2", "+5", "90deg", ".5"})
    refused.push_back({"mod phase Keys pan 1 " + std::string(degrees),
                       std::string("error: mod: a phase is from 0 to 360 degrees: ") +
                           degrees + '\n'});
  for (const auto& [command, reply] : refused) {
    CAPTURE(command);
    CHECK(song.refused(command) == reply);
    CHECK(daw::projectSnapshot(song.project()) == before);
  }
  // A length and a phase the LFO already has change nothing and are no step
  // of undo.
  CHECK(song.run("mod length Keys pan 1 1/4") == "Keys pan.mod1 length 1/4 beat\n");
  CHECK(song.run("mod phase Keys pan 1 0") == "Keys pan.mod1 phase 0 degrees\n");
  CHECK(song.run("undo") == "undid mod length Keys pan 1 1/4\n");
  CHECK(song.run("undo") == "undid mod add Keys pan controller cc1\n");
}

TEST_CASE("undo and redo take mod length and mod phase back and make them again") {
  Song song("150", 2);
  song.run("mod add Keys pan lfo");
  std::vector<std::string> views{song.run("view")};
  std::vector<std::string> snapshots{daw::projectSnapshot(song.project())};
  const std::vector<std::string> commands{
      "mod length Keys pan 1 1/2.", "mod phase Keys pan 1 90",
      "mod length Keys pan 1 350ms", "mod length Keys pan 1 2t",
      "mod phase Keys pan 1 0"};
  for (const auto& command : commands) {
    song.run(command);
    views.push_back(song.run("view"));
    snapshots.push_back(daw::projectSnapshot(song.project()));
  }
  for (std::size_t i = commands.size(); i-- > 0;) {
    CAPTURE(commands[i]);
    CHECK(song.run("undo") == "undid " + commands[i] + '\n');
    CHECK(song.run("view") == views[i]);
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i]);
  }
  for (std::size_t i = 0; i < commands.size(); ++i) {
    CAPTURE(commands[i]);
    CHECK(song.run("redo") == "redid " + commands[i] + '\n');
    CHECK(song.run("view") == views[i + 1]);
  }
}

TEST_CASE("an LFO in beats stays on the beat through a tempo lane, and one in "
          "milliseconds keeps its own time, each heard on the grid frames its place "
          "works out to") {
  // A tempo lane held at 150 to bar 2, beat 4, then at 100: 19200 frames a
  // beat, then 28800 from frame 76800.
  const auto beatAt = [](std::uint64_t frame) {
    if (frame < 76800) return frame / 19200.0;
    return 4.0 + static_cast<double>(frame - 76800) / 28800.0;
  };
  const auto high = [](double cycles) { return cycles - std::floor(cycles) < 0.5; };
  struct Case {
    std::string length;
    std::string phase;
    std::function<bool(std::uint64_t)> muted;
  };
  // Each phase keeps the square's edges off the grid's frames, where a float's
  // rounding would pick the frame.
  const std::vector<Case> cases{
      // A dotted half beat: a cycle every 0.75 beats, whatever the tempo.
      {"1/2.", "10",
       [&](std::uint64_t g) { return high(beatAt(g) / 0.75 + 10.0 / 360); }},
      // A triplet beat, more than a quarter turn on.
      {"1t", "100",
       [&](std::uint64_t g) { return high(beatAt(g) / (2.0 / 3) + 100.0 / 360); }},
      // 350 ms: 16800 frames a cycle, through both tempos.
      {"350ms", "10", [&](std::uint64_t g) { return high(g / 16800.0 + 10.0 / 360); }},
      // 230.7 ms at a rate of 2, half a turn on: two cycles each 11073.6 frames.
      {"230.7ms", "180",
       [&](std::uint64_t g) { return high(g / 11073.6 * 2 + 0.5); }}};
  for (const auto& each : cases) {
    CAPTURE(each.length);
    Song song("150", 8);
    song.run("lane add tempo");
    song.run("point shape tempo 1 hold");
    song.run("point add tempo 2 100 hold");
    const auto reference = channel(song.keys(), 0);
    song.run("mod add Keys mute lfo");
    song.run("mod wave Keys mute 1 square");
    song.run("set Keys mute.mod1.depth 1");
    song.run("mod length Keys mute 1 " + each.length);
    song.run("mod phase Keys mute 1 " + each.phase);
    if (each.length == "230.7ms") song.run("set Keys mute.mod1.rate 2");
    const auto heard = channel(song.keys(), 0);
    checkMuteSquare(heard, reference, each.muted, 76800 + 4 * 28800 - kRamp - 2);
    sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
  }
}

TEST_CASE("an LFO in milliseconds sways at Play from a later bar, after a seek and on "
          "every pass of a loop as the bounce sways there, with a tempo lane and "
          "without") {
  // 150 beats a minute, 19200 frames a beat: bar 3 starts on frame 153600 of
  // the bounce and bar 4 on 230400, and a pass of a loop over bar 3 is 76800
  // frames. Under a tempo lane held at 150 to bar 2 and at 100 from there,
  // 28800 frames a beat, bar 3 starts on 192000 and bar 4 on 307200, and a
  // pass is 115200. A note in each bar, so each is heard alone from where
  // Play or a seek lands.
  struct Case {
    bool lane;
    std::size_t bar3, bar4, pass;
  };
  for (const auto& each : {Case{false, 153600, 230400, 76800},
                           Case{true, 192000, 307200, 115200}}) {
    CAPTURE(each.lane);
    Song song("150", 4);
    song.run("track mute Bass on");
    if (each.lane) {
      song.run("lane add tempo");
      song.run("point shape tempo 1 hold");
      song.run("point add tempo 2 100 hold");
    }
    song.run("clip new Keys 3 2 later");
    song.run("note add Keys later 3 4 60");
    song.run("note add Keys later 4 4 64");
    song.run("mod add Keys pan lfo");
    song.run("mod wave Keys pan 1 triangle");
    song.run("set Keys pan.mod1.depth 1");
    song.run("mod length Keys pan 1 350ms");
    song.run("mod phase Keys pan 1 40");
    const auto bounce = song.render();
    song.run("seek 3");
    song.run("play");
    song.steps(100); // 50000 frames into bar 3
    song.run("seek 4");
    song.steps(100);
    song.run("stop");
    auto heard = *song.heard;
    CHECK(apart(heard, 0, bounce, each.bar3, 50000) < 1e-6);
    CHECK(apart(heard, 50000, bounce, each.bar4, 50000) < 1e-6);
    // Bar 1 of the bounce, where the LFO is elsewhere in its wave, sways
    // otherwise.
    CHECK(apart(heard, 0, bounce, 0, 50000) > 0.01);

    // A loop over bar 3: every pass sways as the bounce does there.
    song.heard->clear();
    song.run("loop 3 4 on");
    song.run("seek 3");
    song.run("play");
    while (song.heard->size() < 2 * 3 * each.pass) song.steps(1);
    song.run("stop");
    heard = *song.heard;
    for (std::size_t pass = 0; pass < 3; ++pass) {
      CAPTURE(pass);
      CHECK(apart(heard, pass * each.pass, bounce, each.bar3, each.pass) < 1e-6);
    }
  }
}

TEST_CASE("the song bounces the same bytes at every block size with LFOs in beats and in "
          "milliseconds over a tempo lane, and after save and reopen") {
  Song song("127", 6);
  const auto still = song.render();
  for (const auto& command : std::vector<std::string>{
           "lane add tempo", "point add tempo 1:3 90", "point add tempo 2 140 curve 0.5",
           "mod add Keys pan lfo", "mod wave Keys pan 1 triangle",
           "set Keys pan.mod1.depth 0.8", "mod length Keys pan 1 1/4t",
           "mod phase Keys pan 1 33.5", "mod add Keys volume lfo",
           "set Keys volume.mod1.depth -12", "mod length Keys volume 1 350ms",
           "mod phase Keys volume 1 270", "mod add Keys pan.mod1.rate lfo",
           "set Keys pan.mod1.rate.mod1.depth 0.5",
           "mod length Keys pan.mod1.rate 1 123ms",
           "mod add Bass mute lfo", "mod wave Bass mute 1 square",
           "set Bass mute.mod1.depth 1", "mod length Bass mute 1 2."})
    song.run(command);
  const auto view = song.run("view");
  const auto sound = song.render(17);
  CHECK(sound != still);
  sameAtEveryBlockSize([&](std::uint32_t block) { return song.render(block); });
  CHECK(song.render(64) == sound);
  song.run("save " + song.folder.quoted("lengths.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("lengths.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == sound);
  CHECK(daw::renderSong(reopened.workspace(), 512).interleaved == sound);
  CHECK(daw::projectSnapshot(reopened.workspace()) ==
        daw::projectSnapshot(song.project()));
  auto& bare = reopened.workspace();
  stripAnnotations(bare, bare.graph(), {});
  CHECK(daw::renderSong(bare, 64).interleaved == sound);
}

TEST_CASE("a project saved before an LFO had a length opens with each LFO one beat long, "
          "bounces the bytes it did and saves them again") {
  Folder folder;
  folder.write("project.modular", fixture("before-lfo-length/project.modular"));
  folder.write("tone.sf2", fixture("before-automation/tone.sf2"));
  Session session;
  runOk(session, "open " + folder.quoted("project.modular"));
  CHECK(runOk(session, "problems") == "no problems\n");
  // Each rate counted cycles a beat, as each now counts them in a length of
  // one beat; a rate off the list's lengths stays a rate.
  CHECK(runOk(session, "controls Lead") ==
        "volume: 0 dB, lane none, modulators mod1 lfo triangle length 1 beat phase 0 "
        "degrees\n"
        "volume.mod1.depth: -6 dB, lane none, modulators none\n"
        "volume.mod1.rate: 0.25 per length, lane none, modulators none\n"
        "pan: 0, lane none, modulators mod1 lfo sine length 1 beat phase 0 degrees, "
        "mod2 lfo square length 1 beat phase 0 degrees\n"
        "pan.mod1.depth: 0.8, lane none, modulators none\n"
        "pan.mod1.rate: 1 per length, lane none, modulators mod1 lfo sine length 1 beat "
        "phase 0 degrees\n"
        "pan.mod1.rate.mod1.depth: 0.5 per length, lane none, modulators none\n"
        "pan.mod1.rate.mod1.rate: 2 per length, lane none, modulators none\n"
        "pan.mod2.depth: 0.3, lane none, modulators none\n"
        "pan.mod2.rate: 0.37 per length, lane on with 3 points, modulators none\n"
        "mute: off, lane none, modulators none\n" +
            std::string(kInstrumentControls));
  runOk(session, "bounce " + folder.quoted("again.wav"));
  CHECK(folder.read("again.wav") == fixture("before-lfo-length/bounce.wav"));
  runOk(session, "save");
  CHECK(folder.read("project.modular") == fixture("before-lfo-length/project.modular"));
  // Given a length, an LFO saves its second version.
  runOk(session, "mod length Lead pan 2 350ms");
  runOk(session, "save");
  const auto saved = folder.read("project.modular");
  const std::string text(saved.begin(), saved.end());
  CHECK(text.find("\"modular.lfo/2\"\nSETTINGS \"square ms 350 0\"") !=
        std::string::npos);
}

TEST_CASE("mod length and mod phase while playing are value changes: they build no "
          "Engine, and are heard from the next block") {
  const auto play = [](bool change) {
    Song song("150", 8);
    song.run("mod add Keys pan lfo");
    song.run("set Keys pan.mod1.depth 1");
    song.run("track mute Bass on");
    song.run("play");
    song.steps(20); // 10000 frames
    const auto built = song.session.enginesBuilt();
    if (change) {
      song.run("mod length Keys pan 1 350ms");
      song.run("mod phase Keys pan 1 180");
    }
    song.steps(40);
    CHECK(song.session.enginesBuilt() == built);
    song.run("stop");
    return *song.heard;
  };
  const auto changed = play(true);
  const auto plain = play(false);
  REQUIRE(changed.size() == plain.size());
  // The same up to the block the change came before, and not after it.
  CHECK(std::equal(changed.begin(), changed.begin() + 2 * 10000, plain.begin()));
  CHECK_FALSE(std::equal(changed.begin() + 2 * 10000, changed.begin() + 2 * 10500,
                         plain.begin() + 2 * 10000));
}

TEST_CASE("a lane on an LFO's rate keeps counting cycles in each length when the length "
          "turns from beats to milliseconds") {
  // At 120 beats a minute a beat is 500 ms, so one beat long and 500 ms long
  // sway alike, the rate's lane and all.
  const auto sway = [](const std::string& length) {
    Song song("120", 6);
    song.run("track mute Bass on");
    song.run("mod add Keys pan lfo");
    song.run("set Keys pan.mod1.depth 1");
    song.run("lane add Keys pan.mod1.rate");
    song.run("point add Keys pan.mod1.rate 2 3 hold");
    song.run("mod length Keys pan 1 " + length);
    CHECK(song.run("controls Keys")
              .find("pan.mod1.rate: 1 per length, lane on with 2 points, modulators "
                    "none\n") != std::string::npos);
    return channel(song.render(), 0);
  };
  const auto beats = sway("1");
  const auto time = sway("500ms");
  REQUIRE(beats.size() == time.size());
  double most = 0;
  for (std::size_t i = 0; i < beats.size(); ++i)
    most = std::max(most, double(std::abs(beats[i] - time[i])));
  CHECK(most < 1e-4);
}
