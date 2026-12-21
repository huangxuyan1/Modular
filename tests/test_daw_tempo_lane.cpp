#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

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
#include <typeinfo>
#include <utility>
#include <vector>

#include "Bounce.h"
#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/Line.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The tempo lane (docs/daw.md, "The tempo lane") and the commands on it,
// `lane`, `points` and `point` naming `tempo`, and `tempo` overriding it,
// driven by command text as the prompt drives it: where each note lands at
// every block size, a loop over a tempo change, seconds and the bounce's
// length, the views, undo, save and reopen, editing while playing and the
// projects saved before it. Every frame a step or a note is expected on is
// worked out here from the tempo points. Every soundfont and MIDI file is built
// here or by the test helpers; every name is made up.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-tempo-lane-" + std::to_string(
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

// 480 ticks to a beat: one note per beat for `beats` beats, each half a beat.
sf2test::Bytes notes(int beats, int key) {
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

// --- what is heard, worked out here --------------------------------------------

LinePoint tempoAt(double beat, double tempo, LineShape shape = LineShape::Straight,
                  double tension = 0.0) {
  return {beat, tempo, shape, tension};
}

// (stream frame, beat, tempo) of one anchor heard.
struct Heard {
  std::uint64_t frame = 0;
  double beat = 0.0;
  double tempo = 0.0;
  bool operator==(const Heard&) const = default;
};

// The anchors a tempo lane plays from an anchor at `frame`, as the spec words
// the steps: the first anchor, then every point after its beat on its own
// beat's frame, as a clip rounds it, at its beat exactly; inside a straight or
// curved segment between two different tempos, every 48th frame counted from
// `frame` (the grid at 48 kHz), at the beat that frame falls on and the lane's
// tempo there; a point first on a frame they share.
std::vector<Heard> stepsFrom(const std::vector<LinePoint>& line, std::uint64_t frame,
                             double beat) {
  const double first = lineValueAt(line, beat, 0.0);
  std::vector<Heard> steps{{frame, beat, first}};
  double tempo = first;
  const std::uint64_t start = frame;
  for (;;) {
    const double perBeat = 48000.0 * 60.0 / tempo;
    std::size_t next = 0;
    while (next < line.size() && line[next].beat <= beat) ++next;
    if (next == line.size()) return steps;
    const double ahead = (line[next].beat - beat) * perBeat;
    std::uint64_t at = frame + static_cast<std::uint64_t>(std::llround(ahead));
    double atBeat = line[next].beat;
    if (next > 0 && line[next - 1].shape != LineShape::Hold &&
        line[next - 1].value != line[next].value) {
      const std::uint64_t grid = start + ((frame - start) / 48 + 1) * 48;
      if (grid < at) {
        atBeat = beat + static_cast<double>(grid - frame) / perBeat;
        at = grid;
      }
    }
    tempo = lineValueAt(line, atBeat, 0.0);
    steps.push_back({at, atBeat, tempo});
    frame = at;
    beat = atBeat;
  }
}

// The frame a clip sends a message at `beat` on, under the anchors heard: the
// last one at or before the beat.
std::uint64_t frameOf(const std::vector<Heard>& anchors, double beat) {
  const Heard* in = nullptr;
  for (const auto& anchor : anchors)
    if (anchor.beat <= beat) in = &anchor;
  REQUIRE(in);
  return in->frame +
         static_cast<std::uint64_t>(std::llround((beat - in->beat) * 48000.0 * 60.0 /
                                                 in->tempo));
}

// Logs the stream frame of every note-on reaching it: put beside a track's
// merge by a test, never by a command, and taken away before the next command,
// which saves the project to tell whether it changed.
class NoteOns : public Node {
public:
  explicit NoteOns(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Midi), "midi");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& event : ctx.eventsIn(in))
      if (event.as<MidiMsg>().isNoteOn())
        frames.push_back(ctx.blockStartFrame() + event.offset);
  }
  PortId in = kNoPort;
  std::vector<std::uint64_t> frames;
};

// Logs every anchor the transport sends the tracks.
class AnchorLog : public Node {
public:
  explicit AnchorLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& event : ctx.eventsIn(in)) {
      const auto anchor = event.as<TransportAnchor>();
      seen.push_back({anchor.kind, {ctx.blockStartFrame() + event.offset, anchor.beat,
                                    anchor.tempo}});
    }
  }
  PortId in = kNoPort;
  std::vector<std::pair<TransportAnchor::Kind, Heard>> seen;
};

