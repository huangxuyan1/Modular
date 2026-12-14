#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Bounce.h"
#include "Script.h"
#include "Session.h"
#include "ViewData.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The demo the automation claim stands on (ADR-0012; .scratch/automation/spec.md, the
// claim and its Testing Decisions 2 and 3). The falsifier's song, written here as a
// script of command lines over a soundfont and MIDI parts made here, runs through the
// real daw_cli and through the session at several block sizes and bounces the same
// bytes; each held point of its volume lane is heard from the frame its beat falls on,
// worked out here from the tempo lane; stripped of every annotation, or with its clip's
// pedal drawn as a lane instead, it bounces the same bytes. Every control `controls`
// lists takes a lane and a modulator through the same commands, each heard. And a
// script using every feature saves, and a fresh daw_cli prints the same view of it and
// bounces the same bytes. Every name is made up. The real daw_cli runs natively only,
// as in daw_cli_tests: the web build leaves out its bounce and the last case.
//
// Against a kernel that latches values per block again, the diff kept beside the spec
// (.scratch/automation/block-latched-kernel.diff), every case here but the last fails:
// the ticket records the run. It is part of no build.

using namespace modular;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-automation-demo-" + std::to_string(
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
  void write(const std::string& name, const std::string& text) const {
    std::ofstream out(path / name, std::ios::binary);
    out << text;
  }
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
  }
  // The file's text, each line ending in a line feed however it was written.
  std::string text(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    std::erase(text, '\r');
    return text;
  }
  std::vector<std::uint8_t> bytes(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

// A looping sine of 480 Hz at its own key under a release of about 10 ms, on presets
// 0:0 and 0:33: a pitch, a level and a place are each heard, and a released note is
// silent within a few tens of milliseconds.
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
  file.presets.push_back({"low tone", 33, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

miditest::Event controller(std::uint32_t tick, int number, int value) {
  return {tick,
          {0xb0, static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)}};
}

constexpr std::uint32_t kTicks = 480; // to a beat, as MidiTestFiles.h writes

// The number as the views print it: the shortest text that reads back as it.
std::string numberText(double value) {
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

// A beat typed as bar:beat in 4/4, where the songs here type their positions.
std::string positionOf(double beat) {
  const double bar = std::floor(beat / 4.0);
  return numberText(bar + 1.0) + ':' + numberText(beat - 4.0 * bar + 1.0);
}

// --- the falsifier's song ----------------------------------------------------------

// The sustain pedal of Keys' part, pressed twice: a value from a beat on.
struct Pedal {
  double beat;
  int value;
};
constexpr std::array<Pedal, 4> kPedal{{{1.5, 127}, {4.25, 0}, {6.75, 127}, {9.5, 0}}};

// Keys' part: a note on every beat of three bars, each 7/8 of a beat long and a step up
// a scale, under the pedal.
sf2test::Bytes keysPart() {
  constexpr int kScale[] = {60, 62, 64, 65, 67, 69, 71, 72};
  std::vector<miditest::Event> events;
  for (std::uint32_t beat = 0; beat < 12; ++beat) {
    const int key = kScale[beat % 8];
    events.push_back(miditest::noteOn(kTicks * beat, key, 90));
    events.push_back(miditest::noteOff(kTicks * beat + kTicks * 7 / 8, key));
  }
  for (const auto& pedal : kPedal)
    events.push_back(
        controller(static_cast<std::uint32_t>(pedal.beat * kTicks), 64, pedal.value));
  return miditest::midiFile(events, kTicks * 12);
}

// Bass's part: a note every other beat, each a beat and a half long.
sf2test::Bytes bassPart() {
  constexpr int kKeys[] = {36, 43, 41, 38, 36, 43};
  std::vector<miditest::Event> events;
  for (std::uint32_t note = 0; note < 6; ++note) {
    events.push_back(miditest::noteOn(2 * kTicks * note, kKeys[note], 110));
    events.push_back(miditest::noteOff(2 * kTicks * note + kTicks * 3 / 2, kKeys[note]));
  }
  return miditest::midiFile(events, kTicks * 12);
}

// A point of a tempo lane, and the shape of the segment leaving it.
struct TempoPoint {
  enum class Shape { Straight, Hold, Curve };
  double beat;
  double tempo;
  Shape shape;
  double tension;
};

// The tempo lane the song draws: from 160 bending down to 120 at bar 2:3, beat 6, up
// to 180 at bar 3:2, beat 9, and held there.
const std::vector<TempoPoint> kTempoLine{{0.0, 160.0, TempoPoint::Shape::Curve, 0.4},
                                         {6.0, 120.0, TempoPoint::Shape::Straight, 0.0},
                                         {9.0, 180.0, TempoPoint::Shape::Hold, 0.0}};

// The words of a tempo point's shape, as `point` takes them.
std::string shapeWords(const TempoPoint& point) {
  switch (point.shape) {
  case TempoPoint::Shape::Straight: return "straight";
  case TempoPoint::Shape::Hold: return "hold";
  case TempoPoint::Shape::Curve: return "curve " + numberText(point.tension);
  }
  return {};
}

// The lines drawing the tempo lane after `lane add tempo`, which opens it with one
// point at the hand-set tempo: the first point's shape, then each point after it.
std::string tempoLaneLines(const std::vector<TempoPoint>& line) {
  std::string lines = "point shape tempo 1 " + shapeWords(line.front()) + "\n";
  for (std::size_t i = 1; i < line.size(); ++i)
    lines += "point add tempo " + positionOf(line[i].beat) + ' ' +
             numberText(line[i].tempo) + ' ' + shapeWords(line[i]) + "\n";
  return lines;
}

// A held point of Keys' volume lane: the point before it holds, so its value is heard
// from the frame its own beat falls on. The lane's first two points are before them.
struct HeldPoint {
  int number;
  double beat;
  const char* value;
};
constexpr std::array<HeldPoint, 3> kHeldPoints{
    {{3, 5.375, "-3"}, {4, 8.625, "-inf"}, {5, 9.25, "-6"}}};

// The falsifier's song as the spec names it: a volume lane, a tempo curve, a pan LFO,
// a clip with a sustain pedal and an envelope follower. Keys plays its part under the
// pedal, with a volume lane and an LFO on its pan; Bass plays its part, ducked by a
// follower on its volume. The script writes its soundfont and its parts into the
// folder first. Lines only: no save and no bounce.
std::string falsifierSong(const Folder& folder) {
  const auto font = folder.write("tone.sf2", toneFont());
  std::string heldPoints;
  for (const auto& point : kHeldPoints)
    heldPoints += "point add Keys volume " + positionOf(point.beat) + ' ' + point.value +
                  " hold\n";
  return "# the falsifier's song\n"
         "new\n"
         "tempo " + numberText(kTempoLine.front().tempo) + "\n"
         "track add Keys " + font + "\n"
         "track add Bass " + font + " 33\n"
         "clip import Keys " + folder.write("keys.mid", keysPart()) + "\n"
         "clip import Bass " + folder.write("bass.mid", bassPart()) + "\n"
         "# a tempo curve\n"
         "lane add tempo\n" +
         tempoLaneLines(kTempoLine) +
         "# a volume lane: a ramp down to bar 1:3.5, then held points\n"
         "lane add Keys volume\n"
         "point add Keys volume 1:3.5 -9 hold\n" +
         heldPoints +
         "# a pan LFO\n"
         "mod add Keys pan lfo\n"
         "mod wave Keys pan 1 triangle\n"
         "set Keys pan.mod1.depth 0.6\n"
         "set Keys pan.mod1.rate 0.75\n"
         "# an envelope follower\n"
         "mod add Bass volume follower\n"
         "set Bass volume.mod1.depth -12\n"
         "mod attack Bass volume 1 3\n"
         "mod release Bass volume 1 80\n";
}

// --- running it -------------------------------------------------------------------

// The block sizes the session bounces in, odd and prime among them; daw_cli bounces in
// 512.
constexpr std::array<std::uint32_t, 5> kBlocks{17, 64, 97, 509, 4093};

Session::Options noDevice(std::uint32_t block) { return {block, {}, false}; }

// Runs a script in the session as daw_cli --script runs it, every command succeeding.
void runLines(Session& session, const std::string& script) {
  std::istringstream in(script);
  std::ostringstream out;
  const bool ran = daw::runScript(session, in, out);
  REQUIRE_MESSAGE(ran, out.str());
  REQUIRE_MESSAGE(out.str().find("error:") == std::string::npos, out.str());
}

std::string runOk(Session& session, const std::string& command) {
  const auto reply = session.run(command);
  REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
  return reply;
}

#ifdef DAW_CLI
// Runs the real daw_cli with these arguments, its output going to out.txt in the
// folder. Returns the exit status: zero or not.
int runCli(const Folder& folder, const std::string& arguments) {
  auto command = std::string("\"") + DAW_CLI + "\" " + arguments + " > " +
                 folder.quoted("out.txt") + " 2>&1";
#ifdef _WIN32
  // cmd.exe drops the first and last quote of a line that starts with one.
  command = '"' + command + '"';
#endif
  return std::system(command.c_str());
}
#endif

std::vector<float> render(Session& session, std::uint32_t block) {
  return daw::renderSong(session.workspace(), block).interleaved;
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

// How many annotations the graph holds at every depth.
std::size_t annotationsIn(const Workspace& workspace, const Graph& graph,
                          const GraphPath& path) {
  std::size_t count = 0;
  for (const auto id : graph.nodeIds()) {
    count += workspace.annotations(path, id).size();
    if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id))) {
      auto inner = path;
      inner.push_back(id);
      count += annotationsIn(workspace, supernode->inner(), inner);
    }
  }
  return count;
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

// --- where a beat is heard, worked out here ---------------------------------------

// The lane's tempo at a beat, as the spec draws a line: before the first point its
// tempo, after the last its tempo, on a point's beat the point's; between two, the
// first's tempo held, or a share of the way to the second's, x straight and
// (1 - e^(-k x)) / (1 - e^(-k)) curved, k being 6 times the tension.
double tempoOn(const std::vector<TempoPoint>& line, double beat) {
  std::size_t next = 0;
  while (next < line.size() && line[next].beat <= beat) ++next;
  if (next == 0) return line.front().tempo;
  const auto& from = line[next - 1];
  if (next == line.size() || from.shape == TempoPoint::Shape::Hold) return from.tempo;
  const auto& to = line[next];
  const double x = (beat - from.beat) / (to.beat - from.beat);
  const double k = 6.0 * from.tension;
  const double share = from.shape == TempoPoint::Shape::Curve
                           ? (1.0 - std::exp(-k * x)) / (1.0 - std::exp(-k))
                           : x;
  return from.tempo + (to.tempo - from.tempo) * share;
}

// (stream frame, beat, tempo) of one tempo anchor.
struct Anchor {
  std::uint64_t frame = 0;
  double beat = 0.0;
  double tempo = 0.0;
};

// The anchors a tempo lane plays from beat 0 on frame 0, as the spec words its steps
// (the tempo lane's tests write the same rule): every point on the frame its beat falls
// on under the anchor before it, as a clip rounds it, at its beat exactly; inside a
// straight or curved segment between two different tempos, every 48th frame (the grid
// at 48 kHz), at the beat that frame falls on and the lane's tempo there; a point
// first on a frame they share.
std::vector<Anchor> tempoSteps(const std::vector<TempoPoint>& line) {
  std::uint64_t frame = 0;
  double beat = 0.0;
  double tempo = tempoOn(line, beat);
  std::vector<Anchor> steps{{frame, beat, tempo}};
  for (;;) {
    const double perBeat = 48000.0 * 60.0 / tempo;
    std::size_t next = 0;
    while (next < line.size() && line[next].beat <= beat) ++next;
    if (next == line.size()) return steps;
    const double ahead = (line[next].beat - beat) * perBeat;
    std::uint64_t at = frame + static_cast<std::uint64_t>(std::llround(ahead));
    double atBeat = line[next].beat;
    if (next > 0 && line[next - 1].shape != TempoPoint::Shape::Hold &&
        line[next - 1].tempo != line[next].tempo) {
      const std::uint64_t grid = (frame / 48 + 1) * 48;
      if (grid < at) {
        atBeat = beat + static_cast<double>(grid - frame) / perBeat;
        at = grid;
      }
    }
    tempo = tempoOn(line, atBeat);
    steps.push_back({at, atBeat, tempo});
    frame = at;
    beat = atBeat;
  }
}

// The frame a beat falls on under the anchors: the last one at or before it, and the
// beats after it in frames, rounded as a clip rounds them.
std::uint64_t frameOf(const std::vector<Anchor>& anchors, double beat) {
  const Anchor* in = nullptr;
  for (const auto& anchor : anchors)
    if (anchor.beat <= beat) in = &anchor;
  REQUIRE(in);
  return in->frame + static_cast<std::uint64_t>(
                         std::llround((beat - in->beat) * 48000.0 * 60.0 / in->tempo));
}

// --- every control ------------------------------------------------------------------

// The every-control song plays at 240 beats a minute, in stretches of a quarter of a
// beat, 3000 frames each. They start a 32nd of a beat, 375 frames, after the quarter
// beats, so each starts on an odd frame.
constexpr std::uint64_t kStretchFrames = 3000;
constexpr std::uint64_t kLeadFrames = 375;
constexpr std::uint32_t kStretchTicks = kTicks / 4;
constexpr std::uint32_t kLeadTicks = kTicks / 32;

// The first frame of stretch `k`.
std::uint64_t stretchFrame(std::uint32_t k) { return kLeadFrames + k * kStretchFrames; }

// Keys' part for it, `stretches` long: a low note held throughout; in each stretch the
// sustain pedal down for its first half, with two short notes let go under it, and up
// for its second half, with two more; and every other controller set away from where
// it rests from the start, so each controller's depth is heard.
sf2test::Bytes stretchesPart(std::uint32_t stretches) {
  constexpr int kBend = 8192 + 3000;
  std::vector<miditest::Event> events{controller(0, 1, 100), controller(0, 7, 60),
                                      controller(0, 10, 30), controller(0, 11, 90),
                                      {0, {0xe0, kBend & 0x7f, kBend >> 7}},
                                      {0, {0xd0, 100}}, miditest::noteOn(0, 48, 100)};
  constexpr auto kEighth = kStretchTicks / 8;
  for (std::uint32_t s = 0; s < stretches; ++s) {
    const auto at = kLeadTicks + kStretchTicks * s;
    events.push_back(controller(at, 64, 127));
    for (const auto& [key, from] : {std::pair{60, 0u}, {62, 2u}, {64, 4u}, {65, 6u}}) {
      if (from == 4) events.push_back(controller(at + 4 * kEighth, 64, 0));
      events.push_back(miditest::noteOn(at + from * kEighth, key, 90));
      events.push_back(miditest::noteOff(at + (from + 1) * kEighth, key));
    }
  }
  const auto end = kLeadTicks + kStretchTicks * stretches;
  events.push_back(miditest::noteOff(end, 48));
  return miditest::midiFile(events, end);
}

// Where stretch `k` starts, typed as bar:beat.
std::string stretchAt(std::uint32_t k) {
  return positionOf(static_cast<double>(kLeadTicks + kStretchTicks * k) / kTicks);
}

const daw::ControlView& controlNamed(const daw::ViewData& view, const std::string& name) {
  const auto& controls = view.tracks.at(0).controls;
  const auto found =
      std::find_if(controls.begin(), controls.end(),
                   [&](const auto& control) { return control.name == name; });
  REQUIRE(found != controls.end());
  REQUIRE(found->value);
  return *found;
}

// The control's hand-set value, typed as the views print it.
std::string handSet(const daw::ControlView& control) {
  if (control.flag) return *control.value >= 0.5 ? "on" : "off";
  return numberText(*control.value);
}

// Where a lane steps the control in its stretch, from the views' record of it alone:
// a flag's other state, or the low end of its range, or the high end where the hand
// set it at the low end.
std::string farFrom(const daw::ControlView& control) {
  if (control.flag) return *control.value >= 0.5 ? "off" : "on";
  return numberText(*control.value != control.low ? control.low : control.high);
}

#ifdef DAW_CLI
// The view text with the transport's timeline position left out.
std::string withoutPosition(std::string view) {
  const std::string field = " position ";
  const auto at = view.find(field);
  if (at == std::string::npos) return view;
  const auto end = view.find(' ', at + field.size());
  view.erase(at + field.size(), end - at - field.size());
  return view;
}
#endif

} // namespace

// --- the falsifier's song -----------------------------------------------------------

TEST_CASE("the falsifier's song bounces the same bytes through the real daw_cli and at "
          "every block size, each a fresh graph") {
  Folder folder;
  const auto song = falsifierSong(folder);
  std::vector<std::uint8_t> first;
#ifdef DAW_CLI
  folder.write("song.txt", song + "bounce " + folder.quoted("cli.wav") + "\n");
  const auto status = runCli(folder, "--script " + folder.quoted("song.txt"));
  const auto out = folder.text("out.txt");
  CAPTURE(out);
  REQUIRE(status == 0);
  first = folder.bytes("cli.wav");
  REQUIRE(first.size() > 44);
#endif
  for (const auto block : kBlocks) {
    CAPTURE(block);
    Session session(noDevice(block));
    const auto wav = "block-" + std::to_string(block) + ".wav";
    runLines(session, song + "bounce " + folder.quoted(wav) + "\n");
    if (first.empty()) first = folder.bytes(wav);
    CHECK(folder.bytes(wav) == first);
  }
  // It sounds, and longer than its three bars would last at its fastest tempo.
  REQUIRE(first.size() > 44 + 4 * (12 * 48000 * 60 / 180));
  CHECK(std::any_of(first.begin() + 44, first.end(), [](auto b) { return b != 0; }));
}

TEST_CASE("each held point of the falsifier's volume lane is heard from the frame its "
          "beat falls on, worked out from the tempo lane") {
  Folder folder;
  Session session(noDevice(97));
  runLines(session, falsifierSong(folder));
  // The first held point falls inside the tempo's curve, the second inside its straight
  // ramp and the third where it holds at 180: each one's frame comes from every tempo
  // step before it.
  const auto anchors = tempoSteps(kTempoLine);
  REQUIRE(anchors.size() > 100);
  for (const std::uint32_t block : {97u, 509u}) {
    CAPTURE(block);
    const auto heard = render(session, block);
    for (const auto& point : kHeldPoints) {
      CAPTURE(point.number);
      // Without the point, the one before it holds on: the two differ from its frame.
      runOk(session, "point remove Keys volume " + std::to_string(point.number));
      const auto without = render(session, block);
      runOk(session, "undo");
      const auto changed = firstDifference(heard, without);
      REQUIRE(changed);
      CHECK(*changed == frameOf(anchors, point.beat));
      // At the song's first tempo alone, 18000 frames a beat, it would be elsewhere.
      CHECK(*changed != static_cast<std::uint64_t>(std::llround(point.beat * 18000)));
    }
  }
}

TEST_CASE("the falsifier's song stripped of every annotation bounces the same bytes") {
  Folder folder;
  Session session(noDevice(509));
  runLines(session, falsifierSong(folder) + "bounce " + folder.quoted("dressed.wav") +
                        "\n");
  const auto dressed = render(session, 509);
  auto& project = session.workspace();
  // The project holds annotations, and every one is taken off.
  CHECK(annotationsIn(project, project.graph(), {}) > 0);
  stripAnnotations(project, project.graph(), {});
  REQUIRE(annotationsIn(project, project.graph(), {}) == 0);
  CHECK(render(session, 97) == dressed);
  runOk(session, "bounce " + folder.quoted("bare.wav"));
  CHECK(folder.bytes("bare.wav") == folder.bytes("dressed.wav"));
}

TEST_CASE("the clip's pedal, and the same pedal drawn as a sustain lane with the clip's "
          "controller modulation removed, bounce the same bytes") {
  Folder folder;
  Session session(noDevice(509));
  runLines(session, falsifierSong(folder) + "bounce " + folder.quoted("clip.wav") + "\n");
  const auto fromClip = render(session, 509);
  // The pedal reaches the instrument only by its modulation's wire: without the wire
  // the clip's pedal is not heard, and taking its messages away then changes nothing.
  runOk(session, "mod remove Keys instrument.sustain 1");
  const auto unwired = render(session, 509);
  CHECK(unwired != fromClip);
  runOk(session, "controller remove Keys keys cc64 1-4");
  CHECK(render(session, 509) == unwired);
  // The pedal's own messages, drawn on the lane a hand would draw them on.
  runOk(session, "lane add Keys instrument.sustain");
  for (const auto& pedal : kPedal)
    runOk(session, "point add Keys instrument.sustain " + positionOf(pedal.beat) +
                       (pedal.value ? " on" : " off"));
  CHECK(render(session, 97) == fromClip);
  CHECK(render(session, 17) == fromClip);
  runOk(session, "bounce " + folder.quoted("lane.wav"));
  CHECK(folder.bytes("lane.wav") == folder.bytes("clip.wav"));
}

// --- every control (Q21) ------------------------------------------------------------

TEST_CASE("every control `controls` lists takes a lane and a modulator through the same "
          "commands, each heard in a stretch of the song of its own, the same at several "
          "block sizes") {
  // Keys is given one modulator of each kind, then the controls `controls` lists are
  // read. In one song, each control in turn gets a lane that steps it far in a stretch
  // of its own, then an LFO whose square swings it far in the next, by a lane on the
  // LFO's depth. Both go back to what they were at their stretch's end. So nothing done
  // to a control before can hide what is done to another now, wherever it sits in the
  // list, and each bounce first differs from the one before it inside its stretch.
  Folder folder;
  Session session(noDevice(97));
  runOk(session, "tempo 240");
  runOk(session, "track add Keys " + folder.write("tone.sf2", toneFont()));
  for (const char* command :
       {"mod add Keys volume lfo", "set Keys volume.mod1.depth 3",
        "mod add Keys pan follower", "set Keys pan.mod1.depth 0.5",
        "mod add Keys pan controller cc1", "set Keys pan.mod2.depth 0.25"})
    runOk(session, command);
  std::vector<std::string> names;
  {
    std::istringstream lines(runOk(session, "controls Keys"));
    for (std::string line; std::getline(lines, line);)
      names.push_back(line.substr(0, line.find(": ")));
  }
  // The strip's three and the instrument's seven controls, the soundfont's controllers'
  // depths and the three modulators' own controls, at least.
  CHECK(names.size() >= 21);
  for (const char* name :
       {"volume", "volume.mod1.rate", "pan.mod1.depth", "pan.mod2.depth", "mute",
        "instrument.sustain", "instrument.sustain.mod1.depth"})
    CHECK(std::find(names.begin(), names.end(), name) != names.end());
  // A stretch to start with, then two for each control.
  const auto stretches = static_cast<std::uint32_t>(1 + 2 * names.size());
  runOk(session,
        "clip import Keys " + folder.write("stretches.mid", stretchesPart(stretches)));

  // Each step renders at two block sizes, the pair changing from step to step.
  constexpr std::array<std::array<std::uint32_t, 2>, 3> kPairs{
      {{97, 509}, {64, 4093}, {17, 512}}};
  std::size_t step = 0;
  auto before = render(session, kPairs[0][0]);
  // Renders the song as the step left it and checks it against the render before.
  const auto checkHeardFirstIn = [&](std::uint32_t stretch) {
    const auto& blocks = kPairs[step++ % kPairs.size()];
    auto after = render(session, blocks[0]);
    CHECK(render(session, blocks[1]) == after);
    const auto changed = firstDifference(before, after);
    REQUIRE(changed);
    CHECK(*changed >= stretchFrame(stretch));
    CHECK(*changed < stretchFrame(stretch + 1));
    before = std::move(after);
  };
  // A held point on the lane of a control, from the start of a stretch.
  const auto holdFrom = [&](const std::string& control, std::uint32_t stretch,
                            const std::string& value) {
    runOk(session, "point add Keys " + control + ' ' + stretchAt(stretch) + ' ' + value +
                       " hold");
  };
  for (std::size_t i = 0; i < names.size(); ++i) {
    const auto& name = names[i];
    CAPTURE(name);
    const auto view = session.view();
    const auto& control = controlNamed(view, name);
    const auto stretch = static_cast<std::uint32_t>(1 + 2 * i);
    // A lane, at the hand-set value but in its stretch.
    runOk(session, "lane add Keys " + name);
    if (!control.flag) runOk(session, "point shape Keys " + name + " 1 hold");
    holdFrom(name, stretch, farFrom(control));
    holdFrom(name, stretch + 1, handSet(control));
    checkHeardFirstIn(stretch);
    // An LFO, its square swinging the control far and fast in the next stretch alone.
    const auto added = runOk(session, "mod add Keys " + name + " lfo");
    const auto prefix = "added lfo " + name + ".mod";
    REQUIRE(added.rfind(prefix, 0) == 0);
    const auto number =
        added.substr(prefix.size(), added.find(' ', prefix.size()) - prefix.size());
    const auto modulator = name + ".mod" + number;
    runOk(session, "mod wave Keys " + name + ' ' + number + " square");
    runOk(session, "set Keys " + modulator + ".rate 16");
    runOk(session, "lane add Keys " + modulator + ".depth");
    runOk(session, "point shape Keys " + modulator + ".depth 1 hold");
    holdFrom(modulator + ".depth", stretch + 1, "64");
    holdFrom(modulator + ".depth", stretch + 2, "0");
    checkHeardFirstIn(stretch + 1);
  }
  // Every control listed holds its lane and its LFO.
  const auto listed = '\n' + runOk(session, "controls Keys");
  for (const auto& name : names) {
    CAPTURE(name);
    const auto at = listed.find('\n' + name + ": ");
    REQUIRE(at != std::string::npos);
    const auto line = listed.substr(at + 1, listed.find('\n', at + 1) - at - 1);
    CHECK(line.find(", lane on with 3 points, modulators ") != std::string::npos);
    CHECK(line.find(" lfo square") != std::string::npos);
  }
}

// --- saved and reopened -------------------------------------------------------------

#ifdef DAW_CLI
TEST_CASE("a script using every feature saves and prints view, and a fresh daw_cli "
          "opening the file prints it again, byte for byte but the timeline position, "
          "and bounces the same bytes") {
  Folder folder;
  // The falsifier's song, then time signatures, which move nothing heard; a lane a hand
  // overrides, a controller written into a clip and a controller modulation on a
  // strip's control, a lane on an instrument's control, and the timeline position
  // moved by a seek.
  const std::string everyFeature = "bounce " + folder.quoted("plain.wav") + "\n"
                            "signature 2 3/4\n"
                            "signature 3 6/8\n"
                            "bounce " + folder.quoted("signed.wav") + "\n"
                            "lane add Bass pan\n"
                            "point add Bass pan 2:2 -0.5\n"
                            "track pan Bass 0.25\n"
                            "controller add Bass bass cc1 1:2 90 2:1 20\n"
                            "mod add Bass pan controller cc1\n"
                            "set Bass pan.mod1.depth 0.4\n"
                            "lane add Keys instrument.pitch-bend\n"
                            "point add Keys instrument.pitch-bend 3:4 -1200 hold\n"
                            "seek 2:2\n"
                            "save " + folder.quoted("song.modular") + "\n"
                            "view\n"
                            "bounce " + folder.quoted("saved.wav") + "\n";
  folder.write("song.txt", falsifierSong(folder) + everyFeature);
  const auto status = runCli(folder, "--script " + folder.quoted("song.txt"));
  const auto built = folder.text("out.txt");
  CAPTURE(built);
  REQUIRE(status == 0);
  CHECK(folder.bytes("signed.wav") == folder.bytes("plain.wav"));
  const auto from = built.find("tempo 160\ntransport ");
  REQUIRE(from != std::string::npos);
  const auto to = built.find("bounced ", from);
  REQUIRE(to != std::string::npos);
  const auto printed = built.substr(from, to - from);
  // Every feature is in the view: the tempo lane and the time signatures, a lane and
  // an override, the modulators of each kind and their settings, and the controllers
  // in clips.
  for (const char* record :
       {"tempo-lane state on\n"
        "  point number 1 beat 0 value 160 shape curve tension 0.4\n",
        "signature bar 3 beat 7 numerator 6 denominator 8\n",
        "  control name \"volume\" units \"dB\" value 0 low -inf high 6\n"
        "    lane state on floor -96\n",
        "      point number 4 beat 8.625 value -inf shape hold tension 0\n",
        "  control name \"pan\" units \"\" value 0.25 low -1 high 1\n"
        "    lane state overridden floor -1\n",
        "    modulator number 1 kind lfo wave triangle depth \"pan.mod1.depth\"",
        "    modulator number 1 kind follower attack 3 release 80 depth",
        "    modulator number 1 kind controller controller cc1 "
        "depth \"pan.mod1.depth\"\n",
        "    lane state on floor -8192\n",
        "    controller name cc64 number 2 beat 4.25 value 0 channel 1\n",
        "    controller name cc1 number 2 beat 4 value 20 channel 1\n"}) {
    CAPTURE(record);
    CHECK(printed.find(record) != std::string::npos);
  }

  folder.write("reopen.txt", "view\nbounce " + folder.quoted("reopened.wav") + "\n");
  REQUIRE(runCli(folder, "--script " + folder.quoted("reopen.txt") + ' ' +
                             folder.quoted("song.modular")) == 0);
  const auto reopened = folder.text("out.txt");
  const auto opened = "opened " + (folder.path / "song.modular").string() + '\n';
  REQUIRE(reopened.rfind(opened, 0) == 0);
  const auto again =
      reopened.substr(opened.size(), reopened.find("bounced ") - opened.size());
  CHECK(withoutPosition(again) == withoutPosition(printed));
  CHECK(folder.bytes("reopened.wav") == folder.bytes("saved.wav"));
}
#endif
