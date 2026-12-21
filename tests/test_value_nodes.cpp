#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/TransportFollower.h"
#include "modular/nodes/ValueNodes.h"

// The value nodes (ValueNodes.h): a select, a sum and a decibels-to-gain node,
// by the values they pass and by the samples a gain they feed makes, and their
// codecs, behind valueCodecs(). Then the transport follower
// (TransportFollower.h): the beat it reads and the grid it gives, the same
// however frames are cut into blocks.

using namespace modular;
using namespace modular::nodes;

namespace {

constexpr double kRate = 48000.0;
constexpr std::array<std::uint32_t, 5> kBlocks{1, 7, 64, 97, 512};

template <class T> T& nodeAt(Graph& graph, NodeId id) {
  return static_cast<T&>(graph.node(id));
}

// A signal no two frames share, with no maths library.
float wave(std::uint64_t frame) {
  return static_cast<float>(static_cast<int>((frame * 37) % 101) - 50) / 50.0f;
}

class SignalSource : public Node {
public:
  explicit SignalSource(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(1), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto audio = ctx.audioOut(out);
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
      audio.channels[0][i] = wave(ctx.blockStartFrame() + i);
  }
  PortId out;
};

// Writes the float it holds every block, whatever it is: a value source that
// takes a non-number too.
class RawSource : public Node {
public:
  RawSource(Graph& graph, float value) : Node(graph), value_(value) {
    out = addOutput(PortType::value(subtype::Float), "value");
  }
  void process(ProcessContext& ctx) override { ctx.valueOut(out).set(value_); }
  PortId out;

private:
  float value_;
};

// Records the value on its input once per block, and its bytes.
class ValueProbe : public Node {
public:
  explicit ValueProbe(Graph& graph) : Node(graph) {
    in = addInput(PortType::value(subtype::Float), "in");
  }
  void process(ProcessContext& ctx) override {
    const auto value = ctx.valueIn(in);
    seen.push_back(value.valueAt<float>(0));
    sizes.push_back(value.bytesAt(0).size());
  }
  PortId in;
  std::vector<float> seen;
  std::vector<std::size_t> sizes;
};

void runTo(Engine& engine, std::uint32_t block, std::uint64_t end) {
  while (engine.streamTime() < end)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, end - engine.streamTime())));
}

// The value reaching a probe through `wire`, which adds nodes between `from`
// (a value output) and the probe's input and returns what feeds the probe.
template <class Wire>
float through(float source, Wire wire) {
  Graph graph;
  const auto value = graph.addNode<RawSource>(source);
  const auto [node, port] = wire(graph, value, nodeAt<RawSource>(graph, value).out);
  const auto probe = graph.addNode<ValueProbe>();
  graph.connect(node, port, probe, nodeAt<ValueProbe>(graph, probe).in);
  Engine engine(graph, kRate, 8);
  engine.process(8);
  return nodeAt<ValueProbe>(graph, probe).seen.at(0);
}

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

// The signal through a gain whose gain input `feed` drives, in blocks of
// `block` frames to frame `end`. Each change runs `change` on the graph
// between blocks at its frame.
struct GainRig {
  Graph graph;
  NodeId gain = kNoNode, capture = kNoNode;
  GainRig() {
    const auto source = graph.addNode<SignalSource>();
    gain = graph.addNode<GainNode>(1u);
    capture = graph.addNode<CaptureSinkNode>(1u);
    graph.connect(source, nodeAt<SignalSource>(graph, source).out, gain,
                  nodeAt<GainNode>(graph, gain).in());
    graph.connect(gain, nodeAt<GainNode>(graph, gain).out(), capture,
                  nodeAt<CaptureSinkNode>(graph, capture).in());
  }
  PortId gainIn() { return nodeAt<GainNode>(graph, gain).gain(); }
  template <class Change>
  std::vector<float> render(std::uint32_t block,
                            const std::vector<std::pair<std::uint64_t, Change>>& changes,
                            std::uint64_t end) {
    Engine engine(graph, kRate, block);
    for (const auto& [frame, change] : changes) {
      runTo(engine, block, frame);
      change(graph);
    }
    runTo(engine, block, end);
    return nodeAt<CaptureSinkNode>(graph, capture).samples();
  }
};

} // namespace

// --- the select ----------------------------------------------------------------

TEST_CASE("a select passes the input its switch picks, byte for byte") {
  Graph graph;
  const auto select = graph.addNode<SelectNode>();
  const auto& node = nodeAt<SelectNode>(graph, select);
  CHECK(node.pick() == SelectNode::Pick::First);
  REQUIRE(node.inputs().size() == 2);
  REQUIRE(node.outputs().size() == 1);
  CHECK(node.inputs()[0].name == "first");
  CHECK(node.inputs()[1].name == "second");
  CHECK(node.outputs()[0].name == "out");
  for (const auto& port : node.inputs())
    CHECK(port.type == PortType::value(subtype::Float));
  CHECK(node.outputs()[0].type == PortType::value(subtype::Float));

  // Minus zero, the smallest subnormal and a quiet NaN with a payload keep
  // their bits.
  for (const float value :
       {-0.0f, std::numeric_limits<float>::denorm_min(), -3.25f,
        std::bit_cast<float>(std::uint32_t{0x7fc01234})}) {
    const auto passed = through(value, [](Graph& g, NodeId from, PortId out) {
      const auto s = g.addNode<SelectNode>();
      g.connect(from, out, s, nodeAt<SelectNode>(g, s).first());
      return std::pair{s, nodeAt<SelectNode>(g, s).out()};
    });
    CHECK(bits(passed) == bits(value));
  }
}

