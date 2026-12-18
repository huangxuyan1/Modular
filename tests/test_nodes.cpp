#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MidiNodes.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/WavRecorderNode.h"
#include "WavTestFiles.h"
#include "modular/nodes/ManualTriggerNode.h"
#include "modular/nodes/WavFile.h"

using namespace modular;
using namespace modular::nodes;

namespace {

// A node and its id kept together. addNode() returns the id alone, and wiring
// needs both: the id to name the node, and the node itself to ask it for a
// port id through the accessors it publishes. No test below names a port by
// position.
template <class T>
struct Placed {
  NodeId id = kNoNode;
  T* node = nullptr;
  T* operator->() const { return node; }
};

template <class T, class... Args>
Placed<T> place(Graph& g, Args&&... args) {
  const NodeId id = g.addNode<T>(std::forward<Args>(args)...);
  return Placed<T>{id, static_cast<T*>(&g.node(id))};
}

// A steady audio level, so mixing can be checked as exact arithmetic.
class ConstAudioNode : public Node {
public:
  ConstAudioNode(Graph& graph, float v, std::uint32_t channels)
      : Node(graph), v_(v), channels_(channels) {
    out_ = addOutput(PortType::audio(channels), "out");
  }

  PortId out() const { return out_; }

  void process(ProcessContext& ctx) override {
    const auto out = ctx.audioOut(out_);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) out.channels[c][i] = v_;
  }

private:
  PortId out_ = kNoPort;
  float v_;
  std::uint32_t channels_;
};

class ScheduledTriggers : public Node {
public:
  ScheduledTriggers(Graph& graph, std::vector<std::uint64_t> frames)
      : Node(graph), frames_(std::move(frames)) {
    out = addOutput(PortType::event(subtype::Trigger), "trigger");
  }
  void process(ProcessContext& ctx) override {
    for (auto frame : frames_)
      if (frame >= ctx.blockStartFrame() && frame < ctx.blockStartFrame() + ctx.numFrames())
        ctx.eventsOut(out).push(Event::make(
            static_cast<std::uint32_t>(frame - ctx.blockStartFrame()), TriggerPayload{}));
  }
  PortId out;
private:
  std::vector<std::uint64_t> frames_;
};

class StereoPattern : public Node {
public:
  explicit StereoPattern(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(2), "out");
  }
  void process(ProcessContext& ctx) override {
    constexpr float kSamples[]{0, 0.25f, 0.5f, 0.75f};
    const auto output = ctx.audioOut(out);
    for (std::uint32_t frame = 0; frame < ctx.numFrames(); ++frame) {
      const auto value = kSamples[(ctx.blockStartFrame() + frame) % 4];
      output.channels[0][frame] = value;
      output.channels[1][frame] = -value;
    }
  }
  PortId out;
};

// Records every event on every input at its absolute stream frame, so
// assertions can talk about time rather than about blocks.
class EventLogNode : public Node {
public:
  // (frame, port index, status, note) — ordered so sorting gives a canonical
  // sequence that cannot depend on how the blocks happened to fall. The port
  // is logged by index because that is what the assertions are about: which
  // voice, not which id.
  using Rec = std::tuple<std::uint64_t, std::size_t, int, int>;

  EventLogNode(Graph& graph, std::uint32_t ports) : Node(graph) {
    for (std::uint32_t p = 0; p < ports; ++p)
      ins_.push_back(addInput(PortType::event(subtype::Midi), "in" + std::to_string(p)));
  }

  PortId in(std::uint32_t index) const { return ins_[index]; }

  void process(ProcessContext& ctx) override {
    for (std::size_t p = 0; p < ins_.size(); ++p)
      for (const Event& e : ctx.eventsIn(ins_[p])) {
        const MidiMsg m = e.as<MidiMsg>();
        log.push_back({ctx.blockStartFrame() + e.offset, p, m.status, m.data1});
      }
  }

  std::vector<Rec> sorted() const {
    std::vector<Rec> s = log;
    std::sort(s.begin(), s.end());
    return s;
  }

  std::vector<Rec> log;

private:
  std::vector<PortId> ins_;
};

void render(Engine& e, std::uint64_t totalFrames, std::uint32_t block) {
  while (e.streamTime() < totalFrames) {
    const std::uint64_t remaining = totalFrames - e.streamTime();
    e.process(remaining < block ? static_cast<std::uint32_t>(remaining) : block);
  }
}

// A chord struck at `at` and released 4000 frames later, as one MIDI clip.
std::vector<MidiBlockNode::Entry> chord(std::vector<std::uint8_t> notes,
                                        std::uint64_t at) {
  std::vector<MidiBlockNode::Entry> clip;
  for (std::uint8_t n : notes) clip.push_back({at, MidiMsg{0x90, n, 100}});
  for (std::uint8_t n : notes) clip.push_back({at + 4000, MidiMsg{0x80, n, 0}});
  return clip;
}

// Notes struck at explicit frames, each released 4000 frames later. Where a
// chord leaves the arrival order to the event buffer, this pins it to the
// clock — which is what a test about *ordering* has to do.
std::vector<MidiBlockNode::Entry> sequence(
    const std::vector<std::pair<std::uint64_t, std::uint8_t>>& notes) {
  std::vector<MidiBlockNode::Entry> clip;
  for (const auto& [at, n] : notes) clip.push_back({at, MidiMsg{0x90, n, 100}});
  for (const auto& [at, n] : notes) clip.push_back({at + 4000, MidiMsg{0x80, n, 0}});
  return clip;
}

// An event subtype the node library does not define: the merge never reads a
// payload, so its tests carry a bare tag that tells every event apart.
constexpr std::uint32_t kTagged = 900;

// (stream frame, tag), one per event, in the order the events arrived.
using Tagged = std::pair<std::uint64_t, std::uint32_t>;

bool earlier(const Tagged& x, const Tagged& y) { return x.first < y.first; }

// Emits each listed event at its stream frame, in list order within a frame.
class TaggedEvents : public Node {
public:
  TaggedEvents(Graph& graph, std::vector<Tagged> events)
      : Node(graph), events_(std::move(events)) {
    out = addOutput(PortType::event(kTagged), "out");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    for (const auto& [frame, tag] : events_)
      if (frame >= start && frame < start + ctx.numFrames())
        ctx.eventsOut(out).push(
            Event::make(static_cast<std::uint32_t>(frame - start), tag));
  }
  PortId out;

private:
  std::vector<Tagged> events_;
};

// Logs what one input receives, unsorted: the order is what the merge tests test.
class TaggedLog : public Node {
public:
  explicit TaggedLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(kTagged), "in");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in))
      seen.push_back({ctx.blockStartFrame() + e.offset, e.as<std::uint32_t>()});
  }
  PortId in;
  std::vector<Tagged> seen;
};

} // namespace

TEST_CASE("a wired recorder captures the Start sample and excludes the Stop sample") {
  for (const std::uint32_t block : {7, 64, 331}) {
    WavTestFiles files;
    Graph graph;
    const auto audio = place<StereoPattern>(graph);
    const auto start = place<TriggerAtNode>(graph, 101);
    const auto stop = place<TriggerAtNode>(graph, 509);
    const auto recorder = place<WavRecorderNode>(graph, files.directory, "take", 2);
    graph.connect(audio.id, audio->out, recorder.id, recorder->in());
    graph.connect(start.id, start->trigger(), recorder.id, recorder->start());
    graph.connect(stop.id, stop->trigger(), recorder.id, recorder->stop());
    Engine engine(graph, 48000, block);
    render(engine, 701, block);
    const auto wav = readTestWav(files.directory / "take-1.wav");
    CHECK(wav.channels == 2);
    CHECK(wav.sampleRate == 48000);
    REQUIRE(wav.samples.size() == 816);
    // Frame 101 is the positive quarter-scale/negative quarter-scale pair.
    const std::int16_t cycle[]{8191, -8191, 16383, -16383, 24575, -24575, 0, 0};
    for (std::size_t i = 0; i < wav.samples.size(); ++i) CHECK(wav.samples[i] == cycle[i % 8]);
  }
}

TEST_CASE("a failed completed take refuses Start until Retry saves it or Discard releases it") {
  WavTestFiles files;
  const auto directory = files.directory / "missing";
  Graph graph;
  const auto audio = place<ConstAudioNode>(graph, -0.5f, 1);
  const auto start = place<ManualTriggerNode>(graph);
  const auto stop = place<ManualTriggerNode>(graph, ManualTriggerNode::Label::Stop);
  const auto recorder = place<WavRecorderNode>(graph, directory);
  graph.connect(audio.id, audio->out(), recorder.id, recorder->in());
  graph.connect(start.id, start->trigger(), recorder.id, recorder->start());
  graph.connect(stop.id, stop->trigger(), recorder.id, recorder->stop());
  Engine engine(graph, 48000, 13);
  start->press(); engine.process(13);
  stop->press(); CHECK_NOTHROW(engine.process(13));
  CHECK(recorder->state() == WavRecorderNode::State::Failed);
  CHECK(recorder->statusText() == "Output folder not found. Take retained; Retry or Discard.");
  CHECK(engine.errorMessage().empty());
  start->press(); engine.process(13);
  stop->press(); engine.process(13);
  std::filesystem::create_directory(directory);
  recorder->retry(); engine.process(13);
  CHECK(recorder->state() == WavRecorderNode::State::Idle);
  CHECK(readTestWav(directory / "take-1.wav").samples ==
        std::vector<std::int16_t>(13, -16383));
  std::filesystem::rename(directory, files.directory / "completed");
  start->press(); engine.process(7);
  stop->press(); engine.process(7);
  CHECK(recorder->state() == WavRecorderNode::State::Failed);
  recorder->discard(); engine.process(7);
  CHECK(recorder->state() == WavRecorderNode::State::Idle);
  std::filesystem::create_directory(directory);
  start->press(); engine.process(5);
  stop->press(); engine.process(5);
  CHECK(readTestWav(directory / "take-1.wav").samples.size() == 5);
  CHECK(readTestWav(files.directory / "completed/take-1.wav").samples.size() == 13);
}

#ifdef _WIN32
TEST_CASE("a recorder saves to a Windows directory pasted with surrounding quotes") {
  WavTestFiles files;
  const auto output = files.directory / L"My recordings-é";
  std::filesystem::create_directory(output);
  const auto pasted = std::filesystem::path(L"\"" + output.wstring() + L"\"");
  for (const bool configure : {false, true}) {
    Graph graph;
    const auto start = place<TriggerAtNode>(graph, 3);
    const auto stop = place<TriggerAtNode>(graph, 17);
    const auto recorder = place<WavRecorderNode>(graph, configure ? files.directory : pasted);
    if (configure) recorder->configure(graph, recorder.id, pasted, "take", 1);
    graph.connect(start.id, start->trigger(), recorder.id, recorder->start());
    graph.connect(stop.id, stop->trigger(), recorder.id, recorder->stop());
    Engine engine(graph, 48000, 23);
    engine.process(23);
    INFO(recorder->statusText());
    CHECK(recorder->state() == WavRecorderNode::State::Idle);
    const auto file = output / (configure ? "take-2.wav" : "take-1.wav");
    REQUIRE(std::filesystem::exists(file));
    CHECK(readTestWav(file).samples == std::vector<std::int16_t>(14, 0));
    CHECK(recorder->directory() == output);
  }
}
#endif

TEST_CASE("duplicate triggers and Stop ties preserve distinct numbered takes across blocks") {
  for (const std::uint32_t block : {7, 64, 331}) {
    WavTestFiles files;
    std::ofstream(files.directory / "take-1.wav") << "unrelated";
    std::filesystem::create_directory(files.directory / "take-2.wav");
    Graph graph;
    const auto audio = place<ConstAudioNode>(graph, 0.5f, 1);
    const auto starts = place<ScheduledTriggers>(graph,
        std::vector<std::uint64_t>{11, 101, 101, 103, 509, 601, 701, 809});
    const auto stops = place<ScheduledTriggers>(graph,
        std::vector<std::uint64_t>{11, 17, 509, 509, 607, 701});
    const auto recorder = place<WavRecorderNode>(graph, files.directory);
    graph.connect(audio.id, audio->out(), recorder.id, recorder->in());
    graph.connect(starts.id, starts->out, recorder.id, recorder->start());
    graph.connect(stops.id, stops->out, recorder.id, recorder->stop());
    {
      Engine engine(graph, 48000, block);
      render(engine, 901, block);
      CHECK(recorder->state() == WavRecorderNode::State::Recording);
    }
    CHECK(recorder->state() == WavRecorderNode::State::Idle);
    CHECK(readTestWav(files.directory / "take-3.wav").samples ==
          std::vector<std::int16_t>(408, 16383));
    CHECK(readTestWav(files.directory / "take-4.wav").samples ==
          std::vector<std::int16_t>(6, 16383));
    std::ifstream existing(files.directory / "take-1.wav");
    std::string text; existing >> text;
    CHECK(text == "unrelated");
    CHECK(std::filesystem::is_directory(files.directory / "take-2.wav"));
    CHECK(std::distance(std::filesystem::directory_iterator(files.directory),
                        std::filesystem::directory_iterator{}) == 4);
  }
}

TEST_CASE("MIDI completion releases sound but only the recorder Stop completes the WAV") {
  std::vector<std::int16_t> reference;
  for (const std::uint32_t block : {7, 64, 331}) {
    WavTestFiles files;
    Graph graph;
    const auto start = place<TriggerAtNode>(graph, 101);
    const auto stop = place<TriggerAtNode>(graph, 809);
    const auto midi = place<MidiBlockNode>(graph, std::vector<MidiBlockNode::Entry>{
        {0, {0x90, 69, 100}}, {211, {0xb0, 1, 0}}});
    const auto synth = place<SineSynthNode>(graph);
    const auto recorder = place<WavRecorderNode>(graph, files.directory);
    graph.connect(start.id, start->trigger(), midi.id, midi->trigger());
    graph.connect(midi.id, midi->midi(), synth.id, synth->midiIn());
    graph.connect(synth.id, synth->out(), recorder.id, recorder->in());
    graph.connect(start.id, start->trigger(), recorder.id, recorder->start());
    graph.connect(stop.id, stop->trigger(), recorder.id, recorder->stop());
    Engine engine(graph, 48000, block);
    render(engine, 701, block);
    CHECK(recorder->state() == WavRecorderNode::State::Recording);
    CHECK(std::filesystem::is_empty(files.directory));
    render(engine, 901, block);
    const auto wav = readTestWav(files.directory / "take-1.wav");
    REQUIRE(wav.samples.size() == 708);
    CHECK(std::any_of(wav.samples.begin(), wav.samples.begin() + 211,
                     [](auto sample) { return sample != 0; }));
    CHECK(std::all_of(wav.samples.begin() + 211, wav.samples.end(),
                     [](auto sample) { return sample == 0; }));
    if (reference.empty()) reference = wav.samples;
    else CHECK(wav.samples == reference);
  }
}

