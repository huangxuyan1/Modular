#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "Project.h"
#include "Script.h"
#include "Session.h"
#include "modular/Supernode.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"
#include "WavTestFiles.h"

// The real daw_cli, run as a person or a build check runs it: a script of
// commands, the exit status and the WAV it bounces. DAW_CLI is the program's
// path, set by the build. Every soundfont and MIDI file is built here.

using namespace modular;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-cli-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  void write(const std::string& name, const std::vector<std::uint8_t>& bytes) const {
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  }
  void write(const std::string& name, const std::string& text) const {
    std::ofstream out(path / name, std::ios::binary);
    out << text;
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
  std::string quoted(const std::string& name) const {
    return '"' + (path / name).string() + '"';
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

sf2test::Bytes notes(int beats, int key) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, 100));
    events.push_back(miditest::noteOff(480 * beat + 240, key));
  }
  return miditest::midiFile(events, 480 * beats);
}

// Runs daw_cli with these arguments, its output going to a file in the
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

// A song of three tracks, written as a script for this folder. edits run
// before the song is listed and saved.
std::string songScript(const Folder& folder, const std::string& edits = {}) {
  folder.write("tone.sf2", toneFont());
  folder.write("riff.mid", notes(8, 40));
  folder.write("hook.mid", notes(4, 67));
  const auto font = folder.quoted("tone.sf2");
  return "# three tracks\n"
         "new\n"
         "tempo 132\n"
         "\n"
         "track add Bass " + font + " 33\n"
         "track add Keys " + font + "\n"
         "track add Lead " + font + "\n"
         "clip import Bass " + folder.quoted("riff.mid") + "\n"
         "clip import Bass " + folder.quoted("riff.mid") + " 3\n"
         "clip import Keys " + folder.quoted("hook.mid") + " 2:3 chorus\n"
         "clip import Lead " + folder.quoted("hook.mid") + " 4\n"
         "track move Lead 1\n" +
         edits +
         "tracks\n"
         "save " + folder.quoted("song.modular") + "\n"
         "bounce " + folder.quoted("song.wav") + "\n";
}

} // namespace