// A log node wired into a graph of the project while it lives, and taken away
// with its wire after, so the project saves as it did.
template <class Log>
class Listening {
public:
  Listening(Graph& graph, NodeId source, PortId out)
      : graph_(graph), id_(graph.addNode<Log>()) {
    graph.connect(source, out, id_, log().in);
  }
  ~Listening() {
    graph_.disconnect(id_, log().in);
    graph_.removeNode(id_);
  }
  Listening(const Listening&) = delete;
  Listening& operator=(const Listening&) = delete;
  Log& log() { return static_cast<Log&>(graph_.node(id_)); }

private:
  Graph& graph_;
  NodeId id_;
};

// Two tracks on the tone font, each a note on every beat for 16 beats.
struct Song {
  Folder folder;
  Session session;
  std::string font = folder.write("tone.sf2", toneFont());
  explicit Song(const std::string& tempo = "120") {
    run("tempo " + tempo);
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("low.mid", notes(16, 48)));
    run("clip import Keys " + folder.write("high.mid", notes(16, 72)));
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

std::vector<float> renderAtEveryBlock(Song& song) {
  const auto first = song.render(kBlocks[0]);
  REQUIRE(!first.empty());
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(song.render(block) == first);
  }
  return first;
}

// The beats 0 to 15, where the songs' notes are.
std::vector<double> everyBeat() {
  std::vector<double> beats;
  for (int beat = 0; beat < 16; ++beat) beats.push_back(beat);
  return beats;
}

// The note-ons a bounce sends on Keys, at every block size, which must agree.
std::vector<std::uint64_t> noteOnsAtEveryBlock(Song& song) {
  auto& project = song.project();
  const auto track = song.track(1);
  auto& inner = static_cast<Supernode&>(project.graph().node(track)).inner();
  const auto clip = daw::clipsOf(project, track).at(0);
  Listening<NoteOns> listening(inner, clip,
                               static_cast<ClipNode&>(inner.node(clip)).midi());
  std::vector<std::uint64_t> first;
  for (const auto block : kBlocks) {
    CAPTURE(block);
    listening.log().frames.clear();
    daw::renderSong(project, block);
    if (first.empty()) first = listening.log().frames;
    CHECK(listening.log().frames == first);
  }
  return first;
}

} // namespace

// --- a new tempo lane ------------------------------------------------------------

TEST_CASE("lane add tempo opens a tempo lane at the hand-set tempo, and no sample "
          "changes") {
  Song song("127");
  const auto before = renderAtEveryBlock(song);
  CHECK(song.run("lane add tempo") == "added a lane to the tempo\n");
  CHECK(song.run("points tempo") == "1. bar 1:1, 127 bpm, straight\n");
  CHECK(song.run("tempo") == "tempo 127\n");
  CHECK(renderAtEveryBlock(song) == before);
  const auto& lane = song.session.view().transport.tempoLane;
  REQUIRE(lane);
  CHECK_FALSE(lane->overridden);
  REQUIRE(lane->points.size() == 1);
  CHECK(lane->points[0].value == 127.0);
  CHECK(lane->points[0].shape == daw::LanePointView::Shape::Straight);
}

// --- what is heard ----------------------------------------------------------------

TEST_CASE("a tempo ramp lands each note on the frame the steps put it, at every block "
          "size") {
  Song song;
  song.run("lane add tempo");
  // From 120 at bar 2 down to 90 at bar 4, then held there.
  CHECK(song.run("point add tempo 2 120") ==
        "added point 2 to the tempo at bar 2:1, 120 bpm\n");
  CHECK(song.run("point add tempo 4 90") ==
        "added point 3 to the tempo at bar 4:1, 90 bpm\n");
  CHECK(song.run("points tempo") ==
        "1. bar 1:1, 120 bpm, straight\n2. bar 2:1, 120 bpm, straight\n"
        "3. bar 4:1, 90 bpm, straight\n");
  const std::vector<LinePoint> line{tempoAt(0, 120), tempoAt(4, 120), tempoAt(12, 90)};
  const auto steps = stepsFrom(line, 0, 0.0);
  REQUIRE(steps.size() > 100);
  const auto heard = noteOnsAtEveryBlock(song);
  std::vector<std::uint64_t> expected;
  for (const double beat : everyBeat()) expected.push_back(frameOf(steps, beat));
  CHECK(heard == expected);
  // Before the ramp, every beat on 24000 frames; after it, on 32000.
  CHECK(heard[3] == 72000);
  CHECK(heard[4] == 96000);
  CHECK(heard[13] - heard[12] == 32000);
  CHECK(heard[15] - heard[14] == 32000);
  // The ramp itself takes about 60 * 8 / 30 * ln(120 / 90) seconds.
  const double ramp = (heard[12] - heard[4]) / 48000.0;
  CHECK(ramp == doctest::Approx(16.0 * std::log(120.0 / 90.0)).epsilon(0.002));
}

