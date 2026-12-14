#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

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

#include "Bars.h"
#include "Bounce.h"
#include "ProjectFile.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Workspace.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The time signatures (docs/daw.md, "Time signatures"): the `signature`
// commands, the bars every typed position and every view reads through them,
// and the proof that a signature moves nothing on the timeline and changes
// nothing heard. Driven by command text as the prompt drives it. Every position
// expected below is worked out here from the signatures, not by the code under
// test. Every soundfont and MIDI file is built here or by the test helpers;
// every name is made up.

using namespace modular;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-signatures-" + std::to_string(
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
  std::string text(const std::string& name) const {
    const auto bytes = read(name);
    return {bytes.begin(), bytes.end()};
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

// 480 ticks to a beat: one note per beat for `beats` beats, half a beat long.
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

// The `view` text without its signature records: what a signature must never
// change.
std::string withoutSignatures(const std::string& view) {
  std::string kept;
  std::size_t from = 0;
  while (from < view.size()) {
    const auto end = view.find('\n', from) + 1;
    const auto line = view.substr(from, end - from);
    if (line.rfind("signature ", 0) != 0) kept += line;
    from = end;
  }
  return kept;
}

// A saved project with its timer's record as a timer in 4/4 alone saves it:
// what saving with signatures must differ from saving without, and nothing else.
std::string asFourFour(std::string saved) {
  const auto kind = saved.find("\"modular.timer/2\"\n");
  REQUIRE(kind != std::string::npos);
  saved.replace(kind, 17, "\"modular.timer/1\"");
  const auto content = saved.find("CONTENT \"", kind) + 9;
  saved.erase(content, saved.find('"', content) - content);
  return saved;
}

// Two tracks on the tone font, both playing, with a loop, so that nothing on
// the timeline is left out of what a signature must not move.
struct Song {
  Folder folder;
  Session session;
  std::string font = folder.write("tone.sf2", toneFont());
  Song() {
    run("tempo 150");
    run("track add Bass " + font + " 33");
    run("track add Keys " + font);
    run("clip import Bass " + folder.write("low.mid", notes(12, 48)) + " 1 low");
    run("clip import Keys " + folder.write("high.mid", notes(6, 72)) + " 3:2 high");
    run("clip new Keys 6 2 hook");
    run("note add Keys hook 6:3 1.5 67 90");
    run("note add Keys hook 7:2.5 0.5 71");
    run("clip trim Keys hook start 6:2");
    run("loop 2 4:3 on");
  }
  std::string run(const std::string& command) { return runOk(session, command); }
  Workspace& project() { return session.workspace(); }
  std::string refused(const std::string& command) { return session.run(command); }
};

constexpr char kFourFour[] = "bar 1: 4/4\n";

// A session's options to play by hand on a device that hears nothing.
Session::Options silentPlayer() {
  return Session::Options{
      500, [](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        struct Silent : daw::SoundDevice {
          std::string write(std::span<const float>, std::span<const float>) override {
            return {};
          }
        };
        return std::make_unique<Silent>();
      },
      true};
}

} // namespace

// --- the list ------------------------------------------------------------------

TEST_CASE("a new project is in 4/4 from bar 1, and signature lists it") {
  Session session;
  CHECK(runOk(session, "signature") == kFourFour);
  const auto view = session.view();
  REQUIRE(view.transport.signatures.size() == 1);
  CHECK(view.transport.signatures[0].bar == 1);
  CHECK(view.transport.signatures[0].beat == 0.0);
  CHECK(view.transport.signatures[0].numerator == 4);
  CHECK(view.transport.signatures[0].denominator == 4);
  CHECK(runOk(session, "view") ==
        "tempo 120\ntransport stopped position 0 loop off start 0 end 16\n"
        "signature bar 1 beat 0 numerator 4 denominator 4\n");
  CHECK(runOk(session, "undo") == "nothing to undo\n");
}

