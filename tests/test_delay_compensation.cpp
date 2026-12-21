#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/Supernode.h"

// Delay compensation at the Engine's public seam: plain test nodes, no media and
// no plugin. A path's latency is what the nodes on it report; the Engine lines up
// every node's inputs, in all three domains, whatever the paths into it delay.

using namespace modular;

namespace {

// Every sound test runs at these block sizes, one size per render.
constexpr std::uint32_t kBlockSizes[] = {1, 7, 64, 97, 509, 512};
constexpr std::uint32_t kMaxBlock = 512;
constexpr double kRate = 48000.0;
constexpr std::uint64_t kFrames = 3001;

// The test's own subtypes. The kernel compares them and reads nothing else.
constexpr std::uint32_t kMark = 7;   // an event: a number, on its frame
constexpr std::uint32_t kLevel = 11; // a value: a float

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

// What a source writes at stream frame t on channel c: never zero, and unlike
// the frames around it, so a path off by one frame reads another number.
float signalAt(std::uint64_t t, std::uint32_t c) {
  return static_cast<float>((t * 7919 + c * 104729) % 1021 + 1);
}

// The first frame where two recordings differ, or -1 when they agree.
std::int64_t firstDifference(const std::vector<float>& heard,
                             const std::vector<float>& expected) {
  const std::size_t n = std::max(heard.size(), expected.size());
  for (std::size_t t = 0; t < n; ++t)
    if (t >= heard.size() || t >= expected.size() || heard[t] != expected[t])
      return static_cast<std::int64_t>(t);
  return -1;
}

// The source's signal on one channel, `late` frames late: silence before it.
std::vector<float> signalLate(std::uint64_t late, std::uint32_t channel = 0,
                              std::uint64_t frames = kFrames) {
  std::vector<float> samples(frames, 0.0f);
  for (std::uint64_t t = late; t < frames; ++t) samples[t] = signalAt(t - late, channel);
  return samples;
}

// A level held from each listed frame until the next, over a whole render.
std::vector<float> held(std::initializer_list<std::pair<std::uint64_t, float>> from,
                        std::uint64_t frames = kFrames) {
  std::vector<float> levels(frames, 0.0f);
  for (const auto& [frame, level] : from)
    std::fill(levels.begin() + static_cast<std::ptrdiff_t>(std::min(frame, frames)),
              levels.end(), level);
  return levels;
}

// A mark heard: its number and the stream frame it was heard on.
struct Mark {
  std::uint64_t frame = 0;
  std::int32_t id = 0;
};

// Marks as "frame:id" words, so a failure prints what was heard.
std::string describe(const std::vector<Mark>& marks) {
  std::string text;
  for (const Mark& m : marks) {
    if (!text.empty()) text += " ";
    text += std::to_string(m.frame) + ":" + std::to_string(m.id);
  }
  return text;
}

// Every test node counts the running lives the Engine gives it and keeps what
// it was told at its prepare.
class Counted : public Node {
public:
  using Node::Node;
  void prepare(const PrepareInfo& info) override {
    ++prepared_;
    told_ = info;
  }
  void release() noexcept override { ++released_; }
  int prepared() const { return prepared_; }
  int released() const { return released_; }
  const PrepareInfo& told() const { return told_; }

private:
  int prepared_ = 0;
  int released_ = 0;
  PrepareInfo told_;
};

// The level a source holds before its first change.
constexpr float kFirstLevel = 0.25f;

// Writes signalAt() on every channel of its audio output, `shift` frames on, the
// marks it was given on their frames, and a level from kFirstLevel through the
// changes it was given, each a step on its frame. Marks and changes come in
// frame order.
class Source : public Counted {
public:
  explicit Source(Graph& graph, std::uint32_t channels = 1, std::uint64_t shift = 0)
      : Counted(graph), shift_(shift) {
    audio_ = addOutput(PortType::audio(channels), "audio");
    marks_ = addOutput(PortType::event(kMark), "marks");
    level_ = addOutput(PortType::value(kLevel), "level");
    channels_ = channels;
  }
  PortId audio() const { return audio_; }
  PortId marks() const { return marks_; }
  PortId level() const { return level_; }

