#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"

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

// Writes signalAt() on every channel of its audio output.
class Source : public Node {
public:
  explicit Source(Graph& graph, std::uint32_t channels = 1) : Node(graph) {
    audio_ = addOutput(PortType::audio(channels), "audio");
    channels_ = channels;
  }
  PortId audio() const { return audio_; }

  void process(ProcessContext& ctx) override {
    const AudioView out = ctx.audioOut(audio_);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
        out.channels[c][f] = signalAt(ctx.blockStartFrame() + f, c);
  }

private:
  PortId audio_ = kNoPort;
  std::uint32_t channels_ = 1;
};

// Puts its audio input out `latency` frames later and reports that latency. It
// keeps all it has heard, by stream frame, so a latency changed while it runs
// takes effect at its next block (a test node may allocate).
class Delaying : public Node {
public:
  Delaying(Graph& graph, std::uint32_t latency, std::uint32_t channels = 1)
      : Node(graph), latency_(latency), history_(channels) {
    in_ = addInput(PortType::audio(channels), "in");
    out_ = addOutput(PortType::audio(channels), "out");
  }
  PortId in() const { return in_; }
  PortId out() const { return out_; }
  std::uint32_t latencySamples() const override { return latency_; }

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
  std::vector<std::vector<float>> history_; // [channel][stream frame]
};

// Records what reaches each of its audio inputs, by stream frame.
class Probe : public Node {
public:
  Probe(Graph& graph, std::size_t audioInputs, std::uint32_t channels = 1)
      : Node(graph), heard_(audioInputs, std::vector<std::vector<float>>(channels)) {
    for (std::size_t i = 0; i < audioInputs; ++i)
      audio_.push_back(addInput(PortType::audio(channels), "in" + std::to_string(i)));
  }
  PortId audio(std::size_t input) const { return audio_[input]; }
  const std::vector<float>& heard(std::size_t input, std::uint32_t channel = 0) const {
    return heard_[input][channel];
  }

  void process(ProcessContext& ctx) override {
    for (std::size_t i = 0; i < audio_.size(); ++i) {
      const ConstAudioView in = ctx.audioIn(audio_[i]);
      for (std::uint32_t c = 0; c < in.numChannels; ++c)
        heard_[i][c].insert(heard_[i][c].end(), in.channels[c],
                            in.channels[c] + in.numFrames);
    }
  }

private:
  std::vector<PortId> audio_;
  std::vector<std::vector<std::vector<float>>> heard_; // [input][channel][frame]
};

void render(Engine& engine, std::uint64_t frames, std::uint32_t block) {
  for (std::uint64_t done = 0; done < frames;) {
    const auto n = static_cast<std::uint32_t>(std::min<std::uint64_t>(block, frames - done));
    engine.process(n);
    done += n;
  }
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
