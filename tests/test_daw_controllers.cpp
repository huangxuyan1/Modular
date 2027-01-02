#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "Session.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/PrimitivePersistence.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// A clip's controllers by command (automation ticket 04): `controllers`, and
// `controller add`, `move` and `remove`, driven by command text as the prompt
// drives them. Every soundfont and MIDI file is built here; the repository
// ships none, and every name is made up.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-controllers-" + std::to_string(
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

// A looping sine under a short release, on preset 0:0.
sf2test::Bytes toneFont() {
  std::vector<std::int16_t> tone(4410);
  for (std::size_t i = 0; i < tone.size(); ++i)
    tone[i] = static_cast<std::int16_t>(
        std::lround(12000 * std::sin(2 * 3.14159265358979 * 0.01 * i)));
  sf2test::File file;
  sf2test::Sample sample{"tone", tone, 44100, 57};
  sample.loop = sf2test::Loop{100, 4100};
  file.samples = {sample};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{set(gen::kReleaseVolEnv, -1200), set(gen::kSampleModes, 1),
                               set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"tone", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

miditest::Event message(std::uint32_t tick, std::vector<std::uint8_t> bytes) {
  return {tick, std::move(bytes)};
}

// A made-up part four beats long, 480 ticks a beat: two notes, a pedal
// pressed, let go and pressed again on channel 2, a mod wheel, a pitch bend on
// channel 2 and a channel pressure.
sf2test::Bytes played() {
  return miditest::midiFile(
      {miditest::noteOn(0, 60, 100), message(0, {0xb0, 64, 127}),
       message(240, {0xb0, 1, 20}),
       // -1000 is 7192 from the bottom: 56 * 128 + 24.
       message(480, {0xe1, 24, 56}), miditest::noteOff(480, 60),
       message(720, {0xb0, 64, 0}), miditest::noteOn(960, 64, 90),
       message(960, {0xb0, 1, 90}), message(960, {0xd0, 50}),
       miditest::noteOff(1440, 64), message(1440, {0xb1, 64, 127})},
      480 * 4);
}

// What `controllers` prints for played() at bar 5.
constexpr char kPlayedControllers[] = "cc1: 2 messages\n"
                                      "   1. bar 5:1.5, value 20, channel 1\n"
                                      "   2. bar 5:3, value 90, channel 1\n"
                                      "cc64: 3 messages\n"
                                      "   1. bar 5:1, value 127, channel 1\n"
                                      "   2. bar 5:2.5, value 0, channel 1\n"
                                      "   3. bar 5:4, value 127, channel 2\n"
                                      "pitch-bend: 1 message\n"
                                      "   1. bar 5:2, value -1000, channel 2\n"
                                      "pressure: 1 message\n"
                                      "   1. bar 5:3, value 50, channel 1\n";

// Where a test's Play sends its blocks: it keeps every frame of the left
// channel.
struct Heard {
  std::vector<float> left;
};

class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    return {};
  }
  void finish() override {}
  std::size_t queued() const override { return 0; }
  bool running() const override { return true; }
  void drop() override {}

private:
  std::shared_ptr<Heard> heard_;
};

// A session with the track Keys on the tone font, the made-up part on it as
// the clip `played` at bar 5 and an empty clip one bar long at bar 9. Its
// Play is stepped by hand, one block of 500 frames at a time.
struct Part {
  Folder folder;
  std::shared_ptr<Heard> heard = std::make_shared<Heard>();
  Session session{Session::Options{
      500,
      [heard = heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
        return std::make_unique<TestDevice>(heard);
      },
      true}};
  Part() {
    run("track add Keys " + folder.write("tone.sf2", toneFont()));
    run("clip import Keys " + folder.write("part.mid", played()) + " 5 played");
    run("clip new Keys 9 1 empty");
  }
  std::string run(const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    return reply;
  }
  void steps(std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) REQUIRE(session.step());
  }
  std::vector<std::uint8_t> bounce(const std::string& name) {
    REQUIRE(run("bounce " + folder.quoted(name)).rfind("bounced ", 0) == 0);
    return folder.read(name);
  }
  // The project as saved, every codec the DAW saves with.
  std::string saved() const {
    std::vector<NodeCodec> codecs;
    for (const auto list : {primitiveCodecs(), eventMergeCodecs(), timelineCodecs(),
                            mainOutputCodecs(), mixerCodecs(), valueCodecs(),
                            modulatorCodecs(), controllerCodecs(), liveEventCodecs()})
      codecs.insert(codecs.end(), list.begin(), list.end());
    const auto links = soundFontLinkCodecs(linkedFilesBeside(folder.path / "song.mg"));
    codecs.insert(codecs.end(), links.begin(), links.end());
    std::ostringstream out;
    saveGraph(session.workspace(), out, codecs);
    return out.str();
  }
};

