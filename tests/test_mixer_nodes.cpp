#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <typeinfo>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/PrimitivePersistence.h"

// The mixer's small nodes (MixerNodes.h), the gain's smoothing and the value
// source a strip reads: their samples, their block-size invariance and their
// codecs, behind mixerCodecs().

using namespace modular;
using namespace modular::nodes;

namespace {

constexpr double kRate = 48000.0;
// The smoothing time at 48 kHz: 5 ms.
constexpr std::uint32_t kRamp = 240;

// A signal no two frames or channels share, with no maths library.
float wave(std::uint64_t frame, std::uint32_t channel) {
  return static_cast<float>(static_cast<int>((frame * 37 + channel * 11) % 101) - 50) /
         50.0f;
}

class SignalSource : public Node {
public:
  SignalSource(Graph& graph, std::uint32_t channels) : Node(graph), channels_(channels) {
    out = addOutput(PortType::audio(channels), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto audio = ctx.audioOut(out);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
        audio.channels[c][i] = wave(ctx.blockStartFrame() + i, c);
  }
  PortId out;

private:
  std::uint32_t channels_;
};

// Records the value on its input once per block.
class ValueProbe : public Node {
public:
  explicit ValueProbe(Graph& graph) : Node(graph) {
    in = addInput(PortType::value(subtype::Float), "in");
  }
  void process(ProcessContext& ctx) override {
    seen.push_back(ctx.valueIn(in).valueAt<float>(0));
  }
  PortId in;
  std::vector<float> seen;
};

// A value's changes, each from its own stream frame on, in frame order.
using Changes = std::vector<std::pair<std::uint64_t, float>>;

// How a render's changes reach the value wire: set on a value source between
// two blocks cut at the change's frame, or written as steps by a StepSource,
// wherever the frame falls in a block.
enum class Arrive { BetweenBlocks, AsSteps };

// A float value source that starts at `start` and steps to each change's
// value on its own stream frame. Every block it writes the value the block
// starts with, then the steps inside the block.
class StepSource : public Node {
public:
  StepSource(Graph& graph, float start, Changes changes)
      : Node(graph), start_(start), changes_(std::move(changes)) {
    out = addOutput(PortType::value(subtype::Float), "out");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t begin = ctx.blockStartFrame();
    const std::uint64_t end = begin + ctx.numFrames();
    ValueSlot& slot = ctx.valueOut(out);
    float held = start_;
    for (const auto& [frame, value] : changes_)
      if (frame <= begin) held = value;
    slot.set(held);
    for (const auto& [frame, value] : changes_)
      if (frame > begin && frame < end)
        slot.step(static_cast<std::uint32_t>(frame - begin), value);
  }
  PortId out;

private:
  float start_;
  Changes changes_;
};

// Records the value on its input at every frame.
class ValueTrace : public Node {
public:
  explicit ValueTrace(Graph& graph) : Node(graph) {
    in = addInput(PortType::value(subtype::Float), "in");
  }
  void process(ProcessContext& ctx) override {
    const ValueView value = ctx.valueIn(in);
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
      seen.push_back(value.valueAt<float>(i));
  }
  PortId in;
  std::vector<float> seen;
};

template <class T> T& nodeAt(Graph& graph, NodeId id) {
  return static_cast<T&>(graph.node(id));
}

// Runs `engine` in blocks of at most `block` frames to stream frame `end`, so a
// change made between calls lands on exactly that frame at every block size.
void runTo(Engine& engine, std::uint32_t block, std::uint64_t end) {
  while (engine.streamTime() < end)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, end - engine.streamTime())));
}

// A source through `channels`-wide processing into a capture, driven by value
// sources. Built per render.
struct Chain {
  Graph graph;
  NodeId source = kNoNode, capture = kNoNode;
  CaptureSinkNode& sink() { return nodeAt<CaptureSinkNode>(graph, capture); }
};

// A value wire into `node`'s `input` that starts at `start` and takes each
// change on its frame, and the way to run the render that makes it so.
struct Driven {
  Graph& graph;
  NodeId value = kNoNode; // a ConstFloatNode when changes arrive between blocks
  Changes changes;

  Driven(Graph& graph, NodeId node, PortId input, float start, Changes changes,
         Arrive arrive)
      : graph(graph) {
    if (arrive == Arrive::AsSteps) {
      const auto steps = graph.addNode<StepSource>(start, std::move(changes));
      graph.connect(steps, nodeAt<StepSource>(graph, steps).out, node, input);
      return;
    }
    this->changes = std::move(changes);
    value = graph.addNode<ConstFloatNode>(start);
    graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), node, input);
  }

  void run(Engine& engine, std::uint32_t block, std::uint64_t end) {
    for (const auto& [frame, to] : changes) {
      runTo(engine, block, frame);
      nodeAt<ConstFloatNode>(graph, value).setConstant(to);
    }
    runTo(engine, block, end);
  }
};

// The source through a gain whose `gain` input starts at `start` and takes
// each change on its frame.
std::vector<float> renderGain(std::uint32_t block, float start, const Changes& changes,
                              std::uint64_t end, std::uint32_t channels = 1,
                              Arrive arrive = Arrive::BetweenBlocks) {
  Chain chain;
  auto& graph = chain.graph;
  chain.source = graph.addNode<SignalSource>(channels);
  const auto gain = graph.addNode<GainNode>(channels);
  chain.capture = graph.addNode<CaptureSinkNode>(channels);
  graph.connect(chain.source, nodeAt<SignalSource>(graph, chain.source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), chain.capture,
                chain.sink().in());
  Driven driven(graph, gain, nodeAt<GainNode>(graph, gain).gain(), start, changes,
                arrive);
  Engine engine(graph, kRate, block);
  driven.run(engine, block, end);
  return chain.sink().samples();
}

