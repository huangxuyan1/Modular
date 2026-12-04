#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <atomic>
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
#include <thread>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "Bounce.h"
#include "ProjectFile.h"
#include "Session.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// A VST3 instrument on a DAW track (docs/daw.md, "Plugin tracks"), driven by command
// text as daw_cli drives it, on Modular's own fixture plugins (tests/fixtures/vst3/).
// Their output is a formula of the frames they are handed (TestInstrument.cpp), so
// every expected sample here is worked out from that formula. Built only with
// MODULAR_VST3.

using namespace modular;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// A fixture bundle's folder for this configuration.
std::filesystem::path bundle(const char* name) {
  return std::filesystem::path(MODULAR_PLUGIN_FIXTURES) / name;
}

std::string quoted(const std::filesystem::path& path) {
  return '"' + path.string() + '"';
}

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-plugin-" + std::to_string(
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
    return quoted(path / name);
  }
  std::vector<std::uint8_t> read(const std::string& name) const {
    std::ifstream in(path / name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
  }
};

// The smallest soundfont a track can start on: one silent looping sample.
sf2test::Bytes quietFont() {
  sf2test::File file;
  sf2test::Sample sample{"quiet", std::vector<std::int16_t>(400, 0)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"quiet", {{{set(gen::kSampleModes, 1), set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"quiet", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// 480 ticks to a beat: A4 at velocity 127 for half a beat, the file one beat long.
sf2test::Bytes oneNote() {
  return miditest::midiFile({miditest::noteOn(0, 69, 127), miditest::noteOff(240, 69)},
                            480);
}

// A session holding one track, "Synth", on the quiet soundfont.
struct Synth {
  Folder folder;
  Session session;
  Synth() { run("track add Synth " + folder.write("quiet.sf2", quietFont())); }
  std::string run(const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    return reply;
  }
};

// The fixture's sound for one note from frame 0 (TestInstrument.cpp): A4 at
// velocity 127 is level 0.25 at 440 Hz, the volume param at its default of 1.
float sineAt(std::size_t frame, double rate) {
  const double step = 2.0 * 3.141592653589793 * 440.0 / rate;
  return static_cast<float>(1.0 * (0.25 * std::sin(step * static_cast<double>(frame))));
}

} // namespace

TEST_CASE("track plugin puts the plugin on the track and the views name its file") {
  Synth synth;
  CHECK(synth.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3"))) ==
        "Synth plays plugin ModularTestSine.vst3 (Modular Test Sine)\n");
  CHECK_FALSE(synth.session.failed());
  CHECK(synth.run("tracks") == "1. Synth: plugin ModularTestSine.vst3, 0 clips\n");
  CHECK(synth.run("arrangement") ==
        "tempo 120\n1. Synth: plugin ModularTestSine.vst3\n   no clips\n");
  // A plugin instrument has the Instrument shape the rules check.
  CHECK(synth.run("problems") == "no problems\n");
}

TEST_CASE("a plugin that does not load prints one error line and leaves the track as it "
          "was") {
  Synth synth;
  const auto before = daw::projectSnapshot(synth.session.workspace());
  std::ofstream(synth.folder.path / "Text.vst3") << "not a library";
  const std::pair<std::string, std::string> refusals[] = {
      {"track plugin Synth " + quoted(synth.folder.path / "Missing.vst3"),
       "error: vst3: cannot find Missing.vst3\n"},
      {"track plugin Synth " + quoted(synth.folder.path / "Text.vst3"),
       "error: vst3: cannot load Text.vst3 (error 193)\n"},
      {"track plugin Synth " + quoted(bundle("NotAPlugin.vst3")),
       "error: vst3: NotAPlugin.vst3 is not a plugin: it has no plugin factory\n"},
      {"track plugin Synth " + quoted(bundle("ModularTestEffect.vst3")),
       "error: vst3: ModularTestEffect.vst3 holds no instrument class\n"},
      {"track plugin Lead " + quoted(bundle("ModularTestSine.vst3")),
       "error: track: no track named Lead\n"},
      {"track plugin Synth", "error: usage: track plugin <track> <VST3 plugin>\n"},
  };
  for (const auto& [command, reply] : refusals) {
    CAPTURE(command);
    CHECK(synth.session.run(command) == reply);
    CHECK(synth.session.failed());
  }
  CHECK(daw::projectSnapshot(synth.session.workspace()) == before);
  CHECK(synth.run("tracks") == "1. Synth: soundfont quiet.sf2, preset 0:0, 0 clips\n");
}

TEST_CASE("a bundle named with a separator at its end is the same plugin") {
  Synth synth;
  CHECK(synth.run("track plugin 1 " + quoted(bundle("ModularTestSine.vst3") / "")) ==
        "Synth plays plugin ModularTestSine.vst3 (Modular Test Sine)\n");
}

TEST_CASE("a bounce through the plugin is the fixture's formula, at any block size") {
  for (const std::uint32_t block : {512u, 7u, 4096u}) {
    CAPTURE(block);
    Synth synth;
    synth.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));
    synth.run("clip import Synth " + synth.folder.write("a.mid", oneNote()));
    // At tempo 120 a beat is 24000 frames: the note sounds for the first 12000.
    const auto rendering = daw::renderSong(synth.session.workspace(), block);
    REQUIRE(rendering.frames == 24000);
    CHECK(rendering.clipped == 0);
    std::size_t wrong = 0;
    for (std::size_t i = 0; i < rendering.frames; ++i) {
      const float expected = i < 12000 ? sineAt(i, daw::kBounceRate) : 0.0f;
      if (rendering.interleaved[2 * i] != expected ||
          rendering.interleaved[2 * i + 1] != expected)
        ++wrong;
    }
    CHECK(wrong == 0);
  }
}

TEST_CASE("bounce writes the plugin track to a WAV file") {
  Synth synth;
  synth.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));
  synth.run("clip import Synth " + synth.folder.write("a.mid", oneNote()));
  CHECK(synth.run("bounce " + quoted(synth.folder.path / "song.wav"))
            .rfind("bounced 24000 frames (0.500 s) to ", 0) == 0);
  CHECK(synth.folder.read("song.wav").size() == 44 + 4 * 24000);
}

