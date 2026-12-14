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
#include "modular/nodes/Line.h"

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
// bounces the same bytes. Every name is made up.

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

// --- the falsifier's song ----------------------------------------------------------

// The sustain pedal of Keys' part: (beat, value), pressed twice.
struct Pedal {
  double beat;
  int value;
  const char* position; // the beat as bar:beat, in 4/4
};
constexpr std::array<Pedal, 4> kPedal{{{1.5, 127, "1:2.5"}, {4.25, 0, "2:1.25"},
                                       {6.75, 127, "2:3.75"}, {9.5, 0, "3:2.5"}}};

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

// The tempo lane the song draws: from 160 bending down to 120 at bar 2:3, beat 6, up
// to 180 at bar 3:2, beat 9, and held there.
const std::vector<nodes::LinePoint> kTempoLine{
    {0.0, 160.0, nodes::LineShape::Curve, 0.4},
    {6.0, 120.0, nodes::LineShape::Straight, 0.0},
    {9.0, 180.0, nodes::LineShape::Hold, 0.0}};

// A held point of Keys' volume lane: the point before it holds, so its value is heard
// from the frame its own beat falls on.
struct HeldPoint {
  int number;
  double beat;
};
constexpr std::array<HeldPoint, 3> kHeldPoints{{{3, 5.375}, {4, 8.625}, {5, 9.25}}};