// The stereo source through a pan node, its `pan` input driven as renderGain's.
std::vector<float> renderPan(std::uint32_t block, float start, const Changes& changes,
                             std::uint64_t end, Arrive arrive = Arrive::BetweenBlocks) {
  Chain chain;
  auto& graph = chain.graph;
  chain.source = graph.addNode<SignalSource>(2);
  const auto pan = graph.addNode<PanNode>();
  chain.capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(chain.source, nodeAt<SignalSource>(graph, chain.source).out, pan,
                nodeAt<PanNode>(graph, pan).in());
  graph.connect(pan, nodeAt<PanNode>(graph, pan).out(), chain.capture, chain.sink().in());
  Driven driven(graph, pan, nodeAt<PanNode>(graph, pan).pan(), start, changes, arrive);
  Engine engine(graph, kRate, block);
  driven.run(engine, block, end);
  return chain.sink().samples();
}

constexpr std::array<std::uint32_t, 4> kBlocks{1, 7, 64, 509};

} // namespace

// --- the value source ------------------------------------------------------

TEST_CASE("a value source set between blocks is read by the next block") {
  Graph graph;
  const auto value = graph.addNode<ConstFloatNode>(0.25f);
  const auto probe = graph.addNode<ValueProbe>();
  graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), probe,
                nodeAt<ValueProbe>(graph, probe).in);
  Engine engine(graph, kRate, 64);
  engine.process(64);
  engine.process(13);
  nodeAt<ConstFloatNode>(graph, value).setConstant(-3.5f);
  engine.process(64);
  engine.process(1);
  CHECK(nodeAt<ValueProbe>(graph, probe).seen ==
        std::vector<float>{0.25f, 0.25f, -3.5f, -3.5f});
  CHECK_THROWS_AS(nodeAt<ConstFloatNode>(graph, value).setConstant(
                      std::numeric_limits<float>::quiet_NaN()),
                  std::invalid_argument);
  CHECK(nodeAt<ConstFloatNode>(graph, value).constant() == -3.5f);
}

// --- the gain's smoothing --------------------------------------------------

TEST_CASE("a constant gain renders exactly in times gain from the first frame") {
  for (const auto block : kBlocks) {
    CAPTURE(block);
    const auto out = renderGain(block, 0.15f, {}, 1031, 2);
    REQUIRE(out.size() == 2 * 1031);
    for (std::uint64_t i = 0; i < 1031; ++i)
      for (std::uint32_t c = 0; c < 2; ++c) {
        CAPTURE(i);
        CHECK(out[i * 2 + c] == wave(i, c) * 0.15f);
      }
  }
}

TEST_CASE("a gain change ramps linearly over 5 ms from the frame it lands on") {
  const auto out = renderGain(64, 1.0f, {{97, 0.0f}}, 97 + kRamp + 50);
  const auto gainAt = [&](std::uint64_t i) {
    return out[i] / wave(i, 0);
  };
  for (std::uint64_t i = 0; i < 97; ++i) CHECK(out[i] == wave(i, 0));
  // The first ramped frame has moved one step; the last lands on the target.
  CHECK(gainAt(97) == doctest::Approx(1.0 - 1.0 / kRamp).epsilon(1e-5));
  CHECK(gainAt(97 + kRamp / 2 - 1) == doctest::Approx(0.5).epsilon(1e-5));
  for (std::uint64_t i = 97; i + 1 < 97 + kRamp; ++i)
    if (wave(i, 0) != 0 && wave(i + 1, 0) != 0) CHECK(gainAt(i + 1) < gainAt(i));
  for (std::uint64_t i = 97 + kRamp - 1; i < out.size(); ++i) CHECK(out[i] == 0.0f);
}

TEST_CASE("the gain's ramp is defined in time, not in frames") {
  // At 96 kHz the same 5 ms is 480 frames.
  Graph graph;
  const auto source = graph.addNode<SignalSource>(1);
  const auto gain = graph.addNode<GainNode>(1);
  const auto value = graph.addNode<ConstFloatNode>(0.0f);
  const auto capture = graph.addNode<CaptureSinkNode>(1);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), gain,
                nodeAt<GainNode>(graph, gain).gain());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  Engine engine(graph, 96000.0, 128);
  engine.process(128);
  nodeAt<ConstFloatNode>(graph, value).setConstant(1.0f);
  runTo(engine, 128, 128 + 480 + 10);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  CHECK(out[128 + 478] != wave(128 + 478, 0));
  for (std::uint64_t i = 128 + 479; i < out.size(); ++i) CHECK(out[i] == wave(i, 0));
}

TEST_CASE("a gain changed again mid-ramp ramps from where it is to the new value") {
  const auto out = renderGain(1, 0.0f, {{101, 1.0f}, {101 + 60, 0.5f}}, 101 + 60 + kRamp);
  const auto gainAt = [&](std::uint64_t i) {
    return out[i] / wave(i, 0);
  };
  // A quarter of the way up, then down from there over a full ramp.
  CHECK(gainAt(101 + 59) == doctest::Approx(0.25).epsilon(1e-5));
  CHECK(gainAt(101 + 60) == doctest::Approx(0.25 + 0.25 / kRamp).epsilon(1e-5));
  CHECK(out[101 + 60 + kRamp - 1] == wave(101 + 60 + kRamp - 1, 0) * 0.5f);
}