TEST_CASE("a partial external write is cleaned and Retry preserves existing output") {
  WavTestFiles files;
  bool fail = true;
  const auto writer = [&](const std::filesystem::path& path,
                          const std::vector<float>& samples,
                          std::uint32_t channels, std::uint32_t rate) {
    if (!fail) { writeWav16(path, samples, channels, rate); return; }
    std::ofstream(path, std::ios::binary) << "partial";
    throw std::runtime_error("test disk full");
  };
  Graph graph;
  const auto start = place<ManualTriggerNode>(graph);
  const auto stop = place<ManualTriggerNode>(graph);
  const auto recorder = place<WavRecorderNode>(graph, files.directory, "take", 1, writer);
  graph.connect(start.id, start->trigger(), recorder.id, recorder->start());
  graph.connect(stop.id, stop->trigger(), recorder.id, recorder->stop());
  {
    Engine engine(graph, 48000, 13);
    start->press(); engine.process(13);
    stop->press(); engine.process(13);
    CHECK(recorder->state() == WavRecorderNode::State::Failed);
    CHECK(std::filesystem::is_empty(files.directory));
    recorder->retry(); engine.process(13);
    CHECK(recorder->state() == WavRecorderNode::State::Failed);
    CHECK(std::filesystem::is_empty(files.directory));
    std::ofstream(files.directory / "take-1.wav") << "unrelated";
    fail = false;
    recorder->retry(); engine.process(13);
    CHECK(readTestWav(files.directory / "take-2.wav").samples ==
          std::vector<std::int16_t>(13, 0));
    fail = true;
    start->press(); engine.process(13);
    stop->press(); engine.process(13);
  }
  CHECK(recorder->state() == WavRecorderNode::State::Idle);
  CHECK(std::distance(std::filesystem::directory_iterator(files.directory),
                      std::filesystem::directory_iterator{}) == 2);
}

// --- MixNode: the fan-in policy the graph refuses to have ---

TEST_CASE("a mixer sums its inputs sample for sample") {
  Graph g;
  const auto a = place<ConstAudioNode>(g, 0.125f, 1);
  const auto b = place<ConstAudioNode>(g, 0.25f, 1);
  const auto c = place<ConstAudioNode>(g, 0.5f, 1);
  const auto mix = place<MixNode>(g, 3, 1);
  const auto sink = place<CaptureSinkNode>(g, 1);
  g.connect(a.id, a->out(), mix.id, mix->in(0));
  g.connect(b.id, b->out(), mix.id, mix->in(1));
  g.connect(c.id, c->out(), mix.id, mix->in(2));
  g.connect(mix.id, mix->out(), sink.id, sink->in());

  Engine e(g, 48000.0, 128);
  render(e, 512, 128);
  // Every level is a negative power of two, so the sum is exact in binary.
  for (float s : sink->samples()) CHECK(s == 0.875f);
}

TEST_CASE("an unconnected mixer input contributes silence, not garbage") {
  Graph g;
  const auto a = place<ConstAudioNode>(g, 0.25f, 1);
  const auto mix = place<MixNode>(g, 3, 1); // two left dangling
  const auto sink = place<CaptureSinkNode>(g, 1);
  g.connect(a.id, a->out(), mix.id, mix->in(1));
  g.connect(mix.id, mix->out(), sink.id, sink->in());

  Engine e(g, 48000.0, 128);
  render(e, 256, 128);
  for (float s : sink->samples()) CHECK(s == 0.25f);
}

TEST_CASE("a mixer needs at least one input") {
  Graph g;
  CHECK_THROWS_AS(g.addNode<MixNode>(0, 1), std::invalid_argument);
  CHECK(g.nodeCount() == 0); // a node whose constructor threw was never adopted
}

// --- EventMergeNode: several event streams into one ---

TEST_CASE("an event merge interleaves two inputs in sample-offset order") {
  Graph g;
  const auto a = place<TaggedEvents>(g, std::vector<Tagged>{{3, 1}, {101, 2}, {389, 3}});
  const auto b =
      place<TaggedEvents>(g, std::vector<Tagged>{{47, 11}, {211, 12}, {397, 13}});
  const auto merge = place<EventMergeNode>(g, kTagged);
  const auto log = place<TaggedLog>(g);
  g.connect(a.id, a->out, merge.id, merge->in(0));
  g.connect(b.id, b->out, merge.id, merge->in(1));
  g.connect(merge.id, merge->out(), log.id, log->in);

  Engine e(g, 48000.0, 128);
  render(e, 512, 128);
  CHECK(log->seen == std::vector<Tagged>{
      {3, 1}, {47, 11}, {101, 2}, {211, 12}, {389, 3}, {397, 13}});
}

TEST_CASE("simultaneous merged events go by input order, then each input's own order") {
  Graph g;
  // The second input's source is placed and wired first, so neither node ids nor
  // wiring order can stand in for the merge's own input order.
  const auto late = place<TaggedEvents>(g,
      std::vector<Tagged>{{211, 11}, {211, 12}, {499, 13}});
  const auto early = place<TaggedEvents>(g,
      std::vector<Tagged>{{211, 1}, {211, 2}, {503, 3}});
  const auto merge = place<EventMergeNode>(g, kTagged);
  const auto log = place<TaggedLog>(g);
  g.connect(late.id, late->out, merge.id, merge->in(1));
  g.connect(early.id, early->out, merge.id, merge->in(0));
  g.connect(merge.id, merge->out(), log.id, log->in);

  Engine e(g, 48000.0, 128);
  render(e, 640, 128);
  CHECK(log->seen == std::vector<Tagged>{
      {211, 1}, {211, 2}, {211, 11}, {211, 12}, {499, 13}, {503, 3}});
}

TEST_CASE("an unconnected merge input adds nothing") {
  Graph g;
  const auto a = place<TaggedEvents>(g, std::vector<Tagged>{{5, 1}, {263, 2}});
  const auto c = place<TaggedEvents>(g, std::vector<Tagged>{{5, 21}, {131, 22}});
  const auto merge = place<EventMergeNode>(g, kTagged, 3); // the middle one dangles
  const auto log = place<TaggedLog>(g);
  g.connect(a.id, a->out, merge.id, merge->in(0));
  g.connect(c.id, c->out, merge.id, merge->in(2));
  g.connect(merge.id, merge->out(), log.id, log->in);
  const auto silent = place<EventMergeNode>(g, kTagged, 2); // nothing wired at all
  const auto silentLog = place<TaggedLog>(g);
  g.connect(silent.id, silent->out(), silentLog.id, silentLog->in);

  Engine e(g, 48000.0, 128);
  render(e, 384, 128);
  CHECK(log->seen == std::vector<Tagged>{{5, 1}, {5, 21}, {131, 22}, {263, 2}});
  CHECK(silentLog->seen.empty());
}

TEST_CASE("an event merge gives the same output with 64-frame and 512-frame blocks") {
  // Ties, block edges at both sizes and a frame no block size divides.
  const std::vector<std::vector<Tagged>> inputs{
      {{0, 1}, {63, 2}, {64, 3}, {511, 4}, {512, 5}, {1031, 6}},
      {{63, 11}, {64, 12}, {64, 13}, {701, 14}, {1031, 15}, {1999, 16}},
      {{1, 21}, {512, 22}, {997, 23}, {1031, 24}}};
  const auto merged = [&](std::uint32_t block) {
    Graph g;
    const auto merge = place<EventMergeNode>(g, kTagged, 3);
    const auto log = place<TaggedLog>(g);
    for (std::uint32_t i = 0; i < inputs.size(); ++i) {
      const auto source = place<TaggedEvents>(g, inputs[i]);
      g.connect(source.id, source->out, merge.id, merge->in(i));
    }
    g.connect(merge.id, merge->out(), log.id, log->in);
    Engine e(g, 48000.0, block);
    render(e, 2048, block);
    return log->seen;
  };
  const auto at64 = merged(64);
  CHECK(at64.size() == 16);
  CHECK(std::is_sorted(at64.begin(), at64.end(), earlier));
  CHECK(merged(512) == at64);
  CHECK(merged(37) == at64);
}

TEST_CASE("every event of a crowded block comes out of the merge") {
  // Four inputs of 300 events in one block: more than any input carries, so the
  // output holds more events than any buffer feeding it.
  Graph g;
  const auto merge = place<EventMergeNode>(g, kTagged, 4);
  const auto log = place<TaggedLog>(g);
  std::vector<Tagged> expected;
  for (std::uint32_t i = 0; i < 4; ++i) {
    std::vector<Tagged> events;
    for (std::uint32_t k = 0; k < 300; ++k)
      events.push_back({k % 7 * 73, i * 1000 + k}); // seven frames, many ties
    std::stable_sort(events.begin(), events.end(), earlier);
    const auto source = place<TaggedEvents>(g, events);
    g.connect(source.id, source->out, merge.id, merge->in(i));
    expected.insert(expected.end(), events.begin(), events.end());
  }
  std::stable_sort(expected.begin(), expected.end(), earlier);
  g.connect(merge.id, merge->out(), log.id, log->in);

  Engine e(g, 48000.0, 512);
  render(e, 512, 512);
  CHECK(log->seen.size() == 1200);
  CHECK(log->seen == expected);
}

TEST_CASE("merge inputs are added and removed while authoring, keeping order and ids") {
  Graph g;
  const auto merge = place<EventMergeNode>(g, kTagged); // two inputs to start
  REQUIRE(merge->inputCount() == 2);
  const auto first = merge->in(0), second = merge->in(1), out = merge->out();
  const auto third = merge->appendInput();
  CHECK(merge->inputCount() == 3);
  CHECK(merge->in(2) == third);
  CHECK(third > out);
  for (const auto& port : merge->inputs()) {
    CHECK(port.type == PortType::event(kTagged));
    CHECK(port.name == "in");
  }
  CHECK(merge->outputs()[0].type == PortType::event(kTagged));
  CHECK(merge->eventSubtype() == kTagged);

  const auto a = place<TaggedEvents>(g, std::vector<Tagged>{{17, 1}, {307, 2}});
  const auto c = place<TaggedEvents>(g, std::vector<Tagged>{{17, 31}, {29, 32}});
  g.connect(a.id, a->out, merge.id, first);
  g.connect(c.id, c->out, merge.id, third);
  CHECK_THROWS_AS(g.removePort(merge.id, third), std::invalid_argument); // RESTRICT
  g.removePort(merge.id, second); // a middle input, unwired
  CHECK(merge->inputCount() == 2);
  CHECK(merge->in(0) == first);
  CHECK(merge->in(1) == third);
  const auto fourth = merge->appendInput();
  CHECK(fourth != second);
  CHECK(fourth > c.id);
  CHECK(merge->in(2) == fourth);

  const auto log = place<TaggedLog>(g);
  g.connect(merge.id, merge->out(), log.id, log->in);
  Engine e(g, 48000.0, 64);
  render(e, 320, 64);
  CHECK(log->seen == std::vector<Tagged>{{17, 1}, {17, 31}, {29, 32}, {307, 2}});
}

TEST_CASE("a merge input refuses a wire of another event subtype") {
  Graph g;
  const auto merge = place<EventMergeNode>(g, kTagged);
  const auto trigger = place<TriggerAtNode>(g, 0);
  CHECK_THROWS_AS(g.connect(trigger.id, trigger->trigger(), merge.id, merge->in(0)),
                  std::invalid_argument);
  CHECK(g.connections().empty());
}

TEST_CASE("a merge with every input removed emits nothing") {
  Graph g;
  const auto merge = place<EventMergeNode>(g, kTagged);
  for (const auto port : {merge->in(1), merge->in(0)}) g.removePort(merge.id, port);
  CHECK(merge->inputCount() == 0);
  const auto empty = place<EventMergeNode>(g, kTagged, 0); // or built with none
  std::vector<Placed<TaggedLog>> logs;
  for (const auto& node : {merge, empty}) {
    logs.push_back(place<TaggedLog>(g));
    g.connect(node.id, node->out(), logs.back().id, logs.back()->in);
  }
  Engine e(g, 48000.0, 64);
  render(e, 320, 64);
  for (const auto& log : logs) CHECK(log->seen.empty());
}

// --- VoiceAllocatorNode: one stream in, N monophonic streams out ---

TEST_CASE("simultaneous notes are handed to different voices") {
  // 1009 is prime, so the chord cannot land on a block boundary by accident.
  constexpr std::uint64_t kAt = 1009;
  Graph g;
  const auto trig = place<TriggerAtNode>(g, 0);
  const auto blk = place<MidiBlockNode>(g, chord({60, 63, 67}, kAt));
  const auto alloc = place<VoiceAllocatorNode>(g, 3);
  const auto log = place<EventLogNode>(g, 3);
  g.connect(trig.id, trig->trigger(), blk.id, blk->trigger());
  g.connect(blk.id, blk->midi(), alloc.id, alloc->midiIn());
  for (std::uint32_t v = 0; v < 3; ++v)
    g.connect(alloc.id, alloc->voice(v), log.id, log->in(v));

  Engine e(g, 48000.0, 256);
  render(e, 8000, 256);

  const auto recs = log->sorted();
  REQUIRE(recs.size() == 6); // three note-ons, three note-offs
  // Each note went to its own voice, at the right frame, and its note-off
  // followed it to the same voice.
  const int expected[] = {60, 63, 67};
  for (std::size_t i = 0; i < 3; ++i) {
    const auto& on = recs[i];
    const auto& off = recs[i + 3];
    CHECK(std::get<0>(on) == kAt);
    CHECK(std::get<1>(on) == i); // voice i, lowest free index first
    CHECK(std::get<2>(on) == 0x90);
    CHECK(std::get<3>(on) == expected[i]);
    CHECK(std::get<0>(off) == kAt + 4000);
    CHECK(std::get<1>(off) == std::get<1>(on)); // note-off found its voice
    CHECK(std::get<3>(off) == std::get<3>(on));
  }
}

TEST_CASE("a note beyond the voice count steals the longest-held voice") {
  // Four notes, two voices, struck at distinct primes so the order the
  // allocator sees them in is fixed by the clock and not by push order.
  Graph g;
  const auto trig = place<TriggerAtNode>(g, 0);
  const auto blk = place<MidiBlockNode>(
      g, sequence({{1009, 60}, {1103, 63}, {1201, 67}, {1301, 70}}));
  const auto alloc = place<VoiceAllocatorNode>(g, 2);
  const auto log = place<EventLogNode>(g, 2);
  g.connect(trig.id, trig->trigger(), blk.id, blk->trigger());
  g.connect(blk.id, blk->midi(), alloc.id, alloc->midiIn());
  for (std::uint32_t v = 0; v < 2; ++v)
    g.connect(alloc.id, alloc->voice(v), log.id, log->in(v));

  Engine e(g, 48000.0, 256);
  render(e, 8000, 256);

  const auto recs = log->sorted();
  // Four note-ons arrive, but only two note-offs: a stolen note is held by
  // nobody by the time its note-off comes, so it is dropped rather than
  // silencing whichever note took its voice.
  CHECK(recs.size() == 6);

  std::vector<std::pair<std::size_t, int>> ons;
  for (const auto& r : recs)
    if (std::get<2>(r) == 0x90) ons.push_back({std::get<1>(r), std::get<3>(r)});
  REQUIRE(ons.size() == 4);
  CHECK(ons[0] == std::pair<std::size_t, int>{0, 60}); // free voice
  CHECK(ons[1] == std::pair<std::size_t, int>{1, 63}); // free voice
  CHECK(ons[2] == std::pair<std::size_t, int>{0, 67}); // steals 60, held longest
  CHECK(ons[3] == std::pair<std::size_t, int>{1, 70}); // steals 63, now oldest
}