TEST_CASE("a held tempo segment steps only on its points, and a curved one bends the "
          "ramp") {
  Song song;
  song.run("lane add tempo");
  song.run("point add tempo 2 120");
  song.run("point add tempo 4 90");
  const auto straight = noteOnsAtEveryBlock(song);
  CHECK(song.run("point shape tempo 2 hold") ==
        "set point 2 of the tempo to hold\n");
  {
    Song held;
    held.run("lane add tempo");
    held.run("point add tempo 2 120 hold");
    held.run("point add tempo 4 90");
    const auto frames = noteOnsAtEveryBlock(held);
    // 120 until beat 12, then 90: 24000 frames a beat, then 32000.
    CHECK(frames[12] == 288000);
    CHECK(frames[13] == 320000);
  }
  CHECK(song.run("point shape tempo 2 curve -0.5") ==
        "set point 2 of the tempo to curve -0.5\n");
  CHECK(song.run("points tempo") ==
        "1. bar 1:1, 120 bpm, straight\n2. bar 2:1, 120 bpm, curve -0.5\n"
        "3. bar 4:1, 90 bpm, straight\n");
  const std::vector<LinePoint> curve{tempoAt(0, 120),
                                     tempoAt(4, 120, LineShape::Curve, -0.5),
                                     tempoAt(12, 90)};
  const auto steps = stepsFrom(curve, 0, 0.0);
  const auto heard = noteOnsAtEveryBlock(song);
  for (std::size_t i = 0; i < heard.size(); ++i) {
    CAPTURE(i);
    CHECK(heard[i] == frameOf(steps, static_cast<double>(i)));
  }
  // Slow first: the curve keeps nearer 120 for longer than the straight ramp.
  CHECK(heard[12] < straight[12]);
}

// --- tempo and the override --------------------------------------------------------

TEST_CASE("tempo overrides the tempo lane until it is enabled again, and Play does not "
          "enable it") {
  Song song, plain("100");
  song.run("lane add tempo");
  song.run("point add tempo 2 120");
  song.run("point add tempo 4 90");
  const auto laned = renderAtEveryBlock(song);

  CHECK(song.run("tempo 100") == "tempo 100\n");
  CHECK(song.run("tempo") == "tempo 100\n");
  CHECK(song.session.view().transport.tempoLane->overridden);
  CHECK(renderAtEveryBlock(song) == plain.render(kBlocks[0]));
  CHECK(song.run("lane enable tempo") == "the tempo lane on\n");
  CHECK_FALSE(song.session.view().transport.tempoLane->overridden);
  CHECK(renderAtEveryBlock(song) == laned);
  CHECK(song.run("lane enable all") == "no lane is overridden\n");

  // A tempo equal to the hand-set one still overrides; enable all counts it.
  CHECK(song.run("tempo 100") == "tempo 100\n");
  CHECK(song.session.view().transport.tempoLane->overridden);
  song.run("lane add Keys volume");
  song.run("set Keys volume -3");
  CHECK(song.run("lane enable all") == "enabled 2 lanes\n");
  CHECK_FALSE(song.session.view().transport.tempoLane->overridden);
  // `tempo` that prints changes nothing.
  const auto snapshot = daw::projectSnapshot(song.project());
  song.run("tempo");
  CHECK(daw::projectSnapshot(song.project()) == snapshot);

  // Play does not enable an overridden lane again.
  Folder folder;
  Session player{Session::Options{
      500, [](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        struct Silent : daw::SoundDevice {
          std::string write(std::span<const float>, std::span<const float>) override {
            return {};
          }
        };
        return std::make_unique<Silent>();
      },
      true}};
  runOk(player, "track add Keys " + folder.write("tone.sf2", toneFont()));
  runOk(player, "clip import Keys " + folder.write("high.mid", notes(4, 72)));
  runOk(player, "lane add tempo");
  runOk(player, "tempo 90");
  for (int i = 0; i < 2; ++i) {
    runOk(player, "play");
    for (int s = 0; s < 5; ++s) REQUIRE(player.step());
    runOk(player, "stop");
    runOk(player, "seek 1");
  }
  CHECK(player.view().transport.tempoLane->overridden);
}