TEST_CASE("a select's switch picks the second input from the block it is set before, and "
          "an unwired input reads zero") {
  Graph graph;
  const auto first = graph.addNode<ConstFloatNode>(0.25f);
  const auto second = graph.addNode<ConstFloatNode>(-0.75f);
  const auto select = graph.addNode<SelectNode>();
  const auto probe = graph.addNode<ValueProbe>();
  auto& node = nodeAt<SelectNode>(graph, select);
  graph.connect(first, nodeAt<ConstFloatNode>(graph, first).value(), select,
                node.first());
  graph.connect(select, node.out(), probe, nodeAt<ValueProbe>(graph, probe).in);
  Engine engine(graph, kRate, 4);
  engine.process(4);
  node.setPick(SelectNode::Pick::Second);
  engine.process(4);
  node.setPick(SelectNode::Pick::First);
  engine.process(4);
  const auto& seen = nodeAt<ValueProbe>(graph, probe);
  CHECK(seen.seen == std::vector<float>{0.25f, 0.0f, 0.25f});
  CHECK(seen.sizes == std::vector<std::size_t>{4, 0, 4});

  graph.connect(second, nodeAt<ConstFloatNode>(graph, second).value(), select,
                node.second());
  node.setPick(SelectNode::Pick::Second);
  Engine again(graph, kRate, 4);
  again.process(4);
  CHECK(nodeAt<ValueProbe>(graph, probe).seen.back() == -0.75f);
}

// --- the sum -------------------------------------------------------------------

TEST_CASE("a sum of one input passes it bit for bit, and several add in input order") {
  for (const float value :
       {-0.0f, std::numeric_limits<float>::denorm_min(), 1.0f / 3.0f, -96.5f}) {
    const auto passed = through(value, [](Graph& g, NodeId from, PortId out) {
      const auto s = g.addNode<SumNode>(1u);
      g.connect(from, out, s, nodeAt<SumNode>(g, s).in(0));
      return std::pair{s, nodeAt<SumNode>(g, s).out()};
    });
    CHECK(bits(passed) == bits(value));
  }

  Graph graph;
  const auto sum = graph.addNode<SumNode>(3u);
  auto& node = nodeAt<SumNode>(graph, sum);
  CHECK(node.inputCount() == 3);
  for (const auto& port : node.inputs()) CHECK(port.name == "in");
  const std::array values{0.5f, 0.25f, -2.0f};
  for (std::uint32_t i = 0; i < 3; ++i) {
    const auto value = graph.addNode<ConstFloatNode>(values[i]);
    graph.connect(value, nodeAt<ConstFloatNode>(graph, value).value(), sum, node.in(i));
  }
  const auto probe = graph.addNode<ValueProbe>();
  graph.connect(sum, node.out(), probe, nodeAt<ValueProbe>(graph, probe).in);
  Engine engine(graph, kRate, 4);
  engine.process(4);
  CHECK(nodeAt<ValueProbe>(graph, probe).seen.at(0) == (0.5f + 0.25f) + -2.0f);
}

TEST_CASE("a sum with no inputs writes zero, an unwired input reads zero, and its "
          "inputs come and go as the any-set node's do") {
  CHECK(through(7.0f, [](Graph& g, NodeId, PortId) {
          const auto s = g.addNode<SumNode>(0u);
          return std::pair{s, nodeAt<SumNode>(g, s).out()};
        }) == 0.0f);
  CHECK(through(7.0f, [](Graph& g, NodeId from, PortId out) {
          const auto s = g.addNode<SumNode>(2u);
          g.connect(from, out, s, nodeAt<SumNode>(g, s).in(1));
          return std::pair{s, nodeAt<SumNode>(g, s).out()};
        }) == 7.0f);

  Workspace workspace;
  const auto sum = workspace.addNode<SumNode>({}, 3u);
  auto& node = nodeAt<SumNode>(workspace.graph(), sum);
  const std::array before{node.in(0), node.in(1), node.in(2)};
  workspace.beginBatch("remove");
  workspace.removePort({}, sum, before[1]);
  workspace.commitBatch();
  REQUIRE(node.inputCount() == 2);
  CHECK(node.in(0) == before[0]);
  CHECK(node.in(1) == before[2]);
  workspace.beginBatch("append");
  const auto added = workspace.addPorts({}, sum, [](Graph& graph, NodeId id) {
    nodeAt<SumNode>(graph, id).appendInput();
  });
  workspace.commitBatch();
  REQUIRE(added.size() == 1);
  CHECK(node.in(2) == added[0]);
  workspace.undo();
  workspace.undo();
  REQUIRE(node.inputCount() == 3);
  for (std::uint32_t i = 0; i < 3; ++i) CHECK(node.in(i) == before[i]);
}

// --- decibels to gain --------------------------------------------------------------