TEST_CASE("voice allocation is independent of block size") {
  // The kernel invariant, extended to a stateful user-space node: 331 is
  // prime and shares no structure with 256 or with the note offsets.
  auto allocateWith = [](std::uint32_t block) {
    Graph g;
    const auto trig = place<TriggerAtNode>(g, 0);
    auto clip = chord({60, 63, 67}, 1009);
    for (auto& entry : chord({55, 59, 62}, 6007)) clip.push_back(entry);
    const auto blk = place<MidiBlockNode>(g, std::move(clip));
    const auto alloc = place<VoiceAllocatorNode>(g, 3);
    const auto log = place<EventLogNode>(g, 3);
    g.connect(trig.id, trig->trigger(), blk.id, blk->trigger());
    g.connect(blk.id, blk->midi(), alloc.id, alloc->midiIn());
    for (std::uint32_t v = 0; v < 3; ++v)
      g.connect(alloc.id, alloc->voice(v), log.id, log->in(v));
    Engine e(g, 48000.0, block);
    render(e, 16000, block);
    return log->sorted();
  };
  const auto a = allocateWith(256);
  REQUIRE(a.size() == 12);
  CHECK(allocateWith(331) == a);
}

TEST_CASE("a voice allocator needs at least one voice") {
  Graph g;
  CHECK_THROWS_AS(g.addNode<VoiceAllocatorNode>(0), std::invalid_argument);
}

TEST_CASE("voice growth rejects identity exhaustion before changing its declared outputs") {
  Graph graph(4294967291ULL);
  const auto allocator = place<VoiceAllocatorNode>(graph, 2);
  CHECK_THROWS_AS(allocator->setVoiceCount(graph, allocator.id, 4), std::invalid_argument);
  CHECK(allocator->voiceCount() == 2);
  allocator->setVoiceCount(graph, allocator.id, 3);
  CHECK(allocator->voice(2) == 4294967295u);
  Engine engine(graph, 48000, 13);
  CHECK_NOTHROW(engine.process(13));
}

TEST_CASE("editing voice count preserves surviving wires and never reuses deleted ports") {
  Graph graph;
  const auto allocator = place<VoiceAllocatorNode>(graph, 2);
  const auto synth = place<SineSynthNode>(graph);
  const auto first = allocator->voice(0), second = allocator->voice(1);
  graph.connect(allocator.id, second, synth.id, synth->midiIn());
  CHECK_THROWS_AS(allocator->setVoiceCount(graph, allocator.id, 1), std::invalid_argument);
  CHECK(allocator->voiceCount() == 2);
  graph.disconnect(synth.id, synth->midiIn());
  allocator->setVoiceCount(graph, allocator.id, 1);
  allocator->setVoiceCount(graph, allocator.id, 3);
  CHECK(allocator->voice(0) == first);
  CHECK(allocator->voice(1) > second);
  CHECK(allocator->voiceCount() == 3);
  graph.connect(allocator.id, allocator->voice(2), synth.id, synth->midiIn());
  CHECK_NOTHROW(Engine(graph, 48000, 127));
}

TEST_CASE("invalid stored note numbers are rejected before playback") {
  Graph graph;
  CHECK_THROWS_AS(graph.addNode<MidiBlockNode>(
      std::vector<MidiBlockNode::Entry>{{0, MidiMsg{0x90, 128, 100}}}), std::invalid_argument);
}

TEST_CASE("removing a middle allocator output preserves sound through the surviving voices") {
  const auto renderAfterEdit = [](bool removeMiddle, std::uint32_t block) {
    Graph graph;
    const auto start = place<TriggerAtNode>(graph, 101);
    const auto midi = place<MidiBlockNode>(graph, chord({60, 64, 67}, 0));
    const auto allocator = place<VoiceAllocatorNode>(graph, removeMiddle ? 3 : 2);
    if (removeMiddle) graph.removePort(allocator.id, allocator->voice(1));
    const auto mix = place<MixNode>(graph, 2, 1);
    const auto sink = place<CaptureSinkNode>(graph, 1);
    graph.connect(start.id, start->trigger(), midi.id, midi->trigger());
    graph.connect(midi.id, midi->midi(), allocator.id, allocator->midiIn());
    for (std::uint32_t voice = 0; voice < 2; ++voice) {
      const auto synth = place<SineSynthNode>(graph);
      graph.connect(allocator.id, allocator->voice(voice), synth.id, synth->midiIn());
      graph.connect(synth.id, synth->out(), mix.id, mix->in(voice));
    }
    graph.connect(mix.id, mix->out(), sink.id, sink->in());
    Engine engine(graph, 48000, block);
    render(engine, 5003, block);
    return sink->samples();
  };
  const auto reference = renderAfterEdit(false, 127);
  REQUIRE(std::any_of(reference.begin(), reference.end(), [](float s) { return s != 0; }));
  CHECK(renderAfterEdit(true, 127) == reference);
  CHECK(renderAfterEdit(true, 331) == reference);
}

// --- nodes carried over a recompile whose own ports changed (ADR-0011) ---

namespace {
// The swap made between two blocks: the next Engine takes over from the running one.
void recompile(std::unique_ptr<Engine>& engine, Graph& graph) {
  auto next = std::make_unique<Engine>(graph, std::move(*engine));
  engine = std::move(next);
}
} // namespace

TEST_CASE("a merge that gains an input while it runs merges it from the next block") {
  for (const std::uint32_t block : {64u, 127u}) {
    CAPTURE(block);
    Graph g;
    const auto a =
        place<TaggedEvents>(g, std::vector<Tagged>{{3, 1}, {101, 2}, {389, 3}});
    const auto late =
        place<TaggedEvents>(g, std::vector<Tagged>{{11, 20}, {300, 21}, {450, 22}});
    const auto merge = place<EventMergeNode>(g, kTagged, 1);
    const auto log = place<TaggedLog>(g);
    g.connect(a.id, a->out, merge.id, merge->in(0));
    g.connect(merge.id, merge->out(), log.id, log->in);

    auto engine = std::make_unique<Engine>(g, 48000.0, block);
    render(*engine, 257, block);
    g.connect(late.id, late->out, merge.id, merge->appendInput());
    recompile(engine, g);
    render(*engine, 512, block);
    CHECK(log->seen ==
          std::vector<Tagged>{{3, 1}, {101, 2}, {300, 21}, {389, 3}, {450, 22}});

    g.disconnect(merge.id, merge->in(0));
    g.removePort(merge.id, merge->in(0));
    recompile(engine, g);
    render(*engine, 1024, block); // one input left, and one cursor
    CHECK(log->seen.size() == 5);
  }
}

TEST_CASE("an allocator that loses an output while it runs keeps the notes it holds") {
  Graph g;
  const auto trig = place<TriggerAtNode>(g, 0);
  const auto blk = place<MidiBlockNode>(
      g, std::vector<MidiBlockNode::Entry>{{100, MidiMsg{0x90, 60, 100}},
                                           {200, MidiMsg{0x90, 63, 100}},
                                           {300, MidiMsg{0x90, 67, 100}},
                                           {2000, MidiMsg{0x80, 67, 0}},
                                           {2100, MidiMsg{0x80, 60, 0}},
                                           {2203, MidiMsg{0x90, 72, 100}},
                                           {2903, MidiMsg{0x80, 72, 0}}});
  const auto alloc = place<VoiceAllocatorNode>(g, 3);
  const auto log = place<EventLogNode>(g, 2);
  g.connect(trig.id, trig->trigger(), blk.id, blk->trigger());
  g.connect(blk.id, blk->midi(), alloc.id, alloc->midiIn());
  g.connect(alloc.id, alloc->voice(0), log.id, log->in(0));
  g.connect(alloc.id, alloc->voice(2), log.id, log->in(1));

  auto engine = std::make_unique<Engine>(g, 48000.0, 127);
  render(*engine, 1009, 127);
  g.removePort(alloc.id, alloc->voice(1)); // the middle voice, heard by nobody
  recompile(engine, g);
  render(*engine, 3001, 127);

  // Each note-off found the voice its note went to, and the freed first voice
  // took the next note.
  CHECK(log->sorted() == std::vector<EventLogNode::Rec>{{100, 0, 0x90, 60},
                                                        {300, 1, 0x90, 67},
                                                        {2000, 1, 0x80, 67},
                                                        {2100, 0, 0x80, 60},
                                                        {2203, 0, 0x90, 72},
                                                        {2903, 0, 0x80, 72}});
}

// --- the timeline: a timer node and clip nodes -----------------------------

namespace {

using Kind = TransportAnchor::Kind;

// (stream frame, kind, beat, tempo) of one anchor.
using AnchorRec = std::tuple<std::uint64_t, Kind, double, double>;

// Logs every anchor a transport wire carries, in arrival order.
class AnchorLog : public Node {
public:
  explicit AnchorLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto anchor = e.as<TransportAnchor>();
      seen.push_back({ctx.blockStartFrame() + e.offset, anchor.kind, anchor.beat,
                      anchor.tempo});
    }
  }
  PortId in;
  std::vector<AnchorRec> seen;
};

// Sends each listed anchor at its stream frame: a transport with no timer, so
// a clip can be tested with anchors that fall inside a block.
class AnchorsAt : public Node {
public:
  AnchorsAt(Graph& graph, std::vector<AnchorRec> anchors)
      : Node(graph), anchors_(std::move(anchors)) {
    out = addOutput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    for (const auto& [frame, kind, beat, tempo] : anchors_)
      if (frame >= start && frame < start + ctx.numFrames())
        ctx.eventsOut(out).push(Event::make(static_cast<std::uint32_t>(frame - start),
                                            TransportAnchor{kind, beat, tempo}));
  }
  PortId out;

private:
  std::vector<AnchorRec> anchors_;
};

// (stream frame, status, key) of one MIDI message, in arrival order.
using MidiRec = std::tuple<std::uint64_t, int, int>;

std::vector<MidiRec> arrivals(const EventLogNode& log) {
  std::vector<MidiRec> out;
  for (const auto& [frame, port, status, key] : log.log)
    out.push_back({frame, status, key});
  return out;
}

// What one clip sends when the listed anchors drive it.
std::vector<MidiRec> playClip(double start, std::vector<ClipNode::Entry> entries,
                              std::vector<AnchorRec> anchors, std::uint64_t frames,
                              std::uint32_t block, double length = 8.0,
                              double offset = 0.0) {
  Graph graph;
  const auto transport = place<AnchorsAt>(graph, std::move(anchors));
  const auto clip = place<ClipNode>(graph, start, length, std::move(entries), offset);
  const auto log = place<EventLogNode>(graph, 1);
  graph.connect(transport.id, transport->out, clip.id, clip->transport());
  graph.connect(clip.id, clip->midi(), log.id, log->in(0));
  Engine engine(graph, 48000, block);
  render(engine, frames, block);
  return arrivals(*log.node);
}

constexpr MidiMsg on(std::uint8_t key, std::uint8_t channel = 0) {
  return {static_cast<std::uint8_t>(0x90 | channel), key, 100};
}
constexpr MidiMsg off(std::uint8_t key, std::uint8_t channel = 0) {
  return {static_cast<std::uint8_t>(0x80 | channel), key, 0};
}

// Two notes whose beats need rounding at tempo 133 (21654.135... frames a beat).
std::vector<ClipNode::Entry> roundedNotes() {
  return {{1.0 / 3.0, on(62)}, {1.0, on(60)}, {2.5, off(62)}, {7.75, off(60)}};
}

const std::uint32_t kBlocks[]{1, 7, 64, 331, 4096};

} // namespace

TEST_CASE("a timer has one transport output and a clip turns transport into MIDI") {
  static_assert(sizeof(TransportAnchor) <= Event::kInlineBytes);
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  CHECK(timer->inputs().empty());
  REQUIRE(timer->outputs().size() == 1);
  CHECK(timer->outputs()[0].id == timer->transport());
  CHECK(timer->outputs()[0].type == PortType::event(subtype::Transport));

  const auto clip = place<ClipNode>(graph, 4.0, 8.0, roundedNotes());
  REQUIRE(clip->inputs().size() == 1);
  REQUIRE(clip->outputs().size() == 1);
  CHECK(clip->inputs()[0].id == clip->transport());
  CHECK(clip->inputs()[0].type == PortType::event(subtype::Transport));
  CHECK(clip->outputs()[0].id == clip->midi());
  CHECK(clip->outputs()[0].type == PortType::event(subtype::Midi));
  CHECK(clip->start() == 4.0);
  CHECK(clip->length() == 8.0);
  REQUIRE(clip->entries().size() == 4);
  CHECK(clip->entries()[0].beat == 1.0 / 3.0);
  CHECK(clip->entries()[3].message.data1 == 60);
  clip->setStart(12.5);
  CHECK(clip->start() == 12.5);
}

TEST_CASE("a clip's notes land on the frames the anchor gives, at any block size") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Anchor at frame 101: beat 0, tempo 133.
    CHECK(playClip(0.0, roundedNotes(), {{101, Kind::PlayFrom, 0.0, 133.0}}, 170000,
                   block) ==
          std::vector<MidiRec>{{7319, 0x90, 62},
                               {21755, 0x90, 60},
                               {54236, 0x80, 62},
                               {167921, 0x80, 60}});
    // A clip that starts at beat 8.5, played from beat 8.25 at frame 977.
    CHECK(playClip(8.5, roundedNotes(), {{977, Kind::PlayFrom, 8.25, 133.0}}, 176000,
                   block) ==
          std::vector<MidiRec>{{13609, 0x90, 62},
                               {28045, 0x90, 60},
                               {60526, 0x80, 62},
                               {174210, 0x80, 60}});
  }
}

TEST_CASE("a clip sends nothing before its first play-from anchor") {
  CHECK(playClip(0.0, {{0.0, on(60)}, {1.0, off(60)}}, {}, 60000, 331).empty());
  CHECK(playClip(0.0, {{0.0, on(60)}, {1.0, off(60)}}, {{101, Kind::Tempo, 0.0, 120.0}},
                 60000, 331)
            .empty());
}

TEST_CASE("a clip's length is heard only where its notes reach past it") {
  const std::vector<AnchorRec> play{{101, Kind::PlayFrom, 0.0, 133.0}};
  const auto whole = playClip(0.0, roundedNotes(), play, 170000, 331);
  REQUIRE(whole.size() == 4);
  CHECK(playClip(0.0, roundedNotes(), play, 170000, 331, 7.75) == whole);
  CHECK(playClip(0.0, roundedNotes(), play, 170000, 331, 100.0) == whole);
  // Two beats long: key 62 is released at beat 2, key 60 sounds on to there.
  CHECK(playClip(0.0, roundedNotes(), play, 170000, 331, 2.0) ==
        std::vector<MidiRec>{{7319, 0x90, 62}, {21755, 0x90, 60}, {43409, 0x80, 60},
                             {43409, 0x80, 62}});
  CHECK(playClip(0.0, roundedNotes(), play, 170000, 331, 0.0).empty());
}