  void mark(std::uint64_t frame, std::int32_t id) { toMark_.push_back({frame, id}); }
  void change(std::uint64_t frame, float level) { changes_.push_back({frame, level}); }

  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    const std::uint64_t end = start + ctx.numFrames();
    const AudioView out = ctx.audioOut(audio_);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
        out.channels[c][f] = signalAt(start + f + shift_, c);

    EventBuffer& marks = ctx.eventsOut(marks_);
    for (const Mark& m : toMark_)
      if (m.frame >= start && m.frame < end)
        marks.push(Event::make(static_cast<std::uint32_t>(m.frame - start), m.id));

    // The level in force at the block's first frame, then the steps inside it.
    ValueSlot& level = ctx.valueOut(level_);
    float first = kFirstLevel;
    for (const auto& [frame, value] : changes_)
      if (frame <= start) first = value;
    level.set(first);
    for (const auto& [frame, value] : changes_)
      if (frame > start && frame < end)
        level.step(static_cast<std::uint32_t>(frame - start), value);
  }

private:
  PortId audio_ = kNoPort, marks_ = kNoPort, level_ = kNoPort;
  std::uint32_t channels_ = 1;
  std::uint64_t shift_;
  std::vector<Mark> toMark_;
  std::vector<std::pair<std::uint64_t, float>> changes_;
};

// Puts its audio input out `latency` frames later and reports that latency,
// and reports a tail it is given, as a reverb would. It keeps all it has
// heard, by stream frame, so a latency changed while it runs takes effect at
// its next block (a test node may allocate).
class Delaying : public Counted {
public:
  Delaying(Graph& graph, std::uint32_t latency, std::uint32_t channels = 1)
      : Counted(graph), latency_(latency), history_(channels) {
    in_ = addInput(PortType::audio(channels), "in");
    out_ = addOutput(PortType::audio(channels), "out");
  }
  PortId in() const { return in_; }
  PortId out() const { return out_; }
  std::uint32_t latencySamples() const override { return latency_; }
  void setLatency(std::uint32_t latency) { latency_ = latency; }
  std::uint32_t tailSamples() const override { return tail_; }
  void setTail(std::uint32_t tail) { tail_ = tail; }

  void process(ProcessContext& ctx) override {
    const ConstAudioView in = ctx.audioIn(in_);
    const AudioView out = ctx.audioOut(out_);
    const std::uint64_t start = ctx.blockStartFrame();
    for (std::size_t c = 0; c < history_.size(); ++c) {
      std::vector<float>& heard = history_[c];
      heard.resize(start + ctx.numFrames(), 0.0f);
      for (std::uint32_t f = 0; f < ctx.numFrames(); ++f) {
        const std::uint64_t t = start + f;
        heard[t] = in.channels[c][f];
        out.channels[c][f] = t < latency_ ? 0.0f : heard[t - latency_];
      }
    }
  }

private:
  PortId in_ = kNoPort, out_ = kNoPort;
  std::uint32_t latency_;
  std::uint32_t tail_ = 0;
  std::vector<std::vector<float>> history_; // [channel][stream frame]
};

// Records what reaches each of its inputs, by stream frame: the samples of
// each audio input, the marks, and the level in force at every frame.
class Probe : public Counted {
public:
  Probe(Graph& graph, std::size_t audioInputs, std::uint32_t channels = 1)
      : Counted(graph), heard_(audioInputs, std::vector<std::vector<float>>(channels)) {
    for (std::size_t i = 0; i < audioInputs; ++i)
      audio_.push_back(addInput(PortType::audio(channels), "in" + std::to_string(i)));
    marks_ = addInput(PortType::event(kMark), "marks");
    level_ = addInput(PortType::value(kLevel), "level");
  }
  PortId audio(std::size_t input) const { return audio_[input]; }
  PortId marks() const { return marks_; }
  PortId level() const { return level_; }
  const std::vector<float>& heard(std::size_t input, std::uint32_t channel = 0) const {
    return heard_[input][channel];
  }
  const std::vector<Mark>& marksHeard() const { return marksHeard_; }
  const std::vector<float>& levels() const { return levels_; }

  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    for (std::size_t i = 0; i < audio_.size(); ++i) {
      const ConstAudioView in = ctx.audioIn(audio_[i]);
      for (std::uint32_t c = 0; c < in.numChannels; ++c)
        heard_[i][c].insert(heard_[i][c].end(), in.channels[c],
                            in.channels[c] + in.numFrames);
    }
    for (const Event& e : ctx.eventsIn(marks_))
      marksHeard_.push_back({start + e.offset, e.as<std::int32_t>()});
    const ValueView level = ctx.valueIn(level_);
    for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
      levels_.push_back(level.valueAt<float>(f));
  }

