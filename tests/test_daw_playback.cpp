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
#include <numeric>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Bounce.h"
#include "Playback.h"
#include "Project.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/TimelineNodes.h"

#include "SoundFontTestFiles.h"

// The project's Engine runs while the song is stopped (plugin hosting ticket
// 06): a note's release rings after Stop as a bounce of the notes stopped
// there rings, the keys sound through a track's own instrument and strip, the
// playhead shows the beat heard behind the main output's path latency, and
// edits while stopped are taken between two blocks. Driven by command text,
// with a device the test steps by hand and reads, as the session tests do.
// Every soundfont and MIDI file is built here; the repository ships none.

using namespace modular;
using namespace modular::nodes;
using daw::Session;
using sf2test::set;
namespace gen = sf2test::gen;

namespace {

// --- files -------------------------------------------------------------------

struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-playback-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  std::string write(const std::string& name,
                    const std::vector<std::uint8_t>& bytes) const {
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

// One zone looping a steady sample of 8000, full left. At velocity 127 a note
// leaves about 0.15 on the left and zeros on the right, from a near-instant
// attack, and is released over `release` timecents.
sf2test::Bytes steadyFont(int release) {
  sf2test::File file;
  sf2test::Sample sample{"steady", std::vector<std::int16_t>(400, 8000)};
  sample.loop = sf2test::Loop{100, 300};
  file.samples.push_back(sample);
  file.instruments.push_back(
      {"steady", {{{set(gen::kReleaseVolEnv, release), set(gen::kPan, -500),
                    set(gen::kSampleModes, 1), set(gen::kSampleId, 0)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// A release of a quarter of a second: long enough to ring across many
// blocks after Stop.
constexpr int kLongRelease = -2400;

// --- a device the test reads -------------------------------------------------

// What a test's device was given. It says it still holds the last `queued`
// blocks, and dropping them takes them out of what was heard.
struct Heard {
  std::vector<float> left, right;
  std::size_t opened = 0, finished = 0, dropped = 0;
  std::size_t queued = 0; // blocks it says it still holds
  std::uint32_t block = 0;
};

class TestDevice : public daw::SoundDevice {
public:
  explicit TestDevice(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float> right) override {
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    heard_->right.insert(heard_->right.end(), right.begin(), right.end());
    return {};
  }
  void finish() override { ++heard_->finished; }
  std::size_t queued() const override { return heard_->queued; }
  void drop() override {
    const auto frames = std::min(heard_->queued * heard_->block, heard_->left.size());
    heard_->left.resize(heard_->left.size() - frames);
    heard_->right.resize(heard_->right.size() - frames);
    ++heard_->dropped;
  }

private:
  std::shared_ptr<Heard> heard_;
};

daw::OpenDevice testDevice(const std::shared_ptr<Heard>& heard) {
  return [heard](double, std::uint32_t block) -> std::unique_ptr<daw::SoundDevice> {
    ++heard->opened;
    heard->block = block;
    return std::make_unique<TestDevice>(heard);
  };
}

// A session whose device the test steps by hand, a block of `frames` at a
// time, with one track named Steady on the steady font. At tempo 120 a beat
// is 24000 frames.
struct Player {
  explicit Player(std::uint32_t frames = 500, int release = kLongRelease)
      : frames(frames), session(Session::Options{frames, testDevice(heard), true}) {
    run("track add Steady " + folder.write("steady.sf2", steadyFont(release)));
  }
  std::string run(const std::string& command) {
    const auto reply = session.run(command);
    REQUIRE_MESSAGE(reply.rfind("error:", 0) != 0, command << " -> " << reply);
    return reply;
  }
  // Steps for at least `count` frames: whole blocks, playing or stopped.
  void play(std::size_t count) {
    for (std::size_t made = 0; made < count; made += frames) REQUIRE(session.step());
  }
  void ring(std::size_t count) {
    for (std::size_t made = 0; made < count; made += frames)
      REQUIRE_FALSE(session.step());
  }
  NodeId track() { return daw::tracks(session.workspace()).at(0); }

  Folder folder;
  std::shared_ptr<Heard> heard = std::make_shared<Heard>();
  std::uint32_t frames;
  Session session;
};

// A clip on the session's track holding notes at exact beats, each a key held
// from a beat to a beat, velocity 127 on channel 1, built through the DAW's
// own template so its beats need no text.
struct Held {
  double from, to;
  std::uint8_t key = 60;
};
void addNotes(Player& player, std::vector<Held> notes, double length,
              NodeId track = kNoNode) {
  std::vector<ClipNode::Entry> entries;
  for (const auto& note : notes) {
    entries.push_back({note.from, MidiMsg{0x90, note.key, 127}});
    entries.push_back({note.to, MidiMsg{0x80, note.key, 0}});
  }
  std::stable_sort(entries.begin(), entries.end(),
                   [](const auto& a, const auto& b) { return a.beat < b.beat; });
  auto& project = player.session.workspace();
  project.beginBatch("notes");
  daw::addClip(project, track == kNoNode ? player.track() : track, 0.0, length,
               std::move(entries), 0.0, "notes");
  project.commitBatch();
}

// The bounce of a session that has never played, one channel.
std::vector<float> bounced(Player& player, int channel) {
  REQUIRE(player.session.enginesBuilt() == 0);
  const auto rendering = daw::renderSong(player.session.workspace());
  std::vector<float> samples;
  for (std::size_t i = 0; i < rendering.frames; ++i)
    samples.push_back(rendering.interleaved[2 * i + channel]);
  return samples;
}

bool quiet(const std::vector<float>& samples, std::size_t from) {
  return std::all_of(samples.begin() + static_cast<std::ptrdiff_t>(from), samples.end(),
                     [](float sample) { return std::abs(sample) < 1e-4f; });
}

bool same(const std::vector<float>& heard, const std::vector<float>& bounce) {
  return heard.size() >= bounce.size() &&
         std::equal(bounce.begin(), bounce.end(), heard.begin()) &&
         quiet(heard, bounce.size());
}

// --- a node that delays ------------------------------------------------------

// Delays a stereo signal by a fixed number of frames and says so, as a
// lookahead limiter does.
class DelayNode : public Node {
public:
  DelayNode(Graph& graph, std::uint32_t frames) : Node(graph), frames_(frames) {
    in_ = addInput(PortType::audio(2), "in");
    out_ = addOutput(PortType::audio(2), "out");
  }
  PortId in() const { return in_; }
  PortId out() const { return out_; }
  std::uint32_t latencySamples() const override { return frames_; }
  void prepare(const PrepareInfo&) override {
    for (auto& line : lines_) line.assign(frames_, 0.0f);
    at_ = 0;
  }
  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    auto out = ctx.audioOut(out_);
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) {
      for (std::uint32_t c = 0; c < 2; ++c) {
        const float sample = in.channels[c][i];
        out.channels[c][i] = lines_[c][at_];
        lines_[c][at_] = sample;
      }
      at_ = (at_ + 1) % frames_;
    }
  }

private:
  std::uint32_t frames_;
  PortId in_ = kNoPort, out_ = kNoPort;
  std::array<std::vector<float>, 2> lines_;
  std::uint32_t at_ = 0;
};

// Puts a delay between the track's instrument and its strip.
void delayTrack(Workspace& project, NodeId track, std::uint32_t frames) {
  auto& inner = static_cast<Supernode&>(project.graph().node(track)).inner();
  const auto instrument = daw::instrumentOf(project, track).value();
  const auto audio = inner.node(instrument).outputs()[0].id;
  const auto wire = inner.connectionsOf(instrument, audio).at(0);
  const auto delay = inner.addNode<DelayNode>(frames);
  const auto& node = static_cast<const DelayNode&>(inner.node(delay));
  inner.disconnect(wire.dstNode, wire.dstPort);
  inner.connect(wire.srcNode, wire.srcPort, delay, node.in());
  inner.connect(delay, node.out(), wire.dstNode, wire.dstPort);
}

constexpr std::array<std::uint32_t, 6> kBlockSizes{1, 7, 64, 97, 509, 512};

} // namespace

// --- the live notes in a track -----------------------------------------------

TEST_CASE("track add builds a track's live notes; a project saved before them saves the "
          "bytes it was, and gains them at its first audition as one step of undo") {
  Player player;
  auto& project = player.session.workspace();
  REQUIRE(daw::liveNotesOf(project, player.track()) != nullptr);
  CHECK(daw::liveNotesOf(project, player.track())->eventSubtype() == subtype::Midi);
  CHECK_FALSE(daw::ensureLiveNotes(project));

  // The project daw_cli saved before automation, and so before live notes.
  Folder folder;
  for (const auto* name : {"project.modular", "tone.sf2"})
    folder.write(name, fixture(std::string("before-automation/") + name));
  const auto older = fixture("before-automation/project.modular");
  const std::string olderText(older.begin(), older.end());
  REQUIRE(olderText.find("modular.live-events") == std::string::npos);
  const auto heard = std::make_shared<Heard>();
  Session session(Session::Options{512, testDevice(heard), true});
  const auto file = (folder.path / "project.modular").string();
  CHECK(session.run("open " + folder.quoted("project.modular")) ==
        "opened " + file + '\n');
  const auto tracks = daw::tracks(session.workspace());
  REQUIRE(tracks.size() == 2);
  for (const auto track : tracks)
    CHECK(daw::liveNotesOf(session.workspace(), track) == nullptr);
  CHECK(session.run("save") == "saved " + file + '\n');
  CHECK(folder.read("project.modular") == older);

  // The first audition gives every track its live notes, as its own step.
  CHECK(session.run("audition Piano 60") == "sounded key 60 on Piano\n");
  for (const auto track : tracks)
    CHECK(daw::liveNotesOf(session.workspace(), track) != nullptr);
  CHECK(session.unsaved());
  for (int block = 0; block < 20; ++block) session.step();
  const auto sounding = [&](std::size_t from) {
    return std::any_of(heard->left.begin() + static_cast<std::ptrdiff_t>(from),
                       heard->left.end(), [](float sample) { return sample != 0.0f; });
  };
  CHECK(sounding(0));
  // Undone while the key is held, the key is released: the tone font rings
  // out for half a second, then nothing.
  CHECK(session.run("undo") == "undid audition Piano 60\n");
  for (const auto track : tracks)
    CHECK(daw::liveNotesOf(session.workspace(), track) == nullptr);
  CHECK_FALSE(session.unsaved());
  for (int block = 0; block < 100; ++block) session.step();
  const auto rung = heard->left.size();
  for (int block = 0; block < 100; ++block) session.step();
  CHECK_FALSE(sounding(rung));
  CHECK(session.run("redo") == "redid audition Piano 60\n");
  CHECK(session.run("audition Pad 64") == "sounded key 64 on Pad\n");
  CHECK(session.run("undo") == "undid audition Piano 60\n");
}

// --- Stop -------------------------------------------------------------------

TEST_CASE("Stop: no note from the beat heard on is heard but for the release of one "
          "the dropped blocks began, and a note held across Stop rings out, faded in, as "
          "a bounce of the notes stopped there, at every block size") {
  constexpr auto fade = daw::Playback::kStopFadeFrames;
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    // The beat made at Stop falls on a block's edge and on a beat a double holds
    // exactly: a whole number of 64ths of a beat, each 375 frames at tempo 120,
    // and far enough in for what follows.
    const std::size_t step = std::lcm<std::size_t>(frames, 375);
    const std::size_t stop = (1500 + step - 1) / step * step;
    const double stopBeat = static_cast<double>(stop) / 24000.0;
    // A second note, on a track of its own with a release of a millisecond,
    // begins a 64th of a beat before the beat made: after the beat heard, in
    // the blocks the device still holds at Stop.
    const double lateBeat = stopBeat - 1.0 / 64;
    const std::size_t held = (375 + frames) / frames; // blocks: past its start
    const auto twoTracks = [&](Player& player) {
      player.run("track add Late " + player.folder.write("late.sf2", steadyFont(-12000)));
      return daw::tracks(player.session.workspace()).at(1);
    };
    Player played(frames);
    addNotes(played, {{0.0, 10.0}}, 10.0);
    addNotes(played, {{lateBeat, 10.0, 64}}, 10.0, twoTracks(played));
    // The bounce of both notes stopped at the beat made, and of the held note
    // alone.
    Player both(frames);
    addNotes(both, {{0.0, stopBeat}}, stopBeat);
    addNotes(both, {{lateBeat, stopBeat, 64}}, stopBeat, twoTracks(both));
    Player first(frames);
    addNotes(first, {{0.0, stopBeat}}, stopBeat);
    const auto left = bounced(both, 0), right = bounced(both, 1);
    const auto alone = bounced(first, 0);
    REQUIRE(left.size() > stop + 4000);
    // In a bounce the second note sounds from its start.
    CHECK_FALSE(std::equal(left.begin() + static_cast<std::ptrdiff_t>(stop - 375),
                           left.begin() + static_cast<std::ptrdiff_t>(stop),
                           alone.begin() + static_cast<std::ptrdiff_t>(stop - 375)));

    played.heard->queued = held;
    played.run("play");
    played.play(stop);
    REQUIRE(played.heard->left.size() == stop);
    played.run("stop");
    // The blocks the device held are dropped: the song ends at the beat heard,
    // before the second note began, and the playhead stays there.
    const auto heardTo = stop - held * frames;
    REQUIRE(heardTo < stop - 375);
    REQUIRE(played.heard->left.size() == heardTo);
    CHECK(played.heard->dropped == 1);
    CHECK(played.session.view().transport.position ==
          doctest::Approx(static_cast<double>(heardTo) / 24000.0).epsilon(1e-12));
    played.heard->queued = 0;
    played.ring(left.size() - stop + 2400);
    for (const auto& [heard, bounce] :
         {std::pair{&played.heard->left, &left}, {&played.heard->right, &right}}) {
      // The song to the beat heard, as the bounce plays it.
      const auto songEnd = heard->begin() + static_cast<std::ptrdiff_t>(heardTo);
      CHECK(std::equal(heard->begin(), songEnd, bounce->begin()));
      // Then what the Engine sounded at the beat made, its first frames fading
      // in: the held note's release, ringing on, and of the second note, whose
      // start the device had already been given, only its release.
      bool matches = true;
      for (std::size_t k = 0; k < bounce->size() - stop; ++k) {
        float expected = (*bounce)[stop + k];
        if (k < fade)
          expected *= static_cast<float>(k + 1) / static_cast<float>(fade);
        matches = matches && (*heard)[heardTo + k] == expected;
      }
      CHECK(matches);
      CHECK(quiet(*heard, heardTo + (bounce->size() - stop)));
    }
    // That release is over within 100 frames, a little over 2 ms: from there on
    // only the held note's release is heard, as the bounce of it alone rings.
    const auto& heard = played.heard->left;
    bool onlyFirst = true;
    for (std::size_t k = 100; k < alone.size() - stop; ++k) {
      float expected = alone[stop + k];
      if (k < fade) expected *= static_cast<float>(k + 1) / static_cast<float>(fade);
      onlyFirst = onlyFirst && heard[heardTo + k] == expected;
    }
    CHECK(onlyFirst);
    CHECK(std::any_of(heard.begin() + static_cast<std::ptrdiff_t>(heardTo + 100),
                      heard.begin() + static_cast<std::ptrdiff_t>(heardTo + 4000),
                      [](float sample) { return std::abs(sample) > 1e-3f; }));
    CHECK(played.heard->finished == 0);
    // The playhead never moved past where Stop was pressed.
    CHECK(played.session.view().transport.position ==
          doctest::Approx(static_cast<double>(heardTo) / 24000.0).epsilon(1e-12));
    // A key after Stop, once the release has ended, sounds as its bounce
    // through the same Engine.
    played.ring(24000);
    Player key(frames);
    addNotes(key, {{0.0, 1.0, 64}}, 1.0);
    const auto keyLeft = bounced(key, 0);
    const auto keyFrom = played.heard->left.size();
    played.run("audition Steady 64 127");
    played.ring(keyLeft.size() + 4800);
    const std::vector<float> after(
        played.heard->left.begin() + static_cast<std::ptrdiff_t>(keyFrom),
        played.heard->left.end());
    CHECK(same(after, keyLeft));
  }
}

TEST_CASE("Play after Stop goes on with the running Engine, and the release of the last "
          "note rings into it") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    Player player(frames);
    // A note held past the stop, near beat 1, and another at beat 2.
    addNotes(player, {{0.0, 4.0}, {2.0, 2.5, 64}}, 4.0);
    player.run("play");
    player.play(24000);
    const auto built = player.session.enginesBuilt();
    CHECK(player.run("stop").rfind("stopped at bar 1:", 0) == 0);
    const auto stoppedAt = player.heard->left.size();
    player.ring(2048);
    const auto resumedAt = player.heard->left.size();
    CHECK(player.run("play").rfind("playing from bar 1:", 0) == 0);
    player.play(4096);
    CHECK(player.session.enginesBuilt() == built);
    // The release rang through the stopped blocks and on into the Play: no new
    // Engine cut it.
    const auto& heard = player.heard->left;
    CHECK(heard[resumedAt] != 0.0f);
    CHECK(std::abs(heard[resumedAt]) < std::abs(heard[stoppedAt - 1]));
  }
}

// --- the keys ------------------------------------------------------------------

TEST_CASE("audition sounds the track's own preset through its strip: its volume, pan "
          "and mute heard") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    Player played(frames);
    played.run("track volume Steady -6");
    played.run("track pan Steady 0.5");
    Player bounce(frames);
    bounce.run("track volume Steady -6");
    bounce.run("track pan Steady 0.5");
    addNotes(bounce, {{0.0, 1.0, 64}}, 1.0);
    const auto left = bounced(bounce, 0), right = bounced(bounce, 1);
    REQUIRE(left.size() > 24000);
    // The strip changes the key: at rest it would sound otherwise.
    Player plain(frames);
    addNotes(plain, {{0.0, 1.0, 64}}, 1.0);
    CHECK(bounced(plain, 0) != left);

    CHECK(played.run("audition Steady 64 127") == "sounded key 64 on Steady\n");
    played.ring(left.size() + 4800);
    CHECK(same(played.heard->left, left));
    CHECK(same(played.heard->right, right));

    // Muted, the key is not heard, once the mute has closed: it fades in a few
    // milliseconds, as it does while playing.
    played.run("track mute Steady on");
    played.ring(4800);
    const auto before = played.heard->left.size();
    played.run("audition Steady 64 127");
    played.ring(24000);
    CHECK(quiet(played.heard->left, before));
    CHECK(quiet(played.heard->right, before));
  }
}