TEST_CASE("decibels become a gain's factor, held at +6 dB, and minus infinity is "
          "silence") {
  const auto factor = [](float decibels) {
    return through(decibels, [](Graph& g, NodeId from, PortId out) {
      const auto d = g.addNode<DecibelsToGainNode>();
      g.connect(from, out, d, nodeAt<DecibelsToGainNode>(g, d).decibels());
      return std::pair{d, nodeAt<DecibelsToGainNode>(g, d).gain()};
    });
  };
  CHECK(factor(0.0f) == 1.0f);
  CHECK(factor(-6.0f) == static_cast<float>(std::pow(10.0, -0.3)));
  CHECK(factor(-20.0f) == static_cast<float>(0.1));
  CHECK(factor(6.0f) == static_cast<float>(std::pow(10.0, 0.3)));
  CHECK(factor(12.0f) == factor(6.0f));
  CHECK(factor(std::numeric_limits<float>::max()) == factor(6.0f));
  CHECK(factor(std::numeric_limits<float>::lowest()) == 0.0f);
  // A value source holds finite values only; the node is fed infinity and a
  // non-number by asking it directly.
  CHECK(DecibelsToGainNode::gainOf(-std::numeric_limits<float>::infinity()) == 0.0f);
  CHECK(DecibelsToGainNode::gainOf(std::numeric_limits<float>::quiet_NaN()) == 0.0f);
  CHECK(DecibelsToGainNode::gainOf(std::numeric_limits<float>::infinity()) ==
        factor(6.0f));
  for (const float decibels : {-0.1f, -4.5f, -59.25f, 3.0f})
    CHECK(factor(decibels) == DecibelsToGainNode::gainOf(decibels));

  Graph graph;
  const auto node = graph.addNode<DecibelsToGainNode>();
  const auto& d = nodeAt<DecibelsToGainNode>(graph, node);
  REQUIRE(d.inputs().size() == 1);
  REQUIRE(d.outputs().size() == 1);
  CHECK(d.inputs()[0].name == "decibels");
  CHECK(d.outputs()[0].name == "gain");
}

TEST_CASE("a gain fed through a select, a sum of one and decibels to gain plays the "
          "samples its factor plays, at every block size") {
  // Each change sets the value sources between blocks at an odd frame.
  const std::vector<std::pair<std::uint64_t, float>> levels{
      {0, -4.5f}, {997, 0.0f}, {2003, -60.0f}, {3001, 6.0f}};
  const std::uint64_t end = 4099;
  for (const auto block : kBlocks) {
    CAPTURE(block);
    // The factor straight into the gain.
    GainRig plain;
    const auto factor =
        plain.graph.addNode<ConstFloatNode>(DecibelsToGainNode::gainOf(levels[0].second));
    plain.graph.connect(factor, nodeAt<ConstFloatNode>(plain.graph, factor).value(),
                        plain.gain, plain.gainIn());
    // Decibels through the chain.
    GainRig chained;
    auto& g = chained.graph;
    const auto source = g.addNode<ConstFloatNode>(levels[0].second);
    const auto select = g.addNode<SelectNode>();
    const auto sum = g.addNode<SumNode>(1u);
    const auto unit = g.addNode<DecibelsToGainNode>();
    g.connect(source, nodeAt<ConstFloatNode>(g, source).value(), select,
              nodeAt<SelectNode>(g, select).first());
    g.connect(select, nodeAt<SelectNode>(g, select).out(), sum,
              nodeAt<SumNode>(g, sum).in(0));
    g.connect(sum, nodeAt<SumNode>(g, sum).out(), unit,
              nodeAt<DecibelsToGainNode>(g, unit).decibels());
    g.connect(unit, nodeAt<DecibelsToGainNode>(g, unit).gain(), chained.gain,
              chained.gainIn());

    std::vector<std::pair<std::uint64_t, std::function<void(Graph&)>>> toFactor,
        toDecibels;
    for (const auto& [frame, level] : levels) {
      toFactor.push_back({frame, [factor, level](Graph& graph) {
                            nodeAt<ConstFloatNode>(graph, factor)
                                .setConstant(DecibelsToGainNode::gainOf(level));
                          }});
      toDecibels.push_back({frame, [source, level](Graph& graph) {
                              nodeAt<ConstFloatNode>(graph, source).setConstant(level);
                            }});
    }
    const auto heard = plain.render(block, toFactor, end);
    REQUIRE(heard.size() == end);
    CHECK(chained.render(block, toDecibels, end) == heard);
  }
}

// --- steps -----------------------------------------------------------------------

namespace {

// A value's changes, each from its own stream frame on, in frame order.
using Changes = std::vector<std::pair<std::uint64_t, float>>;

// A float value source that starts at `start` and steps to each change's
// value on its own stream frame, wherever the frame falls in a block. Every
// block it writes the value the block starts with, then the steps inside it.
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

// No step frame below is a multiple of any of these but 1.
constexpr std::array<std::uint32_t, 5> kStepBlocks{1, 7, 64, 97, 4096};

void stepsInto(Graph& graph, NodeId node, PortId input, float start, Changes changes) {
  const auto steps = graph.addNode<StepSource>(start, std::move(changes));
  graph.connect(steps, nodeAt<StepSource>(graph, steps).out, node, input);
}

// What `node`'s `output` holds at every frame of a render of `end` frames.
std::vector<float> traced(Graph& graph, NodeId node, PortId output, std::uint32_t block,
                          std::uint64_t end) {
  const auto trace = graph.addNode<ValueTrace>();
  graph.connect(node, output, trace, nodeAt<ValueTrace>(graph, trace).in);
  Engine engine(graph, kRate, block);
  runTo(engine, block, end);
  return nodeAt<ValueTrace>(graph, trace).seen;
}

// Fails once for each frame of `trace` whose bits are not `expected`'s.
template <class Expected>
void checkEveryFrame(const std::vector<float>& trace, Expected expected) {
  for (std::uint64_t i = 0; i < trace.size(); ++i)
    if (bits(trace[i]) != bits(expected(i)))
      FAIL_CHECK("frame " << i << " read " << trace[i]);
}

} // namespace