private:
  std::vector<PortId> audio_;
  PortId marks_ = kNoPort, level_ = kNoPort;
  std::vector<std::vector<std::vector<float>>> heard_; // [input][channel][frame]
  std::vector<Mark> marksHeard_;
  std::vector<float> levels_; // [frame]
};

// Renders `frames` in blocks of the given sizes, taken in turn.
void render(Engine& engine, std::uint64_t frames, std::span<const std::uint32_t> sizes) {
  for (std::uint64_t done = 0, next = 0; done < frames; ++next) {
    const std::uint64_t size = sizes[next % sizes.size()];
    const auto n = static_cast<std::uint32_t>(std::min(size, frames - done));
    engine.process(n);
    done += n;
  }
}

void render(Engine& engine, std::uint64_t frames, std::uint32_t block) {
  render(engine, frames, std::span<const std::uint32_t>(&block, 1));
}

// The swap an app makes between two blocks: the next Engine is built from the
// edited graph and the running one (ADR-0011).
void recompile(std::unique_ptr<Engine>& engine, Graph& graph) {
  auto next = std::make_unique<Engine>(graph, std::move(*engine));
  engine = std::move(next);
}

// What compiling the graph throws, or nothing when it compiles.
std::string compileError(Graph& g) {
  try {
    Engine engine(g, kRate, kMaxBlock);
  } catch (const std::invalid_argument& error) {
    return error.what();
  }
  return {};
}

} // namespace

TEST_CASE("two branches, one through a node that delays 37 frames, meet in line") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g, 2);
    const auto late = place<Delaying>(g, 37, 2);
    const auto join = place<Probe>(g, 2, 2);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->audio(), join.id, join->audio(1));

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    // Each channel is delayed on its own: both inputs hear the source 37 frames
    // late, the direct one as much as the one through the delaying node.
    for (std::uint32_t c = 0; c < 2; ++c) {
      CAPTURE(c);
      CHECK(firstDifference(join->heard(0, c), signalLate(37, c)) == -1);
      CHECK(firstDifference(join->heard(1, c), signalLate(37, c)) == -1);
    }
  }
}

TEST_CASE("a chain of two delaying nodes adds their latencies, and the Engine says so") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto first = place<Delaying>(g, 37);
    const auto second = place<Delaying>(g, 53);
    const auto join = place<Probe>(g, 2);
    g.connect(source.id, source->audio(), first.id, first->in());
    g.connect(first.id, first->out(), second.id, second->in());
    g.connect(second.id, second->out(), join.id, join->audio(0));
    g.connect(source.id, source->audio(), join.id, join->audio(1));

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    CHECK(firstDifference(join->heard(0), signalLate(90)) == -1);
    CHECK(firstDifference(join->heard(1), signalLate(90)) == -1);
    // The path latency into a node: what its inputs lag behind the sources.
    CHECK(engine.pathLatency(*source.node) == 0);
    CHECK(engine.pathLatency(*first.node) == 0);
    CHECK(engine.pathLatency(*second.node) == 37);
    CHECK(engine.pathLatency(*join.node) == 90);
  }
}