// --- a loop and a seek ---------------------------------------------------------------

namespace {

struct Sound {
  std::vector<float> left;
};

class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<Sound> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    return {};
  }

private:
  std::shared_ptr<Sound> heard_;
};

// The song played by hand, a block of 500 frames per step.
struct Player {
  std::shared_ptr<Sound> heard = std::make_shared<Sound>();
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
    run("clip import Bass " + folder.write("low.mid", notes(16, 48)));
    run("clip import Keys " + folder.write("high.mid", notes(16, 72)));
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
};

} // namespace

TEST_CASE("a loop over a tempo change plays each pass alike, sample for sample, at the "
          "tempo the lane gives there") {
  // The loop from bar 2 to bar 3, beats 4 to 8; the ramp inside it from bar
  // 2:3 to bar 2:4, 120 down to 80.
  Player player;
  player.run("lane add tempo");
  player.run("point add tempo 2:3 120");
  player.run("point add tempo 2:4 80 hold");
  player.run("loop 2 3 on");
  player.run("seek 2");
  player.run("play");
  player.steps(800);
  player.run("stop");

  // A pass, played from the loop's start on the stream's first frame.
  const std::vector<LinePoint> line{tempoAt(0, 120), tempoAt(6, 120),
                                    tempoAt(7, 80, LineShape::Hold)};
  const auto pass = stepsFrom(line, 0, 4.0);
  const auto length = frameOf(pass, 8.0);
  REQUIRE(3 * length < 800 * 500);
  // 2 beats at 120, a beat's ramp from 120 to 80, then a beat at 80.
  CHECK(length > 48000 + 24000 + 36000);
  CHECK(length < 48000 + 36000 + 36000);
  // The second pass and the third sound alike, sample for sample: each pass is
  // the length the steps give it, to the frame.
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() >= 3 * length);
  CHECK(std::vector<float>(heard.begin() + static_cast<std::ptrdiff_t>(length),
                           heard.begin() + static_cast<std::ptrdiff_t>(2 * length)) ==
        std::vector<float>(heard.begin() + static_cast<std::ptrdiff_t>(2 * length),
                           heard.begin() + static_cast<std::ptrdiff_t>(3 * length)));
}

TEST_CASE("seek into a tempo ramp while playing lands at the lane's tempo, and the beat "
          "heard goes on by its steps") {
  Player player;
  player.run("lane add tempo");
  player.run("point add tempo 2 120");
  player.run("point add tempo 4 90");
  player.run("play");
  player.steps(20);
  CHECK(player.run("seek 3") == "at bar 3:1\n");
  // The seek is heard from the next block on: from beat 8 at 105, halfway down
  // the ramp, stepping on the grid from its frame.
  const std::vector<LinePoint> line{tempoAt(0, 120), tempoAt(4, 120), tempoAt(12, 90)};
  const auto steps = stepsFrom(line, 0, 8.0);
  CHECK(steps[0].tempo == 105.0);
  const auto beatAfter = [&](std::uint64_t frames) {
    const Heard* in = &steps[0];
    for (const auto& step : steps)
      if (step.frame < frames) in = &step;
    return in->beat + static_cast<double>(frames - in->frame) /
                          (48000.0 * 60.0 / in->tempo);
  };
  std::size_t played = 0;
  for (const std::size_t blocks : {1u, 40u, 100u}) {
    CAPTURE(blocks);
    player.steps(blocks - played);
    played = blocks;
    REQUIRE(player.session.view().transport.position);
    CHECK(*player.session.view().transport.position ==
          doctest::Approx(beatAfter(blocks * 500)).epsilon(1e-12));
  }
  player.run("stop");
}