namespace {

constexpr MidiMsg pedal(std::uint8_t value) { return {0xb0, 64, value}; }

// Content beats 2 to 6 of these, played at beat 8: a note begun before the
// window, a note-on and a pedal at its end, and key 64 held past it.
std::vector<ClipNode::Entry> windowNotes() {
  return {{0.0, on(60)},  {1.0, on(61)},     {2.0, on(62)},    {2.5, off(61)},
          {3.0, off(60)}, {3.5, on(64)},     {4.0, pedal(127)}, {5.0, off(62)},
          {6.0, on(67)},  {6.0, pedal(0)},   {7.0, off(64)},    {7.5, off(67)}};
}

// What windowNotes() sends from content beats 2 to 6 placed at beat 8, at
// tempo 120 from frame 101: 24000 frames a beat.
const std::vector<MidiRec> kWindowed{{192101, 0x90, 62}, {228101, 0x90, 64},
                                     {240101, 0xb0, 64}, {264101, 0x80, 62},
                                     {288101, 0xb0, 64}, {288101, 0x80, 64}};

} // namespace

TEST_CASE("a clip plays only its window: nothing begun before it, and what is held "
          "at its end is released there") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    CHECK(playClip(8.0, windowNotes(), {{101, Kind::PlayFrom, 0.0, 120.0}}, 340000,
                   block, 4.0, 2.0) == kWindowed);
    // A tempo anchor just after the window's end changes nothing it sent.
    CHECK(playClip(8.0, windowNotes(),
                   {{101, Kind::PlayFrom, 0.0, 120.0},
                    {288203, Kind::Tempo, 12.0 + 102.0 / 24000, 133.0}},
                   340000, block, 4.0, 2.0) == kWindowed);
    // One just before the end moves the end and its release with it.
    auto moved = kWindowed;
    moved[4] = {286928, 0xb0, 64};
    moved[5] = {286928, 0x80, 64};
    CHECK(playClip(8.0, windowNotes(),
                   {{101, Kind::PlayFrom, 0.0, 120.0},
                    {276101, Kind::Tempo, 11.5, 133.0}},
                   340000, block, 4.0, 2.0) == moved);
    // Played from inside the window, after key 64 began: it is not sounded.
    CHECK(playClip(8.0, windowNotes(), {{977, Kind::PlayFrom, 9.75, 120.0}}, 100000,
                   block, 4.0, 2.0) ==
          std::vector<MidiRec>{{6977, 0xb0, 64}, {54977, 0xb0, 64}});
    // Played from past the window: nothing.
    CHECK(playClip(8.0, windowNotes(), {{977, Kind::PlayFrom, 12.5, 120.0}}, 100000,
                   block, 4.0, 2.0)
              .empty());
  }
}

TEST_CASE("a clip's window moves with its start, offset and length") {
  Graph graph;
  const auto clip = place<ClipNode>(graph, 8.0, 4.0, windowNotes(), 2.0);
  CHECK(clip->start() == 8.0);
  CHECK(clip->length() == 4.0);
  CHECK(clip->offset() == 2.0);
  clip->setWindow(9.0, 3.0, 3.0);
  CHECK(clip->start() == 9.0);
  CHECK(clip->length() == 3.0);
  CHECK(clip->offset() == 3.0);
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const auto& [start, length, offset] :
       std::vector<std::tuple<double, double, double>>{
           {-1.0, 1.0, 0.0}, {nan, 1.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, inf, 0.0},
           {0.0, 1.0, -0.5}, {0.0, 1.0, nan}, {0.0, 1.0, inf}}) {
    CHECK_THROWS_AS(clip->setWindow(start, length, offset), std::invalid_argument);
    CHECK_THROWS_AS(graph.addNode<ClipNode>(start, length, windowNotes(), offset),
                    std::invalid_argument);
  }
  CHECK(clip->start() == 9.0);
  CHECK(clip->length() == 3.0);
  CHECK(clip->offset() == 3.0);
  // Back to beats 2 to 6 at beat 8, it plays as one made so.
  clip->setWindow(8.0, 4.0, 2.0);
  for (const std::uint32_t block : {7u, 331u}) {
    CAPTURE(block);
    Graph played;
    const auto transport = place<AnchorsAt>(
        played, std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0}});
    const auto moved = place<ClipNode>(played, 0.0, 1.0, windowNotes());
    moved->setWindow(8.0, 4.0, 2.0);
    const auto log = place<EventLogNode>(played, 1);
    played.connect(transport.id, transport->out, moved.id, moved->transport());
    played.connect(moved.id, moved->midi(), log.id, log->in(0));
    Engine engine(played, 48000, block);
    render(engine, 340000, block);
    CHECK(arrivals(*log.node) == kWindowed);
  }
}

TEST_CASE("a tempo anchor moves later notes, holds held notes and repeats none") {
  const std::vector<ClipNode::Entry> notes{{0.5, on(60)}, {1.0, on(64)}, {1.5, off(64)},
                                           {2.0, on(67)}, {2.5, off(67)}, {3.0, off(60)}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Tempo 120 is 24000 frames a beat. At frame 30011 the timeline is at beat
    // 1.24625 and the tempo becomes 133: key 60 stays held across the change.
    CHECK(playClip(0.0, notes,
                   {{101, Kind::PlayFrom, 0.0, 120.0},
                    {30011, Kind::Tempo, (30011 - 101) / 24000.0, 133.0}},
                   70000, block) ==
          std::vector<MidiRec>{{12101, 0x90, 60}, {24101, 0x90, 64}, {35506, 0x80, 64},
                               {46333, 0x90, 67}, {57160, 0x80, 67}, {67987, 0x80, 60}});
    // The change falls exactly on a note's beat: that note is sent once.
    CHECK(playClip(0.0, notes,
                   {{101, Kind::PlayFrom, 0.0, 120.0}, {24101, Kind::Tempo, 1.0, 133.0}},
                   70000, block) ==
          std::vector<MidiRec>{{12101, 0x90, 60}, {24101, 0x90, 64}, {34928, 0x80, 64},
                               {45755, 0x90, 67}, {56582, 0x80, 67}, {67409, 0x80, 60}});
  }
}

TEST_CASE("stop and a seek release every held note, two of one key included") {
  const std::vector<ClipNode::Entry> notes{
      {0.0, on(60)},  {0.25, on(60)},    {0.5, on(72, 1)}, {4.0, off(60)},
      {4.25, off(60)}, {4.5, off(72, 1)}, {5.0, on(65)}};
  const std::vector<MidiRec> struck{{101, 0x90, 60}, {6101, 0x90, 60}, {12101, 0x91, 72}};
  const std::vector<MidiRec> released{
      {20011, 0x80, 60}, {20011, 0x80, 60}, {20011, 0x81, 72}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    auto stopped = struck;
    stopped.insert(stopped.end(), released.begin(), released.end());
    CHECK(playClip(0.0, notes,
                   {{101, Kind::PlayFrom, 0.0, 120.0}, {20011, Kind::Stop, 0.0, 120.0}},
                   150000, block) == stopped);
    // A seek to beat 3.9 releases the same notes and plays on from there. The
    // note-offs at beats 4 to 4.5 have nothing left to release and are not sent.
    auto sought = stopped;
    sought.push_back({46411, 0x90, 65});
    CHECK(playClip(0.0, notes,
                   {{101, Kind::PlayFrom, 0.0, 120.0},
                    {20011, Kind::PlayFrom, 3.9, 120.0}},
                   60000, block) == sought);
  }
}

TEST_CASE("a note that began before the start beat is not sounded or released") {
  const std::vector<ClipNode::Entry> notes{
      {0.0, on(60)}, {1.0, on(62)}, {2.0, off(60)}, {3.0, off(62)}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // The clip starts at beat 4; play starts at beat 4.5, inside key 60.
    CHECK(playClip(4.0, notes, {{53, Kind::PlayFrom, 4.5, 120.0}}, 70000, block) ==
          std::vector<MidiRec>{{12053, 0x90, 62}, {60053, 0x80, 62}});
  }
}

TEST_CASE("a clip refuses content it cannot play") {
  Graph graph;
  const auto bad = [&](double start, double length, std::vector<ClipNode::Entry> notes) {
    CHECK_THROWS_AS(graph.addNode<ClipNode>(start, length, std::move(notes)),
                    std::invalid_argument);
  };
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  bad(-1.0, 4.0, {});
  bad(nan, 4.0, {});
  bad(0.0, -1.0, {});
  bad(0.0, inf, {});
  bad(0.0, 4.0, {{-0.5, on(60)}});
  bad(0.0, 4.0, {{nan, on(60)}});
  bad(0.0, 4.0, {{1.0, on(60)}, {0.5, off(60)}});      // not in beat order
  bad(0.0, 4.0, {{0.0, MidiMsg{0x90, 128, 100}}});     // no such key
  bad(0.0, 4.0, {{0.0, MidiMsg{0xf0, 0, 0}}});         // not a channel message
  const auto clip = place<ClipNode>(graph, 0.0, 4.0, std::vector<ClipNode::Entry>{});
  CHECK_THROWS_AS(clip->setStart(-2.0), std::invalid_argument);
  CHECK_THROWS_AS(clip->setStart(inf), std::invalid_argument);
  CHECK(clip->start() == 0.0);
}

TEST_CASE("a clip's content is replaced whole, refused as a new clip's is") {
  Graph graph;
  const auto clip = place<ClipNode>(graph, 0.0, 4.0, std::vector<ClipNode::Entry>{});
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const auto& bad : std::vector<std::vector<ClipNode::Entry>>{
           {{-0.5, on(60)}}, {{nan, on(60)}}, {{1.0, on(60)}, {0.5, off(60)}},
           {{0.0, MidiMsg{0x90, 128, 100}}}, {{0.0, MidiMsg{0xf0, 0, 0}}}}) {
    CHECK_THROWS_AS(clip->setEntries(bad), std::invalid_argument);
    CHECK(clip->entries().empty());
  }
  // Written into an empty clip, the notes play as a clip made with them.
  for (const std::uint32_t block : {7u, 331u}) {
    CAPTURE(block);
    Graph played;
    const auto transport = place<AnchorsAt>(
        played, std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0}});
    const auto written = place<ClipNode>(played, 8.0, 4.0, std::vector<ClipNode::Entry>{},
                                         2.0);
    written->setEntries(windowNotes());
    CHECK(written->entries().size() == windowNotes().size());
    const auto log = place<EventLogNode>(played, 1);
    played.connect(transport.id, transport->out, written.id, written->transport());
    played.connect(written.id, written->midi(), log.id, log->in(0));
    Engine engine(played, 48000, block);
    render(engine, 340000, block);
    CHECK(arrivals(*log.node) == kWindowed);
  }
}

TEST_CASE("a timer sends one anchor per change, at the start of the next block") {
  std::vector<AnchorRec> first;
  for (const std::uint32_t block : {7u, 64u, 331u}) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto log = place<AnchorLog>(graph);
    graph.connect(timer.id, timer->transport(), log.id, log->in);
    Engine engine(graph, 48000, block);

    render(engine, 101, block);
    CHECK(log->seen.empty());
    CHECK_FALSE(timer->playing());
    timer->play();
    CHECK(timer->playing());
    render(engine, 12101, block);
    REQUIRE(log->seen.size() == 1); // nothing is sent between anchors
    CHECK(log->seen[0] == AnchorRec{101, Kind::PlayFrom, 0.0, 120.0});
    CHECK(timer->position() == 0.5);

    timer->setTempo(133.0); // while playing: a tempo anchor from the current beat
    render(engine, 20011, block);
    REQUIRE(log->seen.size() == 2);
    CHECK(log->seen[1] == AnchorRec{12101, Kind::Tempo, 0.5, 133.0});

    timer->setPosition(8.25); // while playing: a play-from anchor
    CHECK(timer->position() == 8.25);
    render(engine, 30011, block);
    REQUIRE(log->seen.size() == 3);
    CHECK(log->seen[2] == AnchorRec{20011, Kind::PlayFrom, 8.25, 133.0});

    timer->stop();
    render(engine, 40009, block);
    REQUIRE(log->seen.size() == 4);
    // 10000 frames at tempo 133 after beat 8.25.
    CHECK(std::get<0>(log->seen[3]) == 30011);
    CHECK(std::get<1>(log->seen[3]) == Kind::Stop);
    CHECK(std::get<2>(log->seen[3]) == doctest::Approx(8.711805555555555).epsilon(1e-14));
    const double reached = std::get<2>(log->seen[3]);
    CHECK(timer->position() == reached); // it remembers where it stopped

    timer->play(); // and starts there
    render(engine, 50021, block);
    REQUIRE(log->seen.size() == 5);
    CHECK(log->seen[4] == AnchorRec{40009, Kind::PlayFrom, reached, 133.0});

    timer->stop();
    render(engine, 50033, block);
    REQUIRE(log->seen.size() == 6);
    timer->setPosition(2.0); // while stopped: nothing is sent
    timer->setTempo(90.0);
    render(engine, 60013, block);
    CHECK(log->seen.size() == 6);
    CHECK(timer->position() == 2.0);
    CHECK(timer->tempo() == 90.0);
    timer->play();
    render(engine, 60029, block);
    REQUIRE(log->seen.size() == 7);
    CHECK(log->seen[6] == AnchorRec{60013, Kind::PlayFrom, 2.0, 90.0});

    if (first.empty()) first = log->seen;
    CHECK(log->seen == first);
  }
}

TEST_CASE("changes made together before a block become one anchor") {
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  const auto log = place<AnchorLog>(graph);
  graph.connect(timer.id, timer->transport(), log.id, log->in);
  Engine engine(graph, 48000, 64);
  timer->play();
  timer->stop(); // never started
  engine.process(64);
  CHECK(log->seen.empty());
  timer->setTempo(90.0);
  timer->setPosition(3.0);
  timer->play();
  engine.process(64);
  REQUIRE(log->seen.size() == 1);
  CHECK(log->seen[0] == AnchorRec{64, Kind::PlayFrom, 3.0, 90.0});
  timer->stop(); // stop then play before one block: it keeps playing
  timer->play();
  engine.process(64);
  CHECK(log->seen.size() == 1);
  CHECK(timer->position() == 3.0 + 128 / 32000.0);
  timer->setTempo(100.0); // a seek carries the new tempo with it
  timer->setPosition(1.0);
  engine.process(64);
  REQUIRE(log->seen.size() == 2);
  CHECK(log->seen[1] == AnchorRec{192, Kind::PlayFrom, 1.0, 100.0});
  timer->stop(); // a stop with a seek: stop where it was, then move
  timer->setPosition(7.0);
  engine.process(64);
  REQUIRE(log->seen.size() == 3);
  CHECK(std::get<1>(log->seen[2]) == Kind::Stop);
  CHECK(std::get<2>(log->seen[2]) == doctest::Approx(1.0 + 64 / 28800.0));
  CHECK(timer->position() == 7.0);
}