// What undo must give back: everything the views show, the saved bytes and
// the bounce.
struct State {
  std::string view, file;
  std::vector<std::uint8_t> sound;
  bool operator==(const State&) const = default;
};

State stateOf(Part& part) {
  return {part.run("view"), part.saved(), part.bounce("state.wav")};
}

void checkRefused(Part& part, const std::vector<std::string>& commands) {
  const auto before = stateOf(part);
  for (const auto& command : commands) {
    CAPTURE(command);
    const auto reply = part.session.run(command);
    CHECK(reply.rfind("error: ", 0) == 0);
    CHECK(reply.find('\n') == reply.size() - 1);
    CHECK(part.session.failed());
  }
  CHECK(stateOf(part) == before);
}

} // namespace

TEST_CASE("controllers lists a clip's controller messages, each controller's numbered "
          "by beat") {
  Part part;
  CHECK(part.run("controllers Keys played") == kPlayedControllers);
  CHECK(part.run("controllers Keys 1 cc64") == "cc64: 3 messages\n"
                                               "   1. bar 5:1, value 127, channel 1\n"
                                               "   2. bar 5:2.5, value 0, channel 1\n"
                                               "   3. bar 5:4, value 127, channel 2\n");
  CHECK(part.run("controllers Keys played pitch-bend") ==
        "pitch-bend: 1 message\n   1. bar 5:2, value -1000, channel 2\n");
  CHECK(part.run("controllers Keys played cc7") == "cc7: no messages\n");
  CHECK(part.run("controllers Keys empty") == "no controller messages\n");
  CHECK(part.run("controllers Keys empty pressure") == "pressure: no messages\n");
  // Messages outside the window are listed and marked, as notes are; one on
  // the window's end is sent there, so it is heard. Of those before the
  // window, the last of each controller and channel is in force at the
  // clip's start, so it is heard there (user, held-pedal question).
  part.run("clip trim Keys played start 5:2");
  part.run("clip trim Keys played end 5:4");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1, heard at the clip's start\n"
        "   2. bar 5:2.5, value 0, channel 1\n"
        "   3. bar 5:4, value 127, channel 2\n");
  part.run("clip trim Keys played end 5:3.5");
  part.run("clip trim Keys played start 5:3");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1, not heard\n"
        "   2. bar 5:2.5, value 0, channel 1, heard at the clip's start\n"
        "   3. bar 5:4, value 127, channel 2, not heard\n");
  // Each channel keeps its own: the last on channel 1 and the last on channel 2.
  part.run("clip trim Keys played end 6");
  part.run("clip trim Keys played start 5:4.5");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1, not heard\n"
        "   2. bar 5:2.5, value 0, channel 1, heard at the clip's start\n"
        "   3. bar 5:4, value 127, channel 2, heard at the clip's start\n");
}

