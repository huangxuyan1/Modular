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
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "Bounce.h"
#include "Playback.h"
#include "Project.h"
#include "Session.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"

#include "MidiTestFiles.h"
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
};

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

struct Heard {
  std::vector<float> left, right;
  std::size_t opened = 0, finished = 0, dropped = 0;
  std::size_t queued = 0; // blocks it says it still holds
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
  void drop() override { ++heard_->dropped; }

private:
  std::shared_ptr<Heard> heard_;
};

daw::OpenDevice testDevice(const std::shared_ptr<Heard>& heard) {
  return [heard](double, std::uint32_t) -> std::unique_ptr<daw::SoundDevice> {
    ++heard->opened;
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
void addNotes(Player& player, std::vector<Held> notes, double length) {
  std::vector<ClipNode::Entry> entries;
  for (const auto& note : notes) {
    entries.push_back({note.from, MidiMsg{0x90, note.key, 127}});
    entries.push_back({note.to, MidiMsg{0x80, note.key, 0}});
  }
  std::stable_sort(entries.begin(), entries.end(),
                   [](const auto& a, const auto& b) { return a.beat < b.beat; });
  auto& project = player.session.workspace();
  project.beginBatch("notes");
  daw::addClip(project, player.track(), 0.0, length, std::move(entries), 0.0, "notes");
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

// --- a node that records what it hears ---------------------------------------

struct Received {
  std::uint64_t frame; // in stream time
  MidiMsg message;
};

class RecorderNode : public Node {
public:
  explicit RecorderNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::event(subtype::Midi), "in");
  }
  PortId in() const { return in_; }
  void process(ProcessContext& ctx) override {
    for (const Event& event : ctx.eventsIn(in_))
      received.push_back({ctx.blockStartFrame() + event.offset, event.as<MidiMsg>()});
  }
  std::vector<Received> received;

private:
  PortId in_ = kNoPort;
};

constexpr std::array<std::uint32_t, 6> kBlockSizes{1, 7, 64, 97, 509, 512};

} // namespace

// --- the live event node -----------------------------------------------------

TEST_CASE("a live event node sends each event the frames after the next block's start "
          "it was asked to, however the stream is cut") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    Graph graph;
    const auto live = graph.addNode<LiveEventNode>(subtype::Midi);
    const auto recorder = graph.addNode<RecorderNode>();
    graph.connect(live, static_cast<LiveEventNode&>(graph.node(live)).out(), recorder,
                  static_cast<RecorderNode&>(graph.node(recorder)).in());
    auto& source = static_cast<LiveEventNode&>(graph.node(live));
    const auto& heard = static_cast<RecorderNode&>(graph.node(recorder)).received;
    Engine engine(graph, 48000.0, frames);
    // Sent before any block, then after 1009 frames of blocks.
    source.send(MidiMsg{0x90, 60, 100});
    source.send(MidiMsg{0x80, 60, 0}, 1201);
    source.send(MidiMsg{0x90, 62, 90}, 1201); // after the note-off on its frame
    while (engine.streamTime() < 1009) engine.process(frames);
    const auto sentAt = engine.streamTime();
    REQUIRE(sentAt + 13 < 1201);
    source.send(MidiMsg{0x90, 64, 80}, 13);
    CHECK(source.queued() == 3);
    while (engine.streamTime() < 3000) engine.process(frames);
    CHECK(source.queued() == 0);
    REQUIRE(heard.size() == 4);
    CHECK(heard[0].frame == 0);
    CHECK(heard[0].message.data1 == 60);
    CHECK(heard[1].frame == sentAt + 13);
    CHECK(heard[1].message.data1 == 64);
    CHECK(heard[2].frame == 1201);
    CHECK(heard[2].message.status == 0x80);
    CHECK(heard[3].frame == 1201);
    CHECK(heard[3].message.data1 == 62);
  }
}