TEST_CASE("a timer's position survives a rebuilt Engine") {
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  const auto log = place<AnchorLog>(graph);
  graph.connect(timer.id, timer->transport(), log.id, log->in);
  timer->setPosition(0.5); // with no Engine at all
  CHECK(timer->position() == 0.5);
  {
    Engine engine(graph, 48000, 331);
    timer->play();
    render(engine, 12000, 331);
    timer->stop();
    engine.process(7);
    CHECK(timer->position() == 1.0);
  }
  log->seen.clear();
  {
    Engine engine(graph, 48000, 64);
    engine.process(64);
    CHECK(log->seen.empty()); // stopped stays stopped
    timer->play();
    render(engine, 12064, 64);
    REQUIRE(log->seen.size() == 1);
    CHECK(log->seen[0] == AnchorRec{64, Kind::PlayFrom, 1.0, 120.0});
  }
  // An Engine that ends while playing leaves the beat it reached, and the next
  // one plays on from there.
  CHECK(timer->position() == 1.5);
  log->seen.clear();
  Engine engine(graph, 48000, 64);
  engine.process(64);
  REQUIRE(log->seen.size() == 1);
  CHECK(log->seen[0] == AnchorRec{0, Kind::PlayFrom, 1.5, 120.0});
}

TEST_CASE("a timer refuses a tempo that is not finite and positive") {
  Graph graph;
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const double tempo : {0.0, -120.0, inf, nan})
    CHECK_THROWS_AS(graph.addNode<TimerNode>(tempo), std::invalid_argument);
  const auto timer = place<TimerNode>(graph, 120.0);
  for (const double tempo : {0.0, -120.0, inf, nan})
    CHECK_THROWS_AS(timer->setTempo(tempo), std::invalid_argument);
  CHECK(timer->tempo() == 120.0);
  for (const double beat : {-1.0, inf, nan})
    CHECK_THROWS_AS(timer->setPosition(beat), std::invalid_argument);
  CHECK(timer->position() == 0.0);
}

TEST_CASE("a timer holds its time signatures, 4/4 from beat 0 unless told, and refuses "
          "a list that is not one") {
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  REQUIRE(timer->signatures().size() == 1);
  CHECK(timer->signatures()[0] == TimeSignature{0.0, 4, 4});
  CHECK(TimeSignature{0.0, 4, 4}.barBeats() == 4.0);
  CHECK(TimeSignature{0.0, 3, 4}.barBeats() == 3.0);
  CHECK(TimeSignature{0.0, 6, 8}.barBeats() == 3.0);
  CHECK(TimeSignature{0.0, 7, 8}.barBeats() == 3.5);
  CHECK(TimeSignature{0.0, 1, 32}.barBeats() == 0.125);
  CHECK(TimeSignature{0.0, 64, 1}.barBeats() == 256.0);

  const std::vector<TimeSignature> waltz{{0.0, 4, 4}, {32.0, 3, 4}, {43.125, 7, 8}};
  timer->setSignatures(waltz);
  CHECK(timer->signatures() == waltz);

  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<std::vector<TimeSignature>> refused{
      {},                                        // none at all
      {{1.0, 4, 4}},                             // the first not at beat 0
      {{0.0, 0, 4}}, {{0.0, 65, 4}},             // numerators
      {{0.0, 4, 0}}, {{0.0, 4, 3}}, {{0.0, 4, 64}}, {{0.0, 4, 12}}, // denominators
      {{0.0, 4, 4}, {8.0, 3, 4}, {8.0, 6, 8}},   // two on one beat
      {{0.0, 4, 4}, {8.0, 3, 4}, {4.0, 6, 8}},   // out of order
      {{0.0, 4, 4}, {-4.0, 3, 4}}, {{0.0, 4, 4}, {inf, 3, 4}},
      {{0.0, 4, 4}, {nan, 3, 4}},
      {{0.0, 4, 4}, {8.1, 3, 4}},                // not on a 32nd note
      {{0.0, 4, 4}, {std::ldexp(1.0, 51), 3, 4}}, // past exact 32nd notes
  };
  for (const auto& list : refused) {
    CAPTURE(list.size());
    CHECK_THROWS_AS(timer->setSignatures(list), std::invalid_argument);
    CHECK_THROWS_AS(checkTimeSignatures(list), std::invalid_argument);
    CHECK(timer->signatures() == waltz);
  }
  CHECK_NOTHROW(checkTimeSignatures(waltz));
}

TEST_CASE("a timer's time signatures change no anchor it sends") {
  std::vector<AnchorRec> plain;
  for (const bool signed_ : {false, true}) {
    CAPTURE(signed_);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 133.0);
    const auto log = place<AnchorLog>(graph);
    graph.connect(timer.id, timer->transport(), log.id, log->in);
    if (signed_) timer->setSignatures({{0.0, 7, 8}, {3.5, 3, 4}});
    Engine engine(graph, 48000, 97);
    timer->play();
    render(engine, 10001, 97);
    if (signed_) timer->setSignatures({{0.0, 6, 8}}); // while playing
    timer->setTempo(90.0);
    render(engine, 20011, 97);
    timer->setPosition(5.25);
    render(engine, 30011, 97);
    timer->stop();
    render(engine, 30107, 97);
    REQUIRE(log->seen.size() == 4);
    if (plain.empty()) plain = log->seen;
    CHECK(log->seen == plain);
  }
}

TEST_CASE("a timer and a clip play, change tempo, seek and stop at any block size") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 133.0);
    const auto clip = place<ClipNode>(graph, 0.5, 8.0, roundedNotes());
    const auto log = place<EventLogNode>(graph, 1);
    graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
    graph.connect(clip.id, clip->midi(), log.id, log->in(0));
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    render(engine, 40009, block);
    timer->setTempo(120.0); // at beat 1.84297..., with keys 62 and 60 held
    render(engine, 70001, block);
    timer->setPosition(0.75); // key 60 is still held, and is struck again later
    render(engine, 90001, block);
    timer->stop();
    render(engine, 120000, block);
    CHECK(arrivals(*log.node) ==
          std::vector<MidiRec>{{18146, 0x90, 62}, {32582, 0x90, 60}, {67778, 0x80, 62},
                               {70001, 0x80, 60}, {72001, 0x90, 62}, {88001, 0x90, 60},
                               {90001, 0x80, 60}, {90001, 0x80, 62}});
  }
}

TEST_CASE("two clips on one timer, merged, play in the right order") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto first = place<ClipNode>(
        graph, 0.0, 1.0, std::vector<ClipNode::Entry>{{0.0, on(60)}, {1.0, off(60)}});
    const auto second = place<ClipNode>(
        graph, 1.0, 1.0, std::vector<ClipNode::Entry>{{0.0, on(62)}, {1.0, off(62)}});
    const auto merge = place<EventMergeNode>(graph, subtype::Midi, 2);
    const auto log = place<EventLogNode>(graph, 1);
    graph.connect(timer.id, timer->transport(), first.id, first->transport());
    graph.connect(timer.id, timer->transport(), second.id, second->transport());
    graph.connect(first.id, first->midi(), merge.id, merge->in(0));
    graph.connect(second.id, second->midi(), merge.id, merge->in(1));
    graph.connect(merge.id, merge->out(), log.id, log->in(0));
    Engine engine(graph, 48000, block);
    render(engine, 53, block);
    timer->play();
    render(engine, 60000, block);
    // At beat 1 the first clip's note ends on the frame the second's begins.
    CHECK(arrivals(*log.node) ==
          std::vector<MidiRec>{
              {53, 0x90, 60}, {24053, 0x80, 60}, {24053, 0x90, 62}, {48053, 0x80, 62}});
  }
}

// --- the timeline edited while it runs (ADR-0011) ---------------------------------

TEST_CASE("a timer says its place again when asked, and its own anchor does not move") {
  for (const std::uint32_t block : {7u, 64u, 331u}) {
    CAPTURE(block);
    const auto run = [&](bool announce) {
      Graph graph;
      const auto timer = place<TimerNode>(graph, 133.0);
      const auto log = place<AnchorLog>(graph);
      graph.connect(timer.id, timer->transport(), log.id, log->in);
      Engine engine(graph, 48000, block);
      if (announce) timer->announce(); // stopped: there is no place to say
      render(engine, 101, block);
      timer->play();
      if (announce) timer->announce(); // the play-from anchor says it already
      render(engine, 12101, block);
      if (announce) timer->announce();
      render(engine, 20011, block);
      timer->setTempo(97.0);
      if (announce) timer->announce(); // after the tempo anchor, which starts nobody
      render(engine, 30011, block);
      timer->stop();
      if (announce) timer->announce(); // a stop says there is no place
      render(engine, 40009, block);
      return log->seen;
    };
    const auto plain = run(false);
    auto told = run(true);
    REQUIRE(plain.size() == 3);
    REQUIRE(told.size() == 5);
    CHECK(told[1] ==
          AnchorRec{12101, Kind::Place, 12000 / framesPerBeat(48000, 133.0), 133.0});
    CHECK(told[3] == AnchorRec{20011, Kind::Place, std::get<2>(plain[1]), 97.0});
    // Every other anchor is the same to the last bit.
    told.erase(told.begin() + 3);
    told.erase(told.begin() + 1);
    CHECK(told == plain);
  }
}

TEST_CASE("a place anchor starts a clip that follows nothing and moves no clip that "
          "follows") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // At frame 30011 the timeline is at beat 0.5: key 62 began at beat 1/3 and
    // is neither sounded nor released; key 60 plays from this anchor.
    CHECK(playClip(0.0, roundedNotes(), {{30011, Kind::Place, 0.5, 133.0}}, 200000,
                   block) == std::vector<MidiRec>{{40838, 0x90, 60}, {187003, 0x80, 60}});
    // A clip that follows keeps its anchor, whatever the place anchor says.
    const auto plain =
        playClip(0.0, roundedNotes(), {{101, Kind::PlayFrom, 0.0, 133.0}}, 170000, block);
    REQUIRE(plain.size() == 4);
    for (const double beat : {29910 / framesPerBeat(48000, 133.0), 5.0}) {
      const std::vector<AnchorRec> anchors{{101, Kind::PlayFrom, 0.0, 133.0},
                                           {30011, Kind::Place, beat, 133.0}};
      CHECK(playClip(0.0, roundedNotes(), anchors, 170000, block) == plain);
    }
  }
}

TEST_CASE("a clip moved while it runs releases what it holds and plays on from its new "
          "place") {
  const std::vector<ClipNode::Entry> notes{
      {0.5, on(60)}, {1.0, on(64)}, {1.5, off(64)}, {3.0, off(60)}};
  // Plays from beat 0 at frame 101 and tempo 120, the clip moved at `at`.
  const auto moved = [&](double start, std::uint64_t at, double to, std::uint32_t block) {
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto clip = place<ClipNode>(graph, start, 4.0, notes);
    const auto log = place<EventLogNode>(graph, 1);
    graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
    graph.connect(clip.id, clip->midi(), log.id, log->in(0));
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    render(engine, at, block);
    clip->setStart(to);
    render(engine, 200003, block);
    return arrivals(*log.node);
  };
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Two beats later, at beat 1.24625 with both keys held: both are released
    // on the next block's first frame and every note plays again at its new
    // beat, once.
    CHECK(moved(0.0, 30011, 2.0, block) ==
          std::vector<MidiRec>{{12101, 0x90, 60}, {24101, 0x90, 64}, {30011, 0x80, 60},
                               {30011, 0x80, 64}, {60101, 0x90, 60}, {72101, 0x90, 64},
                               {84101, 0x80, 64}, {120101, 0x80, 60}});
    // Half a beat earlier, at beat 4.6 with key 60 held: it is released, key
    // 64 now began earlier and is not sounded, and no note-off is left to send.
    CHECK(moved(4.0, 110501, 3.5, block) ==
          std::vector<MidiRec>{{108101, 0x90, 60}, {110501, 0x80, 60}});
  }
  // A clip that follows nothing has no place to find: it is only moved.
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  const auto clip = place<ClipNode>(graph, 0.0, 4.0, notes);
  const auto log = place<EventLogNode>(graph, 1);
  graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
  graph.connect(clip.id, clip->midi(), log.id, log->in(0));
  Engine engine(graph, 48000, 331);
  render(engine, 101, 331);
  clip->setStart(1.0);
  render(engine, 5003, 331);
  CHECK(log->log.empty());
  timer->play();
  render(engine, 50000, 331);
  CHECK(arrivals(*log.node) == std::vector<MidiRec>{{41003, 0x90, 60}});
}

TEST_CASE("a clip says which note-offs would release what it holds") {
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  const auto clip = place<ClipNode>(
      graph, 0.0, 4.0,
      std::vector<ClipNode::Entry>{{0.0, on(60)}, {0.25, on(60)}, {0.5, on(72, 1)},
                                   {1.0, off(60)}, {3.0, off(60)}, {3.5, off(72, 1)}});
  graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
  Engine engine(graph, 48000, 331);
  CHECK(clip->releases().empty());
  timer->play();
  render(engine, 30011, 331); // beat 1.25: one key 60 and key 72 are held
  const auto releases = clip->releases();
  REQUIRE(releases.size() == 2);
  CHECK(releases[0].status == 0x80);
  CHECK(releases[0].data1 == 60);
  CHECK(releases[1].status == 0x81);
  CHECK(releases[1].data1 == 72);
  CHECK(clip->releases().size() == 2); // asking releases nothing
  timer->stop();
  render(engine, 30342, 331);
  CHECK(clip->releases().empty());
}

TEST_CASE("what is sent through a merge between blocks leaves first in the next block, "
          "once") {
  Graph g;
  const auto a = place<TaggedEvents>(g, std::vector<Tagged>{{0, 1}, {64, 2}, {130, 3}});
  const auto merge = place<EventMergeNode>(g, kTagged, 1);
  const auto log = place<TaggedLog>(g);
  g.connect(a.id, a->out, merge.id, merge->in(0));
  g.connect(merge.id, merge->out(), log.id, log->in);
  Engine engine(g, 48000.0, 64);
  engine.process(64);
  merge->sendNext(std::uint32_t{77});
  merge->sendNext(std::uint32_t{78});
  engine.process(64);
  CHECK(log->seen == std::vector<Tagged>{{0, 1}, {64, 77}, {64, 78}, {64, 2}});
  engine.process(64);
  CHECK(log->seen.size() == 5);
  CHECK(log->seen.back() == Tagged{130, 3});
}

// --- a removed port put back (ADR-0010) ------------------------------------------

TEST_CASE("the variable-port nodes take a removed port back in its place") {
  Graph g;
  const auto mix = place<MixNode>(g, 3, 1);
  const auto merge = place<EventMergeNode>(g, kTagged, 3);
  const auto allocator = place<VoiceAllocatorNode>(g, 3);
  const auto anySet = place<AnySetNode>(g, 3);
  const std::vector<PortId> flags = {anySet->in(0), anySet->in(1), anySet->in(2)};
  const std::vector<PortId> mixIns = {mix->in(0), mix->in(1), mix->in(2)};
  const std::vector<PortId> mergeIns = {merge->in(0), merge->in(1), merge->in(2)};
  const std::vector<PortId> voices = {allocator->voice(0), allocator->voice(1),
                                      allocator->voice(2)};

  // A middle port and then the first, put back in the reverse order: what an
  // undo of the two removals does.
  for (const auto& [node, ports] :
       {std::pair{mix.id, mixIns}, {merge.id, mergeIns}, {allocator.id, voices},
        {anySet.id, flags}}) {
    const auto middle = g.removePort(node, ports[1]);
    const auto first = g.removePort(node, ports[0]);
    g.reinsertPort(node, first);
    g.reinsertPort(node, middle);
  }
  REQUIRE(mix->inputCount() == 3);
  REQUIRE(merge->inputCount() == 3);
  REQUIRE(allocator->voiceCount() == 3);
  REQUIRE(anySet->inputCount() == 3);
  for (std::uint32_t i = 0; i < 3; ++i) {
    CHECK(anySet->in(i) == flags[i]);
    CHECK(mix->in(i) == mixIns[i]);
    CHECK(merge->in(i) == mergeIns[i]);
    CHECK(allocator->voice(i) == voices[i]);
  }
}