TEST_CASE("the gain's smoothing is identical at four block sizes") {
  const Changes changes{
      {97, 0.0f}, {211, 1.5f}, {1009, 0.25f}, {1013, 0.75f}, {2003, 0.75f}};
  const auto reference = renderGain(kBlocks[0], 1.0f, changes, 2503, 2);
  REQUIRE(reference.size() == 2 * 2503);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(renderGain(block, 1.0f, changes, 2503, 2) == reference);
  }
}

TEST_CASE("a gain step inside a block starts its ramp on the step's frame") {
  // Frame 97 lies inside the second block of 64.
  const auto out =
      renderGain(64, 1.0f, {{97, 0.0f}}, 97 + kRamp + 50, 1, Arrive::AsSteps);
  for (std::uint64_t i = 0; i < 97; ++i) CHECK(out[i] == wave(i, 0));
  CHECK(out[97] / wave(97, 0) == doctest::Approx(1.0 - 1.0 / kRamp).epsilon(1e-5));
  for (std::uint64_t i = 97 + kRamp - 1; i < out.size(); ++i) CHECK(out[i] == 0.0f);
  // Bit for bit what the same change gives between two blocks cut at its frame.
  CHECK(out == renderGain(64, 1.0f, {{97, 0.0f}}, 97 + kRamp + 50));
}

TEST_CASE("the gain follows steps identically at five block sizes") {
  const Changes changes{
      {97, 0.0f}, {211, 1.5f}, {1009, 0.25f}, {1013, 0.75f}, {2003, 0.75f}};
  const auto reference = renderGain(1, 1.0f, changes, 2503, 2);
  REQUIRE(reference.size() == 2 * 2503);
  for (const std::uint32_t block : {1u, 7u, 64u, 509u, 4096u}) {
    CAPTURE(block);
    CHECK(renderGain(block, 1.0f, changes, 2503, 2, Arrive::AsSteps) == reference);
  }
}

TEST_CASE("a fresh Engine starts a gain at its value with no ramp") {
  Graph graph;
  const auto source = graph.addNode<SignalSource>(1);
  const auto gain = graph.addNode<GainNode>(1);
  const auto value = graph.addNode<ConstFloatNode>(1.0f);
  const auto capture = graph.addNode<CaptureSinkNode>(1);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), gain,
                nodeAt<GainNode>(graph, gain).gain());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  {
    Engine engine(graph, kRate, 64);
    engine.process(64);
  }
  nodeAt<ConstFloatNode>(graph, value).setConstant(0.5f);
  Engine engine(graph, kRate, 64);
  engine.process(64);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  REQUIRE(out.size() == 128);
  for (std::uint64_t i = 0; i < 64; ++i) CHECK(out[64 + i] == wave(i, 0) * 0.5f);
}

TEST_CASE("a gain jumps to and from a value that is not finite, with no ramp") {
  // A value wire may carry anything; the value source refuses it, others may not.
  class RawValue : public Node {
  public:
    explicit RawValue(Graph& graph) : Node(graph) {
      out = addOutput(PortType::value(subtype::Float), "value");
    }
    void process(ProcessContext& ctx) override { ctx.valueOut(out).set(value); }
    PortId out;
    float value = 1.0f;
  };
  Graph graph;
  const auto source = graph.addNode<SignalSource>(1);
  const auto gain = graph.addNode<GainNode>(1);
  const auto value = graph.addNode<RawValue>();
  const auto capture = graph.addNode<CaptureSinkNode>(1);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(value, nodeAt<RawValue>(graph, value).out, gain,
                nodeAt<GainNode>(graph, gain).gain());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  Engine engine(graph, kRate, 64);
  engine.process(50);
  nodeAt<RawValue>(graph, value).value = std::numeric_limits<float>::infinity();
  engine.process(50);
  nodeAt<RawValue>(graph, value).value = 0.5f;
  engine.process(50);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  REQUIRE(out.size() == 150);
  for (std::uint64_t i = 50; i < 100; ++i)
    CHECK(out[i] == wave(i, 0) * std::numeric_limits<float>::infinity());
  for (std::uint64_t i = 100; i < 150; ++i) CHECK(out[i] == wave(i, 0) * 0.5f);
}

// --- the pan node ----------------------------------------------------------

TEST_CASE("the pan node is a stereo balance from full left to full right") {
  struct Case {
    float pan, left, right;
  };
  for (const auto& [pan, left, right] : std::vector<Case>{
           {0.0f, 1.0f, 1.0f}, {-1.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 1.0f},
           {-0.5f, 1.0f, 0.5f}, {0.25f, 0.75f, 1.0f},
           // Out of range is held at the ends.
           {-7.0f, 1.0f, 0.0f}, {2.0f, 0.0f, 1.0f}}) {
    CAPTURE(pan);
    const auto out = renderPan(13, pan, {}, 331);
    REQUIRE(out.size() == 2 * 331);
    for (std::uint64_t i = 0; i < 331; ++i) {
      CAPTURE(i);
      CHECK(out[i * 2] == wave(i, 0) * left);
      CHECK(out[i * 2 + 1] == wave(i, 1) * right);
    }
  }
}

TEST_CASE("a centred pan node passes its input through bit for bit") {
  const auto out = renderPan(64, 0.0f, {}, 257);
  for (std::uint64_t i = 0; i < 257; ++i) {
    CHECK(out[i * 2] == wave(i, 0));
    CHECK(out[i * 2 + 1] == wave(i, 1));
  }
}