TEST_CASE("the right-hand clip of a split lists what is set before it as heard at its "
          "start (user, held-pedal question)") {
  Part part;
  CHECK(part.run("clip split Keys played 5:2") == "split clip played on Keys at 5:2\n");
  CHECK(part.run("controllers Keys 2") ==
        "cc1: 2 messages\n"
        "   1. bar 5:1.5, value 20, channel 1, heard at the clip's start\n"
        "   2. bar 5:3, value 90, channel 1\n"
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1, heard at the clip's start\n"
        "   2. bar 5:2.5, value 0, channel 1\n"
        "   3. bar 5:4, value 127, channel 2\n"
        "pitch-bend: 1 message\n"
        "   1. bar 5:2, value -1000, channel 2\n"
        "pressure: 1 message\n"
        "   1. bar 5:3, value 50, channel 1\n");
  // The left-hand clip ends there: what lies past its end is not heard.
  CHECK(part.run("controllers Keys 1 cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1\n"
        "   2. bar 5:2.5, value 0, channel 1, not heard\n"
        "   3. bar 5:4, value 127, channel 2, not heard\n");
}

TEST_CASE("the view data holds each clip's controller messages, and view prints them "
          "after its notes") {
  Part part;
  const auto clip = part.session.view().tracks.at(0).clips.at(0);
  REQUIRE(clip.controllers.size() == 7);
  // In the order of their controllers, cc0 to cc127, pitch-bend and pressure,
  // and each controller's by number; beats in the clip's content.
  CHECK(clip.controllers[0].controller == "cc1");
  CHECK(clip.controllers[0].number == 1);
  CHECK(clip.controllers[0].beat == 0.5);
  CHECK(clip.controllers[0].value == 20);
  CHECK(clip.controllers[0].channel == 1);
  CHECK(clip.controllers[4].controller == "cc64");
  CHECK(clip.controllers[4].number == 3);
  CHECK(clip.controllers[4].channel == 2);
  CHECK(clip.controllers[5].controller == "pitch-bend");
  CHECK(clip.controllers[5].value == -1000);
  CHECK(clip.controllers[6].controller == "pressure");
  CHECK(clip.controllers[6].beat == 2);
  CHECK(part.run("view").find(
            "    note number 2 start 2 length 1 key 64 velocity 90 channel 1\n"
            "    controller name cc1 number 1 beat 0.5 value 20 channel 1\n"
            "    controller name cc1 number 2 beat 2 value 90 channel 1\n"
            "    controller name cc64 number 1 beat 0 value 127 channel 1\n"
            "    controller name cc64 number 2 beat 1.5 value 0 channel 1\n"
            "    controller name cc64 number 3 beat 3 value 127 channel 2\n"
            "    controller name pitch-bend number 1 beat 1 value -1000 channel 2\n"
            "    controller name pressure number 1 beat 2 value 50 channel 1\n"
            "  clip ") != std::string::npos);
  CHECK(part.session.view().tracks.at(0).clips.at(1).controllers.empty());
}

TEST_CASE("the notes view keeps counting controllers among the other messages") {
  Part part;
  const auto notes = part.run("notes Keys played");
  CHECK(notes == "1. bar 5:1, 1 beat, key 60, velocity 100, channel 1\n"
                 "2. bar 5:3, 1 beat, key 64, velocity 90, channel 1\n"
                 "7 other messages\n");
  part.run("controller add Keys played cc11 5:2 100 5:3 80");
  CHECK(part.run("notes Keys played") ==
        "1. bar 5:1, 1 beat, key 60, velocity 100, channel 1\n"
        "2. bar 5:3, 1 beat, key 64, velocity 90, channel 1\n"
        "9 other messages\n");
  CHECK(part.session.view().tracks.at(0).clips.at(0).others == 9);
}

TEST_CASE("controller add adds messages on channel 1, several as one step of undo") {
  Part part;
  // A pedal block: its press and its release.
  CHECK(part.run("controller add Keys played cc64 5:2 127 5:3.5 0") ==
        "added 2 cc64 messages to played on Keys\n");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 5 messages\n"
        "   1. bar 5:1, value 127, channel 1\n"
        "   2. bar 5:2, value 127, channel 1\n"
        "   3. bar 5:2.5, value 0, channel 1\n"
        "   4. bar 5:3.5, value 0, channel 1\n"
        "   5. bar 5:4, value 127, channel 2\n");
  CHECK(part.run("undo") == "undid controller add Keys played cc64 5:2 127 5:3.5 0\n");
  CHECK(part.run("controllers Keys played") == kPlayedControllers);
  part.run("redo");
  CHECK(part.session.view().tracks.at(0).clips.at(0).controllers.size() == 9);

  CHECK(part.run("controller add Keys empty pitch-bend 9 8191") ==
        "added a pitch-bend message to empty on Keys at 9:1\n");
  CHECK(part.run("controller add Keys empty pitch-bend 9:2 -8192 9:2 0") ==
        "added 2 pitch-bend messages to empty on Keys\n");
  CHECK(part.run("controller add Keys empty pressure 9:4 127") ==
        "added a pressure message to empty on Keys at 9:4\n");
  CHECK(part.run("controller add Keys empty cc0 9 0") ==
        "added a cc0 message to empty on Keys at 9:1\n");
  // Messages on one beat keep the order given, and are numbered so.
  CHECK(part.run("controllers Keys empty") == "cc0: 1 message\n"
                                              "   1. bar 9:1, value 0, channel 1\n"
                                              "pitch-bend: 3 messages\n"
                                              "   1. bar 9:1, value 8191, channel 1\n"
                                              "   2. bar 9:2, value -8192, channel 1\n"
                                              "   3. bar 9:2, value 0, channel 1\n"
                                              "pressure: 1 message\n"
                                              "   1. bar 9:4, value 127, channel 1\n");
  // A message past the content's end extends it, and the window follows when
  // it ended there, as for a note.
  part.run("controller add Keys empty cc7 10:3 90");
  CHECK(part.session.view().tracks.at(0).clips.at(1).length == 6);
}