// --- the loop node ----------------------------------------------------------

namespace {

constexpr double kLoopStart = 1.0 / 3.0;
constexpr double kLoopEnd = 2.5;

// Key 60 is struck at the loop's start and held past its end; key 62 sounds
// inside it. Frames a beat at tempo 133 are 21654.135..., so every frame below
// needs rounding.
std::vector<ClipNode::Entry> loopNotes() {
  return {{kLoopStart, on(60)}, {1.0, on(62)}, {2.0, off(62)}, {3.0, off(60)}};
}

// A timer, a loop node and a clip, each wire logged.
struct LoopRig {
  explicit LoopRig(double tempo, double start = kLoopStart, double end = kLoopEnd,
                   bool on = true)
      : timer(place<TimerNode>(graph, tempo)),
        loop(place<LoopNode>(graph, start, end, on)),
        clip(place<ClipNode>(graph, 0.0, 4.0, loopNotes())),
        anchors(place<AnchorLog>(graph)), midi(place<EventLogNode>(graph, 1)) {
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), clip.id, clip->transport());
    graph.connect(loop.id, loop->transportOut(), anchors.id, anchors->in);
    graph.connect(clip.id, clip->midi(), midi.id, midi->in(0));
  }
  Graph graph;
  Placed<TimerNode> timer;
  Placed<LoopNode> loop;
  Placed<ClipNode> clip;
  Placed<AnchorLog> anchors;
  Placed<EventLogNode> midi;
};

} // namespace

TEST_CASE("a loop node has one transport input and output, a range and an on flag") {
  Graph graph;
  const auto loop = place<LoopNode>(graph, 4.0, 12.0);
  REQUIRE(loop->inputs().size() == 1);
  REQUIRE(loop->outputs().size() == 1);
  CHECK(loop->inputs()[0].id == loop->transportIn());
  CHECK(loop->inputs()[0].type == PortType::event(subtype::Transport));
  CHECK(loop->outputs()[0].id == loop->transportOut());
  CHECK(loop->outputs()[0].type == PortType::event(subtype::Transport));
  CHECK(loop->start() == 4.0);
  CHECK(loop->end() == 12.0);
  CHECK_FALSE(loop->on()); // off unless asked
  loop->setOn(true);
  CHECK(loop->on());
  loop->setRange(0.0, LoopNode::kShortestRange);
  CHECK(loop->start() == 0.0);
  CHECK(loop->end() == LoopNode::kShortestRange);
  CHECK(LoopNode::kShortestRange == 1.0 / 16);
  CHECK(place<LoopNode>(graph, 1.0, 2.0, true)->on());
}

TEST_CASE("a loop node refuses a range it cannot loop") {
  Graph graph;
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double shortest = LoopNode::kShortestRange;
  const std::pair<double, double> bad[]{
      {-1.0, 4.0}, {nan, 4.0}, {0.0, nan}, {0.0, inf}, {inf, inf}, {4.0, 4.0},
      {4.0, 2.0},  {0.0, std::nextafter(shortest, 0.0)}};
  for (const auto& [start, end] : bad) {
    CAPTURE(start);
    CAPTURE(end);
    CHECK_THROWS_AS(graph.addNode<LoopNode>(start, end), std::invalid_argument);
  }
  const auto loop = place<LoopNode>(graph, 1.0, 2.0);
  for (const auto& [start, end] : bad)
    CHECK_THROWS_AS(loop->setRange(start, end), std::invalid_argument);
  CHECK(loop->start() == 1.0);
  CHECK(loop->end() == 2.0);
}

TEST_CASE("off, a loop node passes every anchor through unchanged") {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  // Anchors inside blocks, beyond the range and through it, and one that
  // names no usable tempo.
  const std::vector<AnchorRec> sent{
      {101, Kind::PlayFrom, 0.0, 133.0},  {30011, Kind::Tempo, 1.38, 90.0},
      {60013, Kind::PlayFrom, 2.25, 90.0}, {60013, Kind::Tempo, 2.25, 61.0},
      {90001, Kind::Stop, 3.7, 61.0},      {90007, Kind::PlayFrom, 9.0, nan},
      {100003, Kind::PlayFrom, 0.5, 120.0}, {200003, Kind::Stop, 4.66, 120.0}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto source = place<AnchorsAt>(graph, sent);
    const auto loop = place<LoopNode>(graph, 0.5, 1.0);
    const auto log = place<AnchorLog>(graph);
    graph.connect(source.id, source->out, loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 250000, block);
    REQUIRE(log->seen.size() == sent.size());
    for (std::size_t i = 0; i < sent.size(); ++i) {
      CAPTURE(i);
      CHECK(std::get<0>(log->seen[i]) == std::get<0>(sent[i]));
      CHECK(std::get<1>(log->seen[i]) == std::get<1>(sent[i]));
      const double beat = std::get<2>(log->seen[i]), tempo = std::get<3>(log->seen[i]);
      CHECK(beat == std::get<2>(sent[i]));
      CHECK((tempo == std::get<3>(sent[i]) || (std::isnan(tempo) && i == 5)));
    }
  }
}

TEST_CASE("on, the loop jumps to its start on the frame the position reaches its end") {
  struct Case {
    double tempo;
    std::vector<AnchorRec> anchors;
    std::vector<MidiRec> midi;
  };
  // Played from beat 0 at frame 101, so the clip plays into the range first.
  // A pass is 46917 frames at tempo 133 and 64330 at tempo 97. Key 60 is
  // released at each wrap and struck again on the same frame; key 62 sounds
  // once a pass; the note-off of key 60 at beat 3 is never reached.
  const Case cases[]{
      {133.0,
       {{101, Kind::PlayFrom, 0.0, 133.0},
        {54236, Kind::PlayFrom, kLoopStart, 133.0},
        {101153, Kind::PlayFrom, kLoopStart, 133.0},
        {148070, Kind::PlayFrom, kLoopStart, 133.0}},
       {{7319, 0x90, 60},   {21755, 0x90, 62},  {43409, 0x80, 62},  {54236, 0x80, 60},
        {54236, 0x90, 60},  {68672, 0x90, 62},  {90326, 0x80, 62},  {101153, 0x80, 60},
        {101153, 0x90, 60}, {115589, 0x90, 62}, {137243, 0x80, 62}, {148070, 0x80, 60},
        {148070, 0x90, 60}, {162506, 0x90, 62}, {184160, 0x80, 62}}},
      {97.0,
       {{101, Kind::PlayFrom, 0.0, 97.0},
        {74328, Kind::PlayFrom, kLoopStart, 97.0},
        {138658, Kind::PlayFrom, kLoopStart, 97.0},
        {202988, Kind::PlayFrom, kLoopStart, 97.0}},
       {{9998, 0x90, 60},   {29792, 0x90, 62},  {59482, 0x80, 62},  {74328, 0x80, 60},
        {74328, 0x90, 60},  {94122, 0x90, 62},  {123813, 0x80, 62}, {138658, 0x80, 60},
        {138658, 0x90, 60}, {158452, 0x90, 62}, {188143, 0x80, 62}, {202988, 0x80, 60},
        {202988, 0x90, 60}, {222782, 0x90, 62}, {252473, 0x80, 62}}},
  };
  for (const Case& c : cases) {
    CAPTURE(c.tempo);
    // One frame before the fourth wrap.
    const std::uint64_t until = c.tempo == 133.0 ? 194986 : 267317;
    for (const std::uint32_t block : kBlocks) {
      CAPTURE(block);
      LoopRig rig(c.tempo);
      Engine engine(rig.graph, 48000, block);
      render(engine, 101, block);
      rig.timer->play();
      render(engine, until, block);
      CHECK(rig.anchors->seen == c.anchors);
      CHECK(arrivals(*rig.midi.node) == c.midi);
    }
  }
}

TEST_CASE("the loop follows a tempo change and a seek, and stops where it is heard") {
  const std::vector<AnchorRec> anchors{
      {101, Kind::PlayFrom, 0.0, 133.0},
      {54236, Kind::PlayFrom, kLoopStart, 133.0},
      {101153, Kind::PlayFrom, kLoopStart, 133.0},
      // The timer is at beat 5.5543... but the clip hears 1.2037...
      {120001, Kind::Tempo, kLoopStart + (120001 - 101153) / framesPerBeat(48000, 133.0),
       97.0},
      {158488, Kind::PlayFrom, kLoopStart, 97.0},
      {200003, Kind::PlayFrom, 1.5, 97.0}, // a seek inside the range
      {229694, Kind::PlayFrom, kLoopStart, 97.0},
      {250007, Kind::Stop, kLoopStart + (250007 - 229694) / framesPerBeat(48000, 97.0),
       97.0}};
  // Key 62's note-off at beat 2 moves with the tempo; the seek releases both
  // keys, and the note-off it skips is not sent.
  const std::vector<MidiRec> midi{
      {7319, 0x90, 60},   {21755, 0x90, 62},  {43409, 0x80, 62},  {54236, 0x80, 60},
      {54236, 0x90, 60},  {68672, 0x90, 62},  {90326, 0x80, 62},  {101153, 0x80, 60},
      {101153, 0x90, 60}, {115589, 0x90, 62}, {143642, 0x80, 62}, {158488, 0x80, 60},
      {158488, 0x90, 60}, {178282, 0x90, 62}, {200003, 0x80, 60}, {200003, 0x80, 62},
      {229694, 0x90, 60}, {249488, 0x90, 62}, {250007, 0x80, 60}, {250007, 0x80, 62}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 120001, block);
    rig.timer->setTempo(97.0);
    render(engine, 200003, block);
    rig.timer->setPosition(1.5);
    render(engine, 250007, block);
    rig.timer->stop();
    render(engine, 260003, block);
    CHECK(rig.anchors->seen == anchors);
    CHECK(arrivals(*rig.midi.node) == midi);
    // The timer counted straight on; the loop node knows what was heard.
    CHECK(rig.loop->position() == std::get<2>(anchors.back()));
    CHECK(rig.timer->position() > 2.0);
  }
}

TEST_CASE("a loop node publishes the beat heard at the end of each block") {
  LoopRig rig(120.0, 1.0, 2.0); // 24000 frames a beat
  Engine engine(rig.graph, 48000, 331);
  rig.timer->play();
  render(engine, 36000, 331);
  CHECK(rig.loop->position() == 1.5);
  render(engine, 60000, 331); // wrapped at frame 48000
  CHECK(rig.loop->position() == 1.5);
  CHECK(rig.timer->position() == 2.5);
  render(engine, 72000, 331);
  CHECK(rig.loop->position() == 1.0); // wrapped again on the block's last frame
}

TEST_CASE("a position that starts at or beyond the end plays on without looping") {
  for (const double from : {2.0, 5.0}) {
    CAPTURE(from);
    LoopRig rig(120.0, 1.0, 2.0);
    rig.timer->setPosition(from);
    Engine engine(rig.graph, 48000, 331);
    render(engine, 101, 331);
    rig.timer->play();
    render(engine, 100000, 331);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, from, 120.0}});
    CHECK(rig.loop->position() == from + (100000 - 101) / 24000.0);
  }
}

TEST_CASE("switching the loop between blocks never jumps what is heard") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(120.0, 1.0, 2.0, false);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 30011, block);
    rig.loop->setOn(true); // at beat 1.246, inside the range
    render(engine, 60013, block);
    rig.loop->setOn(false); // no more wraps, and no jump back to the timer
    render(engine, 100003, block);
    rig.timer->setTempo(90.0); // the tempo anchor carries the beat heard
    render(engine, 120001, block);
    rig.loop->setOn(true); // beyond the end: plays on
    render(engine, 150000, block);
    rig.timer->setPosition(0.5); // a seek before the range plays into it
    render(engine, 200003, block);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                 {48101, Kind::PlayFrom, 1.0, 120.0},
                                 {100003, Kind::Tempo, 3.1625833333333335, 90.0},
                                 {150000, Kind::PlayFrom, 0.5, 90.0},
                                 {198000, Kind::PlayFrom, 1.0, 90.0}});
    CHECK(rig.loop->position() == 1.06259375);
  }
}

TEST_CASE("the shortest range wraps several times in one block, exactly") {
  // A pass of 1/16 beat at tempo 133 is 1353 frames: three wraps in a block
  // of 4096.
  std::vector<AnchorRec> expected{{101, Kind::PlayFrom, 0.0, 133.0}};
  for (std::uint64_t frame = 23109; frame < 40009; frame += 1353)
    expected.push_back({frame, Kind::PlayFrom, 1.0, 133.0});
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, 1.0, 1.0 + LoopNode::kShortestRange);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 40009, block);
    CHECK(rig.anchors->seen == expected);
  }
}

TEST_CASE("with the loop off, a render is identical to the same graph with no loop") {
  const auto renderSong = [](bool withLoop, std::uint32_t block) {
    Graph graph;
    const auto timer = place<TimerNode>(graph, 133.0);
    const auto clip = place<ClipNode>(graph, 0.5, 8.0, roundedNotes());
    const auto synth = place<SineSynthNode>(graph);
    const auto sink = place<CaptureSinkNode>(graph, 1);
    if (withLoop) {
      const auto loop = place<LoopNode>(graph, 1.0, 1.5); // off
      graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
      graph.connect(loop.id, loop->transportOut(), clip.id, clip->transport());
    } else {
      graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
    }
    graph.connect(clip.id, clip->midi(), synth.id, synth->midiIn());
    graph.connect(synth.id, synth->out(), sink.id, sink->in());
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    render(engine, 40009, block);
    timer->setTempo(120.0);
    render(engine, 70001, block);
    timer->setPosition(0.75);
    render(engine, 90001, block);
    timer->stop();
    render(engine, 120000, block);
    return sink->samples();
  };
  for (const std::uint32_t block : {7u, 331u, 4096u}) {
    CAPTURE(block);
    const auto plain = renderSong(false, block);
    REQUIRE(std::any_of(plain.begin(), plain.end(), [](float s) { return s != 0; }));
    CHECK(renderSong(true, block) == plain);
  }
}