TEST_CASE("a seek into a tempo ramp lands at the lane's tempo, and steps on from there") {
  Song song;
  song.run("lane add tempo");
  song.run("point add tempo 2 120");
  song.run("point add tempo 4 90");
  // The project's own graph played as Play plays it, in blocks of 500 frames,
  // and sought to bar 3 while playing as `seek` seeks: the timer and the loop
  // node told the beat between two blocks.
  auto& project = song.project();
  const auto place = *daw::transportOf(project);
  auto& timer = daw::timerAt(project, place);
  auto& loop = *daw::loopAt(project, place);
  std::vector<std::pair<TransportAnchor::Kind, Heard>> seen;
  {
    Listening<AnchorLog> listening(project.graph(), place.node, place.out);
    timer.play();
    Engine engine(project.graph(), 48000.0, 500);
    for (int block = 0; block < 20; ++block) engine.process(500);
    timer.setPosition(8.0);
    loop.setPosition(8.0);
    for (int block = 0; block < 40; ++block) engine.process(500);
    seen = listening.log().seen;
  }
  timer.stop();
  timer.setPosition(0.0);
  // Before the seek, 120 held from the play-from at frame 0.
  REQUIRE(seen.size() > 10);
  CHECK(seen[0] == std::pair{TransportAnchor::Kind::PlayFrom, Heard{0, 0.0, 120.0}});
  // The seek, on the next block's first frame, halfway down the ramp: 105.
  CHECK(seen[1] == std::pair{TransportAnchor::Kind::PlayFrom, Heard{10000, 8.0, 105.0}});
  const std::vector<LinePoint> line{tempoAt(0, 120), tempoAt(4, 120), tempoAt(12, 90)};
  const auto steps = stepsFrom(line, 10000, 8.0);
  for (std::size_t i = 1; i < seen.size(); ++i) {
    CAPTURE(i);
    CHECK(seen[i].second == steps.at(i - 1));
    CHECK(seen[i].first == (i == 1 ? TransportAnchor::Kind::PlayFrom
                                    : TransportAnchor::Kind::Tempo));
  }
  CHECK(seen.back().second.frame > 29000 - 48);
}

// --- seconds and the bounce's length ------------------------------------------------

TEST_CASE("the views' seconds and the bounce's length follow the tempo lane") {
  Song song;
  // An empty clip of 4 bars at bar 5, so the song ends in silence at beat 32.
  song.run("clip new Keys 5 4 quiet");
  song.run("lane add tempo");
  song.run("point shape tempo 1 hold");
  song.run("point add tempo 3 60 hold");
  // 120 for 8 beats, then 60: bar 5 at 4 + 8 seconds; the song's end, beat 32,
  // at 4 + 24 seconds.
  const auto arrangement = song.run("arrangement");
  CHECK(arrangement.find("   2. #") != std::string::npos);
  CHECK(arrangement.find(" quiet: bar 5:1 at 12.000 s, 4 bars\n") != std::string::npos);
  CHECK(arrangement.find(" high: bar 1:1 at 0.000 s, 4 bars\n") != std::string::npos);
  CHECK(song.run("bounce " + song.folder.quoted("held.wav"))
            .find("bounced 1344000 frames (28.000 s) to ") == 0);
  CHECK(daw::secondsAt(song.session.view(), 16.0) == 12.0);
  // Several beats at once, in any order, as each alone.
  CHECK(daw::secondsAt(song.session.view(), std::vector<double>{16.0, 0.0, 9.0}) ==
        std::vector<double>{12.0, 0.0, 5.0});

  // A ramp: as the steps play it.
  song.run("point shape tempo 1 straight");
  const std::vector<LinePoint> line{tempoAt(0, 120), tempoAt(8, 60, LineShape::Hold)};
  const auto steps = stepsFrom(line, 0, 0.0);
  const double at = static_cast<double>(steps.back().frame) + 8 * 48000.0;
  CHECK(daw::secondsAt(song.session.view(), 16.0) == at / 48000.0);
  const auto frames = std::llround(steps.back().frame + 24 * 48000.0);
  CHECK(song.run("bounce " + song.folder.quoted("ramp.wav"))
            .find("bounced " + std::to_string(frames) + " frames (") == 0);
  CHECK(daw::renderSong(song.project()).frames == static_cast<std::uint64_t>(frames));

  // Overridden, the hand-set tempo's seconds.
  song.run("tempo 96");
  CHECK(song.run("arrangement").find(" quiet: bar 5:1 at 10.000 s, 4 bars\n") !=
        std::string::npos);
  CHECK(daw::secondsAt(song.session.view(), 16.0) == 10.0);
}

// --- the commands -----------------------------------------------------------------