TEST_CASE("a select passes the steps of the input it picks, each on its frame, byte for "
          "byte") {
  // The first input steps to minus zero on 101 and to a NaN with a payload
  // on 1009; the second steps on 211 and 307.
  const float nan = std::bit_cast<float>(std::uint32_t{0x7fc01234});
  const auto first = [&](std::uint64_t frame) {
    return frame < 101 ? 0.25f : frame < 1009 ? -0.0f : nan;
  };
  const auto second = [](std::uint64_t frame) {
    return frame < 211 ? -3.0f : frame < 307 ? 8.5f : 0.125f;
  };
  for (const auto pick : {SelectNode::Pick::First, SelectNode::Pick::Second})
    for (const auto block : kStepBlocks) {
      CAPTURE(block);
      Graph graph;
      const auto select = graph.addNode<SelectNode>(pick);
      auto& node = nodeAt<SelectNode>(graph, select);
      stepsInto(graph, select, node.first(), 0.25f, {{101, -0.0f}, {1009, nan}});
      stepsInto(graph, select, node.second(), -3.0f, {{211, 8.5f}, {307, 0.125f}});
      const auto trace = traced(graph, select, node.out(), block, 1200);
      REQUIRE(trace.size() == 1200);
      if (pick == SelectNode::Pick::First) checkEveryFrame(trace, first);
      else checkEveryFrame(trace, second);
    }
}

TEST_CASE("a sum steps wherever one of its inputs steps, and a sum of one passes its "
          "steps bit for bit") {
  // 0.5, then 1.5 from 101 and -2 from 1009; plus 0.25, then 4 from 211; plus
  // an unwired input.
  const auto expected = [](std::uint64_t frame) {
    return frame < 101 ? 0.75f : frame < 211 ? 1.75f : frame < 1009 ? 5.5f : 2.0f;
  };
  const auto one = [](std::uint64_t frame) {
    return frame < 101 ? 1.0f / 3.0f : frame < 211 ? -0.0f : -96.5f;
  };
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto sum = graph.addNode<SumNode>(3u);
    auto& node = nodeAt<SumNode>(graph, sum);
    stepsInto(graph, sum, node.in(0), 0.5f, {{101, 1.5f}, {1009, -2.0f}});
    stepsInto(graph, sum, node.in(1), 0.25f, {{211, 4.0f}});
    const auto trace = traced(graph, sum, node.out(), block, 1200);
    REQUIRE(trace.size() == 1200);
    checkEveryFrame(trace, expected);

    Graph single;
    const auto alone = single.addNode<SumNode>(1u);
    stepsInto(single, alone, nodeAt<SumNode>(single, alone).in(0), 1.0f / 3.0f,
              {{101, -0.0f}, {211, -96.5f}});
    const auto passed =
        traced(single, alone, nodeAt<SumNode>(single, alone).out(), block, 400);
    REQUIRE(passed.size() == 400);
    checkEveryFrame(passed, one);
  }
}

TEST_CASE("the decibels-to-gain node turns each step on the step's frame") {
  // 0 dB, then -20 dB from 101, +20 dB, held at +6, from 211, and minus
  // infinity from 1009.
  const auto expected = [](std::uint64_t frame) {
    return frame < 101    ? 1.0f
           : frame < 211  ? static_cast<float>(0.1)
           : frame < 1009 ? static_cast<float>(std::pow(10.0, 0.3))
                          : 0.0f;
  };
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto unit = graph.addNode<DecibelsToGainNode>();
    auto& node = nodeAt<DecibelsToGainNode>(graph, unit);
    stepsInto(graph, unit, node.decibels(), 0.0f,
              {{101, -20.0f},
               {211, 20.0f},
               {1009, -std::numeric_limits<float>::infinity()}});
    const auto trace = traced(graph, unit, node.gain(), block, 1200);
    REQUIRE(trace.size() == 1200);
    checkEveryFrame(trace, expected);
  }
}

TEST_CASE("a gain fed through the chain hears a step inside a block on the step's "
          "frame, at every block size") {
  // The levels of the test before the steps, now steps wherever they fall.
  const Changes levels{{997, 0.0f}, {2003, -60.0f}, {3001, 6.0f}};
  const float start = -4.5f;
  const std::uint64_t end = 4099;
  using Edits = std::vector<std::pair<std::uint64_t, std::function<void(Graph&)>>>;

  // What is heard when the factor itself is set between two blocks cut at
  // each level's frame.
  GainRig plain;
  const auto factor =
      plain.graph.addNode<ConstFloatNode>(DecibelsToGainNode::gainOf(start));
  plain.graph.connect(factor, nodeAt<ConstFloatNode>(plain.graph, factor).value(),
                      plain.gain, plain.gainIn());
  Edits toFactor;
  for (const auto& [frame, level] : levels)
    toFactor.push_back({frame, [factor, level](Graph& graph) {
                          nodeAt<ConstFloatNode>(graph, factor)
                              .setConstant(DecibelsToGainNode::gainOf(level));
                        }});
  const auto heard = plain.render(1, toFactor, end);
  REQUIRE(heard.size() == end);

  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    GainRig chained;
    auto& g = chained.graph;
    const auto select = g.addNode<SelectNode>();
    const auto sum = g.addNode<SumNode>(1u);
    const auto unit = g.addNode<DecibelsToGainNode>();
    stepsInto(g, select, nodeAt<SelectNode>(g, select).first(), start, levels);
    g.connect(select, nodeAt<SelectNode>(g, select).out(), sum,
              nodeAt<SumNode>(g, sum).in(0));
    g.connect(sum, nodeAt<SumNode>(g, sum).out(), unit,
              nodeAt<DecibelsToGainNode>(g, unit).decibels());
    g.connect(unit, nodeAt<DecibelsToGainNode>(g, unit).gain(), chained.gain,
              chained.gainIn());
    CHECK(chained.render(block, Edits{}, end) == heard);
  }
}