TEST_CASE("a plugin's latency is not compensated: the latent fixture sounds 37 frames "
          "late") {
  Synth synth;
  synth.run("track plugin Synth " + quoted(bundle("ModularTestLatent.vst3")));
  synth.run("clip import Synth " + synth.folder.write("a.mid", oneNote()));
  const auto rendering = daw::renderSong(synth.session.workspace());
  REQUIRE(rendering.frames == 24000);
  std::size_t wrong = 0;
  for (std::size_t i = 0; i < rendering.frames; ++i) {
    const float expected =
        i >= 37 && i < 12000 ? sineAt(i - 37, daw::kBounceRate) : 0.0f;
    if (rendering.interleaved[2 * i] != expected) ++wrong;
  }
  CHECK(wrong == 0);
}

namespace {

// A sound device that keeps every block it is handed.
struct Kept {
  std::vector<float> left;
  std::atomic<std::size_t> blocks{0};
};

class KeepingDevice : public daw::SoundDevice {
public:
  explicit KeepingDevice(std::shared_ptr<Kept> kept) : kept_(std::move(kept)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    kept_->left.insert(kept_->left.end(), left.begin(), left.end());
    ++kept_->blocks;
    return {};
  }

private:
  std::shared_ptr<Kept> kept_;
};

daw::OpenDevice keeping(const std::shared_ptr<Kept>& kept) {
  return [kept](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
    return std::make_unique<KeepingDevice>(kept);
  };
}

} // namespace

TEST_CASE("play sounds the plugin as the bounce does, and track plugin waits for stop") {
  Folder folder;
  const auto kept = std::make_shared<Kept>();
  Session session(Session::Options{500, keeping(kept), true});
  session.run("track add Synth " + folder.write("quiet.sf2", quietFont()));
  REQUIRE_FALSE(session.failed());
  session.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));
  session.run("clip import Synth " + folder.write("a.mid", oneNote()));
  REQUIRE_FALSE(session.failed());
  CHECK(session.run("play") == "playing from bar 1:1\n");
  for (int i = 0; i < 30; ++i) REQUIRE(session.step());
  const auto before = daw::projectSnapshot(session.workspace());
  CHECK(session.run("track plugin Synth " + quoted(bundle("ModularTestLatent.vst3"))) ==
        "error: stop before editing\n");
  CHECK(daw::projectSnapshot(session.workspace()) == before);
  session.run("stop");
  REQUIRE(kept->left.size() == 15000);
  std::size_t wrong = 0;
  for (std::size_t i = 0; i < kept->left.size(); ++i)
    if (kept->left[i] != (i < 12000 ? sineAt(i, daw::kPlayRate) : 0.0f)) ++wrong;
  CHECK(wrong == 0);
}