TEST_CASE("point add, move, shape and remove edit the tempo lane's points by number, as "
          "a control lane's") {
  Song song;
  song.run("lane add tempo");
  CHECK(song.run("point add tempo 3 90 curve") ==
        "added point 2 to the tempo at bar 3:1, 90 bpm\n");
  CHECK(song.run("point add tempo 2:3 100.5 hold") ==
        "added point 2 to the tempo at bar 2:3, 100.5 bpm\n");
  CHECK(song.run("points tempo") ==
        "1. bar 1:1, 120 bpm, straight\n2. bar 2:3, 100.5 bpm, hold\n"
        "3. bar 3:1, 90 bpm, curve 0.5\n");
  CHECK(song.run("point move tempo 2,3 4 80") ==
        "moved 2 points of the tempo to bar 4:1, 80 bpm\n");
  CHECK(song.run("points tempo") ==
        "1. bar 1:1, 120 bpm, straight\n2. bar 4:1, 80 bpm, hold\n"
        "3. bar 4:3, 69.5 bpm, curve 0.5\n");
  CHECK(song.run("point shape tempo 1,3 curve -1") ==
        "set 2 points of the tempo to curve -1\n");
  CHECK(song.run("point remove tempo 2") == "removed point 2 from the tempo\n");
  CHECK(song.run("points tempo") ==
        "1. bar 1:1, 120 bpm, curve -1\n2. bar 4:3, 69.5 bpm, curve -1\n");
  CHECK(song.run("lane remove tempo") == "removed the lane from the tempo\n");
  CHECK_FALSE(song.session.view().transport.tempoLane);
  CHECK(song.run("tempo") == "tempo 120\n");
}

TEST_CASE("the tempo lane commands refuse what they cannot do and change nothing") {
  Song song;
  song.run("lane add tempo");
  song.run("point add tempo 2 90");
  const auto snapshot = daw::projectSnapshot(song.project());
  const auto view = song.run("view");
  for (const auto& [command, said] : std::vector<std::pair<std::string, std::string>>{
           {"lane add tempo", "lane: the tempo already has a lane"},
           {"lane add tempo now", "usage: lane add tempo"},
           {"lane remove tempo now", "usage: lane remove tempo"},
           {"lane enable tempo now", "usage: lane enable tempo"},
           {"points tempo now", "usage: points tempo"},
           {"point add tempo 3",
            "usage: point add tempo <position> <value> [straight|hold|curve [tension]]"},
           {"point add tempo 3 0", "tempo: must be from 1 to 1000: 0"},
           {"point add tempo 3 1001", "tempo: must be from 1 to 1000: 1001"},
           {"point add tempo 3 -inf", "tempo: must be from 1 to 1000: -inf"},
           {"point add tempo 3 fast", "tempo: must be from 1 to 1000: fast"},
           {"point add tempo 3 90 wavy",
            "point: a shape is straight, hold or curve: wavy"},
           {"point add tempo 3 90 curve 2", "tension: must be from -1 to 1: 2"},
           {"point move tempo 3 2", "point: the tempo has no point 3"},
           {"point move tempo 2 2 1000.5", "tempo: must be from 1 to 1000: 1000.5"},
           {"point move tempo 1,2 2 1",
            "point: the move would put a value outside the tempo's range"},
           {"point move tempo 1",
            "usage: point move tempo <points> <position> [value]"},
           {"point shape tempo 1", "usage: point shape tempo <points> "
                                   "straight|hold|curve [tension]"},
           {"point remove tempo 1,2",
            "point: a lane keeps at least one point: the tempo"},
           {"point remove tempo", "usage: point remove tempo <points>"},
       }) {
    CAPTURE(command);
    CHECK(song.refused(command) == "error: " + said + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshot);
  }
  CHECK(song.run("view") == view);

  song.run("lane remove tempo");
  const auto removed = daw::projectSnapshot(song.project());
  for (const auto* command : {"lane remove tempo", "lane enable tempo", "points tempo",
                              "point add tempo 2 90", "point remove tempo 1"}) {
    CAPTURE(command);
    CHECK(song.refused(command) == "error: lane: the tempo has no lane\n");
    CHECK(daw::projectSnapshot(song.project()) == removed);
  }
}