TEST_CASE("no note sticks or sounds twice when a change lands beside a wrap") {
  // The first wrap at tempo 133 is at frame 54236. Each change lands on a
  // frame around it; the song then plays on, stops, and every key struck has
  // been released exactly once, the same at every block size.
  enum class Change { Tempo, SeekBeforeEnd, SeekToEnd, LoopOff, RangeBehind };
  for (const Change change : {Change::Tempo, Change::SeekBeforeEnd, Change::SeekToEnd,
                              Change::LoopOff, Change::RangeBehind}) {
    for (std::uint64_t at = 54233; at <= 54239; ++at) {
      CAPTURE(static_cast<int>(change));
      CAPTURE(at);
      std::vector<MidiRec> first;
      for (const std::uint32_t block : {7u, 64u, 331u, 4096u}) {
        CAPTURE(block);
        LoopRig rig(133.0);
        Engine engine(rig.graph, 48000, block);
        rig.timer->play();
        render(engine, at, block);
        switch (change) {
        case Change::Tempo: rig.timer->setTempo(400.0); break;
        case Change::SeekBeforeEnd:
          rig.timer->setPosition(std::nextafter(kLoopEnd, 0.0));
          break;
        case Change::SeekToEnd: rig.timer->setPosition(kLoopEnd); break;
        case Change::LoopOff: rig.loop->setOn(false); break;
        case Change::RangeBehind: rig.loop->setRange(0.0, 1.0); break;
        }
        render(engine, 160003, block);
        rig.timer->stop();
        render(engine, 170000, block);
        const auto midi = arrivals(*rig.midi.node);
        int held[128]{};
        for (const auto& [frame, status, key] : midi) {
          held[key] += status == 0x90 ? 1 : -1;
          CHECK(held[key] >= 0);
          CHECK(held[key] <= 1);
        }
        for (const int count : held) CHECK(count == 0);
        if (first.empty()) first = midi;
        CHECK(midi == first);
      }
    }
  }
}

TEST_CASE("a seek on a wrap's own frame is sent alone") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 54236, block); // the first wrap is due on this frame
    rig.timer->setPosition(1.5);
    render(engine, 60000, block);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 133.0},
                                 {54236, Kind::PlayFrom, 1.5, 133.0}});
  }
}

TEST_CASE("a loop node passes a place anchor on at the beat heard and moves no wrap") {
  const double beat = framesPerBeat(48000, 133.0);
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    const auto run = [&](bool announce) {
      LoopRig rig(133.0);
      Engine engine(rig.graph, 48000, block);
      render(engine, 101, block);
      rig.timer->play();
      render(engine, 30011, block); // before the first wrap
      if (announce) rig.timer->announce();
      render(engine, 80021, block); // after it: the timer is at beat 3.69...
      if (announce) rig.timer->announce();
      render(engine, 194986, block);
      return std::pair{rig.anchors->seen, arrivals(*rig.midi.node)};
    };
    const auto plain = run(false);
    auto told = run(true);
    REQUIRE(plain.first.size() == 4);
    REQUIRE(told.first.size() == 6);
    CHECK(told.first[1] == AnchorRec{30011, Kind::Place, 29910 / beat, 133.0});
    CHECK(told.first[3] ==
          AnchorRec{80021, Kind::Place, kLoopStart + (80021 - 54236) / beat, 133.0});
    told.first.erase(told.first.begin() + 3);
    told.first.erase(told.first.begin() + 1);
    CHECK(told.first == plain.first);
    CHECK(told.second == plain.second);
  }
  // A loop node that follows nothing starts from a place anchor.
  Graph graph;
  const auto source =
      place<AnchorsAt>(graph, std::vector<AnchorRec>{{101, Kind::Place, 0.0, 133.0}});
  const auto loop = place<LoopNode>(graph, kLoopStart, kLoopEnd, true);
  const auto log = place<AnchorLog>(graph);
  graph.connect(source.id, source->out, loop.id, loop->transportIn());
  graph.connect(loop.id, loop->transportOut(), log.id, log->in);
  Engine engine(graph, 48000, 331);
  render(engine, 60000, 331);
  CHECK(log->seen == std::vector<AnchorRec>{{101, Kind::Place, 0.0, 133.0},
                                            {54236, Kind::PlayFrom, kLoopStart, 133.0}});
}

// --- the loop node's tempo line --------------------------------------------------

namespace {

LinePoint tempoAt(double beat, double tempo, LineShape shape = LineShape::Straight,
                  double tension = 0.0) {
  return {beat, tempo, shape, tension};
}

// The tempo anchors a tempo line steps by after an anchor (frame, beat,
// tempo), up to `until`, worked out here from the rule the spec words: every
// point after the beat on its own beat's frame, as a clip rounds it, at its
// beat exactly; inside a straight or curved segment between two different
// tempos, every 48th frame counted from `frame` (the grid at 48 kHz), at the
// beat that frame falls on and the line's tempo there; the point first on a
// frame they share.
std::vector<AnchorRec> stepsOf(const std::vector<LinePoint>& line, std::uint64_t frame,
                               double beat, double tempo, std::uint64_t until) {
  std::vector<AnchorRec> steps;
  const std::uint64_t start = frame;
  for (;;) {
    const double perBeat = 48000.0 * 60.0 / tempo;
    std::size_t next = 0;
    while (next < line.size() && line[next].beat <= beat) ++next;
    if (next == line.size()) break;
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
    if (at >= until) break;
    const double atTempo = lineValueAt(line, atBeat, 0.0);
    steps.push_back({at, Kind::Tempo, atBeat, atTempo});
    frame = at;
    beat = atBeat;
    tempo = atTempo;
  }
  return steps;
}

// The frame a clip sends a message at `beat` on, under the anchors heard: the
// last one at or before the beat.
std::uint64_t frameUnder(const std::vector<AnchorRec>& anchors, double beat) {
  const AnchorRec* in = nullptr;
  for (const auto& anchor : anchors)
    if (std::get<2>(anchor) <= beat) in = &anchor;
  REQUIRE(in);
  const auto& [frame, kind, from, tempo] = *in;
  return frame +
         static_cast<std::uint64_t>(std::llround((beat - from) * 48000.0 * 60.0 / tempo));
}

} // namespace

TEST_CASE("a loop node holds a tempo line and its switch, and refuses a line it cannot "
          "play") {
  Graph graph;
  const auto loop = place<LoopNode>(graph, 0.0, 4.0);
  CHECK(loop->tempoLine().empty());
  CHECK(loop->tempoLineOn());
  CHECK_FALSE(loop->playsTempoLine());
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0),
                                    tempoAt(8.0, 90.0, LineShape::Hold),
                                    tempoAt(12.0, 140.0, LineShape::Curve, -0.5)};
  loop->setTempoLine(line);
  CHECK(loop->tempoLine() == line);
  CHECK(loop->playsTempoLine());
  loop->setTempoLineOn(false);
  CHECK_FALSE(loop->tempoLineOn());
  CHECK_FALSE(loop->playsTempoLine());
  loop->setTempoLineOn(true);

  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const std::vector<std::vector<LinePoint>> refused{
      {tempoAt(0.0, 0.0)},
      {tempoAt(0.0, -120.0)},
      {tempoAt(0.0, inf)},
      {tempoAt(0.0, -inf)},
      {tempoAt(0.0, nan)},
      {tempoAt(4.0, 120.0), tempoAt(2.0, 90.0)},
      {tempoAt(-1.0, 120.0)},
      {tempoAt(nan, 120.0)},
      {tempoAt(0.0, 120.0, LineShape::Curve, 1.5)},
      {tempoAt(0.0, 120.0, LineShape::Hold, 0.5)},
      {tempoAt(0.0, 120.0, static_cast<LineShape>(3))}};
  for (const auto& points : refused) {
    CHECK_THROWS_AS(loop->setTempoLine(points), std::invalid_argument);
    CHECK(loop->tempoLine() == line);
  }
  loop->setTempoLine({});
  CHECK(loop->tempoLine().empty());
}

TEST_CASE("a tempo line's held points step the tempo on their beats' frames, and every "
          "note stays on its beat") {
  // The timer's own tempo, 133, is never heard while the line plays.
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Hold),
                                    tempoAt(2.0, 60.0, LineShape::Hold),
                                    tempoAt(3.0, 97.0, LineShape::Hold)};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 120000, block);
    // 24000 frames a beat at 120 and 48000 at 60; 29690.72... at 97.
    CHECK(rig.anchors->seen == std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                                      {48101, Kind::Tempo, 2.0, 60.0},
                                                      {96101, Kind::Tempo, 3.0, 97.0}});
    CHECK(arrivals(*rig.midi.node) ==
          std::vector<MidiRec>{{8101, 0x90, 60}, {24101, 0x90, 62}, {48101, 0x80, 62},
                               {96101, 0x80, 60}});
    // The timer counted on at 133; the loop node knows the beat heard.
    CHECK(rig.loop->position() == 3.0 + (120000 - 96101) / framesPerBeat(48000, 97.0));
  }
}

TEST_CASE("a straight segment steps the tempo on the grid counted from the play-from's "
          "frame, and lands its end point on its beat's frame") {
  // From 120 to 60 over beat 0 to 1: about ln 2 seconds.
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0),
                                    tempoAt(1.0, 60.0, LineShape::Hold)};
  auto expected = stepsOf(line, 101, 0.0, 120.0, 200000);
  expected.insert(expected.begin(), AnchorRec{101, Kind::PlayFrom, 0.0, 120.0});
  // The first step: 48 frames on, 0.002 beats in, at 120 - 60 * 0.002.
  REQUIRE(expected.size() > 600);
  CHECK(std::get<0>(expected[1]) == 149);
  CHECK(std::get<2>(expected[1]) == 0.002);
  CHECK(std::get<3>(expected[1]) == doctest::Approx(119.88));
  const auto& last = expected.back();
  CHECK(std::get<2>(last) == 1.0);
  CHECK(std::get<3>(last) == 60.0);
  const double seconds = (std::get<0>(last) - 101) / 48000.0;
  CHECK(seconds == doctest::Approx(std::log(2.0)).epsilon(0.002));
  for (std::size_t i = 2; i + 1 < expected.size(); ++i)
    CHECK(std::get<0>(expected[i]) - std::get<0>(expected[i - 1]) == 48);

  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 200000, block);
    CHECK(rig.anchors->seen == expected);
    const auto midi = arrivals(*rig.midi.node);
    REQUIRE(midi.size() == 4);
    for (std::size_t i = 0; i < midi.size(); ++i) {
      const double beat = loopNotes()[i].beat;
      CAPTURE(beat);
      CHECK(std::get<0>(midi[i]) == frameUnder(expected, beat));
      // Where an app puts the beat, played from frame 0: the same frame.
      CHECK(std::get<0>(midi[i]) ==
            101 + static_cast<std::uint64_t>(
                      std::llround(rig.loop->framesToBeat(133.0, beat, 48000.0))));
    }
  }
}

TEST_CASE("a curve bends the tempo ramp, and a held segment adds no step") {
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Curve, 0.5),
                                    tempoAt(1.0, 60.0, LineShape::Hold),
                                    tempoAt(2.0, 90.0, LineShape::Straight),
                                    tempoAt(3.0, 90.0)};
  auto expected = stepsOf(line, 101, 0.0, 120.0, 300000);
  expected.insert(expected.begin(), AnchorRec{101, Kind::PlayFrom, 0.0, 120.0});
  // The curve as Line.h writes it: fast first, 120 - 60 (1 - e^(-3 x)) / (1 - e^(-3)).
  const double x = std::get<2>(expected[1]);
  CHECK(std::get<3>(expected[1]) ==
        doctest::Approx(120.0 - 60.0 * (1 - std::exp(-3 * x)) / (1 - std::exp(-3.0))));
  // After beat 1, the held 60 and the straight 90 to 90 add only their points.
  const auto at1 = std::find_if(expected.begin(), expected.end(),
                                [](const AnchorRec& a) { return std::get<2>(a) == 1.0; });
  REQUIRE(at1 != expected.end());
  REQUIRE(expected.end() - at1 == 3);
  CHECK(std::get<0>(at1[1]) == std::get<0>(at1[0]) + 48000);
  CHECK(at1[1] == AnchorRec{std::get<0>(at1[0]) + 48000, Kind::Tempo, 2.0, 90.0});
  CHECK(at1[2] == AnchorRec{std::get<0>(at1[0]) + 80000, Kind::Tempo, 3.0, 90.0});
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 300000, block);
    CHECK(rig.anchors->seen == expected);
  }
}

TEST_CASE("every pass of a loop over a tempo change steps alike, and a seek lands at "
          "the line's tempo") {
  // A ramp from 120 down to 80 inside the range from beat 1 to 3.
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Hold),
                                    tempoAt(1.5, 120.0),
                                    tempoAt(2.5, 80.0, LineShape::Hold)};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, 1.0, 3.0, true);
    rig.loop->setTempoLine(line);
    rig.timer->setPosition(1.0);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 400000, block);
    const auto& seen = rig.anchors->seen;
    // Each pass starts at the loop's start at 120 and steps as the first.
    std::vector<std::size_t> passes;
    for (std::size_t i = 0; i < seen.size(); ++i)
      if (std::get<1>(seen[i]) == Kind::PlayFrom) passes.push_back(i);
    REQUIRE(passes.size() >= 3);
    auto pass = stepsOf(line, 101, 1.0, 120.0, 400000);
    const auto wrap = std::get<0>(seen[passes[1]]);
    CHECK(std::get<0>(pass.back()) < wrap); // the ramp ends inside the pass
    CHECK(seen[passes[0]] == AnchorRec{101, Kind::PlayFrom, 1.0, 120.0});
    for (std::size_t p = 0; p + 1 < passes.size(); ++p) {
      CAPTURE(p);
      const auto from = std::get<0>(seen[passes[p]]);
      CHECK(seen[passes[p]] == AnchorRec{from, Kind::PlayFrom, 1.0, 120.0});
      REQUIRE(passes[p + 1] - passes[p] == pass.size() + 1);
      for (std::size_t i = 0; i < pass.size(); ++i) {
        const auto& [frame, kind, beat, tempo] = seen[passes[p] + 1 + i];
        CHECK(frame - from == std::get<0>(pass[i]) - 101);
        CHECK(kind == Kind::Tempo);
        CHECK(beat == std::get<2>(pass[i]));
        CHECK(tempo == std::get<3>(pass[i]));
      }
      CHECK(std::get<0>(seen[passes[p + 1]]) - from == wrap - 101);
    }
  }

  // A seek into the ramp while playing: the line's tempo at the beat sought,
  // and the grid from the seek's frame.
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, 1.0, 3.0, true);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 30011, block);
    rig.timer->setPosition(2.0);
    render(engine, 60000, block);
    auto expected = stepsOf(line, 30011, 2.0, 100.0, 60000);
    expected.insert(expected.begin(), AnchorRec{30011, Kind::PlayFrom, 2.0, 100.0});
    const auto& seen = rig.anchors->seen;
    REQUIRE(seen.size() >= expected.size());
    const auto tail = seen.end() - static_cast<std::ptrdiff_t>(expected.size());
    CHECK(std::vector<AnchorRec>(tail, seen.end()) == expected);
  }
}