TEST_CASE("controller move moves messages together, each keeping its channel and its "
          "distance from the first") {
  Part part;
  CHECK(part.run("controller move Keys played cc64 2,3 5:3") ==
        "moved 2 cc64 messages of played on Keys to 5:3\n");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1\n"
        "   2. bar 5:3, value 0, channel 1\n"
        "   3. bar 5:4.5, value 127, channel 2\n");
  CHECK(part.run("controller move Keys played cc64 3 5:2 100") ==
        "moved cc64 message 3 of played on Keys to 5:2, value 100\n");
  CHECK(part.run("controllers Keys played cc64") ==
        "cc64: 3 messages\n"
        "   1. bar 5:1, value 127, channel 1\n"
        "   2. bar 5:2, value 100, channel 2\n"
        "   3. bar 5:3, value 0, channel 1\n");
  // The first named by number leads; the value moves the others with it.
  CHECK(part.run("controller move Keys played cc1 2,1 5:2 30") ==
        "moved 2 cc1 messages of played on Keys to 5:2, value 30\n");
  CHECK(part.run("controllers Keys played cc1") ==
        "cc1: 2 messages\n"
        "   1. bar 5:2, value 30, channel 1\n"
        "   2. bar 5:3.5, value 100, channel 1\n");
  CHECK(part.run("controller move Keys played pitch-bend 1 5 -8192") ==
        "moved pitch-bend message 1 of played on Keys to 5:1, value -8192\n");
  CHECK(part.run("controllers Keys played pitch-bend") ==
        "pitch-bend: 1 message\n   1. bar 5:1, value -8192, channel 2\n");
  // Two messages on one beat, named in either order, keep their order there:
  // the press stays before the release.
  part.run("controller add Keys empty cc64 9:2 127 9:2 0");
  part.run("controller move Keys empty cc64 2,1 9:3");
  CHECK(part.run("controllers Keys empty cc64") ==
        "cc64: 2 messages\n"
        "   1. bar 9:3, value 127, channel 1\n"
        "   2. bar 9:3, value 0, channel 1\n");
}

TEST_CASE("controller remove removes the messages") {
  Part part;
  CHECK(part.run("controller remove Keys played cc64 1,3") ==
        "removed 2 cc64 messages from played on Keys\n");
  CHECK(part.run("controller remove Keys played pressure 1") ==
        "removed pressure message 1 from played on Keys\n");
  CHECK(part.run("controllers Keys played") == "cc1: 2 messages\n"
                                               "   1. bar 5:1.5, value 20, channel 1\n"
                                               "   2. bar 5:3, value 90, channel 1\n"
                                               "cc64: 1 message\n"
                                               "   1. bar 5:2.5, value 0, channel 1\n"
                                               "pitch-bend: 1 message\n"
                                               "   1. bar 5:2, value -1000, channel 2\n");
  // The notes are untouched.
  CHECK(part.run("notes Keys played") ==
        "1. bar 5:1, 1 beat, key 60, velocity 100, channel 1\n"
        "2. bar 5:3, 1 beat, key 64, velocity 90, channel 1\n"
        "4 other messages\n");
}