TEST_CASE("each tempo lane command is one step of undo and redo, and one that changes "
          "nothing is none") {
  Song song;
  std::vector<std::string> snapshots{daw::projectSnapshot(song.project())};
  const std::vector<std::string> commands{
      "lane add tempo",
      "point add tempo 2 100",
      "point add tempo 3 140 curve -0.5",
      "point move tempo 2,3 2:2 90",
      "point shape tempo 1 hold",
      "point remove tempo 2",
      "tempo 132",
      "lane enable tempo",
      "tempo 132",
      "lane enable all",
      "lane remove tempo",
  };
  for (const auto& command : commands) {
    song.run(command);
    snapshots.push_back(daw::projectSnapshot(song.project()));
    CHECK(snapshots.back() != snapshots[snapshots.size() - 2]);
  }
  for (const auto* same : {"tempo 132", "lane enable all"}) {
    CAPTURE(same);
    song.run(same);
    CHECK(daw::projectSnapshot(song.project()) == snapshots.back());
  }
  for (std::size_t i = commands.size(); i-- > 0;) {
    CAPTURE(commands[i]);
    CHECK(song.run("undo") == "undid " + commands[i] + '\n');
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i]);
  }
  for (std::size_t i = 0; i < commands.size(); ++i) {
    CAPTURE(commands[i]);
    song.run("redo");
    CHECK(daw::projectSnapshot(song.project()) == snapshots[i + 1]);
  }
}

TEST_CASE("a tempo lane command that changes nothing is no step of undo") {
  Song song;
  song.run("lane add tempo");
  song.run("point add tempo 3 140 curve -0.5");
  const auto snapshot = daw::projectSnapshot(song.project());
  for (const auto* same :
       {"lane enable tempo", "lane enable all", "point move tempo 1 1",
        "point shape tempo 2 curve -0.5", "point move tempo 2 3 140"}) {
    CAPTURE(same);
    song.run(same);
    CHECK(daw::projectSnapshot(song.project()) == snapshot);
  }
  CHECK(song.run("undo") == "undid point add tempo 3 140 curve -0.5\n");
}

TEST_CASE("help lists the tempo lane commands") {
  Session session;
  const auto help = session.run("help");
  for (const auto* usage :
       {"\nlane add|remove|enable tempo  ", "\npoints tempo  ",
        "\npoint add|move|shape|remove tempo ...  "}) {
    CAPTURE(usage);
    CHECK(help.find(usage) != std::string::npos);
  }
}

// --- the views ------------------------------------------------------------------

TEST_CASE("view prints the tempo lane and its points as new records after the "
          "transport's, and the view data holds them") {
  Song song;
  CHECK(song.run("view").find("tempo-lane") == std::string::npos);
  song.run("lane add tempo");
  song.run("point add tempo 2 90 hold");
  song.run("point shape tempo 1 curve 0.25");
  song.run("signature 3 3/4");
  const auto view = song.run("view");
  CHECK(view.find("signature bar 3 beat 8 numerator 3 denominator 4\n"
                  "tempo-lane state on\n"
                  "  point number 1 beat 0 value 120 shape curve tension 0.25\n"
                  "  point number 2 beat 4 value 90 shape hold tension 0\n"
                  "track ") != std::string::npos);
  song.run("tempo 100");
  CHECK(song.run("view").find("tempo 100\n") == 0);
  CHECK(song.run("view").find("tempo-lane state overridden\n") != std::string::npos);
  const auto data = song.session.view();
  REQUIRE(data.transport.tempoLane);
  const auto& lane = *data.transport.tempoLane;
  CHECK(lane.overridden);
  REQUIRE(lane.points.size() == 2);
  CHECK(lane.points[0].number == 1);
  CHECK(lane.points[0].shape == daw::LanePointView::Shape::Curve);
  CHECK(lane.points[0].tension == 0.25);
  CHECK(lane.points[1].beat == 4.0);
  CHECK(lane.points[1].value == 90.0);
  CHECK(daw::laneValueAt(lane, 4.0) == 90.0);
}

// --- save and reopen --------------------------------------------------------------

TEST_CASE("the tempo lane and its override survive save and reopen") {
  Song song;
  song.run("lane add tempo");
  song.run("point add tempo 2 100 curve -0.75");
  song.run("point add tempo 3:2.5 140 hold");
  const auto heard = renderAtEveryBlock(song);
  const auto view = song.run("view");
  const auto points = song.run("points tempo");
  song.run("save " + song.folder.quoted("tempo.modular"));
  song.run("tempo 77");
  song.run("save " + song.folder.quoted("overridden.modular"));

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("tempo.modular"));
  CHECK(runOk(reopened, "view") == view);
  CHECK(runOk(reopened, "points tempo") == points);
  CHECK(daw::renderSong(reopened.workspace(), 97).interleaved == heard);
  runOk(reopened, "open " + song.folder.quoted("overridden.modular"));
  CHECK(reopened.view().transport.tempoLane->overridden);
  CHECK(runOk(reopened, "tempo") == "tempo 77\n");
  CHECK(runOk(reopened, "lane enable tempo") == "the tempo lane on\n");
  CHECK(daw::renderSong(reopened.workspace(), 509).interleaved == heard);
}