TEST_CASE("while the tempo line plays the timer's tempo is not heard, and switched off "
          "the line gives way to it at the beat heard") {
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Hold),
                                    tempoAt(2.0, 60.0, LineShape::Hold)};
  const double at60 = 2.0 + (60013.0 - 48101.0) / 48000.0;
  const double at80 = at60 + (80021.0 - 60013.0) / framesPerBeat(48000, 90.0);
  const double at100 = at80 + (100003.0 - 80021.0) / 48000.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 30011, block);
    rig.timer->setTempo(90.0); // not heard: the line gives the tempo
    render(engine, 54001, block);
    rig.timer->announce(); // a place at the beat heard and the line's tempo
    render(engine, 60013, block);
    rig.loop->setTempoLineOn(false); // the timer's 90, from the beat heard
    render(engine, 80021, block);
    rig.loop->setTempoLineOn(true); // the line's 60 again
    render(engine, 100003, block);
    rig.timer->stop();
    render(engine, 110000, block);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                 {48101, Kind::Tempo, 2.0, 60.0},
                                 {54001, Kind::Place, 2.0 + 5900.0 / 48000.0, 60.0},
                                 {60013, Kind::Tempo, at60, 90.0},
                                 {80021, Kind::Tempo, at80, 60.0},
                                 {100003, Kind::Stop, at100, 60.0}});
    CHECK(rig.loop->position() == at100);
  }
}

TEST_CASE("the tempo line switched off with a change of the timer's tempo sends the "
          "timer's anchor alone, and switched on again the line's alone") {
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Hold),
                                    tempoAt(2.0, 60.0, LineShape::Hold)};
  const double at60 = 2.0 + (60013.0 - 48101.0) / 48000.0;
  const double at80 = at60 + (80021.0 - 60013.0) / framesPerBeat(48000, 90.0);
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 60013, block);
    // What `tempo 90` does with a tempo lane on.
    rig.timer->setTempo(90.0);
    rig.loop->setTempoLineOn(false);
    render(engine, 80021, block);
    // And its undo.
    rig.timer->setTempo(133.0);
    rig.loop->setTempoLineOn(true);
    render(engine, 100003, block);
    CHECK(rig.anchors->seen == std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                                      {48101, Kind::Tempo, 2.0, 60.0},
                                                      {60013, Kind::Tempo, at60, 90.0},
                                                      {80021, Kind::Tempo, at80, 60.0}});
  }
}

TEST_CASE("an edit to the tempo line while playing finds the tempo again at the next "
          "block, and changes nothing more") {
  const double beat30 = 29910.0 / 24000.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine({tempoAt(0.0, 120.0, LineShape::Hold)});
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 30011, block);
    // A point behind the beat heard: its tempo from the next block's first frame.
    rig.loop->setTempoLine(
        {tempoAt(0.0, 120.0, LineShape::Hold), tempoAt(0.25, 60.0, LineShape::Hold)});
    render(engine, 50021, block);
    // A point ahead, and the tempo heard unchanged: nothing is sent until it.
    rig.loop->setTempoLine({tempoAt(0.0, 120.0, LineShape::Hold),
                            tempoAt(0.25, 60.0, LineShape::Hold),
                            tempoAt(3.0, 90.0, LineShape::Hold)});
    render(engine, 120000, block);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                 {30011, Kind::Tempo, beat30, 60.0},
                                 {30011 + 84180, Kind::Tempo, 3.0, 90.0}});
    CHECK(std::llround((3.0 - beat30) * 48000.0) == 84180);
  }

  // A point put behind the beat heard at the tempo in force: its step would
  // fall before the block, so the beat heard is sent instead, and nothing jumps
  // back to the point's beat.
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine({tempoAt(0.0, 120.0, LineShape::Hold)});
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 30011, block);
    rig.loop->setTempoLine(
        {tempoAt(0.0, 120.0, LineShape::Hold), tempoAt(0.25, 120.0, LineShape::Hold)});
    render(engine, 60000, block);
    CHECK(rig.anchors->seen ==
          std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                 {30011, Kind::Tempo, beat30, 120.0}});
  }
}

TEST_CASE("framesToBeats walks the steps once for beats in order, and ends whatever the "
          "tempos") {
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0),
                                    tempoAt(4.0, 60.0, LineShape::Hold)};
  const std::vector<double> beats{0.0, 1.0 / 3.0, 2.5, 4.0, 7.75};
  const auto frames = framesToBeats(line, 133.0, beats, 48000.0);
  REQUIRE(frames.size() == beats.size());
  for (std::size_t i = 0; i < beats.size(); ++i)
    CHECK(frames[i] == framesToBeat(line, 133.0, beats[i], 48000.0));
  CHECK(frames[4] - frames[3] == 3.75 * 48000.0);
  // No line: the tempo throughout, as before.
  CHECK(framesToBeat({}, 133.0, 7.75, 48000.0) == 7.75 * framesPerBeat(48000.0, 133.0));
  // A ramp from a tempo so slow that a frame moves the beat by nothing, as a
  // file may hold: the walk stops at once, and the beat is never reached.
  const std::vector<LinePoint> crawl{tempoAt(0.0, 1e-320), tempoAt(1.0, 120.0)};
  CHECK(framesToBeat(crawl, 120.0, 1.0, 48000.0) ==
        std::numeric_limits<double>::infinity());
}

TEST_CASE("a tempo point whose frame is a grid frame of the ramp before it wins that "
          "frame") {
  // 0.00201 beats at 120 is 48.24 frames: the point rounds onto the grid's
  // first frame, 149, where the grid's own beat would be 0.002.
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0), tempoAt(0.00201, 60.0),
                                    tempoAt(1.0, 60.0)};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    LoopRig rig(133.0, kLoopStart, kLoopEnd, false);
    rig.loop->setTempoLine(line);
    Engine engine(rig.graph, 48000, block);
    render(engine, 101, block);
    rig.timer->play();
    render(engine, 20000, block);
    CHECK(rig.anchors->seen == std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, 120.0},
                                                      {149, Kind::Tempo, 0.00201, 60.0}});
  }
}

TEST_CASE("a tempo line switched off passes every anchor through unchanged, as no line") {
  const std::vector<AnchorRec> sent{
      {101, Kind::PlayFrom, 0.0, 133.0},  {30011, Kind::Tempo, 1.38, 90.0},
      {60013, Kind::PlayFrom, 2.25, 90.0}, {60013, Kind::Tempo, 2.25, 61.0},
      {90001, Kind::Stop, 3.7, 61.0},      {100003, Kind::Place, 0.5, 120.0},
      {200003, Kind::Stop, 4.66, 120.0}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto source = place<AnchorsAt>(graph, sent);
    const auto loop = place<LoopNode>(graph, 0.5, 1.0);
    loop->setTempoLine({tempoAt(0.0, 200.0), tempoAt(1.0, 40.0)});
    loop->setTempoLineOn(false);
    const auto log = place<AnchorLog>(graph);
    graph.connect(source.id, source->out, loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 250000, block);
    CHECK(log->seen == sent);
  }
}

// --- the time an anchor says --------------------------------------------------------

namespace {

// (stream frame, kind, beat, seconds) of each anchor in arrival order.
using TimeRec = std::tuple<std::uint64_t, Kind, double, double>;

class TimeLog : public Node {
public:
  explicit TimeLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto anchor = e.as<TransportAnchor>();
      seen.push_back({ctx.blockStartFrame() + e.offset, anchor.kind, anchor.beat,
                      anchor.seconds});
    }
  }
  PortId in;
  std::vector<TimeRec> seen;
};

// The time a beat falls at from beat 0 at a tempo, as the timer works it out.
double secondsAtTempo(double beat, double tempo) {
  return beat * framesPerBeat(48000, tempo) / 48000;
}

} // namespace

TEST_CASE("an anchor made with three fields says no time") {
  const TransportAnchor anchor{Kind::PlayFrom, 2.0, 120.0};
  CHECK(std::isnan(anchor.seconds));
  CHECK(sizeof(TransportAnchor) <= Event::kInlineBytes);
}

TEST_CASE("a timer's play-from says the time from beat 0 at its tempo, and its other "
          "anchors that time counted on by frames") {
  for (const std::uint32_t block : {7u, 64u, 331u}) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto log = place<TimeLog>(graph);
    graph.connect(timer.id, timer->transport(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->setPosition(3.0);
    timer->play();
    render(engine, 12101, block);
    timer->setTempo(133.0); // the time goes on: 12000 frames after 1.5 seconds
    render(engine, 20011, block);
    timer->announce();
    render(engine, 30011, block);
    timer->setPosition(8.25); // a jump: 8.25 beats at 133
    render(engine, 40009, block);
    timer->stop();
    render(engine, 50000, block);
    const double jumped = secondsAtTempo(8.25, 133.0);
    REQUIRE(log->seen.size() == 5);
    CHECK(log->seen[0] == TimeRec{101, Kind::PlayFrom, 3.0, 1.5});
    CHECK(log->seen[1] == TimeRec{12101, Kind::Tempo, 3.5, 1.5 + 12000 / 48000.0});
    CHECK(std::get<3>(log->seen[2]) == 1.5 + 19910 / 48000.0);
    CHECK(log->seen[3] == TimeRec{30011, Kind::PlayFrom, 8.25, jumped});
    CHECK(std::get<1>(log->seen[4]) == Kind::Stop);
    CHECK(std::get<3>(log->seen[4]) == jumped + 9998 / 48000.0);
  }
}

TEST_CASE("a loop node says the time through its tempo line, on every anchor it sends") {
  // Held at 120 to beat 2, then at 60: beat 2 is one second after beat 0, and
  // beat 4 three. The timer counts at 133, which is not heard.
  const std::vector<LinePoint> line{tempoAt(0.0, 120.0, LineShape::Hold),
                                    tempoAt(2.0, 60.0, LineShape::Hold)};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 133.0);
    const auto loop = place<LoopNode>(graph, 2.0, 3.0, false);
    loop->setTempoLine(line);
    const auto log = place<TimeLog>(graph);
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    // Beat 2 at 48000 frames after the play-from; then on at 60.
    render(engine, 60101, block);
    timer->setPosition(4.0);
    render(engine, 70101, block);
    timer->announce();
    render(engine, 80101, block);
    loop->setOn(true); // the range is behind the beat heard: no wrap
    timer->setPosition(2.5);
    render(engine, 90101, block); // a wrap at beat 3, 24000 frames on
    render(engine, 130000, block);
    timer->stop();
    render(engine, 140000, block);
    const auto& seen = log->seen;
    REQUIRE(seen.size() == 7);
    CHECK(seen[0] == TimeRec{101, Kind::PlayFrom, 0.0, 0.0});
    CHECK(seen[1] == TimeRec{48101, Kind::Tempo, 2.0, 1.0});
    CHECK(seen[2] == TimeRec{60101, Kind::PlayFrom, 4.0, 3.0});
    CHECK(seen[3] ==
          TimeRec{70101, Kind::Place, std::get<2>(seen[3]), 3.0 + 10000 / 48000.0});
    CHECK(seen[4] == TimeRec{80101, Kind::PlayFrom, 2.5, 1.5});
    CHECK(seen[5] == TimeRec{104101, Kind::PlayFrom, 2.0, 1.0});
    CHECK(std::get<1>(seen[6]) == Kind::Stop);
    CHECK(std::get<3>(seen[6]) == 1.0 + (130000 - 104101) / 48000.0);
  }
}

TEST_CASE("with no tempo line a loop node passes the timer's time, and after a wrap says "
          "the time from there") {
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto loop = place<LoopNode>(graph, 1.0, 2.0, true);
    const auto log = place<TimeLog>(graph);
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    render(engine, 60101, block); // wraps at beat 2, frame 48101
    timer->setTempo(90.0);
    render(engine, 70000, block);
    const auto& seen = log->seen;
    REQUIRE(seen.size() == 3);
    CHECK(seen[0] == TimeRec{101, Kind::PlayFrom, 0.0, 0.0});
    CHECK(seen[1] == TimeRec{48101, Kind::PlayFrom, 1.0, 0.5});
    CHECK(std::get<1>(seen[2]) == Kind::Tempo);
    CHECK(std::get<3>(seen[2]) == 0.5 + 12000 / 48000.0);
  }
}

TEST_CASE("a seek or a wrap far along a long tempo ramp says the time framesToBeat "
          "gives, to the bit") {
  // From 60 up to 200 beats a minute over 64 beats, then held: tens of
  // thousands of the line's steps, so the walk to beat 40 is charted.
  const std::vector<LinePoint> line{tempoAt(0.0, 60.0),
                                    tempoAt(64.0, 200.0, LineShape::Hold)};
  const auto at = [&](double beat) {
    return framesToBeat(line, 120.0, beat, 48000) / 48000;
  };
  for (const std::uint32_t block : {64u, 509u}) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto loop = place<LoopNode>(graph, 40.0, 40.5, true);
    loop->setTempoLine(line);
    const auto log = place<TimeLog>(graph);
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), log.id, log->in);
    Engine engine(graph, 48000, block);
    timer->setPosition(63.75);
    timer->play();
    render(engine, 1000, block);
    timer->setPosition(39.0);
    render(engine, 200000, block);
    std::vector<TimeRec> starts;
    for (const auto& seen : log->seen)
      if (std::get<1>(seen) == Kind::PlayFrom) starts.push_back(seen);
    REQUIRE(starts.size() >= 3);
    CHECK(std::get<2>(starts[0]) == 63.75);
    CHECK(std::get<3>(starts[0]) == at(63.75));
    CHECK(std::get<2>(starts[1]) == 39.0);
    CHECK(std::get<3>(starts[1]) == at(39.0));
    for (std::size_t i = 2; i < starts.size(); ++i) {
      CAPTURE(i);
      CHECK(std::get<2>(starts[i]) == 40.0);
      CHECK(std::get<3>(starts[i]) == at(40.0));
    }
    CHECK(at(63.75) > 30.0);
  }
}

TEST_CASE("a tempo line switched off goes on saying the time it counted, to the next "
          "play-from") {
  // At 60 to beat 2, then 120, the timer's tempo: Play at beat 4 hears the
  // timer's tempo, but its time is 2 + 1 = 3 seconds, not the timer's 2.
  Graph graph;
  const auto timer = place<TimerNode>(graph, 120.0);
  const auto loop = place<LoopNode>(graph, 0.0, 100.0, false);
  loop->setTempoLine({tempoAt(0.0, 60.0, LineShape::Hold),
                      tempoAt(2.0, 120.0, LineShape::Hold)});
  const auto log = place<TimeLog>(graph);
  graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
  graph.connect(loop.id, loop->transportOut(), log.id, log->in);
  Engine engine(graph, 48000, 64);
  timer->setPosition(4.0);
  timer->play();
  render(engine, 6400, 64);
  loop->setTempoLineOn(false); // the tempo heard does not change: nothing is sent
  render(engine, 9600, 64);
  timer->announce();
  render(engine, 12800, 64);
  timer->setPosition(4.0); // the timer's time again
  render(engine, 16000, 64);
  const auto& seen = log->seen;
  REQUIRE(seen.size() == 3);
  CHECK(seen[0] == TimeRec{0, Kind::PlayFrom, 4.0, 3.0});
  CHECK(seen[1] == TimeRec{9600, Kind::Place, 4.0 + 9600 / 24000.0, 3.0 + 0.2});
  CHECK(seen[2] == TimeRec{12800, Kind::PlayFrom, 4.0, 2.0});
}