// The falsifier's song as the spec names it: a volume lane, a tempo curve, a pan LFO,
// a clip with a sustain pedal and an envelope follower. Keys plays its part under the
// pedal, with a volume lane and an LFO on its pan; Bass plays its part, ducked by a
// follower on its volume. The script writes its soundfont and its parts into the
// folder first. Lines only: no save and no bounce.
std::string falsifierSong(const Folder& folder) {
  const auto font = folder.write("tone.sf2", toneFont());
  return "# the falsifier's song\n"
         "new\n"
         "tempo 160\n"
         "track add Keys " + font + "\n"
         "track add Bass " + font + " 33\n"
         "clip import Keys " + folder.write("keys.mid", keysPart()) + "\n"
         "clip import Bass " + folder.write("bass.mid", bassPart()) + "\n"
         "# a tempo curve\n"
         "lane add tempo\n"
         "point shape tempo 1 curve 0.4\n"
         "point add tempo 2:3 120\n"
         "point add tempo 3:2 180 hold\n"
         "# a volume lane: a ramp down to bar 1:3.5, then held points\n"
         "lane add Keys volume\n"
         "point add Keys volume 1:3.5 -9 hold\n"
         "point add Keys volume 2:2.375 -3 hold\n"
         "point add Keys volume 3:1.625 -inf hold\n"
         "point add Keys volume 3:2.25 -6 hold\n"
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

// Odd and prime among them, and the 512 daw_cli bounces in.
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
std::vector<Anchor> tempoSteps(const std::vector<nodes::LinePoint>& line) {
  std::uint64_t frame = 0;
  double beat = 0.0;
  double tempo = nodes::lineValueAt(line, beat, 0.0);
  std::vector<Anchor> steps{{frame, beat, tempo}};
  for (;;) {
    const double perBeat = 48000.0 * 60.0 / tempo;
    std::size_t next = 0;
    while (next < line.size() && line[next].beat <= beat) ++next;
    if (next == line.size()) return steps;
    const double ahead = (line[next].beat - beat) * perBeat;
    std::uint64_t at = frame + static_cast<std::uint64_t>(std::llround(ahead));
    double atBeat = line[next].beat;
    if (next > 0 && line[next - 1].shape != nodes::LineShape::Hold &&
        line[next - 1].value != line[next].value) {
      const std::uint64_t grid = (frame / 48 + 1) * 48;
      if (grid < at) {
        atBeat = beat + static_cast<double>(grid - frame) / perBeat;
        at = grid;
      }
    }
    tempo = nodes::lineValueAt(line, atBeat, 0.0);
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

// The number as the views print it: the shortest text that reads back as it.
std::string numberText(double value) {
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

// The every-control song plays at 240 beats a minute, in stretches of a quarter of a
// beat: 3000 frames each.
constexpr std::uint64_t kStretchFrames = 3000;
constexpr std::uint32_t kStretchTicks = kTicks / 4;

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
    const auto at = kStretchTicks * s;
    events.push_back(controller(at, 64, 127));
    for (const auto& [key, from] : {std::pair{60, 0u}, {62, 2u}, {64, 4u}, {65, 6u}}) {
      if (from == 4) events.push_back(controller(at + 4 * kEighth, 64, 0));
      events.push_back(miditest::noteOn(at + from * kEighth, key, 90));
      events.push_back(miditest::noteOff(at + (from + 1) * kEighth, key));
    }
  }
  events.push_back(miditest::noteOff(kStretchTicks * stretches, 48));
  return miditest::midiFile(events, kStretchTicks * stretches);
}

// Where stretch `k` starts, typed as bar:beat in 4/4.
std::string stretchAt(std::uint32_t k) {
  return std::to_string(k / 16 + 1) + ':' + numberText((k % 16) / 4.0 + 1.0);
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

// The view text with the playhead's beat left out.
std::string withoutPlayhead(std::string view) {
  const std::string field = " position ";
  const auto at = view.find(field);
  if (at == std::string::npos) return view;
  const auto end = view.find(' ', at + field.size());
  view.erase(at + field.size(), end - at - field.size());
  return view;
}

} // namespace

// --- the falsifier's song -----------------------------------------------------------

TEST_CASE("the falsifier's song bounces the same bytes through the real daw_cli and at "
          "every block size, each a fresh graph") {
  Folder folder;
  const auto song = falsifierSong(folder);
  std::vector<std::uint8_t> first;
#ifdef DAW_CLI
  folder.write("song.txt", song + "bounce " + folder.quoted("cli.wav") + "\n");
  REQUIRE(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  const auto out = folder.text("out.txt");
  CAPTURE(out);
  CHECK(out.find("error:") == std::string::npos);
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
  // It sounds, and for longer than three bars at the slowest tempo it plays.
  CHECK(first.size() > 44 + 4 * (12 * 48000 * 60 / 180));
  CHECK(std::any_of(first.begin() + 44, first.end(), [](auto b) { return b != 0; }));
}

TEST_CASE("each held point of the falsifier's volume lane is heard from the frame its "
          "beat falls on, worked out from the tempo lane") {
  Folder folder;
  Session session(noDevice(97));
  runLines(session, falsifierSong(folder));
  const auto anchors = tempoSteps(kTempoLine);
  // The tempo moves under every held point but the last: none falls on a whole number
  // of frames from the start at one tempo.
  REQUIRE(anchors.size() > 100);
  const auto heard = render(session, 97);
  for (const auto& point : kHeldPoints) {
    CAPTURE(point.number);
    // Without the point, the one before it holds on: the two differ from its frame.
    runOk(session, "point remove Keys volume " + std::to_string(point.number));
    const auto without = render(session, 509);
    runOk(session, "undo");
    const auto frame = frameOf(anchors, point.beat);
    CAPTURE(frame);
    CHECK(firstDifference(heard, without) == frame);
  }
  // Worked out at one tempo instead, the last two would be heard elsewhere.
  CHECK(frameOf(anchors, kHeldPoints[1].beat) !=
        static_cast<std::uint64_t>(std::llround(kHeldPoints[1].beat * 48000 * 60 / 160)));
}

TEST_CASE("the falsifier's song stripped of every annotation bounces the same bytes") {
  Folder folder;
  Session session(noDevice(509));
  runLines(session, falsifierSong(folder) + "bounce " + folder.quoted("dressed.wav") +
                        "\n");
  const auto dressed = render(session, 509);
  auto& project = session.workspace();
  stripAnnotations(project, project.graph(), {});
  CHECK(render(session, 97) == dressed);
  session.run("bounce " + folder.quoted("bare.wav"));
  CHECK(folder.bytes("bare.wav") == folder.bytes("dressed.wav"));
}

TEST_CASE("the clip's pedal, and the same pedal drawn as a sustain lane with the clip's "
          "controller modulation removed, bounce the same bytes") {
  Folder folder;
  Session session(noDevice(509));
  runLines(session, falsifierSong(folder) + "bounce " + folder.quoted("clip.wav") + "\n");
  const auto fromClip = render(session, 509);
  // The pedal is heard: without it, the song bounces otherwise.
  runOk(session, "controller remove Keys keys cc64 1-4");
  CHECK(render(session, 509) != fromClip);
  // The pedal's own messages, drawn on the lane a hand would draw them on.
  runOk(session, "mod remove Keys instrument.sustain 1");
  runOk(session, "lane add Keys instrument.sustain");
  for (const auto& pedal : kPedal)
    runOk(session, std::string("point add Keys instrument.sustain ") + pedal.position +
                       (pedal.value ? " on" : " off"));
  CHECK(render(session, 97) == fromClip);
  CHECK(render(session, 17) == fromClip);
  session.run("bounce " + folder.quoted("lane.wav"));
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
  constexpr std::array<std::array<std::uint32_t, 2>, 2> kPairs{{{97, 509}, {64, 4093}}};
  std::size_t step = 0;
  auto before = render(session, kPairs[0][0]);
  const auto heardIn = [&](std::uint32_t stretch) {
    const auto& blocks = kPairs[step++ % kPairs.size()];
    auto after = render(session, blocks[0]);
    CHECK(render(session, blocks[1]) == after);
    const auto first = firstDifference(before, after);
    REQUIRE(first);
    CHECK(*first >= stretch * kStretchFrames);
    CHECK(*first < (stretch + 1) * kStretchFrames);
    before = std::move(after);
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
    runOk(session, "point add Keys " + name + ' ' + stretchAt(stretch) + ' ' +
                       farFrom(control) + " hold");
    runOk(session, "point add Keys " + name + ' ' + stretchAt(stretch + 1) + ' ' +
                       handSet(control) + " hold");
    heardIn(stretch);
    // An LFO, its square swinging the control far and fast in the next stretch alone.
    const auto added = runOk(session, "mod add Keys " + name + " lfo");
    const auto prefix = "added lfo " + name + ".mod";
    REQUIRE(added.rfind(prefix, 0) == 0);
    const auto number =
        added.substr(prefix.size(), added.find(' ', prefix.size()) - prefix.size());
    const auto depth = name + ".mod" + number + ".depth";
    runOk(session, "mod wave Keys " + name + ' ' + number + " square");
    runOk(session, "set Keys " + name + ".mod" + number + ".rate 16");
    runOk(session, "lane add Keys " + depth);
    runOk(session, "point shape Keys " + depth + " 1 hold");
    runOk(session, "point add Keys " + depth + ' ' + stretchAt(stretch + 1) + " 64 hold");
    runOk(session, "point add Keys " + depth + ' ' + stretchAt(stretch + 2) + " 0 hold");
    heardIn(stretch + 1);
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
          "opening the file prints it again, byte for byte but the playhead, and bounces "
          "the same bytes") {
  Folder folder;
  // The falsifier's song, then time signatures, which move nothing heard; a lane a hand
  // overrides, a controller written into a clip and a controller modulation on a
  // strip's control, a lane on an instrument's control, and the playhead moved.
  const std::string every = "bounce " + folder.quoted("plain.wav") + "\n"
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
  folder.write("song.txt", falsifierSong(folder) + every);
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
  CHECK(withoutPlayhead(again) == withoutPlayhead(printed));
  CHECK(folder.bytes("reopened.wav") == folder.bytes("saved.wav"));
}
#endif