TEST_CASE("each controller refusal changes nothing") {
  Part part;
  checkRefused(
      part,
      {"controllers", "controllers Keys", "controllers Keys played cc64 x",
       "controllers Keys played cc128", "controllers Drums played", "controllers Keys x",
       "controller", "controller fly", "controller add", "controller add Keys played",
       "controller add Keys played cc64", "controller add Keys played cc64 5",
       "controller add Keys played cc64 5 127 6", "controller add Keys played cc128 5 0",
       "controller add Keys played cc-1 5 0", "controller add Keys played ccx 5 0",
       "controller add Keys played cc01 5 0", "controller add Keys played cc 5 0",
       "controller add Keys played mod 5 0", "controller add Keys played cc64 5 128",
       "controller add Keys played cc64 5 -1", "controller add Keys played cc64 5 1.5",
       "controller add Keys played cc64 5 +1", "controller add Keys played cc64 5 x",
       "controller add Keys played cc64 x 0", "controller add Keys played cc64 4 0",
       "controller add Keys played cc64 5 0 4:4 0",
       "controller add Keys played pressure 5 128",
       "controller add Keys played pitch-bend 5 8192",
       "controller add Keys played pitch-bend 5 -8193",
       "controller add Drums played cc64 5 0", "controller add Keys x cc64 5 0",
       "controller move Keys played cc64", "controller move Keys played cc64 1",
       "controller move Keys played cc64 4 5", "controller move Keys played cc64 0 5",
       "controller move Keys played cc64 1,1 5", "controller move Keys played cc64 2-1 5",
       "controller move Keys played cc64 x 5", "controller move Keys played cc64 1, 5",
       "controller move Keys played cc64 1 4", "controller move Keys played cc64 1 5 128",
       "controller move Keys played cc1 1,2 5 100",
       "controller move Keys played cc1 2,1 5 60",
       "controller move Keys played cc64 1 5 0 x", "controller move Keys played cc7 1 5",
       "controller move Keys played pitch-bend 1 5 8192",
       "controller move Keys played cc128 1 5", "controller remove Keys played cc64",
       "controller remove Keys played cc64 4", "controller remove Keys played cc64 1 2",
       "controller remove Keys played cc64 1,1", "controller remove Keys played cc7 1",
       "controller remove Keys played cc64,cc1 1"});
  CHECK(part.session.run("controller fly") ==
        "error: usage: controller add|move|remove ...\n");
  CHECK(part.session.run("controller add Keys played cc64 5") ==
        "error: usage: controller add <track> <clip> <controller> <position> <value> "
        "[<position> <value>]...\n");
  constexpr char kNoController[] =
      "error: controller: a controller is cc0 to cc127, pitch-bend or pressure: cc128\n";
  CHECK(part.session.run("controller add Keys played cc128 5 0") == kNoController);
  CHECK(part.session.run("controller add Keys played cc64 5 128") ==
        "error: value: must be from 0 to 127: 128\n");
  CHECK(part.session.run("controller add Keys played pitch-bend 5 8192") ==
        "error: value: must be from -8192 to 8191: 8192\n");
  CHECK(part.session.run("controller add Keys played cc64 4 0") ==
        "error: controller: a message must be from 5:1, where the clip's content "
        "begins: 4\n");
  CHECK(part.session.run("controller move Keys played cc64 4 5") ==
        "error: controller: played on Keys has no cc64 message 4\n");
  CHECK(part.session.run("controller move Keys played cc64 1,1 5") ==
        "error: controller: message 1 is named twice\n");
  CHECK(part.session.run("controller move Keys played cc64 x 5") ==
        "error: controller: messages are numbers such as 3, 1,4 or 2-5: x\n");
  CHECK(part.session.run("controller move Keys played cc1 1,2 5 100") ==
        "error: controller: a value must be from 0 to 127\n");
  CHECK(part.session.run("controllers Keys played cc128") == kNoController);
}