namespace {

// The threads the fixture saw (TestInstrument.cpp, ModularFixtureThreads), read from
// the bundle's library while the session still holds it loaded.
struct FixtureThreads {
  unsigned long setup, activate, process, deactivate, notified;
  int messages;
};

FixtureThreads threadsSeen(const char* name, bool reset = false) {
  const auto library = bundle(name) / "Contents" / "x86_64-win" / name;
  const HMODULE module = GetModuleHandleW(library.wstring().c_str());
  REQUIRE(module != nullptr);
  const auto report = reinterpret_cast<void (*)(FixtureThreads*, int)>(
      GetProcAddress(module, "ModularFixtureThreads"));
  REQUIRE(report != nullptr);
  FixtureThreads seen{};
  report(&seen, reset ? 1 : 0);
  return seen;
}

} // namespace

// Research ticket 5's known problem (.scratch/plugin-hosting/prototype-notes.md, Q4):
// VST3 wants every call but process() on one thread. The DAW's play loop builds and
// destroys its Engine on the command thread, so only process() runs on the worker,
// and the processor's message to its controller arrives, on the command thread.
TEST_CASE("under play, the plugin is set up and torn down on the command thread and "
          "processes on the play thread") {
  Folder folder;
  const auto kept = std::make_shared<Kept>();
  Session session(Session::Options{256, keeping(kept)});
  session.run("track add Synth " + folder.write("quiet.sf2", quietFont()));
  session.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));
  session.run("clip import Synth " + folder.write("a.mid", oneNote()));
  REQUIRE_FALSE(session.failed());
  threadsSeen("ModularTestSine.vst3", true);

  REQUIRE(session.run("play") == "playing from bar 1:1\n");
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (kept->blocks < 20 && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  REQUIRE(kept->blocks >= 20);
  session.run("stop");

  const auto seen = threadsSeen("ModularTestSine.vst3");
  const unsigned long command = GetCurrentThreadId();
  CHECK(seen.setup == command);
  CHECK(seen.activate == command);
  CHECK(seen.deactivate == command);
  CHECK(seen.process != 0);
  CHECK(seen.process != command);
  // The processor tells its controller it activated: delivered, on the same thread.
  CHECK(seen.messages == 1);
  CHECK(seen.notified == command);
}

TEST_CASE("save refuses a project with a plugin track and leaves the file untouched") {
  Synth synth;
  synth.run("track add Keys " + synth.folder.write("keys.sf2", quietFont()));
  synth.run("save " + quoted(synth.folder.path / "song.mg"));
  const auto onDisk = synth.folder.read("song.mg");
  REQUIRE_FALSE(onDisk.empty());
  synth.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));

  CHECK(synth.session.run("save") ==
        "error: save: plugin tracks cannot be saved yet: Synth\n");
  CHECK(synth.session.failed());
  CHECK(synth.folder.read("song.mg") == onDisk);
  synth.run("track plugin Keys " + quoted(bundle("ModularTestSine.vst3")));
  CHECK(synth.session.run("save " + quoted(synth.folder.path / "other.mg")) ==
        "error: save: plugin tracks cannot be saved yet: Synth, Keys\n");
  CHECK_FALSE(std::filesystem::exists(synth.folder.path / "other.mg"));
  CHECK(synth.folder.read("song.mg") == onDisk);

  // Unsaved changes are still told apart, so quit asks first and then quits.
  CHECK(synth.session.run("quit") ==
        "notice: unsaved changes; repeat quit to quit without saving\n");
  CHECK_FALSE(synth.session.quitting());
  synth.session.run("quit");
  CHECK(synth.session.quitting());
}

TEST_CASE("track sound puts a soundfont back on a plugin track") {
  Synth synth;
  synth.run("track plugin Synth " + quoted(bundle("ModularTestSine.vst3")));
  CHECK(synth.run("track sound Synth " + quoted(synth.folder.path / "quiet.sf2")) ==
        "Synth plays soundfont quiet.sf2, preset 0:0\n");
  CHECK(synth.run("tracks") == "1. Synth: soundfont quiet.sf2, preset 0:0, 0 clips\n");
  // Nothing of the plugin is left, so the project saves again.
  CHECK(synth.run("save " + quoted(synth.folder.path / "song.mg")).rfind("saved ", 0) ==
        0);
}