TEST_CASE("a new audition on a track releases the key it still holds where the new one "
          "begins") {
  // The second key comes on a block's edge and on a beat a double holds
  // exactly, within the first key's half second: at these block sizes.
  for (const auto frames : {1u, 7u, 64u}) {
    CAPTURE(frames);
    const std::size_t second = std::lcm<std::size_t>(frames, 375);
    const double beat = static_cast<double>(second) / 24000.0;
    Player played(frames);
    Player bounce(frames);
    addNotes(bounce, {{0.0, beat, 64}, {beat, beat + 1.0, 67}}, 2.0);
    const auto left = bounced(bounce, 0);
    played.run("audition Steady 64 127");
    played.ring(second);
    REQUIRE(played.heard->left.size() == second);
    played.run("audition Steady 67 127");
    played.ring(left.size() - second + 4800);
    CHECK(same(played.heard->left, left));
  }
}

TEST_CASE("a key held while commands run sounds as long as they allow: an edit elsewhere "
          "keeps it, and removing its track ends it") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    Player played(frames);
    Player alone(frames);
    addNotes(alone, {{0.0, 1.0, 64}}, 1.0);
    const auto left = bounced(alone, 0);
    played.run("audition Steady 64 127");
    played.ring(5120);
    const auto built = played.session.enginesBuilt();
    // A structural edit while stopped is taken between two blocks: the Engine
    // is built again from the running one, which hands the held key over.
    played.run("track add Other " + played.folder.quoted("steady.sf2"));
    CHECK(played.session.enginesBuilt() == built + 1);
    played.ring(left.size() + 4800 - played.heard->left.size());
    CHECK(same(played.heard->left, left));

    // Removed while its key is held, the track is silent from the next block.
    played.run("audition Steady 64 127");
    played.ring(5120);
    const auto removedAt = played.heard->left.size();
    played.run("track remove Steady");
    played.ring(5120);
    CHECK(std::all_of(played.heard->left.begin() + static_cast<std::ptrdiff_t>(removedAt),
                      played.heard->left.end(), [](float s) { return s == 0.0f; }));
  }
}