// --- codecs ----------------------------------------------------------------------

namespace {

std::vector<NodeCodec> valueClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), valueCodecs().begin(), valueCodecs().end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, valueClientCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, valueClientCodecs());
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

// `text` with the saved port's numeric type fields replaced.
std::string withPortType(std::string text, PortId port, const std::string& from,
                         const std::string& to) {
  const auto field = "PORT " + std::to_string(port) + " " + from + " ";
  const auto at = text.find(field);
  REQUIRE(at != std::string::npos);
  text.replace(at, field.size(), "PORT " + std::to_string(port) + " " + to + " ");
  return text;
}

// A volume chain's worth of value nodes: a value source, a select on its second
// input, a sum whose middle input was removed and one appended, and a
// decibels-to-gain node.
struct ValueGraph {
  Workspace workspace;
  NodeId source = kNoNode, select = kNoNode, sum = kNoNode, unit = kNoNode;
  ValueGraph() {
    auto& graph = workspace.graph();
    source = graph.addNode<ConstFloatNode>(-4.5f);
    select = graph.addNode<SelectNode>(SelectNode::Pick::Second);
    sum = graph.addNode<SumNode>(3u);
    unit = graph.addNode<DecibelsToGainNode>();
    auto& sumNode = nodeAt<SumNode>(graph, sum);
    graph.removePort(sum, sumNode.in(1));
    sumNode.appendInput();
    graph.connect(source, nodeAt<ConstFloatNode>(graph, source).value(), select,
                  nodeAt<SelectNode>(graph, select).first());
    graph.connect(select, nodeAt<SelectNode>(graph, select).out(), sum, sumNode.in(0));
    graph.connect(sum, sumNode.out(), unit,
                  nodeAt<DecibelsToGainNode>(graph, unit).decibels());
  }
};

template <class Check>
void refusesAndKeeps(const std::string& changed, Check check) {
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  std::istringstream input(changed);
  CHECK_THROWS_AS(current = openGraph(input, valueClientCodecs()), std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  CHECK(nodeAt<ConstFloatNode>(current.graph(), id).constant() == 0.625f);
  check();
}

} // namespace

TEST_CASE("the value nodes save their kinds and settings and reopen with their ports") {
  ValueGraph authored;
  const auto text = saved(authored.workspace);
  const auto expectNode = [&](NodeId id, const std::string& kind,
                              const std::string& settings) {
    CHECK(text.find("NODE " + std::to_string(id) + " \"" + kind + "\"\nSETTINGS \"" +
                    settings + "\"\nCONTENT \"\"\n") != std::string::npos);
  };
  expectNode(authored.select, "modular.select/1", "1");
  expectNode(authored.sum, "modular.sum/1", "");
  expectNode(authored.unit, "modular.decibels-to-gain/1", "");

  auto reopened = reopen(text);
  auto& graph = reopened.graph();
  const auto& before = authored.workspace.graph();
  for (const auto id : {authored.select, authored.sum, authored.unit}) {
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
  CHECK(nodeAt<SelectNode>(graph, authored.select).pick() == SelectNode::Pick::Second);
  auto& sum = nodeAt<SumNode>(graph, authored.sum);
  const auto& sumBefore = nodeAt<SumNode>(authored.workspace.graph(), authored.sum);
  REQUIRE(sum.inputCount() == 3);
  for (std::uint32_t i = 0; i < 3; ++i) CHECK(sum.in(i) == sumBefore.in(i));
  CHECK(saved(reopened) == text);

  // The first pick saves as 0.
  nodeAt<SelectNode>(authored.workspace.graph(), authored.select)
      .setPick(SelectNode::Pick::First);
  const auto first = saved(authored.workspace);
  CHECK(first.find("NODE " + std::to_string(authored.select) +
                   " \"modular.select/1\"\nSETTINGS \"0\"\n") != std::string::npos);
  CHECK(nodeAt<SelectNode>(reopen(first).graph(), authored.select).pick() ==
        SelectNode::Pick::First);
}

TEST_CASE("a reopened chain of value nodes plays as the authored one") {
  ValueGraph authored;
  auto reopened = reopen(saved(authored.workspace));
  const auto play = [](Workspace& workspace, const ValueGraph& ids) {
    auto& graph = workspace.graph();
    nodeAt<SelectNode>(graph, ids.select).setPick(SelectNode::Pick::First);
    const auto probe = graph.addNode<ValueProbe>();
    graph.connect(ids.unit, nodeAt<DecibelsToGainNode>(graph, ids.unit).gain(), probe,
                  nodeAt<ValueProbe>(graph, probe).in);
    Engine engine(graph, kRate, 8);
    engine.process(8);
    return nodeAt<ValueProbe>(graph, probe).seen;
  };
  const auto heard = play(authored.workspace, authored);
  CHECK(heard == std::vector<float>{DecibelsToGainNode::gainOf(-4.5f)});
  CHECK(play(reopened, authored) == heard);
}

TEST_CASE("the value nodes' codecs refuse malformed content and leave the current "
          "graph") {
  ValueGraph authored;
  const auto text = saved(authored.workspace);
  const auto select = authored.select, sum = authored.sum, unit = authored.unit;
  for (const auto& [settings, content] :
       std::vector<std::pair<std::string, std::string>>{
           {"2", ""}, {"", ""}, {"x", ""}, {"-1", ""}, {"0 ", ""}, {"0", "0"},
           {"01x", ""}}) {
    CAPTURE(settings);
    CAPTURE(content);
    refusesAndKeeps(withContent(text, select, settings, content), [] {});
  }
  for (const auto& [settings, content] :
       std::vector<std::pair<std::string, std::string>>{{"1", ""}, {"", "1"}}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(text, sum, settings, content), [] {});
    refusesAndKeeps(withContent(text, unit, settings, content), [] {});
  }
  // A port of another type, on each node.
  auto& graph = authored.workspace.graph();
  const auto firstIn = nodeAt<SelectNode>(graph, select).first();
  const auto sumIn = nodeAt<SumNode>(graph, sum).in(2);
  const auto unitOut = nodeAt<DecibelsToGainNode>(graph, unit).gain();
  for (const auto port : {firstIn, sumIn, unitOut}) {
    CAPTURE(port);
    refusesAndKeeps(withPortType(text, port, "1 3", "1 4"), [] {});
  }
}