TEST_CASE("a live event node's flush sends what it holds on the next block's first "
          "frame, in order, and a new running life starts with nothing held") {
  Graph graph;
  const auto live = graph.addNode<LiveEventNode>(subtype::Midi);
  const auto recorder = graph.addNode<RecorderNode>();
  graph.connect(live, static_cast<LiveEventNode&>(graph.node(live)).out(), recorder,
                static_cast<RecorderNode&>(graph.node(recorder)).in());
  auto& source = static_cast<LiveEventNode&>(graph.node(live));
  auto& heard = static_cast<RecorderNode&>(graph.node(recorder)).received;
  {
    Engine engine(graph, 48000.0, 64);
    source.send(MidiMsg{0x90, 60, 100});
    source.send(MidiMsg{0x80, 60, 0}, 24000);
    engine.process(64);
    source.flush();
    source.send(MidiMsg{0x90, 67, 100});
    engine.process(64);
    REQUIRE(heard.size() == 3);
    CHECK(heard[1].frame == 64);
    CHECK(heard[1].message.status == 0x80);
    CHECK(heard[2].frame == 64);
    CHECK(heard[2].message.data1 == 67);
    source.send(MidiMsg{0x80, 67, 0}, 24000);
  }
  // A new Engine prepares it again: what it held was meant for the last one.
  heard.clear();
  Engine again(graph, 48000.0, 64);
  CHECK(source.queued() == 0);
  for (int i = 0; i < 500; ++i) again.process(64);
  CHECK(heard.empty());
}

TEST_CASE("a live event node saves its subtype and nothing it was sent") {
  Workspace project;
  const auto live = project.graph().addNode<LiveEventNode>(subtype::Midi);
  auto& source = static_cast<LiveEventNode&>(project.graph().node(live));
  source.send(MidiMsg{0x90, 60, 100}, 7);
  const auto codecs = liveEventCodecs();
  std::ostringstream saved;
  saveGraph(project, saved, codecs);
  CHECK(saved.str().find("\"modular.live-events/1\"\nSETTINGS \"" +
                         std::to_string(subtype::Midi) + "\"\nCONTENT \"\"\n") !=
        std::string::npos);
  std::istringstream in(saved.str());
  const auto opened = openGraph(in, codecs);
  const auto& node = opened.graph().node(live);
  REQUIRE(typeid(node) == typeid(LiveEventNode));
  const auto& reopened = static_cast<const LiveEventNode&>(node);
  CHECK(reopened.eventSubtype() == subtype::Midi);
  CHECK(reopened.out() == source.out());
  CHECK(reopened.queued() == 0);
}

// --- the live notes in a track -----------------------------------------------

TEST_CASE("track add builds a track's live notes, merged with its clips, and an older "
          "project gains them on open, unchanged for undo and save") {
  Player player;
  auto& project = player.session.workspace();
  REQUIRE(daw::liveNotesOf(project, player.track()) != nullptr);
  CHECK(daw::liveNotesOf(project, player.track())->eventSubtype() == subtype::Midi);
  CHECK_FALSE(daw::ensureLiveNotes(project));

  // A project saved before tracks had live notes: the same track without them.
  auto& inner =
      static_cast<Supernode&>(project.graph().node(player.track())).inner();
  NodeId source = kNoNode;
  for (const auto id : inner.nodeIds())
    if (typeid(inner.node(id)) == typeid(LiveEventNode)) source = id;
  REQUIRE(source != kNoNode);
  const auto wire = inner.connectionsOf(source).at(0);
  inner.disconnect(wire.dstNode, wire.dstPort);
  inner.removeNode(source);
  inner.removePort(wire.dstNode, wire.dstPort);
  CHECK(daw::liveNotesOf(project, player.track()) == nullptr);
  CHECK(player.session.run("audition Steady 60") ==
        "error: audition: Steady: the track has no live notes\n");
  const auto older = player.folder.quoted("older.modular");
  player.run("save " + older);
  CHECK(player.run("open " + older).rfind("opened ", 0) == 0);
  CHECK(daw::liveNotesOf(player.session.workspace(), player.track()) != nullptr);
  CHECK_FALSE(player.session.unsaved());
  CHECK(player.run("undo") == "nothing to undo\n");
  CHECK(player.run("audition Steady 60") == "sounded key 60 on Steady\n");
}