// --- editing while playing ----------------------------------------------------------

TEST_CASE("while playing, the tempo lane and its points are value changes: they build "
          "no Engine") {
  Player player;
  player.run("play");
  const auto built = player.session.enginesBuilt();
  player.steps(20);
  CHECK(player.run("lane add tempo") == "added a lane to the tempo\n");
  player.steps(3);
  player.run("point add tempo 1:3 90");
  player.steps(3);
  player.run("point move tempo 2 2 80");
  player.run("point shape tempo 1 curve 0.5");
  player.steps(3);
  player.run("tempo 100");
  player.steps(3);
  player.run("lane enable tempo");
  player.run("point remove tempo 2");
  player.steps(3);
  player.run("lane remove tempo");
  player.steps(3);
  CHECK(player.session.enginesBuilt() == built);
  // Stop releases the Engine, and a fresh one runs on (test_daw_playback.cpp).
  player.run("stop");
}

// --- projects saved before the tempo lane ---------------------------------------------

TEST_CASE("the project saved before automation opens with no tempo lane, bounces the "
          "bytes it did, and saves its own bytes after undo") {
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  Session session;
  runOk(session, "open " + folder.quoted("project.modular"));
  CHECK_FALSE(session.view().transport.tempoLane);
  CHECK(session.run("points tempo") == "error: lane: the tempo has no lane\n");
  CHECK(runOk(session, "view").find("tempo-lane") == std::string::npos);
  runOk(session, "bounce " + folder.quoted("opened.wav"));
  CHECK(folder.read("opened.wav") == fixture("before-automation/bounce.wav"));
  CHECK(runOk(session, "lane add tempo") == "added a lane to the tempo\n");
  runOk(session, "bounce " + folder.quoted("laned.wav"));
  CHECK(folder.read("laned.wav") == fixture("before-automation/bounce.wav"));
  runOk(session, "point add tempo 1:3 70");
  runOk(session, "bounce " + folder.quoted("pointed.wav"));
  CHECK(folder.read("pointed.wav") != fixture("before-automation/bounce.wav"));
  CHECK(runOk(session, "undo") == "undid point add tempo 1:3 70\n");
  CHECK(runOk(session, "undo") == "undid lane add tempo\n");
  runOk(session, "save");
  CHECK(folder.read("project.modular") == fixture("before-automation/project.modular"));
}

TEST_CASE("a bare timer from before the transport supernode gains one at its first "
          "tempo lane command, in one step of undo") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  const auto file =
      folder.write("old.mg", fixture("daw-project-before-transport.modular"));
  Session session;
  runOk(session, "open " + file);
  runOk(session, "bounce " + folder.quoted("before.wav"));
  const auto before = folder.read("before.wav");
  runOk(session, "save " + folder.quoted("opened.mg"));
  const auto opened = folder.read("opened.mg");
  const auto bare = [&] {
    for (const auto id : session.workspace().graph().nodeIds())
      if (typeid(session.workspace().graph().node(id)) == typeid(TimerNode)) return true;
    return false;
  };
  REQUIRE(bare());
  // Refused, they change nothing and upgrade nothing.
  CHECK(session.run("points tempo") == "error: lane: the tempo has no lane\n");
  CHECK(session.run("lane enable tempo") == "error: lane: the tempo has no lane\n");
  CHECK(session.run("lane enable all") == "no lane is overridden\n");
  CHECK(session.run("tempo 128") == "tempo 128\n");
  CHECK(bare());

  CHECK(runOk(session, "lane add tempo") == "added a lane to the tempo\n");
  CHECK_FALSE(bare());
  CHECK(runOk(session, "points tempo") == "1. bar 1:1, 128 bpm, straight\n");
  CHECK(runOk(session, "loop") == "loop bar 1:1 to bar 5:1, off\n");
  CHECK(runOk(session, "problems") == "no problems\n");
  runOk(session, "bounce " + folder.quoted("upgraded.wav"));
  CHECK(folder.read("upgraded.wav") == before);

  CHECK(runOk(session, "undo") == "undid lane add tempo\n");
  CHECK(bare());
  runOk(session, "save " + folder.quoted("undone.mg"));
  CHECK(folder.read("undone.mg") == opened);
}