// --- the playhead -------------------------------------------------------------

TEST_CASE("the playhead is the beat heard: behind the beat made by the device's queue "
          "and the main output's path latency, at the tempo heard") {
  // The play loop itself, with a node the session would not save: the session
  // reads the playhead from it as status and the views print it.
  const auto font = steadyFont(kLongRelease);
  for (const auto frames : kBlockSizes) {
    for (const double tempo : {120.0, 60.0}) {
      CAPTURE(frames);
      CAPTURE(tempo);
      const double framesPerBeat = 48000.0 * 60.0 / tempo;
      const auto at = [&](double frame) {
        return doctest::Approx(frame / framesPerBeat).epsilon(1e-12);
      };
      auto project = daw::newProject();
      daw::transportNodes(project)->timer->setTempo(tempo);
      const auto track = daw::makeTrack(
          project, "Steady", daw::soundFontInstrument("steady.sf2", font, 0, 0));
      daw::addClip(project, track, 0.0, 8.0, {{0.0, MidiMsg{0x90, 60, 127}}}, 0.0,
                   "held");
      // A node on the track delays it by 37 frames: every other path is lined
      // up with it, so the main output lags the timeline by 37 frames.
      delayTrack(project, track, 37);
      const auto heard = std::make_shared<Heard>();
      daw::Playback playback(testDevice(heard), frames, true);
      CHECK(playback.start(project) == 0.0);
      // Four blocks still queued: the frame heard is four blocks back, less
      // the 37.
      heard->queued = 4;
      const std::size_t blocks = (5000 + frames - 1) / frames;
      for (std::size_t block = 0; block < blocks; ++block) REQUIRE(playback.step());
      const double made = static_cast<double>(blocks * frames);
      REQUIRE(playback.heard());
      CHECK(*playback.heard() == at(made - 4.0 * frames - 37));
      // None queued: heard 37 frames behind the frame made.
      heard->queued = 0;
      REQUIRE(playback.step());
      CHECK(*playback.heard() == at(made + frames - 37));

      // Stop sets the timer to the beat heard, so the playhead stays there.
      playback.stop();
      const auto& timer = *daw::transportNodes(project)->timer;
      CHECK(timer.position() == at(made + frames - 37));
      CHECK_FALSE(playback.heard());
      playback.halt();
    }
  }
}