TEST_CASE("undo gives back the views, the saved bytes and the bounce from before each "
          "controller command, and redo those from after it") {
  Part part;
  for (const auto& command : std::vector<std::string>{
           "controller add Keys played cc64 5:2 127 5:3.5 0",
           "controller add Keys empty pitch-bend 9:2 4000",
           "controller move Keys played cc1 1,2 5:2 10",
           "controller move Keys played cc64 3 6:2",
           "controller remove Keys played pitch-bend 1",
           "controller remove Keys played cc64 1-5"}) {
    CAPTURE(command);
    const auto before = stateOf(part);
    part.run(command);
    const auto after = stateOf(part);
    CHECK(after != before);
    CHECK(part.run("undo") == "undid " + command + '\n');
    CHECK(stateOf(part) == before);
    CHECK(part.run("redo") == "redid " + command + '\n');
    CHECK(stateOf(part) == after);
  }
  // A move to where the messages are, with the value they hold, changes
  // nothing and is no step of undo.
  part.run("controller move Keys played cc1 1 5:2 10");
  part.run("controller move Keys played cc1 1,2 5:2");
  CHECK(part.run("undo") == "undid controller remove Keys played cc64 1-5\n");
}

TEST_CASE("a new soundfont track hears its clips' controllers: each command that "
          "changes what they set changes the bounce") {
  // A soundfont track made before control inputs ignores them, until `track
  // sound` (test_daw_instrument_controls.cpp).
  Part part;
  part.run("note add Keys empty 9 1 67");
  auto sound = part.bounce("before.wav");
  for (const auto& command : std::vector<std::string>{
           "controller add Keys empty pitch-bend 9 8191 9:2 -8192",
           "controller add Keys empty cc7 9:1.5 0",
           "controller move Keys played cc1 1,2 5:2 10",
           "controller remove Keys played cc64 1-3"}) {
    CAPTURE(command);
    part.run(command);
    const auto after = part.bounce("after.wav");
    CHECK(after != sound);
    sound = after;
  }
}

TEST_CASE("a clip's controller messages are saved with it and come back on reopen") {
  Part part;
  part.run("controller add Keys empty cc11 9 64 9:3 100");
  part.run("controller add Keys empty pitch-bend 9:2 -4096");
  part.run("save " + part.folder.quoted("song.mg"));
  Session fresh;
  REQUIRE(fresh.run("open " + part.folder.quoted("song.mg")).rfind("opened ", 0) == 0);
  CHECK(fresh.run("view") == part.run("view"));
  CHECK(fresh.run("controllers Keys empty") == part.run("controllers Keys empty"));
  CHECK(fresh.run("controllers Keys played") == kPlayedControllers);
}

TEST_CASE("controller commands run while playing, undo and redo included, and no Engine "
          "is built") {
  Part part;
  part.run("play");
  part.steps(20);
  const auto built = part.session.enginesBuilt();
  for (const auto* command : {"controller add Keys played cc64 5:2 127 5:3.5 0",
                              "controller move Keys played cc1 1 5:2 64",
                              "controller remove Keys played pressure 1"}) {
    CAPTURE(command);
    part.run(command);
    part.steps(4);
    part.run("undo");
    part.steps(4);
    part.run("redo");
    part.steps(4);
  }
  CHECK(part.session.enginesBuilt() == built);
  CHECK(part.run("controllers Keys played cc64").rfind("cc64: 5 messages\n", 0) == 0);
  part.run("stop");
}

TEST_CASE("help lists the controller commands") {
  Part part;
  const auto help = part.run("help");
  for (const auto* usage :
       {"controllers <track> <clip> [controller]",
        "controller add <track> <clip> <controller> <position> <value> [<position> "
        "<value>]...",
        "controller move <track> <clip> <controller> <messages> <position> [value]",
        "controller remove <track> <clip> <controller> <messages>"}) {
    CAPTURE(usage);
    CHECK(help.find(std::string("\n") + usage + "  ") != std::string::npos);
  }
}