TEST_CASE("daw_cli --script builds a song of several tracks, bounces it and exits "
          "with zero") {
  Folder folder;
  folder.write("song.txt", songScript(folder));
  CHECK(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  const auto out = folder.text("out.txt");
  CAPTURE(out);
  CHECK(out.find("daw>") == std::string::npos);
  CHECK(out.find("error:") == std::string::npos);
  CHECK(out.find("saved " + (folder.path / "song.modular").string() + '\n') !=
        std::string::npos);
  CHECK(out.find("1. #15 Lead: soundfont tone.sf2, preset 0:0, 1 clip\n"
                 "2. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
                 "3. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n") !=
        std::string::npos);

  const auto wav = readTestWav(folder.path / "song.wav");
  CHECK(wav.channels == 2);
  CHECK(wav.sampleRate == 48000);
  // Four bars at 132 beats per minute, and a ring-out.
  CHECK(wav.samples.size() / 2 > 16 * 48000 * 60 / 132);
  bool sounds = false;
  for (const auto sample : wav.samples) sounds = sounds || sample != 0;
  CHECK(sounds);

  // The program prints what the session prints, and bounces the same bytes.
  daw::Session session;
  std::istringstream script(songScript(folder));
  std::ostringstream printed;
  const auto wavBytes = folder.bytes("song.wav");
  REQUIRE(daw::runScript(session, script, printed));
  CHECK(printed.str() == out);
  CHECK(folder.bytes("song.wav") == wavBytes);
}

TEST_CASE("a failed command does not stop the script, and the exit status is not zero") {
  Folder folder;
  folder.write("song.txt", "dance\ntempo 90\nbounce " + folder.quoted("song.wav") + "\n");
  CHECK(runCli(folder, "--script " + folder.quoted("song.txt")) != 0);
  CHECK(folder.text("out.txt").rfind("error: unknown command: dance\ntempo 90\nbounced ",
                                     0) == 0);
  CHECK(std::filesystem::exists(folder.path / "song.wav"));
}

TEST_CASE("a script whose only trouble is violations and warnings exits with zero") {
  Folder folder;
  folder.write("lost.sf2", toneFont());
  folder.write("tone.sf2", toneFont());
  folder.write("riff.mid", notes(4, 60));
  {
    daw::Session session;
    for (const auto& command :
         {"track add Lead " + folder.quoted("lost.sf2"),
          "track add Keys " + folder.quoted("tone.sf2"),
          "clip import Keys " + folder.quoted("riff.mid")})
      REQUIRE(session.run(command).rfind("error:", 0) != 0);
    // Another tool unwires Keys from the timer: a violation of rule 4.
    auto& graph = session.workspace().graph();
    const auto keys = daw::tracks(session.workspace()).at(1);
    graph.disconnect(keys, static_cast<Supernode&>(graph.node(keys)).inputs()[0].id);
    REQUIRE(session.run("save " + folder.quoted("song.modular")).rfind("saved ", 0) == 0);
  }
  // And Lead's soundfont goes missing: a node warning.
  std::filesystem::remove(folder.path / "lost.sf2");
  folder.write("song.txt",
               "tempo 100\nproblems\nbounce " + folder.quoted("song.wav") + "\n");
  CHECK(runCli(folder, "--script " + folder.quoted("song.txt") + ' ' +
                           folder.quoted("song.modular")) == 0);
  const auto out = folder.text("out.txt");
  CAPTURE(out);
  // After Open, after the tempo changes, on request and before bounce.
  const std::string problems = "violation: Keys: track: not driven by the timer\n"
                               "warning: Lead: soundfont: cannot find lost.sf2\n";
  const auto bounced = out.find("bounced ");
  REQUIRE(bounced != std::string::npos);
  CHECK(out.substr(0, bounced) == "opened " + (folder.path / "song.modular").string() +
                                      '\n' + problems + "tempo 100\n" + problems +
                                      problems + problems);
  CHECK(out.find("error:") == std::string::npos);
  CHECK(std::filesystem::exists(folder.path / "song.wav"));
}

TEST_CASE("daw_cli refuses a script it cannot read and arguments it does not know") {
  Folder folder;
  CHECK(runCli(folder, "--script " + folder.quoted("missing.txt")) != 0);
  CHECK(folder.text("out.txt") ==
        "error: file: cannot read " + (folder.path / "missing.txt").string() + '\n');
  const std::string usage = "usage: daw_cli [--script <file>] [project file]\n";
  CHECK(runCli(folder, "--script") != 0);
  CHECK(folder.text("out.txt") == usage);
  CHECK(runCli(folder, "one two") != 0);
  CHECK(folder.text("out.txt") == usage);
  CHECK(runCli(folder, "--script a.txt one two") != 0);
  CHECK(folder.text("out.txt") == usage);
  CHECK(runCli(folder, "--script a.txt --script b.txt") != 0);
  CHECK(folder.text("out.txt") == usage);
}

TEST_CASE("daw_cli at the prompt still prints the prompt") {
  Folder folder;
  folder.write("in.txt", std::string("tempo 90\n"));
  CHECK(runCli(folder, "< " + folder.quoted("in.txt")) == 0);
  CHECK(folder.text("out.txt") == "daw> tempo 90\ndaw> \n");
}

TEST_CASE("daw_cli --script with a project file opens the project, then runs the "
          "script") {
  Folder folder;
  folder.write("song.txt", songScript(folder));
  REQUIRE(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  folder.write("read.txt", std::string("tracks\ntempo\n"));
  CHECK(runCli(folder, "--script " + folder.quoted("read.txt") + ' ' +
                           folder.quoted("song.modular")) == 0);
  CHECK(folder.text("out.txt") ==
        "opened " + (folder.path / "song.modular").string() + '\n' +
            "1. #15 Lead: soundfont tone.sf2, preset 0:0, 1 clip\n"
            "2. #7 Bass: soundfont tone.sf2, preset 0:33, 2 clips\n"
            "3. #12 Keys: soundfont tone.sf2, preset 0:0, 1 clip\n"
            "tempo 132\n");

  // A project that does not open runs no script.
  folder.write("change.txt", "tempo 90\nsave " + folder.quoted("other.modular") + "\n");
  CHECK(runCli(folder, "--script " + folder.quoted("change.txt") + ' ' +
                           folder.quoted("missing.modular")) != 0);
  const auto out = folder.text("out.txt");
  CHECK(out.rfind("error: ", 0) == 0);
  CHECK(std::count(out.begin(), out.end(), '\n') == 1);
  CHECK_FALSE(std::filesystem::exists(folder.path / "other.modular"));
}

TEST_CASE("the view data a script prints is printed again, byte for byte, by a fresh "
          "daw_cli that opens the saved project") {
  Folder folder;
  // The song is built, its notes written and edited, its controls given lanes,
  // one of them overridden by a hand, saved and bounced, given a loop and time
  // signatures and saved again, and its view data printed last.
  const std::string notes = "clip new Lead 6 1 written\n"
                            "note add Lead written 6 1 64 90\n"
                            "note add Lead written 6:2 0.5 67 80 2\n"
                            "note add Lead written 6:4 2 72\n"
                            "note move Lead written 1,2 6:1.5 62\n"
                            "note resize Lead written 3 +0.5\n"
                            "note velocity Lead written 1 33\n"
                            "note remove Bass 1 2\n"
                            "clip new Bass 9 1 drawn\n"
                            "controller add Bass drawn pitch-bend 9:2 -2048 9:3 0\n"
                            "controller add Bass drawn cc64 9 127 10 0\n"
                            "controller move Bass drawn cc64 2 9:4.5\n"
                            "controller remove Bass drawn pitch-bend 2\n"
                            "clip import Keys " +
                            folder.quoted("pedal.mid") + " 7\n"
                            "lane add Lead volume\n"
                            "point add Lead volume 2 -12 curve 0.25\n"
                            "point add Lead volume 3 -inf hold\n"
                            "lane add Bass mute\n"
                            "point add Bass mute 2:3 on\n"
                            "lane add Keys pan\n"
                            "point add Keys pan 4 0.5\n"
                            "track pan Keys -0.25\n";
  // Modulators on a control, on another's depth and on an LFO's rate, with
  // their depths, rates and waves set.
  const std::string modulators = "mod add Keys pan lfo\n"
                                 "mod wave Keys pan 1 square\n"
                                 "set Keys pan.mod1.depth 0.25\n"
                                 "set Keys pan.mod1.rate 0.5\n"
                                 "mod add Keys pan.mod1.rate lfo\n"
                                 "mod add Keys volume follower\n"
                                 "set Keys volume.mod1.depth -4.5\n"
                                 "mod add Keys volume.mod1.depth lfo\n"
                                 "mod wave Keys volume.mod1.depth 1 falling-saw\n";
  // A pedal, and a note-on with no note-off: others and a note to the end.
  folder.write("pedal.mid", miditest::midiFile({{0, {0xb0, 64, 127}},
                                                 miditest::noteOn(240, 60, 100)},
                                                960));
  // 6/8 from bar 5, beat 16, in bars of 3 beats; 7/8 set at bar 9, beat 28, and
  // moved to bar 10, beat 31. A tempo lane from the hand-set 132, curved down to
  // 100 at bar 3 and held at 140 from bar 6, beat 19, overridden by a hand-set
  // 132.
  const std::string tempo = "lane add tempo\npoint add tempo 3 100 curve -0.5\n"
                            "point add tempo 6 140 hold\ntempo 132\n";
  folder.write("song.txt", songScript(folder, notes + modulators) +
                               "loop 2 4:3 on\nsignature 5 6/8\nsignature 9 7/8\n"
                               "signature move 9 10\n" + tempo + "save\nview\n");
  REQUIRE(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  const auto built = folder.text("out.txt");
  const auto at = built.find("tempo 132\ntransport ");
  REQUIRE(at != std::string::npos);
  const auto printed = built.substr(at);
  CHECK(printed.find("track #15 number 1 name \"Lead\"") != std::string::npos);
  CHECK(printed.find("  clip ") != std::string::npos);
  CHECK(printed.find(" name \"written\" start 20 length 5.5 offset 0 others 0\n"
                     "    note number 1 start 0.5 length 1 key 62 velocity 33 "
                     "channel 1\n") != std::string::npos);
  CHECK(printed.find(" name \"pedal\" start 24 length 2 offset 0 others 1\n"
                     "    note number 1 start 0.5 length 1.5 key 60 velocity 100 "
                     "channel 1\n") != std::string::npos);
  CHECK(printed.find(" loop on start 4 end 14\n"
                     "signature bar 1 beat 0 numerator 4 denominator 4\n"
                     "signature bar 5 beat 16 numerator 6 denominator 8\n"
                     "signature bar 10 beat 31 numerator 7 denominator 8\n") !=
        std::string::npos);
  CHECK(printed.find("denominator 8\n"
                     "tempo-lane state overridden\n"
                     "  point number 1 beat 0 value 132 shape straight tension 0\n"
                     "  point number 2 beat 8 value 100 shape curve tension -0.5\n"
                     "  point number 3 beat 19 value 140 shape hold tension 0\n"
                     "track ") != std::string::npos);
  // A clip's controller messages, written and imported.
  CHECK(printed.find(" name \"drawn\" start 32 length 4 offset 0 others 3\n"
                     "    controller name cc64 number 1 beat 0 value 127 channel 1\n"
                     "    controller name cc64 number 2 beat 3.5 value 0 channel 1\n"
                     "    controller name pitch-bend number 1 beat 1 value -2048 "
                     "channel 1\n") != std::string::npos);
  CHECK(printed.find(" name \"pedal\" start 24 length 2 offset 0 others 1\n"
                     "    note number 1 start 0.5 length 1.5 key 60 velocity 100 "
                     "channel 1\n"
                     "    controller name cc64 number 1 beat 0 value 127 channel 1\n") !=
        std::string::npos);
  CHECK(printed.find("  control name \"volume\" units \"dB\" value 0 low -inf high 6\n"
                     "    lane state on floor -96\n"
                     "      point number 1 beat 0 value 0 shape straight tension 0\n"
                     "      point number 2 beat 4 value -12 shape curve tension 0.25\n"
                     "      point number 3 beat 8 value -inf shape hold tension 0\n") !=
        std::string::npos);
  CHECK(printed.find("  control name \"mute\" units \"flag\" value off low off high on\n"
                     "    lane state on floor 0\n"
                     "      point number 1 beat 0 value off shape hold tension 0\n"
                     "      point number 2 beat 6 value on shape hold tension 0\n") !=
        std::string::npos);
  CHECK(printed.find("  control name \"pan\" units \"\" value -0.25 low -1 high 1\n"
                     "    lane state overridden floor -1\n") != std::string::npos);
  // Pan's modulator follows its lane, and its own controls follow it.
  CHECK(printed.find("    modulator number 1 kind lfo wave square "
                     "depth \"pan.mod1.depth\" rate \"pan.mod1.rate\" "
                     "length \"1\" unit beats amount 1 phase 0\n"
                     "  control name \"pan.mod1.depth\" units \"\" value 0.25"
                     " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n") !=
        std::string::npos);
  CHECK(printed.find("  control name \"pan.mod1.rate\" units \"per length\" value 0.5"
                     " low 0.015625 high 16\n"
                     "    modulator number 1 kind lfo wave sine "
                     "depth \"pan.mod1.rate.mod1.depth\" "
                     "rate \"pan.mod1.rate.mod1.rate\" "
                     "length \"1\" unit beats amount 1 phase 0\n") != std::string::npos);
  CHECK(printed.find("    modulator number 1 kind follower attack 10 release 150 "
                     "depth \"volume.mod1.depth\"\n"
                     "  control name \"volume.mod1.depth\" units \"dB\" value -4.5"
                     " low -3.4028234663852886e+38 high 3.4028234663852886e+38\n"
                     "    modulator number 1 kind lfo wave falling-saw ") !=
        std::string::npos);

  folder.write("view.txt", std::string("view\n"));
  REQUIRE(runCli(folder, "--script " + folder.quoted("view.txt") + ' ' +
                             folder.quoted("song.modular")) == 0);
  CHECK(folder.text("out.txt") ==
        "opened " + (folder.path / "song.modular").string() + '\n' + printed);
}

TEST_CASE("daw_cli --script ends at quit, unsaved changes or not") {
  Folder folder;
  folder.write("song.txt", std::string("tempo 90\nquit\ntempo 50\ntempo\n"));
  CHECK(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  CHECK(folder.text("out.txt") ==
        "tempo 90\nnotice: unsaved changes; repeat quit to quit without saving\n");
}

TEST_CASE("a byte order mark before piped input does not reach the first command") {
  Folder folder;
  folder.write("in.txt", std::string("\xEF\xBB\xBFtempo 90\n"));
  CHECK(runCli(folder, "< " + folder.quoted("in.txt")) == 0);
  CHECK(folder.text("out.txt") == "daw> tempo 90\ndaw> \n");
  folder.write("song.txt", std::string("\xEF\xBB\xBFtempo 90\n"));
  CHECK(runCli(folder, "--script " + folder.quoted("song.txt")) == 0);
  CHECK(folder.text("out.txt") == "tempo 90\n");
}