// --- what halts the Engine ----------------------------------------------------

TEST_CASE("new, open and bounce halt the Engine first: what rang stops, and with the "
          "device open the Engine starts again at once") {
  for (const auto frames : kBlockSizes) {
    for (const std::string halts : {"bounce", "new", "open"}) {
      CAPTURE(frames);
      CAPTURE(halts);
      Player player(frames);
      addNotes(player, {{0.0, 4.0}}, 4.0);
      const auto file = player.folder.quoted("song.modular");
      player.run("save " + file);
      player.run("play");
      player.play(2048);
      player.run("stop");
      // The held note's release, and a key, ring after Stop.
      player.run("audition Steady 60 127");
      player.ring(512);
      const auto built = player.session.enginesBuilt();
      player.run(halts == "bounce" ? "bounce " + player.folder.quoted("song.wav")
                 : halts == "open" ? "open " + file
                                   : std::string("new"));
      CHECK(player.session.enginesBuilt() == built + 1);
      const auto& heard = player.heard->left;
      const auto haltedAt = heard.size();
      player.ring(2048);
      // The key was ringing; from the halt, silence.
      CHECK(heard[haltedAt - 1] != 0.0f);
      const auto from = heard.begin() + static_cast<std::ptrdiff_t>(haltedAt);
      CHECK(std::all_of(from, heard.end(), [](float s) { return s == 0.0f; }));
      // A command that fails halts nothing.
      player.run("play");
      player.play(2048);
      player.run("stop");
      const auto before = player.session.enginesBuilt();
      CHECK(player.session.run("open " + player.folder.quoted("none.modular"))
                .rfind("error: ", 0) == 0);
      CHECK(player.session.run("bounce") == "error: usage: bounce <WAV file>\n");
      CHECK(player.session.enginesBuilt() == before);
    }
  }
}