TEST_CASE("a node fed by three paths of three latencies hears all three in line") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto longest = place<Delaying>(g, 37);
    const auto shorter = place<Delaying>(g, 11);
    const auto join = place<Probe>(g, 3);
    g.connect(source.id, source->audio(), longest.id, longest->in());
    g.connect(source.id, source->audio(), shorter.id, shorter->in());
    g.connect(longest.id, longest->out(), join.id, join->audio(0));
    g.connect(shorter.id, shorter->out(), join.id, join->audio(1));
    g.connect(source.id, source->audio(), join.id, join->audio(2));

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    // The 11-frame path is delayed 26 more and the direct one 37.
    for (std::size_t input = 0; input < 3; ++input) {
      CAPTURE(input);
      CHECK(firstDifference(join->heard(input), signalLate(37)) == -1);
    }
    CHECK(engine.pathLatency(*join.node) == 37);
  }
}

TEST_CASE("marks on a shorter path move forward across blocks, in their order") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto late = place<Delaying>(g, 37);
    const auto join = place<Probe>(g, 1);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->marks(), join.id, join->marks());
    // Two marks share a frame, one is on the next, and the last is sent too
    // late to be heard within the render.
    source->mark(0, 1);
    source->mark(101, 2);
    source->mark(101, 3);
    source->mark(102, 4);
    source->mark(509, 5);
    source->mark(2970, 6);

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    // Each mark is heard on the frame its moment of the audio is.
    CHECK(firstDifference(join->heard(0), signalLate(37)) == -1);
    CHECK(describe(join->marksHeard()) == "37:1 138:2 138:3 139:4 546:5");
  }
}

TEST_CASE("a level's steps on a shorter path arrive on the frame the audio does") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto late = place<Delaying>(g, 37);
    const auto join = place<Probe>(g, 1);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->level(), join.id, join->level());
    // Steps one frame apart, one further on, and one too late to be heard.
    source->change(101, 0.5f);
    source->change(102, 0.75f);
    source->change(140, 1.0f);
    source->change(2990, 2.0f);

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    CHECK(firstDifference(join->heard(0), signalLate(37)) == -1);
    // Nothing has come through for the first 37 frames, which read as an
    // empty value does; then the level the source started with.
    CHECK(firstDifference(join->levels(), held({{37, kFirstLevel},
                                                {138, 0.5f},
                                                {139, 0.75f},
                                                {177, 1.0f}})) == -1);
  }
}

TEST_CASE("a path latency past ten seconds at the rate is refused, naming the node") {
  // Ten seconds at 48 kHz is 480000 frames, and a path may delay that much.
  {
    Graph g;
    const auto source = place<Source>(g);
    const auto late = place<Delaying>(g, 480000);
    const auto join = place<Probe>(g, 2);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->audio(), join.id, join->audio(1));
    CHECK(compileError(g).empty());
  }
  {
    Graph g;
    const auto late = place<Delaying>(g, 480001);
    CHECK(compileError(g) == "engine: node " + std::to_string(late.id) +
                                 " makes a path latency of 480001 frames, past the "
                                 "480000 (10 s) allowed at this rate");
  }
  // Two nodes within the bound whose sum is past it: the second is named.
  {
    Graph g;
    const auto first = place<Delaying>(g, 240000);
    const auto second = place<Delaying>(g, 240001);
    g.connect(first.id, first->out(), second.id, second->in());
    CHECK(compileError(g) == "engine: node " + std::to_string(second.id) +
                                 " makes a path latency of 480001 frames, past the "
                                 "480000 (10 s) allowed at this rate");
  }
  // A node inside a supernode is named in its own graph, then by the
  // supernode that holds it.
  {
    Graph g;
    const NodeId outer = g.addNode<Supernode>();
    Graph& inner = static_cast<Supernode&>(g.node(outer)).inner();
    const auto late = place<Delaying>(inner, 480001);
    CHECK(compileError(g) == "engine: node " + std::to_string(late.id) +
                                 " in supernode " + std::to_string(outer) +
                                 " makes a path latency of 480001 frames, past the "
                                 "480000 (10 s) allowed at this rate");
  }
}