TEST_CASE("a pan change is smoothed like the gain, from the frame it lands on") {
  const auto out = renderPan(64, 0.0f, {{97, 1.0f}}, 97 + kRamp + 20);
  for (std::uint64_t i = 0; i < 97 + kRamp + 20; ++i) {
    CAPTURE(i);
    CHECK(out[i * 2 + 1] == wave(i, 1));
  }
  for (std::uint64_t i = 0; i < 97; ++i) CHECK(out[i * 2] == wave(i, 0));
  CHECK(out[97 * 2] / wave(97, 0) == doctest::Approx(1.0 - 1.0 / kRamp).epsilon(1e-5));
  for (std::uint64_t i = 97 + kRamp - 1; i < 97 + kRamp + 20; ++i)
    CHECK(out[i * 2] == 0.0f);
}

TEST_CASE("the pan node's smoothing is identical at four block sizes") {
  const Changes changes{{97, -1.0f}, {211, 0.5f}, {1009, 1.0f}, {1013, -0.25f}};
  const auto reference = renderPan(kBlocks[0], 0.0f, changes, 2003);
  REQUIRE(reference.size() == 2 * 2003);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(renderPan(block, 0.0f, changes, 2003) == reference);
  }
}

TEST_CASE("a pan step inside a block starts its ramp on the step's frame") {
  const auto out = renderPan(64, 0.0f, {{97, 1.0f}}, 97 + kRamp + 20, Arrive::AsSteps);
  for (std::uint64_t i = 0; i < 97; ++i) CHECK(out[i * 2] == wave(i, 0));
  CHECK(out[97 * 2] / wave(97, 0) == doctest::Approx(1.0 - 1.0 / kRamp).epsilon(1e-5));
  for (std::uint64_t i = 97 + kRamp - 1; i < 97 + kRamp + 20; ++i)
    CHECK(out[i * 2] == 0.0f);
  // Bit for bit what the same change gives between two blocks cut at its frame.
  CHECK(out == renderPan(64, 0.0f, {{97, 1.0f}}, 97 + kRamp + 20));
}

TEST_CASE("the pan node follows steps identically at five block sizes") {
  // The last two lie past the ends, where the node holds them.
  const Changes changes{{97, -1.0f}, {211, 0.5f},  {1009, 1.0f},
                        {1013, -0.25f}, {1499, 3.0f}, {1777, -7.0f}};
  const auto reference = renderPan(1, 0.0f, changes, 2003);
  REQUIRE(reference.size() == 2 * 2003);
  for (const std::uint32_t block : {1u, 7u, 64u, 509u, 4096u}) {
    CAPTURE(block);
    CHECK(renderPan(block, 0.0f, changes, 2003, Arrive::AsSteps) == reference);
  }
}

TEST_CASE("a pan value that is not a number centres the pan node") {
  // A value wire may carry anything; the node is not the setter.
  class NanSource : public Node {
  public:
    explicit NanSource(Graph& graph) : Node(graph) {
      out = addOutput(PortType::value(subtype::Float), "value");
    }
    void process(ProcessContext& ctx) override {
      ctx.valueOut(out).set(std::numeric_limits<float>::quiet_NaN());
    }
    PortId out;
  };
  Graph graph;
  const auto source = graph.addNode<SignalSource>(2);
  const auto pan = graph.addNode<PanNode>();
  const auto value = graph.addNode<NanSource>();
  const auto capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, pan,
                nodeAt<PanNode>(graph, pan).in());
  graph.connect(value, nodeAt<NanSource>(graph, value).out, pan,
                nodeAt<PanNode>(graph, pan).pan());
  graph.connect(pan, nodeAt<PanNode>(graph, pan).out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  Engine engine(graph, kRate, 31);
  engine.process(31);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  for (std::uint64_t i = 0; i < 31; ++i) {
    CHECK(out[i * 2] == wave(i, 0));
    CHECK(out[i * 2 + 1] == wave(i, 1));
  }
}

// --- the gate's pieces -----------------------------------------------------

namespace {

// Value sources into `inputs`, a probe on `output`; returns the probe's value
// after one block.
template <class Wire>
float valueAfterBlock(Graph& graph, NodeId node, PortId output, Wire wireInputs) {
  const auto probe = graph.addNode<ValueProbe>();
  wireInputs();
  graph.connect(node, output, probe, nodeAt<ValueProbe>(graph, probe).in);
  Engine engine(graph, kRate, 17);
  engine.process(17);
  const auto& seen = nodeAt<ValueProbe>(graph, probe).seen;
  REQUIRE(seen.size() == 1);
  return seen[0];
}

float anySet(const std::vector<float>& flags) {
  Graph graph;
  const auto any = graph.addNode<AnySetNode>(static_cast<std::uint32_t>(flags.size()));
  auto& node = nodeAt<AnySetNode>(graph, any);
  REQUIRE(node.inputCount() == flags.size());
  return valueAfterBlock(graph, any, node.out(), [&] {
    for (std::uint32_t i = 0; i < flags.size(); ++i) {
      const auto value = graph.addNode<ConstFloatNode>(flags[i]);
      graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), any,
                    node.in(i));
    }
  });
}

} // namespace

TEST_CASE("the any-set node says whether any of its inputs is set, at several arities") {
  CHECK(anySet({}) == 0.0f);
  CHECK(anySet({0.0f}) == 0.0f);
  CHECK(anySet({1.0f}) == 1.0f);
  CHECK(anySet({0.0f, 0.0f}) == 0.0f);
  CHECK(anySet({0.0f, 1.0f}) == 1.0f);
  CHECK(anySet({1.0f, 0.0f}) == 1.0f);
  CHECK(anySet({1.0f, 1.0f}) == 1.0f);
  CHECK(anySet({0.0f, 0.0f, 0.0f, 0.0f, 0.0f}) == 0.0f);
  CHECK(anySet({0.0f, 0.0f, 0.0f, 0.0f, 1.0f}) == 1.0f);
  CHECK(anySet({0.0f, 0.0f, 1.0f, 0.0f, 0.0f}) == 1.0f);
  // Set means at least one half; anything below is not.
  CHECK(anySet({0.5f}) == 1.0f);
  CHECK(anySet({7.0f}) == 1.0f);
  CHECK(anySet({0.49f, -1.0f}) == 0.0f);
}