TEST_CASE("the value nodes' codecs refuse a node with too few ports") {
  ValueGraph authored;
  auto text = saved(authored.workspace);
  auto& graph = authored.workspace.graph();
  // The select saved with its second input dropped, and the decibels-to-gain
  // node with its one input dropped.
  const auto dropInput = [](std::string from, NodeId id, PortId port,
                            const std::string& count) {
    const auto node = from.find("NODE " + std::to_string(id) + " ");
    REQUIRE(node != std::string::npos);
    const auto inputs = from.find("INPUTS ", node);
    from.replace(inputs, from.find('\n', inputs) - inputs, "INPUTS " + count);
    const auto line = from.find("PORT " + std::to_string(port) + " ", inputs);
    REQUIRE(line != std::string::npos);
    from.erase(line, from.find('\n', line) + 1 - line);
    return from;
  };
  refusesAndKeeps(dropInput(text, authored.select, nodeAt<SelectNode>(graph,
                            authored.select).second(), "1"), [] {});
  // The decibels-to-gain node's input is wired; a graph without the wire.
  graph.disconnect(authored.unit, nodeAt<DecibelsToGainNode>(graph, authored.unit)
                                      .decibels());
  text = saved(authored.workspace);
  refusesAndKeeps(dropInput(text, authored.unit, nodeAt<DecibelsToGainNode>(graph,
                            authored.unit).decibels(), "0"), [] {});
}

TEST_CASE("the value nodes save only through valueCodecs") {
  ValueGraph authored;
  std::ostringstream text;
  CHECK_THROWS_AS(saveGraph(authored.workspace, text, primitiveCodecs()),
                  std::invalid_argument);
}

// --- the transport follower ----------------------------------------------------