TEST_CASE("a recompile refused for a path latency leaves the running Engine as it was") {
  Graph g;
  const auto source = place<Source>(g);
  const auto late = place<Delaying>(g, 37);
  const auto join = place<Probe>(g, 2);
  g.connect(source.id, source->audio(), late.id, late->in());
  g.connect(late.id, late->out(), join.id, join->audio(0));
  g.connect(source.id, source->audio(), join.id, join->audio(1));
  auto engine = std::make_unique<Engine>(g, kRate, kMaxBlock);
  render(*engine, 1009, 97);

  place<Delaying>(g, 480001);
  CHECK_THROWS_AS(Engine(g, std::move(*engine)), std::invalid_argument);
  render(*engine, kFrames - 1009, 97);

  CHECK(firstDifference(join->heard(0), signalLate(37)) == -1);
  CHECK(firstDifference(join->heard(1), signalLate(37)) == -1);
}

TEST_CASE("a recompile after a latency changed carries every node, and only the "
          "changed delay starts empty") {
  constexpr std::uint64_t kSwap = 1009; // the stream frame the recompile comes at
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    // One join is behind a node whose latency changes, the other behind one
    // whose latency stays; the second also hears marks and a level.
    const auto changing = place<Delaying>(g, 37);
    const auto joinChanged = place<Probe>(g, 2);
    g.connect(source.id, source->audio(), changing.id, changing->in());
    g.connect(changing.id, changing->out(), joinChanged.id, joinChanged->audio(0));
    g.connect(source.id, source->audio(), joinChanged.id, joinChanged->audio(1));
    const auto steady = place<Delaying>(g, 29);
    const auto joinSteady = place<Probe>(g, 2);
    g.connect(source.id, source->audio(), steady.id, steady->in());
    g.connect(steady.id, steady->out(), joinSteady.id, joinSteady->audio(0));
    g.connect(source.id, source->audio(), joinSteady.id, joinSteady->audio(1));
    g.connect(source.id, source->marks(), joinSteady.id, joinSteady->marks());
    g.connect(source.id, source->level(), joinSteady.id, joinSteady->level());
    // Sent before the swap and due after it, so in flight across it.
    source->mark(1000, 1);
    source->change(990, 0.5f);
    // Sent after it.
    source->mark(1137, 2);
    source->change(1071, 0.75f);

    auto engine = std::make_unique<Engine>(g, kRate, kMaxBlock);
    render(*engine, kSwap, block);
    changing->setLatency(53);
    recompile(engine, g);
    render(*engine, kFrames - kSwap, block);

    const std::initializer_list<const Counted*> everyNode = {
        source.node, changing.node, joinChanged.node, steady.node, joinSteady.node};
    for (const Counted* node : everyNode) {
      CHECK(node->prepared() == 1);
      CHECK(node->released() == 0);
    }
    CHECK(engine->pathLatency(*joinChanged.node) == 53);
    CHECK(engine->pathLatency(*joinSteady.node) == 29);

    // The delay that changed starts empty: silence for its new length, then
    // the source from the swap on, 53 frames late, in line with the node.
    std::vector<float> direct = signalLate(37);
    for (std::uint64_t t = kSwap; t < kFrames; ++t)
      direct[t] = t < kSwap + 53 ? 0.0f : signalAt(t - 53, 0);
    std::vector<float> through = signalLate(37);
    for (std::uint64_t t = kSwap; t < kFrames; ++t) through[t] = signalAt(t - 53, 0);
    CHECK(firstDifference(joinChanged->heard(0), through) == -1);
    CHECK(firstDifference(joinChanged->heard(1), direct) == -1);

    // The delays that did not change go on as if there had been no swap.
    CHECK(firstDifference(joinSteady->heard(0), signalLate(29)) == -1);
    CHECK(firstDifference(joinSteady->heard(1), signalLate(29)) == -1);
    CHECK(describe(joinSteady->marksHeard()) == "1029:1 1166:2");
    CHECK(firstDifference(joinSteady->levels(),
                          held({{29, kFirstLevel}, {1019, 0.5f}, {1100, 0.75f}})) == -1);
  }
}