namespace {

constexpr std::array<std::uint32_t, 5> kStepBlocks{1, 7, 64, 509, 4096};

// `node`'s `output` at every frame of a render of `end` frames. Each of
// `inputs` starts unset and takes its changes as steps.
std::vector<float> traceFlags(Graph& graph, NodeId node, PortId output,
                              const std::vector<std::pair<PortId, Changes>>& inputs,
                              std::uint32_t block, std::uint64_t end) {
  for (const auto& [port, changes] : inputs) {
    const auto steps = graph.addNode<StepSource>(0.0f, changes);
    graph.connect(steps, nodeAt<StepSource>(graph, steps).out, node, port);
  }
  const auto trace = graph.addNode<ValueTrace>();
  graph.connect(node, output, trace, nodeAt<ValueTrace>(graph, trace).in);
  Engine engine(graph, kRate, block);
  runTo(engine, block, end);
  return nodeAt<ValueTrace>(graph, trace).seen;
}

} // namespace

TEST_CASE("the any-set node's output steps on the frames its inputs step") {
  // The first input is set over [97, 211) and [1201, 1301), the second over
  // [151, 1009), and the third is unwired.
  const auto expected = [](std::uint64_t frame) {
    return (frame >= 97 && frame < 1009) || (frame >= 1201 && frame < 1301) ? 1.0f : 0.0f;
  };
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto any = graph.addNode<AnySetNode>(3);
    auto& node = nodeAt<AnySetNode>(graph, any);
    const auto trace = traceFlags(
        graph, any, node.out(),
        {{node.in(0), {{97, 1.0f}, {211, 0.0f}, {1201, 0.75f}, {1301, 0.25f}}},
         {node.in(1), {{151, 1.0f}, {1009, 0.0f}}}},
        block, 1500);
    REQUIRE(trace.size() == 1500);
    for (std::uint64_t i = 0; i < 1500; ++i)
      if (trace[i] != expected(i)) FAIL_CHECK("frame " << i << " read " << trace[i]);
  }
}

TEST_CASE("the any-set node grows by one input and loses any one of them") {
  Graph graph;
  const auto any = graph.addNode<AnySetNode>(3);
  auto& node = nodeAt<AnySetNode>(graph, any);
  const auto first = node.in(0), middle = node.in(1), last = node.in(2);
  const auto added = node.appendInput();
  CHECK(node.inputCount() == 4);
  CHECK(node.in(3) == added);
  CHECK(graph.node(any).inputs().size() == 4);
  for (const auto& spec : graph.node(any).inputs()) CHECK(spec.name == "in");
  graph.removePort(any, middle);
  CHECK(node.inputCount() == 3);
  CHECK(node.in(0) == first);
  CHECK(node.in(1) == last);
  CHECK(node.in(2) == added);
  // A wired input is refused, as every port removal is.
  const auto value = graph.addNode<ConstFloatNode>(1.0f);
  graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), any, added);
  CHECK_THROWS_AS(graph.removePort(any, added), std::invalid_argument);
  CHECK(valueAfterBlock(graph, any, node.out(), [] {}) == 1.0f);
}

TEST_CASE("the gate sounds when not muted and nothing or this is soloed") {
  for (const float mute : {0.0f, 1.0f})
    for (const float solo : {0.0f, 1.0f})
      for (const float anySolo : {0.0f, 1.0f}) {
        CAPTURE(mute);
        CAPTURE(solo);
        CAPTURE(anySolo);
        Graph graph;
        const auto gate = graph.addNode<MuteSoloGateNode>();
        auto& node = nodeAt<MuteSoloGateNode>(graph, gate);
        const auto sounds = valueAfterBlock(graph, gate, node.sounds(), [&] {
          for (const auto& [v, port] : {std::pair{mute, node.mute()},
                                        std::pair{solo, node.solo()},
                                        std::pair{anySolo, node.anySolo()}}) {
            const auto value = graph.addNode<ConstFloatNode>(v);
            graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), gate,
                          port);
          }
        });
        const bool expected = mute == 0.0f && (anySolo == 0.0f || solo != 0.0f);
        CHECK(sounds == (expected ? 1.0f : 0.0f));
      }
}

TEST_CASE("the gate's output steps on the frames its inputs step") {
  // Muted over [97, 211), something soloed over [307, 1009), and this strip
  // soloed over [401, 499).
  const auto expected = [](std::uint64_t frame) {
    const bool silent =
        (frame >= 97 && frame < 211) || (frame >= 307 && frame < 401) ||
        (frame >= 499 && frame < 1009);
    return silent ? 0.0f : 1.0f;
  };
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto gate = graph.addNode<MuteSoloGateNode>();
    auto& node = nodeAt<MuteSoloGateNode>(graph, gate);
    const auto trace = traceFlags(graph, gate, node.sounds(),
                                  {{node.mute(), {{97, 1.0f}, {211, 0.0f}}},
                                   {node.anySolo(), {{307, 1.0f}, {1009, 0.0f}}},
                                   {node.solo(), {{401, 1.0f}, {499, 0.0f}}}},
                                  block, 1200);
    REQUIRE(trace.size() == 1200);
    for (std::uint64_t i = 0; i < 1200; ++i)
      if (trace[i] != expected(i)) FAIL_CHECK("frame " << i << " read " << trace[i]);
  }
}