namespace {

// Follows its transport input with a TransportFollower and records, while it
// follows, the beat at every frame, the grid's frames and the frames it
// started on.
class FollowProbe : public Node {
public:
  explicit FollowProbe(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void prepare(const PrepareInfo& info) override { follower.prepare(info.sampleRate); }
  void process(ProcessContext& ctx) override {
    const auto start = ctx.blockStartFrame();
    follower.walk(ctx.eventsIn(in), start, ctx.numFrames(),
                  [&](TransportFollower::Stretch run) {
                    if (run.started) starts.push_back(start + run.from);
                    if (!follower.following()) return;
                    for (auto f = start + run.from; f < start + run.to; ++f)
                      beats.push_back({f, follower.beatAt(f)});
                    for (auto g = follower.gridAtOrAfter(start + run.from);
                         g < start + run.to; g += follower.gridFrames())
                      grid.push_back(g);
                  });
  }
  PortId in;
  TransportFollower follower;
  std::vector<std::pair<std::uint64_t, double>> beats;
  std::vector<std::uint64_t> grid;
  std::vector<std::uint64_t> starts;
};

struct Followed {
  std::vector<std::pair<std::uint64_t, double>> beats;
  std::vector<std::uint64_t> grid;
  std::vector<std::uint64_t> starts;
};

// A timer through a loop node into the probe, at `tempo`. Play at frame 0, a
// seek to beat `seekTo` at frame `seekAt`, and the loop on over [0, `end`)
// beats from the start, run to `last`.
Followed follow(std::uint32_t block, double tempo, std::uint64_t seekAt, double seekTo,
                double loopEnd, std::uint64_t last) {
  Graph graph;
  const auto timer = graph.addNode<TimerNode>(tempo);
  const auto loop = graph.addNode<LoopNode>(0.0, loopEnd > 0 ? loopEnd : 1000.0,
                                           loopEnd > 0);
  const auto probe = graph.addNode<FollowProbe>();
  auto& timerNode = nodeAt<TimerNode>(graph, timer);
  const auto& loopNode = nodeAt<LoopNode>(graph, loop);
  graph.connect(timer, timerNode.transport(), loop, loopNode.transportIn());
  graph.connect(loop, loopNode.transportOut(), probe,
                nodeAt<FollowProbe>(graph, probe).in);
  Engine engine(graph, kRate, block);
  timerNode.play();
  if (seekAt > 0) {
    runTo(engine, block, seekAt);
    timerNode.setPosition(seekTo);
  }
  runTo(engine, block, last);
  const auto& node = nodeAt<FollowProbe>(graph, probe);
  return {node.beats, node.grid, node.starts};
}

} // namespace

TEST_CASE("the follower reads the beat at odd frames after Play and a seek, the same at "
          "every block size") {
  constexpr double kTempo = 127.0;
  const double perBeat = framesPerBeat(kRate, kTempo);
  constexpr std::uint64_t kSeek = 1001, kLast = 3001;
  constexpr double kSeekTo = 7.25;
  const auto first = follow(1, kTempo, kSeek, kSeekTo, 0.0, kLast);
  CHECK(first.starts == std::vector<std::uint64_t>{0, kSeek});
  REQUIRE(first.beats.size() == kLast);
  for (const std::uint64_t frame : {0ull, 1ull, 97ull, 1000ull}) {
    CAPTURE(frame);
    CHECK(first.beats[frame].first == frame);
    CHECK(first.beats[frame].second == doctest::Approx(frame / perBeat).epsilon(1e-12));
  }
  for (const std::uint64_t frame : {kSeek, kSeek + 2, 2999ull}) {
    CAPTURE(frame);
    CHECK(first.beats[frame].second ==
          doctest::Approx(kSeekTo + (frame - kSeek) / perBeat).epsilon(1e-12));
  }
  // The grid every 48 frames from each start.
  std::vector<std::uint64_t> grid;
  for (std::uint64_t g = 0; g < kSeek; g += 48) grid.push_back(g);
  for (std::uint64_t g = kSeek; g < kLast; g += 48) grid.push_back(g);
  CHECK(first.grid == grid);

  for (const auto block : kBlocks) {
    CAPTURE(block);
    const auto again = follow(block, kTempo, kSeek, kSeekTo, 0.0, kLast);
    CHECK(again.starts == first.starts);
    CHECK(again.beats == first.beats);
    CHECK(again.grid == first.grid);
  }
}

TEST_CASE("the follower starts again at a loop's wrap, and its grid counts from there, "
          "the same at every block size") {
  constexpr double kTempo = 127.0;
  const double perBeat = framesPerBeat(kRate, kTempo);
  const auto wrap = static_cast<std::uint64_t>(std::round(perBeat));
  const std::uint64_t last = 2 * wrap + 333;
  const auto first = follow(1, kTempo, 0, 0.0, 1.0, last);
  REQUIRE(wrap % 2 == 1);
  CHECK(first.starts == std::vector<std::uint64_t>{0, wrap, 2 * wrap});
  for (const std::uint64_t frame : {wrap - 1, wrap, wrap + 101, 2 * wrap + 7}) {
    CAPTURE(frame);
    const auto anchor = frame < wrap ? 0 : frame < 2 * wrap ? wrap : 2 * wrap;
    CHECK(first.beats.at(frame).second ==
          doctest::Approx((frame - anchor) / perBeat).epsilon(1e-12));
  }
  CHECK(std::count(first.grid.begin(), first.grid.end(), wrap) == 1);
  CHECK(std::count(first.grid.begin(), first.grid.end(), wrap + 48) == 1);
  CHECK(std::count(first.grid.begin(), first.grid.end(), 2 * wrap + 48) == 1);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    const auto again = follow(block, kTempo, 0, 0.0, 1.0, last);
    CHECK(again.starts == first.starts);
    CHECK(again.beats == first.beats);
    CHECK(again.grid == first.grid);
  }
}

TEST_CASE("the follower re-anchors at a tempo anchor without starting, stops at a stop, "
          "ignores a place while it follows, and spaces its grid by the rate") {
  TransportFollower follower;
  follower.prepare(44100.0);
  CHECK(follower.gridFrames() == 44);
  CHECK_FALSE(follower.following());
  CHECK(follower.gridAtOrAfter(5) == 44);
  CHECK(follower.take({TransportAnchor::Kind::Tempo, 1.0, 120.0}, 10) == false);
  CHECK_FALSE(follower.following());
  CHECK(follower.take({TransportAnchor::Kind::Place, 2.0, 120.0}, 101) == true);
  CHECK(follower.following());
  CHECK(follower.startFrame() == 101);
  CHECK(follower.take({TransportAnchor::Kind::Place, 9.0, 60.0}, 151) == false);
  CHECK(follower.beatAt(101 + 22050) == doctest::Approx(3.0));
  CHECK(follower.frameOf(3.0) == 101 + 22050);
  CHECK(follower.take({TransportAnchor::Kind::Tempo, 4.0, 60.0}, 50000) == false);
  CHECK(follower.startFrame() == 101);
  CHECK(follower.beatAt(50000 + 44100) == doctest::Approx(5.0));
  CHECK(follower.gridAtOrAfter(101) == 101);
  CHECK(follower.gridAtOrAfter(102) == 145);
  CHECK(follower.gridAtOrAfter(145) == 145);
  CHECK(follower.gridAtOrAfter(50) == 101);
  CHECK(follower.take({TransportAnchor::Kind::PlayFrom,
                       std::numeric_limits<double>::quiet_NaN(), 60.0},
                      60000) == false);
  CHECK(follower.startFrame() == 101);
  CHECK(follower.take({TransportAnchor::Kind::Stop, 6.5, 60.0}, 70000) == false);
  CHECK_FALSE(follower.following());
  CHECK(follower.beatAt(90000) == 6.5);
  // A stop naming no beat stops at the beat reached.
  CHECK(follower.take({TransportAnchor::Kind::PlayFrom, 1.0, 60.0}, 100000) == true);
  CHECK(follower.take({TransportAnchor::Kind::Stop,
                       std::numeric_limits<double>::quiet_NaN(), 60.0},
                      100000 + 22050) == false);
  CHECK(follower.beatAt(200000) == doctest::Approx(1.5));
  follower.prepare(48000.0);
  CHECK(follower.gridFrames() == 48);
  CHECK_FALSE(follower.following());
  CHECK(follower.startFrame() == 0);
}