// --- Stop -------------------------------------------------------------------

TEST_CASE("a note's release rings past Stop, heard sample for sample as a bounce of "
          "the same note stopped there, at every block size") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    // The stop falls on a block's edge and on a beat a double holds exactly:
    // a whole number of 64ths of a beat, each 375 frames at tempo 120.
    const std::size_t stop = std::lcm<std::size_t>(frames, 375);
    const double stopBeat = static_cast<double>(stop) / 24000.0;
    Player played(frames);
    addNotes(played, {{0.0, 10.0}}, 10.0);
    Player stopped(frames);
    addNotes(stopped, {{0.0, stopBeat}}, stopBeat);
    const auto left = bounced(stopped, 0), right = bounced(stopped, 1);
    // The bounce rings on past the stop for most of a second.
    REQUIRE(left.size() > stop + 4000);

    played.heard->queued = 4;
    played.run("play");
    played.play(stop);
    REQUIRE(played.heard->left.size() == stop);
    played.run("stop");
    played.ring(left.size() - stop + 2400);
    CHECK(same(played.heard->left, left));
    CHECK(same(played.heard->right, right));
    // Nothing the device held was dropped, and it is open still.
    CHECK(played.heard->dropped == 0);
    CHECK(played.heard->finished == 0);
  }
}

TEST_CASE("Play after Stop goes on with the running Engine, and the tail of the last "
          "note rings into it") {
  Player player(512);
  // A note to the stop, at beat 1, and another at beat 2.
  addNotes(player, {{0.0, 4.0}, {2.0, 2.5, 64}}, 4.0);
  player.run("play");
  player.play(24064); // 47 blocks: to beat 1.0027
  CHECK(player.run("stop") == "stopped at bar 1:2.003\n");
  player.ring(2048);
  const auto built = player.session.enginesBuilt();
  CHECK(player.run("play") == "playing from bar 1:2.003\n");
  player.play(4096);
  CHECK(player.session.enginesBuilt() == built);
  // The release rang through the four stopped blocks and on into the Play:
  // it was not cut by a new Engine.
  const auto& heard = player.heard->left;
  REQUIRE(heard.size() == 24064 + 2048 + 4096);
  CHECK(heard[24064 + 2048] != 0.0f);
  CHECK(std::abs(heard[24064 + 2048]) < std::abs(heard[24063]));
}

// --- the keys ------------------------------------------------------------------