TEST_CASE("an unwired gate sounds, and its value feeds a gain") {
  Graph graph;
  const auto source = graph.addNode<SignalSource>(2);
  const auto gate = graph.addNode<MuteSoloGateNode>();
  const auto gain = graph.addNode<GainNode>(2);
  const auto capture = graph.addNode<CaptureSinkNode>(2);
  const auto mute = graph.addNode<ConstFloatNode>(0.0f);
  graph.connect(mute, nodeAt<ConstFloatNode>(graph, mute).value(), gate,
                nodeAt<MuteSoloGateNode>(graph, gate).mute());
  graph.connect(gate, nodeAt<MuteSoloGateNode>(graph, gate).sounds(), gain,
                nodeAt<GainNode>(graph, gain).gain());
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  Engine engine(graph, kRate, 64);
  engine.process(64);
  nodeAt<ConstFloatNode>(graph, mute).setConstant(1.0f);
  runTo(engine, 64, 64 + kRamp + 64);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  for (std::uint64_t i = 0; i < 64; ++i) CHECK(out[i * 2] == wave(i, 0));
  // Muting ramps down rather than cutting.
  CHECK(out[64 * 2] != 0.0f);
  for (std::uint64_t i = 64 + kRamp - 1; i < 64 + kRamp + 64; ++i)
    CHECK(out[i * 2] == 0.0f);
}

namespace {

// The stereo source through a gain whose `gain` is a gate's `sounds`, the
// gate's `mute` driven as renderGain's value is.
std::vector<float> renderMute(std::uint32_t block, const Changes& changes,
                              std::uint64_t end, Arrive arrive) {
  Chain chain;
  auto& graph = chain.graph;
  chain.source = graph.addNode<SignalSource>(2);
  const auto gate = graph.addNode<MuteSoloGateNode>();
  const auto gain = graph.addNode<GainNode>(2);
  chain.capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(gate, nodeAt<MuteSoloGateNode>(graph, gate).sounds(), gain,
                nodeAt<GainNode>(graph, gain).gain());
  graph.connect(chain.source, nodeAt<SignalSource>(graph, chain.source).out, gain,
                nodeAt<GainNode>(graph, gain).in());
  graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), chain.capture,
                chain.sink().in());
  Driven driven(graph, gate, nodeAt<MuteSoloGateNode>(graph, gate).mute(), 0.0f, changes,
                arrive);
  Engine engine(graph, kRate, block);
  driven.run(engine, block, end);
  return chain.sink().samples();
}

} // namespace

TEST_CASE("a mute step inside a block fades from its own frame at every block size") {
  const Changes changes{{97, 1.0f}, {211, 0.0f}, {1009, 1.0f}, {1013, 0.0f}};
  const auto reference = renderMute(1, changes, 1500, Arrive::BetweenBlocks);
  REQUIRE(reference.size() == 2 * 1500);
  // The fade starts on the mute's frame and not before it.
  CHECK(reference[96 * 2] == wave(96, 0));
  CHECK(reference[97 * 2] != wave(97, 0));
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    CHECK(renderMute(block, changes, 1500, Arrive::AsSteps) == reference);
  }
}

// --- the level meter -------------------------------------------------------

TEST_CASE("the level meter passes audio through and keeps the peak since last read") {
  Graph graph;
  const auto source = graph.addNode<SignalSource>(2);
  const auto meter = graph.addNode<LevelMeterNode>(2);
  const auto capture = graph.addNode<CaptureSinkNode>(2);
  auto& node = nodeAt<LevelMeterNode>(graph, meter);
  CHECK(node.channels() == 2);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, meter, node.in());
  graph.connect(meter, node.out(), capture,
                nodeAt<CaptureSinkNode>(graph, capture).in());
  Engine engine(graph, kRate, 64);
  CHECK(node.takePeak() == 0.0f);
  // Frames 0..2: channel 0 is -1, -0.26, 0.48; channel 1 is -0.78, -0.04, 0.70.
  engine.process(1);
  CHECK(node.takePeak() == 1.0f);
  CHECK(node.takePeak() == 0.0f);
  engine.process(1);
  engine.process(1);
  // The largest magnitude over both channels and both blocks.
  CHECK(node.takePeak() == std::max(std::abs(wave(2, 0)), std::abs(wave(2, 1))));
  CHECK(std::abs(wave(2, 1)) > std::abs(wave(1, 0)));
  runTo(engine, 64, 500);
  const auto& out = nodeAt<CaptureSinkNode>(graph, capture).samples();
  REQUIRE(out.size() == 2 * 500);
  for (std::uint64_t i = 0; i < 500; ++i) {
    CHECK(out[i * 2] == wave(i, 0));
    CHECK(out[i * 2 + 1] == wave(i, 1));
  }
  CHECK(node.takePeak() == 1.0f);
}

TEST_CASE("the level meter refuses no channels and starts each Engine at zero") {
  Graph graph;
  CHECK_THROWS_AS(graph.addNode<LevelMeterNode>(0), std::invalid_argument);
  const auto source = graph.addNode<SignalSource>(1);
  const auto meter = graph.addNode<LevelMeterNode>(1);
  auto& node = nodeAt<LevelMeterNode>(graph, meter);
  graph.connect(source, nodeAt<SignalSource>(graph, source).out, meter, node.in());
  {
    Engine engine(graph, kRate, 8);
    engine.process(8);
  }
  Engine engine(graph, kRate, 8);
  CHECK(node.takePeak() == 0.0f);
}

// --- codecs ----------------------------------------------------------------

namespace {

using Contents = std::vector<std::pair<std::string, std::string>>;

std::vector<NodeCodec> mixerClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), mixerCodecs().begin(), mixerCodecs().end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, mixerClientCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, mixerClientCodecs());
}