TEST_CASE("the Engine reports the longest sum of tails along a path into a node") {
  Graph g;
  const auto source = place<Source>(g);
  const auto reverb = place<Delaying>(g, 37);
  const auto echo = place<Delaying>(g, 0);
  const auto shorter = place<Delaying>(g, 0);
  const auto join = place<Probe>(g, 2);
  reverb->setTail(480);
  echo->setTail(1000);
  shorter->setTail(7);
  g.connect(source.id, source->audio(), reverb.id, reverb->in());
  g.connect(reverb.id, reverb->out(), echo.id, echo->in());
  g.connect(echo.id, echo->out(), join.id, join->audio(0));
  g.connect(source.id, source->audio(), shorter.id, shorter->in());
  g.connect(shorter.id, shorter->out(), join.id, join->audio(1));
  Engine engine(g, kRate, kMaxBlock);

  // An echo after a reverb rings for both; a node's own tail is not into it,
  // and a latency is no tail.
  CHECK(engine.pathTail(*join.node) == 1480);
  CHECK(engine.pathTail(*echo.node) == 480);
  CHECK(engine.pathTail(*reverb.node) == 0);
  CHECK(engine.pathTail(*source.node) == 0);

  // A tail is read when it is asked for, so a tail that grew since the
  // compile is counted, here past the longer path.
  shorter->setTail(2000);
  CHECK(engine.pathTail(*join.node) == 2000);
}

TEST_CASE("a run is offline only when its client says so, and a recompile keeps that") {
  for (const bool offline : {false, true}) {
    CAPTURE(offline);
    Graph g;
    const auto first = place<Source>(g);
    auto engine = std::make_unique<Engine>(g, PrepareInfo{kRate, kMaxBlock, offline});
    CHECK(first->told().sampleRate == kRate);
    CHECK(first->told().maxBlockFrames == kMaxBlock);
    CHECK(first->told().offline == offline);
    engine->process(61);

    // A node the edit adds is told what the running Engine was.
    const auto added = place<Source>(g);
    recompile(engine, g);
    CHECK(added->told().offline == offline);
  }

  // Built from a rate and a largest block, a run is not offline.
  Graph g;
  const auto node = place<Source>(g);
  Engine engine(g, kRate, kMaxBlock);
  CHECK_FALSE(node->told().offline);
}

TEST_CASE("a delaying node inside a supernode lines up the paths around it") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto join = place<Probe>(g, 2);
    const NodeId outer = g.addNode<Supernode>();
    auto& super = static_cast<Supernode&>(g.node(outer));
    Graph& inner = super.inner();
    const auto in = place<BoundaryNode>(inner, BoundaryDirection::Input,
                                        PortType::audio(1), "in");
    const auto late = place<Delaying>(inner, 37);
    const auto out = place<BoundaryNode>(inner, BoundaryDirection::Output,
                                         PortType::audio(1), "out");
    inner.connect(in.id, in->port(), late.id, late->in());
    inner.connect(late.id, late->out(), out.id, out->port());
    g.connect(source.id, source->audio(), outer, in->port());
    g.connect(outer, out->port(), join.id, join->audio(0));
    g.connect(source.id, source->audio(), join.id, join->audio(1));

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    CHECK(firstDifference(join->heard(0), signalLate(37)) == -1);
    CHECK(firstDifference(join->heard(1), signalLate(37)) == -1);
    CHECK(engine.pathLatency(*late.node) == 0);
    CHECK(engine.pathLatency(*join.node) == 37);
    // A supernode is erased at compile, so it has no path latency of its own.
    CHECK_THROWS_AS(engine.pathLatency(super), std::invalid_argument);
  }
}

TEST_CASE("paths stay in line when the block size changes from one block to the next") {
  Graph g;
  const auto source = place<Source>(g);
  const auto longest = place<Delaying>(g, 37);
  const auto shorter = place<Delaying>(g, 11);
  const auto join = place<Probe>(g, 3);
  g.connect(source.id, source->audio(), longest.id, longest->in());
  g.connect(source.id, source->audio(), shorter.id, shorter->in());
  g.connect(longest.id, longest->out(), join.id, join->audio(0));
  g.connect(shorter.id, shorter->out(), join.id, join->audio(1));
  g.connect(source.id, source->audio(), join.id, join->audio(2));
  g.connect(source.id, source->marks(), join.id, join->marks());
  g.connect(source.id, source->level(), join.id, join->level());
  source->mark(101, 1);
  source->mark(102, 2);
  source->mark(1500, 3);
  source->change(101, 0.5f);
  source->change(700, 0.75f);

  // Each block takes the next of the six sizes, so blocks begin on frames no
  // one size would cut.
  Engine engine(g, kRate, kMaxBlock);
  render(engine, kFrames, kBlockSizes);

  for (std::size_t input = 0; input < 3; ++input) {
    CAPTURE(input);
    CHECK(firstDifference(join->heard(input), signalLate(37)) == -1);
  }
  CHECK(describe(join->marksHeard()) == "138:1 139:2 1537:3");
  CHECK(firstDifference(join->levels(),
                        held({{37, kFirstLevel}, {138, 0.5f}, {737, 0.75f}})) == -1);
}