TEST_CASE("signature sets a change from a bar, and typed positions and printed bars "
          "read through 3/4, 6/8 and 7/8, each bar's beat its own") {
  Session session;
  // Bars 1 to 8 are 4/4, beats 0 to 32; 3/4 bars from beat 32: bar 13 is at 44;
  // 6/8 bars of 3 beats: bar 15 is at 50; 7/8 bars of 3.5 beats. A bar of 6/8
  // or 7/8 counts its beats in eighths, half a beat each.
  CHECK(runOk(session, "signature 9 3/4") == "bar 1: 4/4\nbar 9: 3/4\n");
  CHECK(runOk(session, "signature 13 6/8") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\n");
  CHECK(runOk(session, "signature 15:1 7/8") ==
        "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\nbar 15: 7/8\n");
  CHECK(runOk(session, "signature") ==
        "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\nbar 15: 7/8\n");

  const auto at = [&](const std::string& typed) {
    const auto reply = runOk(session, "seek " + typed);
    return std::pair{reply, *session.view().transport.position};
  };
  CHECK(at("8:4.5") == std::pair{std::string("at bar 8:4.5\n"), 31.5});
  CHECK(at("9") == std::pair{std::string("at bar 9:1\n"), 32.0});
  CHECK(at("10:3.5") == std::pair{std::string("at bar 10:3.5\n"), 37.5});
  CHECK(at("12:3.875") == std::pair{std::string("at bar 12:3.875\n"), 43.875});
  CHECK(at("13") == std::pair{std::string("at bar 13:1\n"), 44.0});
  CHECK(at("14:3.5") == std::pair{std::string("at bar 14:3.5\n"), 48.25});
  CHECK(at("14:6.5") == std::pair{std::string("at bar 14:6.5\n"), 49.75});
  CHECK(at("15") == std::pair{std::string("at bar 15:1\n"), 50.0});
  CHECK(at("16:4.25") == std::pair{std::string("at bar 16:4.25\n"), 55.125});
  CHECK(at("16:7.5") == std::pair{std::string("at bar 16:7.5\n"), 56.75});
  CHECK(at("100") == std::pair{std::string("at bar 100:1\n"), 50.0 + 85 * 3.5});
  CHECK(runOk(session, "status") == "bar 100:1, tempo 120, stopped\n");
  // A beat a hair before a bar line prints as that bar, to a thousandth.
  CHECK(runOk(session, "seek 9:3.9999") == "at bar 10:1\n");
  CHECK(runOk(session, "seek 13:6.9999") == "at bar 14:1\n");

  // A beat must lie in its own bar.
  for (const auto& [typed, beats] : std::vector<std::pair<std::string, std::string>>{
           {"8:5", "5"}, {"10:4", "4"}, {"14:7", "7"}, {"16:8", "8"}}) {
    CAPTURE(typed);
    const auto bar = typed.substr(0, typed.find(':'));
    CHECK(session.run("seek " + typed) == "error: position: bar " + bar +
                                              " holds beats from 1 to below " + beats +
                                              ": " + typed + '\n');
  }
  CHECK(session.run("seek 0") ==
        "error: position: must be a bar, or bar:beat, counted from 1: 0\n");

  const auto view = session.view();
  REQUIRE(view.transport.signatures.size() == 4);
  const std::vector<std::tuple<std::size_t, double, int, int>> expected{
      {1, 0.0, 4, 4}, {9, 32.0, 3, 4}, {13, 44.0, 6, 8}, {15, 50.0, 7, 8}};
  for (std::size_t i = 0; i < expected.size(); ++i) {
    CAPTURE(i);
    const auto& shown = view.transport.signatures[i];
    CHECK(std::tuple{shown.bar, shown.beat, shown.numerator, shown.denominator} ==
          expected[i]);
  }
  const auto text = runOk(session, "view");
  CHECK(text.find(" loop off start 0 end 16\n"
                  "signature bar 1 beat 0 numerator 4 denominator 4\n"
                  "signature bar 9 beat 32 numerator 3 denominator 4\n"
                  "signature bar 13 beat 44 numerator 6 denominator 8\n"
                  "signature bar 15 beat 50 numerator 7 denominator 8\n") !=
        std::string::npos);
}

TEST_CASE("a position's beat is the bar's own: an eighth in 6/8 and 7/8, a half note "
          "in 2/2, read and printed back as typed") {
  Session session;
  // 6/8 from bar 1, bars of 3 beats: bar 5 is at 12. 7/8 from bar 5, bars of 3.5
  // beats: bar 7 is at 19. 2/2 from bar 7, bars of 4 beats.
  CHECK(runOk(session, "signature 1 6/8") == "bar 1: 6/8\n");
  CHECK(runOk(session, "signature 5 7/8") == "bar 1: 6/8\nbar 5: 7/8\n");
  CHECK(runOk(session, "signature 7 2/2") == "bar 1: 6/8\nbar 5: 7/8\nbar 7: 2/2\n");
  const std::vector<std::pair<std::string, double>> positions{
      {"2:4", 4.5},     // the fourth eighth of bar 2, from beat 3
      {"2:4.5", 4.75},  // halfway through it
      {"2:6.75", 5.875},
      {"4:6.875", 11.9375},
      {"5:1", 12.0},
      {"5:7.5", 15.25},
      {"6:2", 16.0},
      {"7:2", 21.0},    // the second half note of bar 7
      {"7:2.5", 22.0},
      {"7:1.125", 19.25},
      {"8:2.75", 26.5},
  };
  for (const auto& [typed, beat] : positions) {
    CAPTURE(typed);
    CHECK(runOk(session, "seek " + typed) == "at bar " + typed + '\n');
    CHECK(*session.view().transport.position == beat);
    CHECK(runOk(session, "status") == "bar " + typed + ", tempo 120, stopped\n");
  }
  for (const auto& [typed, below] : std::vector<std::pair<std::string, std::string>>{
           {"2:7", "7"}, {"6:8", "8"}, {"7:3", "3"}}) {
    CAPTURE(typed);
    const auto bar = typed.substr(0, typed.find(':'));
    CHECK(session.run("seek " + typed) == "error: position: bar " + bar +
                                              " holds beats from 1 to below " + below +
                                              ": " + typed + '\n');
  }

  // Every 32nd note to the end of bar 9, a quarter of an eighth and a sixteenth
  // of a half note, prints and reads back to its beat: a half note prints to a
  // thousandth of a beat, finer than a thousandth of itself.
  const daw::Bars bars({{0.0, 6, 8}, {12.0, 7, 8}, {19.0, 2, 2}});
  for (double beat = 0.0; beat < bars.start(10); beat += 0.125) {
    CAPTURE(beat);
    CHECK(daw::parsePosition(daw::formatPosition(beat, bars), bars) == beat);
  }
  CHECK(daw::formatPosition(19.125, bars) == "7:1.0625");
  CHECK(daw::formatPosition(19.25, bars) == "7:1.125");
  CHECK(daw::formatPosition(12.125, bars) == "5:1.25");
  // A whole note, 4 beats, prints a 32nd note exactly too: bars of 3/1 are 12
  // beats.
  const daw::Bars whole({{0.0, 3, 1}});
  CHECK(daw::formatPosition(12.125, whole) == "2:1.03125");
  CHECK(daw::parsePosition("2:1.03125", whole) == 12.125);
  // A short bar of 2/2, 7 32nd notes long, ends on a whole step too: a beat a
  // hair before it is the next bar's first.
  const daw::Bars shortBar({{0.0, 2, 2}, {0.875, 4, 4}});
  CHECK(daw::formatPosition(0.8749, shortBar) == "2:1");
  CHECK(daw::formatPosition(0.75, shortBar) == "1:1.375");
}

TEST_CASE("a signature change reprints every position in the new bar's own beat and "
          "moves no beat") {
  Song song;
  song.run("lane add Keys volume");
  song.run("point add Keys volume 6:3 -6");
  song.run("controller add Keys high cc64 3:4.5 127");
  song.run("seek 6:3");
  const auto view = withoutSignatures(song.run("view"));
  // In 4/4 the hook's notes are at beats 22 and 25.5, the volume's second point
  // and the playhead at 22, the high clip's cc64 message at 11.5, the loop from 4
  // to 14, the high clip at 9 and the hook, its content from 1 beat in, at 21.
  const auto printed = [&] {
    const auto arrangement = song.run("arrangement");
    const auto from = [&](const std::string& name) {
      const auto at = arrangement.find(" " + name + ": bar ") + name.size() + 7;
      return arrangement.substr(at, arrangement.find('\n', at) - at);
    };
    return std::vector<std::string>{
        song.run("notes Keys hook"), song.run("points Keys volume"),
        song.run("controllers Keys high"), song.run("status"), song.run("loop"),
        from("high"), from("hook")};
  };
  // What `notes`, `points`, `controllers` and `status` print with their
  // positions as given.
  const auto lists = [](const std::string& first, const std::string& second,
                        const std::string& message) {
    return std::vector<std::string>{
        "1. bar " + first + ", 1.5 beats, key 67, velocity 90, channel 1\n2. bar " +
            second + ", 0.5 beats, key 71, velocity 100, channel 1\nno other messages\n",
        "1. bar 1:1, 0 dB, straight\n2. bar " + first + ", -6 dB, straight\n",
        "cc64: 1 message\n   1. bar " + message + ", value 127, channel 1\n",
        "bar " + first + ", tempo 150, stopped\n"};
  };
  const auto expected = [&](const std::string& first, const std::string& second,
                            const std::string& message,
                            const std::vector<std::string>& rest) {
    auto all = lists(first, second, message);
    all.insert(all.end(), rest.begin(), rest.end());
    return all;
  };
  // 6/8, bars of 3 beats: beat 22 is 1 beat, 2 eighths, into bar 8 at 21.
  song.run("signature 1 6/8");
  CHECK(printed() == expected("8:3", "9:4", "4:6",
                              {"loop bar 2:3 to bar 5:5, on\n", "4:1 at 3.600 s, 2 bars",
                               "8:1 at 8.400 s, 2.333 bars, content from 1:3"}));
  CHECK(withoutSignatures(song.run("view")) == view);
  // 2/2, bars of 4 beats in half notes: beat 22 is the second half of bar 6.
  song.run("signature 1 2/2");
  CHECK(printed() ==
        expected("6:2", "7:1.75", "3:2.75",
                 {"loop bar 2:1 to bar 4:2, on\n", "3:1.5 at 3.600 s, 1.5 bars",
                  "6:1.5 at 8.400 s, 1.75 bars, content from 1:1.5"}));
  CHECK(withoutSignatures(song.run("view")) == view);
  // 7/8, bars of 3.5 beats: beat 21 starts bar 7.
  song.run("signature 1 7/8");
  CHECK(printed() ==
        expected("7:3", "8:3", "4:3",
                 {"loop bar 2:2 to bar 5:1, on\n", "3:5 at 3.600 s, 1.714 bars",
                  "7:1 at 8.400 s, 2 bars, content from 1:3"}));
  CHECK(withoutSignatures(song.run("view")) == view);

  // A short bar of 2/2 counts its half notes: bars of 6 beats in 3/2 from bar 1
  // make bar 2, from 6 to the 3/4 change at 8, one half note long.
  Session session;
  runOk(session, "signature 1 2/2");
  runOk(session, "signature 3 3/4");
  CHECK(runOk(session, "signature 1 3/2") ==
        "bar 1: 3/2\nbar 3: 3/4, after a short bar of 1 beat\n");
  CHECK(runOk(session, "seek 2:1.5") == "at bar 2:1.5\n");
  CHECK(*session.view().transport.position == 7.0);
  CHECK(session.run("seek 2:2") ==
        "error: position: bar 2 holds beats from 1 to below 2: 2:2\n");
  // And exactly, when it is 7 32nd notes, 0.875 beats: bars of 7/32 put the 4/4
  // change at 0.875, and 2/2 from bar 1 leaves bar 1 that long.
  runOk(session, "signature remove 3");
  runOk(session, "signature 1 7/32");
  runOk(session, "signature 2 4/4");
  CHECK(runOk(session, "signature 1 2/2") ==
        "bar 1: 2/2\nbar 2: 4/4, after a short bar of 0.4375 beats\n");
  CHECK(runOk(session, "seek 1:1.25") == "at bar 1:1.25\n");
  CHECK(*session.view().transport.position == 0.5);
  CHECK(session.run("seek 1:1.4375") ==
        "error: position: bar 1 holds beats from 1 to below 1.4375: 1:1.4375\n");
}

TEST_CASE("every view prints bars through the signatures, its layout otherwise "
          "unchanged, and a new clip's bars are counted through them") {
  Folder folder;
  Session session;
  const auto font = folder.write("tone.sf2", toneFont());
  runOk(session, "track add Bass " + font + " 33");
  runOk(session, "signature 9 3/4");
  // Bar 9 is beat 32, bar 10 is 35, bar 11 is 38.
  CHECK(runOk(session, "clip new Bass 9 2 hook") ==
        "added clip hook to Bass at 9:1, 2 bars\n");
  // Bar 8 is 4 beats and bar 9 is 3: two bars from bar 8 are 7 beats.
  CHECK(runOk(session, "clip new Bass 8 2 across") ==
        "added clip across to Bass at 8:1, 2 bars\n");
  // Half a 3/4 bar is 1.5 beats.
  CHECK(runOk(session, "clip new Bass 12 1.5 half") ==
        "added clip half to Bass at 12:1, 1.5 bars\n");
  auto clips = session.view().tracks.at(0).clips;
  REQUIRE(clips.size() == 3);
  CHECK(clips[0].name == "across");
  CHECK(clips[0].start == 28.0);
  CHECK(clips[0].length == 7.0);
  CHECK(clips[1].start == 32.0);
  CHECK(clips[1].length == 6.0);
  CHECK(clips[2].start == 41.0);
  CHECK(clips[2].length == 4.5);

  CHECK(runOk(session, "note add Bass hook 10:2 1 60") ==
        "added a note to hook on Bass at 10:2, key 60\n");
  CHECK(runOk(session, "note move Bass hook 1 10:2.5") ==
        "moved note 1 of hook on Bass to 10:2.5\n");
  CHECK(session.view().tracks[0].clips[1].notes.at(0).start == 4.5);
  CHECK(runOk(session, "notes Bass hook") ==
        "1. bar 10:2.5, 1 beat, key 60, velocity 100, channel 1\nno other messages\n");
  CHECK(runOk(session, "clip trim Bass hook start 9:2") ==
        "trimmed clip hook on Bass: 9:2 to 11:1\n");
  CHECK(runOk(session, "clip move Bass half 11:3") ==
        "moved clip half on Bass to 11:3\n");
  CHECK(runOk(session, "clip copy Bass half 13") ==
        "copied clip half on Bass to Bass at 13:1\n");
  CHECK(runOk(session, "clip split Bass 4 13:2") == "split clip half on Bass at 13:2\n");
  // At tempo 120 a beat is half a second. The content offset of 1 beat reads
  // through the signatures from bar 1, which is 4/4.
  CHECK(runOk(session, "arrangement") ==
        "tempo 120\n"
        "1. #" + std::to_string(session.view().tracks[0].id) +
        " Bass: soundfont tone.sf2, preset 0:33\n" +
        "   1. #" + std::to_string(clips[0].id) +
        " across: bar 8:1 at 14.000 s, 2 bars\n" +
        "   2. #" + std::to_string(clips[1].id) +
        " hook: bar 9:2 at 16.500 s, 1.667 bars, content from 1:2\n" +
        "   3. #" + std::to_string(clips[2].id) +
        " half: bar 11:3 at 20.000 s, 1.5 bars\n" +
        "   4. #" + std::to_string(session.view().tracks[0].clips[3].id) +
        " half: bar 13:1 at 22.000 s, 0.333 bars\n" +
        "   5. #" + std::to_string(session.view().tracks[0].clips[4].id) +
        " half: bar 13:2 at 22.500 s, 1.167 bars, content from 1:2\n");

  CHECK(runOk(session, "loop 9 11 on") == "loop bar 9:1 to bar 11:1, on\n");
  CHECK(session.view().transport.loop->start == 32.0);
  CHECK(session.view().transport.loop->end == 38.0);
  CHECK(runOk(session, "seek 10:3") == "at bar 10:3\n");
  CHECK(runOk(session, "status") == "bar 10:3, tempo 120, stopped\n");
}

TEST_CASE("a clip's controller messages are typed and listed through the signatures, "
          "and a signature moves none") {
  Folder folder;
  Session session;
  runOk(session, "track add Bass " + folder.write("tone.sf2", toneFont()) + " 33");
  runOk(session, "signature 9 3/4");
  // Bar 9 is beat 32, bar 10 is 35: the clip's content begins at beat 32.
  runOk(session, "clip new Bass 9 2 hook");
  CHECK(runOk(session, "controller add Bass hook cc64 10:2 127") ==
        "added a cc64 message to hook on Bass at 10:2\n");
  CHECK(runOk(session, "controller add Bass hook pitch-bend 9:3.5 -2048 10:3 0") ==
        "added 2 pitch-bend messages to hook on Bass\n");
  CHECK(runOk(session, "controller move Bass hook cc64 1 10:3.5 100") ==
        "moved cc64 message 1 of hook on Bass to 10:3.5, value 100\n");
  const auto beats = [&] {
    std::vector<double> found;
    const auto view = session.view();
    for (const auto& message : view.tracks.at(0).clips.at(0).controllers)
      found.push_back(message.beat);
    return found;
  };
  // Beats 37.5, 34.5 and 37, from the content's start at 32.
  CHECK(beats() == std::vector<double>{5.5, 2.5, 5.0});
  CHECK(runOk(session, "controllers Bass hook") ==
        "cc64: 1 message\n   1. bar 10:3.5, value 100, channel 1\n"
        "pitch-bend: 2 messages\n   1. bar 9:3.5, value -2048, channel 1\n"
        "   2. bar 10:3, value 0, channel 1\n");
  CHECK(session.run("controller add Bass hook cc64 10:4 0") ==
        "error: position: bar 10 holds beats from 1 to below 4: 10:4\n");
  CHECK(session.run("controller add Bass hook cc64 8 0") ==
        "error: controller: a message must be from 9:1, where the clip's content "
        "begins: 8\n");

  // 7/8 from bar 1: bars of 3.5 beats to a bar 10 of half a beat, from 31.5; the
  // 3/4 change at beat 32 is bar 11, so beat 35 is bar 12.
  const auto view = withoutSignatures(runOk(session, "view"));
  runOk(session, "signature 1 7/8");
  CHECK(beats() == std::vector<double>{5.5, 2.5, 5.0});
  CHECK(withoutSignatures(runOk(session, "view")) == view);
  CHECK(runOk(session, "controllers Bass hook") ==
        "cc64: 1 message\n   1. bar 12:3.5, value 100, channel 1\n"
        "pitch-bend: 2 messages\n   1. bar 11:3.5, value -2048, channel 1\n"
        "   2. bar 12:3, value 0, channel 1\n");
}

// --- nothing moves -------------------------------------------------------------

TEST_CASE("a change keeps its beat when an earlier one changes, and nothing on the "
          "timeline moves") {
  Song song;
  const auto view = withoutSignatures(song.run("view"));
  // The hook clip starts at bar 6:2, beat 21: printed through the list.
  const auto hookLine = [&] {
    const auto text = song.run("arrangement");
    const auto at = text.find(" hook: bar ");
    REQUIRE(at != std::string::npos);
    return text.substr(at + 11, text.find(' ', at + 11) - at - 11);
  };
  CHECK(hookLine() == "6:2");

  CHECK(song.run("signature 5 3/4") == "bar 1: 4/4\nbar 5: 3/4\n");
  CHECK(song.run("signature 7 3/4") == "bar 1: 4/4\nbar 5: 3/4\nbar 7: 3/4\n");
  // Bar 5 is beat 16 and bar 7 is beat 22; the hook, at beat 21, reads 6:3.
  CHECK(hookLine() == "6:3");
  CHECK(withoutSignatures(song.run("view")) == view);

  // The first change becomes 7/8: from beat 0, bars of 3.5 beats. The change at
  // beat 16 keeps its beat and starts a bar there: bars 1 to 4 end at beat 14,
  // and bar 5, from 14 to 16, is 2 beats, 4 of its own eighths. It is now bar
  // 6, the one at 22 bar 8.
  CHECK(song.run("signature 1 7/8") ==
        "bar 1: 7/8\nbar 6: 3/4, after a short bar of 4 beats\nbar 8: 3/4\n");
  const auto signatures = song.session.view().transport.signatures;
  REQUIRE(signatures.size() == 3);
  CHECK(signatures[1].bar == 6);
  CHECK(signatures[1].beat == 16.0);
  CHECK(signatures[2].bar == 8);
  CHECK(signatures[2].beat == 22.0);
  CHECK(withoutSignatures(song.run("view")) == view);
  CHECK(hookLine() == "7:3");
  // The short bar holds its eighths from 1 to below 5.
  CHECK(song.run("seek 5:4.5") == "at bar 5:4.5\n");
  CHECK(*song.session.view().transport.position == 15.75);
  CHECK(song.refused("seek 5:5") ==
        "error: position: bar 5 holds beats from 1 to below 5: 5:5\n");

  // A change set between two others keeps the later one's beat too: bars of
  // 5/4 from beat 19 make bar 8, from 19 to 22, 3 beats short of 5.
  CHECK(song.run("signature 7 5/4") ==
        "bar 1: 7/8\nbar 6: 3/4, after a short bar of 4 beats\nbar 7: 5/4\n"
        "bar 8: 3/4, after a short bar of 3 beats\n");
  CHECK(song.run("signature remove 7") ==
        "bar 1: 7/8\nbar 6: 3/4, after a short bar of 4 beats\nbar 8: 3/4\n");
  CHECK(song.run("signature 1 4/4") == "bar 1: 4/4\nbar 5: 3/4\nbar 7: 3/4\n");
  song.run("seek 1"); // where the playhead was before the seeks above
  CHECK(withoutSignatures(song.run("view")) == view);
}

TEST_CASE("signature move moves a change to a bar line of the signatures before it") {
  Session session;
  runOk(session, "signature 9 3/4");
  runOk(session, "signature 13 6/8");
  // Without the 6/8 change, bar 12 is 3 bars of 3/4 after beat 32: beat 41.
  CHECK(runOk(session, "signature move 13 12") ==
        "bar 1: 4/4\nbar 9: 3/4\nbar 12: 6/8\n");
  CHECK(session.view().transport.signatures.at(2).beat == 41.0);
  // Without the 3/4 change, bar 7 is beat 24. Its bars of 3 beats then reach 39,
  // and bar 12, from 39 to the 6/8 change at 41, is 2 beats.
  CHECK(runOk(session, "signature move 9 7") ==
        "bar 1: 4/4\nbar 7: 3/4\nbar 13: 6/8, after a short bar of 2 beats\n");
  CHECK(session.view().transport.signatures.at(1).beat == 24.0);
  CHECK(session.view().transport.signatures.at(2).beat == 41.0);
  // Past the 6/8 change: without the 3/4, the 4/4 bars reach 40, bar 11 is 1
  // beat to the 6/8 at 41, bar 12; bar 14 is 41 + 2 * 3 = 47.
  CHECK(runOk(session, "signature move 7 14") ==
        "bar 1: 4/4\nbar 12: 6/8, after a short bar of 1 beat\nbar 14: 3/4\n");
  CHECK(session.view().transport.signatures.at(2).beat == 47.0);
  // A move to where it is changes nothing and is no step of undo.
  const auto before = daw::projectSnapshot(session.workspace());
  CHECK(runOk(session, "signature move 14 14") ==
        "bar 1: 4/4\nbar 12: 6/8, after a short bar of 1 beat\nbar 14: 3/4\n");
  CHECK(daw::projectSnapshot(session.workspace()) == before);
  CHECK(runOk(session, "undo") == "undid signature move 7 14\n");
  CHECK(runOk(session, "undo") == "undid signature move 9 7\n");
  CHECK(runOk(session, "undo") == "undid signature move 13 12\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\n");
  CHECK(runOk(session, "redo") == "redid signature move 13 12\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 9: 3/4\nbar 12: 6/8\n");
}

TEST_CASE("a signature command that cannot run is refused, changes nothing and is no "
          "step of undo; one that changes nothing is none either") {
  Session session;
  runOk(session, "signature 9 3/4");
  runOk(session, "signature 13 6/8");
  const auto before = daw::projectSnapshot(session.workspace());
  const std::string set =
      "error: usage: signature [<position> <numerator>/<denominator>]\n";
  const std::string meter = "error: signature: a time signature is a numerator from 1 to "
                            "64 over a denominator of 1, 2, 4, 8, 16 or 32: ";
  const std::vector<std::pair<std::string, std::string>> refusals{
      {"signature 9", set},
      {"signature 9 3/4 7/8", set},
      {"signature 9 3", meter + "3\n"},
      {"signature 9 3/", meter + "3/\n"},
      {"signature 9 /4", meter + "/4\n"},
      {"signature 9 0/4", meter + "0/4\n"},
      {"signature 9 65/4", meter + "65/4\n"},
      {"signature 9 3/3", meter + "3/3\n"},
      {"signature 9 3/64", meter + "3/64\n"},
      {"signature 9 3/0", meter + "3/0\n"},
      {"signature 9 x/4", meter + "x/4\n"},
      {"signature 9 -3/4", meter + "-3/4\n"},
      {"signature 9 3/4/4", meter + "3/4/4\n"},
      {"signature 0 3/4",
       "error: position: must be a bar, or bar:beat, counted from 1: 0\n"},
      {"signature 9:2 3/4",
       "error: signature: a change starts a bar, not inside one: 9:2\n"},
      {"signature 10:4 3/4",
       "error: position: bar 10 holds beats from 1 to below 4: 10:4\n"},
      {"signature remove", "error: usage: signature remove <position>\n"},
      {"signature remove 9 13", "error: usage: signature remove <position>\n"},
      {"signature remove 1",
       "error: signature: the change at bar 1 can be changed but not removed\n"},
      {"signature remove 10", "error: signature: no change at bar 10\n"},
      {"signature remove 9:2", "error: signature: no change at bar 9:2\n"},
      {"signature move 9", "error: usage: signature move <position> <position>\n"},
      {"signature move 9 10 11", "error: usage: signature move <position> <position>\n"},
      {"signature move 1 3",
       "error: signature: the change at bar 1 can be changed but not moved\n"},
      {"signature move 10 3", "error: signature: no change at bar 10\n"},
      {"signature move 9 9:2",
       "error: signature: a change starts a bar, not inside one: 9:2\n"},
      // Without the 3/4 change, the 6/8 one, at beat 44, is bar 12.
      {"signature move 9 12", "error: signature: a change already starts bar 12\n"},
      {"signature move 13 1", "error: signature: a change already starts bar 1\n"},
      {"signature move 13 9", "error: signature: a change already starts bar 9\n"},
  };
  for (const auto& [command, error] : refusals) {
    CAPTURE(command);
    CHECK(session.run(command) == error);
    CHECK(daw::projectSnapshot(session.workspace()) == before);
  }
  // What a change already holds is no change.
  CHECK(runOk(session, "signature 9 3/4") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\n");
  CHECK(runOk(session, "signature 1 4/4") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 6/8\n");
  CHECK(daw::projectSnapshot(session.workspace()) == before);
  CHECK(runOk(session, "undo") == "undid signature 13 6/8\n");
  CHECK(runOk(session, "undo") == "undid signature 9 3/4\n");
  CHECK(runOk(session, "undo") == "nothing to undo\n");
  CHECK(runOk(session, "signature") == kFourFour);
  CHECK(runOk(session, "redo") == "redid signature 9 3/4\n");
  CHECK(runOk(session, "redo") == "redid signature 13 6/8\n");
  CHECK(daw::projectSnapshot(session.workspace()) == before);

  // A change set, changed again and removed, each one step of undo.
  CHECK(runOk(session, "signature 13 7/8") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 7/8\n");
  // Without the 3/4 change, the 4/4 bars meet the 7/8 change at beat 44 on a bar
  // line: it is bar 12, after no short bar.
  CHECK(runOk(session, "signature remove 9") == "bar 1: 4/4\nbar 12: 7/8\n");
  CHECK(runOk(session, "undo") == "undid signature remove 9\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 9: 3/4\nbar 13: 7/8\n");
  CHECK(runOk(session, "undo") == "undid signature 13 7/8\n");
  CHECK(daw::projectSnapshot(session.workspace()) == before);
  CHECK(runOk(session, "redo") == "redid signature 13 7/8\n");
  CHECK(runOk(session, "redo") == "redid signature remove 9\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 12: 7/8\n");
}

TEST_CASE("signature needs exactly one transport") {
  Session session;
  auto& project = session.workspace();
  const auto transport = daw::transportOf(project);
  REQUIRE(transport);
  project.removeNode({}, transport->node);
  const std::string refusal =
      "error: signature: the project needs exactly one transport\n";
  CHECK(session.run("signature") == refusal);
  CHECK(session.run("signature 2 3/4") == refusal);
  CHECK(session.run("signature move 2 3") == refusal);
  CHECK(session.run("signature remove 2") == refusal);
}

TEST_CASE("the bounce and the saved graph, but for the timer's list, are unchanged by "
          "signatures, and the list survives save and reopen") {
  Song song;
  const auto bounce = daw::renderSong(song.project()).interleaved;
  const auto odd = daw::renderSong(song.project(), 17).interleaved;
  const auto prime = daw::renderSong(song.project(), 97).interleaved;
  song.run("save " + song.folder.quoted("plain.modular"));
  const auto plain = song.folder.text("plain.modular");
  const auto view = withoutSignatures(song.run("view"));

  song.run("signature 2 3/4");
  song.run("signature 4 6/8");
  song.run("signature 6 7/8");
  song.run("signature move 6 7");
  song.run("signature 1 5/4");
  const auto list = song.run("signature");
  const auto signedView = song.run("view");
  CHECK(withoutSignatures(signedView) == view);
  CHECK(daw::renderSong(song.project()).interleaved == bounce);
  CHECK(daw::renderSong(song.project(), 17).interleaved == odd);
  CHECK(daw::renderSong(song.project(), 97).interleaved == prime);
  song.run("save " + song.folder.quoted("signed.modular"));
  const auto signedText = song.folder.text("signed.modular");
  CHECK(asFourFour(signedText) == plain);

  Session reopened;
  runOk(reopened, "open " + song.folder.quoted("signed.modular"));
  CHECK(runOk(reopened, "signature") == list);
  CHECK(runOk(reopened, "view") == signedView);
  CHECK(daw::renderSong(reopened.workspace()).interleaved == bounce);
  runOk(reopened, "save");
  CHECK(song.folder.text("signed.modular") == signedText);

  // Back in 4/4 alone, it saves the bytes it saved before it had signatures.
  for (const auto* bar : {"7", "4", "2"})
    runOk(reopened, std::string("signature remove ") + bar);
  runOk(reopened, "signature 1 4/4");
  runOk(reopened, "save " + song.folder.quoted("again.modular"));
  CHECK(song.folder.text("again.modular") == plain);
}

TEST_CASE("a signature set while playing is a value change: it builds no Engine") {
  Folder folder;
  Session session{silentPlayer()};
  runOk(session, "track add Bass " + folder.write("tone.sf2", toneFont()));
  runOk(session, "clip import Bass " + folder.write("low.mid", notes(16)));
  runOk(session, "play");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  const auto built = session.enginesBuilt();
  CHECK(runOk(session, "signature 2 3/4") == "bar 1: 4/4\nbar 2: 3/4\n");
  CHECK(runOk(session, "signature move 2 3") == "bar 1: 4/4\nbar 3: 3/4\n");
  // Bars of 3 beats from beat 0: bar 3, from 6 to the 3/4 change at 8, is short,
  // 4 of its own eighths.
  CHECK(runOk(session, "signature 1 6/8") ==
        "bar 1: 6/8\nbar 4: 3/4, after a short bar of 4 beats\n");
  CHECK(runOk(session, "signature remove 4") == "bar 1: 6/8\n");
  for (int i = 0; i < 3; ++i) REQUIRE(session.step());
  CHECK(session.enginesBuilt() == built);
  // A seek while playing reads its bar through the list: bar 3 of 6/8 is beat 6.
  CHECK(runOk(session, "seek 3") == "at bar 3:1\n");
  CHECK(*session.view().transport.position == 6.0);
  runOk(session, "stop");
}

// --- older projects ------------------------------------------------------------

TEST_CASE("the project saved before automation opens in 4/4, bounces the bytes it did "
          "and, its signatures taken back, saves its own bytes") {
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  Session session;
  runOk(session, "open " + folder.quoted("project.modular"));
  CHECK(runOk(session, "signature") == kFourFour);
  CHECK(runOk(session, "loop") == "loop bar 1:1 to bar 2:1, on\n");
  runOk(session, "bounce " + folder.quoted("again.wav"));
  CHECK(folder.read("again.wav") == fixture("before-automation/bounce.wav"));
  runOk(session, "signature 2 3/4");
  CHECK(runOk(session, "loop") == "loop bar 1:1 to bar 2:1, on\n");
  runOk(session, "bounce " + folder.quoted("signed.wav"));
  CHECK(folder.read("signed.wav") == fixture("before-automation/bounce.wav"));
  runOk(session, "undo");
  runOk(session, "save");
  CHECK(folder.read("project.modular") == fixture("before-automation/project.modular"));
}

TEST_CASE("a bare timer from before the transport supernode holds signatures, and the "
          "loop's upgrade keeps them") {
  Folder folder;
  folder.write("tone.sf2", toneFont());
  const auto old =
      folder.write("old.mg", fixture("daw-project-before-transport.modular"));
  Session session;
  runOk(session, "open " + old);
  CHECK(runOk(session, "signature") == kFourFour);
  CHECK(runOk(session, "signature 3 3/4") == "bar 1: 4/4\nbar 3: 3/4\n");
  CHECK(runOk(session, "loop 3 5 on") == "loop bar 3:1 to bar 5:1, on\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 3: 3/4\n");
  CHECK(session.view().transport.loop->end == 14.0);
  CHECK(runOk(session, "undo") == "undid loop 3 5 on\n");
  CHECK(runOk(session, "signature") == "bar 1: 4/4\nbar 3: 3/4\n");
  CHECK(runOk(session, "undo") == "undid signature 3 3/4\n");
  CHECK(runOk(session, "signature") == kFourFour);
}

TEST_CASE("help lists the signature commands") {
  Session session;
  const auto help = runOk(session, "help");
  CHECK(help.find("\nsignature [<position> <numerator>/<denominator>]  ") !=
        std::string::npos);
  CHECK(help.find("\nsignature move <position> <position>  ") != std::string::npos);
  CHECK(help.find("\nsignature remove <position>  ") != std::string::npos);
}