TEST_CASE("the follower counts the time from the anchor that started it, by frames, "
          "through a tempo anchor, and holds it while stopped") {
  using Kind = TransportAnchor::Kind;
  TransportFollower follower;
  follower.prepare(48000.0);
  CHECK(follower.secondsAt(500) == 0.0);
  // An anchor that says a time starts it there.
  CHECK(follower.take({Kind::PlayFrom, 8.0, 120.0, 12.5}, 1000));
  CHECK(follower.secondsAt(1000) == 12.5);
  CHECK(follower.secondsAt(1000 + 24000) == 13.0);
  // A tempo anchor changes the beats, not the time: it counts from the start.
  CHECK_FALSE(follower.take({Kind::Tempo, 9.0, 60.0, 99.0}, 25000));
  CHECK(follower.secondsAt(25000 + 48000) == 12.5 + 72000 / 48000.0);
  CHECK(follower.beatAt(25000 + 48000) == doctest::Approx(10.0));
  // A place ignored while it follows changes nothing.
  CHECK_FALSE(follower.take({Kind::Place, 0.0, 120.0, 0.0}, 80000));
  CHECK(follower.secondsAt(97000) == 12.5 + 96000 / 48000.0);
  // Stopped, it holds the time it stopped at.
  CHECK_FALSE(follower.take({Kind::Stop, 11.0, 60.0}, 97000));
  CHECK(follower.secondsAt(200000) == 12.5 + 96000 / 48000.0);
  // An anchor that says no time: the beat at the tempo from beat 0.
  CHECK(follower.take({Kind::PlayFrom, 6.0, 90.0}, 300000));
  CHECK(follower.secondsAt(300000) == 6.0 * framesPerBeat(48000.0, 90.0) / 48000.0);
  CHECK(follower.secondsAt(300000) == doctest::Approx(4.0));
  // A place that starts it, its time.
  CHECK_FALSE(follower.take({Kind::Stop, 7.0, 90.0}, 310000));
  CHECK(follower.take({Kind::Place, 3.0, 90.0, 2.25}, 320000));
  CHECK(follower.secondsAt(320000 + 4800) == 2.35);
  follower.prepare(48000.0);
  CHECK(follower.secondsAt(0) == 0.0);
}

// --- the product ---------------------------------------------------------------

TEST_CASE("a product steps wherever either input steps, worked out in double, and a "
          "zero is +0") {
  // 0.5, then -0.25 from 101 and 3 from 1009; by 127, then 0 from 211 and
  // -0.5 from 307. The value a controller node writes for cc1 at 64, by its
  // span, is 64 exactly.
  const float share = static_cast<float>(64.0 / 127.0);
  const auto expected = [&](std::uint64_t frame) {
    const float in = frame < 101 ? 0.5f : frame < 1009 ? -0.25f : 3.0f;
    const float by = frame < 211 ? 127.0f : frame < 307 ? 0.0f : -0.5f;
    if (frame >= 1100) return 64.0f;
    return static_cast<float>(static_cast<double>(in) * by) + 0.0f;
  };
  for (const auto block : kStepBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto product = graph.addNode<ProductNode>();
    auto& node = nodeAt<ProductNode>(graph, product);
    stepsInto(graph, product, node.in(), 0.5f,
              {{101, -0.25f}, {1009, 3.0f}, {1100, share}});
    stepsInto(graph, product, node.by(), 127.0f,
              {{211, 0.0f}, {307, -0.5f}, {1100, 127.0f}});
    const auto trace = traced(graph, product, node.out(), block, 1200);
    REQUIRE(trace.size() == 1200);
    checkEveryFrame(trace, expected);
    // -0.25 by 0 is +0, not -0.
    CHECK(bits(trace[250]) == bits(0.0f));
  }
  CHECK(bits(ProductNode::productOf(-3.0f, 0.0f)) == bits(0.0f));
  CHECK(ProductNode::productOf(share, 127.0f) == 64.0f);
}

TEST_CASE("the product saves nothing but its ports, reopens with them and refuses "
          "malformed content") {
  Workspace authored;
  auto& graph = authored.graph();
  const auto product = graph.addNode<ProductNode>();
  const auto text = saved(authored);
  CHECK(text.find("NODE " + std::to_string(product) +
                  " \"modular.product/1\"\nSETTINGS \"\"\nCONTENT \"\"\n") !=
        std::string::npos);
  auto reopened = reopen(text);
  const auto& node = nodeAt<ProductNode>(reopened.graph(), product);
  const auto& before = nodeAt<ProductNode>(graph, product);
  CHECK(node.in() == before.in());
  CHECK(node.by() == before.by());
  CHECK(node.out() == before.out());
  CHECK(saved(reopened) == text);
  for (const auto& [settings, content] :
       std::vector<std::pair<std::string, std::string>>{{"1", ""}, {"", "1"}}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(text, product, settings, content), [] {});
  }
  refusesAndKeeps(withPortType(text, before.by(), "1 3", "1 4"), [] {});
  std::ostringstream plain;
  CHECK_THROWS_AS(saveGraph(authored, plain, primitiveCodecs()), std::invalid_argument);
}