TEST_CASE("a recompile that moves a delayed input onto another source starts its "
          "delay empty") {
  constexpr std::uint64_t kSwap = 1009;
  constexpr std::uint64_t kShift = 5003; // the other source's signal, this far on
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    const auto other = place<Source>(g, 1, kShift);
    const auto late = place<Delaying>(g, 37);
    const auto join = place<Probe>(g, 2);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->audio(), join.id, join->audio(1));

    auto engine = std::make_unique<Engine>(g, kRate, kMaxBlock);
    render(*engine, kSwap, block);
    g.disconnect(join.id, join->audio(1));
    g.connect(other.id, other->audio(), join.id, join->audio(1));
    recompile(engine, g);
    render(*engine, kFrames - kSwap, block);

    // The delay is as long as before, but what was in flight came from a
    // source the input no longer hears: it starts empty, as a wire does.
    std::vector<float> moved = signalLate(37);
    for (std::uint64_t t = kSwap; t < kFrames; ++t)
      moved[t] = t < kSwap + 37 ? 0.0f : signalAt(t - 37 + kShift, 0);
    CHECK(firstDifference(join->heard(0), signalLate(37)) == -1);
    CHECK(firstDifference(join->heard(1), moved) == -1);
  }
}

TEST_CASE("a delay that holds more in flight than its room loses nothing and keeps "
          "order") {
  for (const std::uint32_t block : kBlockSizes) {
    CAPTURE(block);
    Graph g;
    const auto source = place<Source>(g);
    // Marks wait 401 frames: one a frame, then three a frame once the first
    // are coming out, so the ring grows while it goes round.
    const auto late = place<Delaying>(g, 401);
    const auto join = place<Probe>(g, 1);
    g.connect(source.id, source->audio(), late.id, late->in());
    g.connect(late.id, late->out(), join.id, join->audio(0));
    g.connect(source.id, source->marks(), join.id, join->marks());
    // A level that steps on every frame waits 1201 frames, more changes than
    // the room a value delay is given.
    const auto longer = place<Delaying>(g, 1201);
    const auto joinLonger = place<Probe>(g, 1);
    g.connect(source.id, source->audio(), longer.id, longer->in());
    g.connect(longer.id, longer->out(), joinLonger.id, joinLonger->audio(0));
    g.connect(source.id, source->level(), joinLonger.id, joinLonger->level());

    std::string expected;
    std::int32_t id = 0;
    for (std::uint64_t frame = 0; frame < 900; ++frame)
      for (int i = 0; i < (frame < 400 ? 1 : 3); ++i, ++id) {
        source->mark(frame, id);
        expected += (expected.empty() ? "" : " ") + std::to_string(frame + 401) + ":" +
                    std::to_string(id);
      }
    for (std::uint64_t frame = 1; frame < 1500; ++frame)
      source->change(frame, static_cast<float>(frame));

    Engine engine(g, kRate, kMaxBlock);
    render(engine, kFrames, block);

    CHECK(describe(join->marksHeard()) == expected);
    std::vector<float> levels(kFrames, 0.0f);
    for (std::uint64_t t = 1201; t < kFrames; ++t)
      levels[t] = t == 1201 ? kFirstLevel : static_cast<float>(std::min<std::uint64_t>(
                                                t - 1201, 1499));
    CHECK(firstDifference(joinLonger->levels(), levels) == -1);
  }
}