std::string hex(const std::string& text) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string result;
  for (const unsigned char c : text) {
    result += kDigits[c >> 4];
    result += kDigits[c & 15];
  }
  return result;
}

// `text` with node `id`'s SETTINGS and decoded CONTENT replaced.
std::string withContent(std::string text, NodeId id, const std::string& settings,
                        const std::string& content) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto replace = [&](const std::string& field, const std::string& value) {
    const auto start = text.find(field + " \"", node) + field.size() + 2;
    text.replace(start, text.find('"', start) - start, value);
  };
  replace("SETTINGS", settings);
  replace("CONTENT", hex(content));
  return text;
}

// `text` with the saved port `port`'s numeric type fields replaced.
std::string withPortType(std::string text, PortId port, const std::string& from,
                         const std::string& to) {
  const auto field = "PORT " + std::to_string(port) + " " + from + " ";
  const auto at = text.find(field);
  REQUIRE(at != std::string::npos);
  text.replace(at, field.size(), "PORT " + std::to_string(port) + " " + to + " ");
  return text;
}

// A strip's worth of mixer nodes: a pan, an any-set whose middle input was
// removed, a gate and a meter, each wired so the reopened graph can run.
struct MixerGraph {
  Workspace workspace;
  NodeId pan = kNoNode, any = kNoNode, gate = kNoNode, meter = kNoNode;
  MixerGraph() {
    auto& graph = workspace.graph();
    pan = graph.addNode<PanNode>();
    any = graph.addNode<AnySetNode>(3);
    gate = graph.addNode<MuteSoloGateNode>();
    meter = graph.addNode<LevelMeterNode>(2);
    auto& anyNode = nodeAt<AnySetNode>(graph, any);
    graph.removePort(any, anyNode.in(1));
    anyNode.appendInput();
    graph.connect(any, anyNode.out(), gate,
                  nodeAt<MuteSoloGateNode>(graph, gate).anySolo());
    graph.connect(pan, nodeAt<PanNode>(graph, pan).out(), meter,
                  nodeAt<LevelMeterNode>(graph, meter).in());
  }
};

template <class Check>
void refusesAndKeeps(const std::string& changed, Check check) {
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  std::istringstream input(changed);
  CHECK_THROWS_AS(current = openGraph(input, mixerClientCodecs()), std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  CHECK(nodeAt<ConstFloatNode>(current.graph(), id).constant() == 0.625f);
  check();
}

} // namespace

TEST_CASE("the mixer nodes save their kinds and settings and reopen with their ports") {
  MixerGraph authored;
  const auto text = saved(authored.workspace);
  const auto expectNode = [&](NodeId id, const std::string& kind,
                              const std::string& settings) {
    CHECK(text.find("NODE " + std::to_string(id) + " \"" + kind + "\"\nSETTINGS \"" +
                    settings + "\"\nCONTENT \"\"\n") != std::string::npos);
  };
  expectNode(authored.pan, "modular.pan/1", "");
  expectNode(authored.any, "modular.any-set/1", "");
  expectNode(authored.gate, "modular.mute-solo-gate/1", "");
  expectNode(authored.meter, "modular.level-meter/1", "2");

  auto reopened = reopen(text);
  auto& graph = reopened.graph();
  const auto& before = authored.workspace.graph();
  for (const auto id : {authored.pan, authored.any, authored.gate, authored.meter}) {
    CAPTURE(id);
    CHECK(typeid(graph.node(id)) == typeid(before.node(id)));
    const auto sameIds = [](auto a, auto b) {
      REQUIRE(a.size() == b.size());
      for (std::size_t i = 0; i < a.size(); ++i) {
        CHECK(a[i].id == b[i].id);
        CHECK(a[i].name == b[i].name);
        CHECK(a[i].type == b[i].type);
      }
    };
    sameIds(graph.node(id).inputs(), before.node(id).inputs());
    sameIds(graph.node(id).outputs(), before.node(id).outputs());
  }
  auto& any = nodeAt<AnySetNode>(graph, authored.any);
  const auto& anyBefore = nodeAt<AnySetNode>(authored.workspace.graph(), authored.any);
  REQUIRE(any.inputCount() == 3);
  for (std::uint32_t i = 0; i < 3; ++i) CHECK(any.in(i) == anyBefore.in(i));
  CHECK(nodeAt<LevelMeterNode>(graph, authored.meter).channels() == 2);
  CHECK(saved(reopened) == text);
}

TEST_CASE("a reopened mixer strip plays as the authored one") {
  MixerGraph authored;
  auto reopened = reopen(saved(authored.workspace));
  const auto play = [](Workspace& workspace, const MixerGraph& ids) {
    auto& graph = workspace.graph();
    const auto source = graph.addNode<SignalSource>(2);
    const auto value = graph.addNode<ConstFloatNode>(-0.5f);
    const auto capture = graph.addNode<CaptureSinkNode>(2);
    graph.connect(source, nodeAt<SignalSource>(graph, source).out, ids.pan,
                  nodeAt<PanNode>(graph, ids.pan).in());
    graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), ids.pan,
                  nodeAt<PanNode>(graph, ids.pan).pan());
    graph.connect(ids.meter, nodeAt<LevelMeterNode>(graph, ids.meter).out(), capture,
                  nodeAt<CaptureSinkNode>(graph, capture).in());
    Engine engine(graph, kRate, 61);
    runTo(engine, 61, 300);
    return nodeAt<CaptureSinkNode>(graph, capture).samples();
  };
  const auto expected = play(authored.workspace, authored);
  CHECK(play(reopened, authored) == expected);
  CHECK(expected[1] == wave(0, 1) * 0.5f);
}