TEST_CASE("audition sounds the track's own preset through its strip: its volume, pan "
          "and mute heard") {
  for (const auto frames : {64u, 97u, 509u}) {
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
  // 375 frames, a 64th of a beat: the second key comes two blocks in.
  Player played(375);
  Player bounce(375);
  addNotes(bounce, {{0.0, 2.0 / 64, 64}, {2.0 / 64, 2.0 / 64 + 1.0, 67}}, 2.0);
  const auto left = bounced(bounce, 0);
  played.run("audition Steady 64 127");
  played.ring(750);
  played.run("audition Steady 67 127");
  played.ring(left.size() + 4800);
  CHECK(same(played.heard->left, left));
}

TEST_CASE("a key held while commands run sounds as long as they allow: an edit elsewhere "
          "keeps it, and removing its track ends it") {
  Player played(512);
  Player alone(512);
  addNotes(alone, {{0.0, 1.0, 64}}, 1.0);
  const auto left = bounced(alone, 0);
  played.run("audition Steady 64 127");
  played.ring(5120);
  const auto built = played.session.enginesBuilt();
  // A structural edit while stopped is taken between two blocks: the Engine
  // is built again from the running one, which hands the held key over.
  played.run("track add Other " + played.folder.quoted("steady.sf2"));
  CHECK(played.session.enginesBuilt() == built + 1);
  played.ring(left.size() - 5120 + 4800);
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

// --- the playhead -------------------------------------------------------------

TEST_CASE("the playhead is the beat heard: behind the beat made by the device's queue "
          "and the main output's path latency, at the tempo heard") {
  // The play loop itself, with a node the session would not save: the session
  // reads the playhead from it as status and the views print it.
  const auto font = steadyFont(kLongRelease);
  for (const double tempo : {120.0, 60.0}) {
    CAPTURE(tempo);
    const double framesPerBeat = 48000.0 * 60.0 / tempo;
    auto project = daw::newProject();
    daw::transportNodes(project)->timer->setTempo(tempo);
    const auto track = daw::makeTrack(
        project, "Steady", daw::soundFontInstrument("steady.sf2", font, 0, 0));
    daw::addClip(project, track, 0.0, 8.0, {{0.0, MidiMsg{0x90, 60, 127}}}, 0.0, "held");
    // A node on the track delays it by 37 frames: every other path is lined up
    // with it, so the main output lags the timeline by 37 frames.
    delayTrack(project, track, 37);
    const auto heard = std::make_shared<Heard>();
    daw::Playback playback(testDevice(heard), 500, true);
    CHECK(playback.start(project) == 0.0);
    // Ten blocks made, four of them still queued: the frame heard is 3000,
    // less the 37.
    heard->queued = 4;
    for (int block = 0; block < 10; ++block) REQUIRE(playback.step());
    REQUIRE(playback.heard());
    CHECK(*playback.heard() == doctest::Approx(2963.0 / framesPerBeat).epsilon(1e-12));
    // None queued: 5500 made, and heard 37 frames behind.
    heard->queued = 0;
    REQUIRE(playback.step());
    CHECK(*playback.heard() == doctest::Approx(5463.0 / framesPerBeat).epsilon(1e-12));

    // Stopped, the timeline halts at the beat made; the playhead reaches it
    // once the device plays the first block made after Stop, and is then the
    // timer's.
    playback.stop();
    const auto& timer = *daw::transportNodes(project)->timer;
    CHECK(timer.position() == doctest::Approx(5500.0 / framesPerBeat).epsilon(1e-12));
    REQUIRE(playback.heard());
    CHECK(*playback.heard() == doctest::Approx(5463.0 / framesPerBeat).epsilon(1e-12));
    CHECK_FALSE(playback.step());
    CHECK_FALSE(playback.heard());
    // The Engine goes before the project does.
    playback.halt();
  }
}

// --- what halts the Engine ----------------------------------------------------

TEST_CASE("new, open and bounce halt the Engine first: what rang stops, and the next "
          "Play builds it again") {
  for (const auto* halts : {"bounce", "new", "open"}) {
    CAPTURE(halts);
    Player player(512);
    addNotes(player, {{0.0, 4.0}}, 4.0);
    const auto file = player.folder.quoted("song.modular");
    player.run("save " + file);
    player.run("play");
    player.play(2048);
    player.run("stop");
    player.ring(512);
    const std::string command = halts == std::string("bounce")
                                    ? "bounce " + player.folder.quoted("song.wav")
                                : halts == std::string("open") ? "open " + file
                                                                : "new";
    player.run(command);
    const auto haltedAt = player.heard->left.size();
    player.ring(2048);
    // The release was ringing; from the halt, silence.
    CHECK(player.heard->left[haltedAt - 1] != 0.0f);
    CHECK(std::all_of(player.heard->left.begin() + static_cast<std::ptrdiff_t>(haltedAt),
                      player.heard->left.end(), [](float s) { return s == 0.0f; }));
    const auto built = player.session.enginesBuilt();
    player.run("play");
    CHECK(player.session.enginesBuilt() == built + 1);
  }
}