TEST_CASE("the gain codec is unchanged by smoothing") {
  Workspace workspace;
  const auto gain = workspace.graph().addNode<GainNode>(2);
  const auto text = saved(workspace);
  CHECK(text.find("NODE " + std::to_string(gain) +
                  " \"modular.gain/1\"\nSETTINGS \"2\"\nCONTENT \"\"\n") !=
        std::string::npos);
  CHECK(typeid(reopen(text).graph().node(gain)) == typeid(GainNode));
}

TEST_CASE("malformed saved mixer content fails open and keeps the current graph") {
  MixerGraph authored;
  const auto text = saved(authored.workspace);
  // Settings or content on the nodes that have none.
  for (const auto id : {authored.pan, authored.any, authored.gate}) {
    for (const auto& [settings, content] : Contents{
             {"x", ""}, {"0", ""}, {"", "x"}, {"", " "}}) {
      CAPTURE(id);
      CAPTURE(settings);
      CAPTURE(content);
      refusesAndKeeps(withContent(text, id, settings, content), [] {});
    }
  }
  // The meter's channel count: missing, malformed, zero, trailing, or content.
  for (const auto& [settings, content] : Contents{
           {"", ""}, {"x", ""}, {"0", ""}, {"-2", ""}, {"2x", ""}, {"2 2", ""},
           {" 2", ""}, {"1", ""}, {"3", ""}, {"4294967296", ""}, {"2", "x"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    refusesAndKeeps(withContent(text, authored.meter, settings, content), [] {});
  }
}

TEST_CASE("a saved mixer port of another type fails open and keeps the graph") {
  MixerGraph authored;
  const auto text = saved(authored.workspace);
  auto& graph = authored.workspace.graph();
  const auto& pan = nodeAt<PanNode>(graph, authored.pan);
  const auto& any = nodeAt<AnySetNode>(graph, authored.any);
  const auto& gate = nodeAt<MuteSoloGateNode>(graph, authored.gate);
  const auto& meter = nodeAt<LevelMeterNode>(graph, authored.meter);
  // Audio "0 0 2", value float "1 3 0", event midi "2 2 0".
  for (const auto& [port, from, to] : std::vector<std::tuple<PortId, std::string,
                                                            std::string>>{
           {pan.in(), "0 0 2", "0 0 1"}, {pan.pan(), "1 3 0", "1 4 0"},
           {pan.out(), "0 0 2", "2 2 0"}, {any.in(2), "1 3 0", "0 0 1"},
           {any.out(), "1 3 0", "1 4 0"}, {gate.mute(), "1 3 0", "2 1 0"},
           {gate.solo(), "1 3 0", "1 4 0"}, {gate.sounds(), "1 3 0", "0 0 1"},
           {meter.in(), "0 0 2", "0 0 1"}, {meter.out(), "0 0 2", "1 3 0"}}) {
    CAPTURE(port);
    refusesAndKeeps(withPortType(text, port, from, to), [] {});
  }
}

namespace {
class DerivedPanNode : public PanNode {
public:
  using PanNode::PanNode;
};
class DerivedMeterNode : public LevelMeterNode {
public:
  using LevelMeterNode::LevelMeterNode;
};
} // namespace

TEST_CASE("the mixer codecs save only an exact node with its own ports") {
  const auto codecs = mixerClientCodecs();
  std::ostringstream output;
  const auto refuses = [&](Workspace& workspace, const char* message) {
    CHECK_THROWS_WITH_AS(saveGraph(workspace, output, codecs), message,
                         std::invalid_argument);
  };
  Workspace derivedPan;
  derivedPan.graph().addNode<DerivedPanNode>();
  refuses(derivedPan, "save: unsupported node kind; graph was not saved");
  Workspace derivedMeter;
  derivedMeter.graph().addNode<DerivedMeterNode>(1);
  refuses(derivedMeter, "save: unsupported node kind; graph was not saved");

  Workspace pan;
  const auto panId = pan.graph().addNode<PanNode>();
  pan.graph().removePort(panId, nodeAt<PanNode>(pan.graph(), panId).pan());
  refuses(pan, "save: unsupported primitive port configuration");
  Workspace gate;
  const auto gateId = gate.graph().addNode<MuteSoloGateNode>();
  gate.graph().removePort(gateId, nodeAt<MuteSoloGateNode>(gate.graph(), gateId).solo());
  refuses(gate, "save: unsupported primitive port configuration");
  Workspace any;
  const auto anyId = any.graph().addNode<AnySetNode>(1);
  any.graph().removePort(anyId, nodeAt<AnySetNode>(any.graph(), anyId).out());
  refuses(any, "save: unsupported primitive port configuration");
  Workspace meter;
  const auto meterId = meter.graph().addNode<LevelMeterNode>(1);
  meter.graph().removePort(meterId, nodeAt<LevelMeterNode>(meter.graph(), meterId).out());
  refuses(meter, "save: unsupported primitive port configuration");
  CHECK(output.str().empty());
}

TEST_CASE("an any-set node with no inputs saves and reopens") {
  Workspace workspace;
  const auto id = workspace.graph().addNode<AnySetNode>(0);
  auto reopened = reopen(saved(workspace));
  CHECK(nodeAt<AnySetNode>(reopened.graph(), id).inputCount() == 0);
}

TEST_CASE("a client without the mixer codecs refuses a mixer graph by kind") {
  MixerGraph authored;
  std::istringstream input(saved(authored.workspace));
  CHECK_THROWS_WITH_AS(openGraph(input, primitiveCodecs()),
                       "open: unsupported node kind modular.pan/1",
                       std::invalid_argument);
}
