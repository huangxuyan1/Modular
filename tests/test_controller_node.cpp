#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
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
#include "modular/nodes/ControllerNode.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"

// The controller node (ControllerNode.h), by the value each of its outputs
// reads at every frame, worked out here from the messages sent and the
// controllers' resting values and spans, not by the code under test; the same
// however frames are cut into blocks; and its codec, behind controllerCodecs().

using namespace modular;
using namespace modular::nodes;
using Controller = ControllerNode::Controller;

namespace {

constexpr double kRate = 48000.0;
constexpr std::array<std::uint32_t, 6> kBlocks{1, 7, 64, 97, 509, 4096};

template <class T> T& nodeAt(Graph& graph, NodeId id) {
  return static_cast<T&>(graph.node(id));
}

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

void runTo(Engine& engine, std::uint32_t block, std::uint64_t end) {
  while (engine.streamTime() < end)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, end - engine.streamTime())));
}

MidiMsg change(int channel, int number, int value) {
  return {static_cast<std::uint8_t>(0xb0 | (channel - 1)),
          static_cast<std::uint8_t>(number), static_cast<std::uint8_t>(value)};
}
// A pitch bend from -8192 to 8191, its centre 0.
MidiMsg bend(int channel, int value) {
  const int raw = value + 8192;
  return {static_cast<std::uint8_t>(0xe0 | (channel - 1)),
          static_cast<std::uint8_t>(raw & 0x7f), static_cast<std::uint8_t>(raw >> 7)};
}
MidiMsg pressure(int channel, int value) {
  return {static_cast<std::uint8_t>(0xd0 | (channel - 1)),
          static_cast<std::uint8_t>(value), 0};
}
MidiMsg noteOn(int key) { return {0x90, static_cast<std::uint8_t>(key), 100}; }

// Sends each message on its stream frame, in the order given.
struct Sent {
  std::uint64_t frame;
  MidiMsg message;
};
class MidiSource : public Node {
public:
  MidiSource(Graph& graph, std::vector<Sent> sent) : Node(graph), sent_(std::move(sent)) {
    out = addOutput(PortType::event(subtype::Midi), "out");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t begin = ctx.blockStartFrame();
    auto& events = ctx.eventsOut(out);
    for (const auto& each : sent_)
      if (each.frame >= begin && each.frame < begin + ctx.numFrames())
        events.push(Event::make(static_cast<std::uint32_t>(each.frame - begin),
                                each.message));
  }
  PortId out;

private:
  std::vector<Sent> sent_;
};

// Records what its value input reads at every frame.
class Trace : public Node {
public:
  explicit Trace(Graph& graph) : Node(graph) {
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

// What a test does to the timer between blocks, at a frame.
struct Change {
  std::uint64_t frame;
  std::function<void(TimerNode&)> apply;
};

// A timer through a loop node into a controller node following `followed`,
// the messages `sent` on its MIDI input, each output traced.
struct Rig {
  Graph graph;
  NodeId timer = kNoNode, loop = kNoNode, node = kNoNode;
  std::vector<NodeId> traces;

  Rig(const std::vector<Controller>& followed, std::vector<Sent> sent,
      double loopEnd = 0.0) {
    timer = graph.addNode<TimerNode>(120.0);
    loop = graph.addNode<LoopNode>(0.0, loopEnd > 0 ? loopEnd : 1000.0, loopEnd > 0);
    node = graph.addNode<ControllerNode>(followed);
    const auto source = graph.addNode<MidiSource>(std::move(sent));
    auto& loopNode = nodeAt<LoopNode>(graph, loop);
    auto& controller = nodeAt<ControllerNode>(graph, node);
    graph.connect(timer, nodeAt<TimerNode>(graph, timer).transport(), loop,
                  loopNode.transportIn());
    graph.connect(loop, loopNode.transportOut(), node, controller.transport());
    graph.connect(source, nodeAt<MidiSource>(graph, source).out, node, controller.midi());
    for (const auto each : followed) {
      const auto trace = graph.addNode<Trace>();
      graph.connect(node, controller.out(each), trace, nodeAt<Trace>(graph, trace).in);
      traces.push_back(trace);
    }
  }

  // Plays from frame 0 to `last` in blocks of `block`, making each change
  // between blocks at its frame; what each output read at every frame.
  std::vector<std::vector<float>> run(std::uint32_t block, std::uint64_t last,
                                      const std::vector<Change>& changes = {}) {
    for (const auto trace : traces) nodeAt<Trace>(graph, trace).seen.clear();
    auto& timerNode = nodeAt<TimerNode>(graph, timer);
    timerNode.setPosition(0.0);
    Engine engine(graph, kRate, block);
    timerNode.play();
    for (const auto& change : changes) {
      runTo(engine, block, change.frame);
      change.apply(timerNode);
    }
    runTo(engine, block, last);
    timerNode.stop();
    std::vector<std::vector<float>> seen;
    for (const auto trace : traces) seen.push_back(nodeAt<Trace>(graph, trace).seen);
    return seen;
  }
};

// The same traces at every block size as at block size 1.
template <class Render>
void sameAtEveryBlockSize(Render render) {
  const auto first = render(1u);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(render(block) == first);
  }
}

// A trace that holds `from` until each step's frame and the step's value from
// there, to the trace's end: what a test expects an output to read.
struct Expect {
  std::uint64_t frame;
  float value;
};
std::vector<float> held(std::size_t frames, std::vector<Expect> steps,
                        float from = 0.0f) {
  std::vector<float> trace(frames, from);
  for (const auto& step : steps)
    std::fill(trace.begin() + static_cast<std::ptrdiff_t>(step.frame), trace.end(),
              step.value);
  return trace;
}

// Bit for bit, so that +0 and -0 differ.
void sameBits(const std::vector<float>& seen, const std::vector<float>& expected) {
  REQUIRE(seen.size() == expected.size());
  for (std::size_t i = 0; i < seen.size(); ++i)
    if (bits(seen[i]) != bits(expected[i])) {
      CAPTURE(i);
      CHECK(seen[i] == expected[i]);
      return;
    }
}

float share(int value, int resting, int span) {
  return static_cast<float>(static_cast<double>(value - resting) / span);
}

} // namespace

TEST_CASE("each controller's signal is its value less its resting value, as a share of "
          "its span, stepping on its message's frame") {
  const std::vector<Controller> followed{1, 7, 10, 11, ControllerNode::kPitchBend,
                                         ControllerNode::kPressure};
  const std::vector<Sent> sent{{101, change(1, 1, 64)},  {211, change(1, 7, 0)},
                               {307, change(1, 10, 127)}, {401, change(1, 11, 0)},
                               {503, bend(1, -8192)},     {601, pressure(1, 127)},
                               {701, change(1, 1, 127)},  {809, change(1, 7, 100)},
                               {907, bend(1, 8191)},      {1009, change(1, 10, 0)}};
  Rig rig(followed, sent);
  const std::size_t frames = 1201;
  const auto seen = rig.run(97, frames);
  REQUIRE(seen.size() == 6);
  sameBits(seen[0], held(frames, {{101, share(64, 0, 127)}, {701, 1.0f}}));
  sameBits(seen[1], held(frames, {{211, share(0, 100, 127)}, {809, 0.0f}}));
  sameBits(seen[2],
           held(frames, {{307, share(127, 64, 127)}, {1009, share(0, 64, 127)}}));
  sameBits(seen[3], held(frames, {{401, -1.0f}}));
  sameBits(seen[4], held(frames, {{503, -1.0f}, {907, share(8191, 0, 8192)}}));
  sameBits(seen[5], held(frames, {{601, 1.0f}}));
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, frames); });

  CHECK(ControllerNode::restingValue(7) == 100);
  CHECK(ControllerNode::restingValue(10) == 64);
  CHECK(ControllerNode::restingValue(11) == 127);
  CHECK(ControllerNode::restingValue(1) == 0);
  CHECK(ControllerNode::restingValue(ControllerNode::kPitchBend) == 0);
  CHECK(ControllerNode::spanOf(ControllerNode::kPitchBend) == 8192);
  CHECK(ControllerNode::spanOf(1) == 127);
}

TEST_CASE("the sustain pedal is followed as a switch, 0 below 64 and 1 from 64") {
  Rig rig({ControllerNode::kSustain},
          {{53, change(1, 64, 63)}, {149, change(1, 64, 64)}, {251, change(1, 64, 0)},
           {347, change(1, 64, 127)}, {443, change(1, 64, 1)}});
  const std::size_t frames = 601;
  sameBits(rig.run(64, frames)[0],
           held(frames,
                {{53, 0.0f}, {149, 1.0f}, {251, 0.0f}, {347, 1.0f}, {443, 0.0f}}));
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, frames); });
}

TEST_CASE("a controller is followed on every channel alike, and the latest message "
          "wins") {
  Rig rig({1, ControllerNode::kPitchBend},
          {{101, change(1, 1, 100)}, {199, change(5, 1, 20)}, {199, change(16, 1, 30)},
           {307, bend(9, 4096)}, {307, bend(2, -4096)}, {409, noteOn(60)},
           {409, change(3, 2, 99)}});
  const std::size_t frames = 503;
  const auto seen = rig.run(97, frames);
  // Two on one frame: the later holds. A note and a controller it does not
  // follow move nothing.
  sameBits(seen[0], held(frames, {{101, share(100, 0, 127)}, {199, share(30, 0, 127)}}));
  sameBits(seen[1], held(frames, {{307, -0.5f}}));
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, frames); });
}

TEST_CASE("at an anchor that starts it, every controller goes back to rest before the "
          "messages on that frame") {
  // Play sets the mod wheel, the volume and the pedal; a seek at frame 1000
  // starts the node again, with a chase of the volume on that frame. The
  // seek's anchor arrives on the first frame of the block after the change.
  const std::vector<Sent> sent{{0, change(1, 1, 90)},     {0, change(1, 64, 127)},
                               {211, change(1, 7, 20)},   {1000, change(4, 7, 50)},
                               {1301, change(1, 64, 100)}};
  Rig rig({1, 7, ControllerNode::kSustain}, sent);
  const std::size_t frames = 1500;
  const auto seek = [](TimerNode& timer) { timer.setPosition(8.0); };
  // At every block size whose blocks start on frame 1000, as the seek's do.
  for (const std::uint32_t block : {1u, 8u, 40u, 125u, 200u, 1000u}) {
    CAPTURE(block);
    const auto seen = rig.run(block, frames, {{1000, seek}});
    sameBits(seen[0], held(frames, {{0, share(90, 0, 127)}, {1000, 0.0f}}));
    sameBits(seen[1],
             held(frames, {{211, share(20, 100, 127)}, {1000, share(50, 100, 127)}}));
    sameBits(seen[2], held(frames, {{0, 1.0f}, {1000, 0.0f}, {1301, 1.0f}}));
  }
}

TEST_CASE("each pass of a loop starts every controller at rest from its wrap") {
  // A loop of one beat, 24000 frames at 120 beats per minute; the mod wheel
  // is set at frame 12001 of each pass and nothing sets it at the wrap.
  const std::vector<Sent> sent{{12001, change(1, 1, 127)}, {36001, change(1, 1, 64)}};
  Rig rig({1}, sent, 1.0);
  const std::size_t frames = 48000;
  const auto expected =
      held(frames, {{12001, 1.0f}, {24000, 0.0f}, {36001, share(64, 0, 127)}});
  for (const std::uint32_t block : {1u, 7u, 97u, 509u, 4096u}) {
    CAPTURE(block);
    sameBits(rig.run(block, frames)[0], expected);
  }
}

TEST_CASE("while stopped it keeps what the messages left, and takes a message still") {
  Rig rig({1}, {{100, change(1, 1, 127)}, {700, change(1, 1, 64)}});
  const std::size_t frames = 1000;
  const auto stop = [](TimerNode& timer) { timer.stop(); };
  for (const std::uint32_t block : {1u, 50u, 250u}) {
    CAPTURE(block);
    sameBits(rig.run(block, frames, {{500, stop}})[0],
             held(frames, {{100, 1.0f}, {700, share(64, 0, 127)}}));
  }
}

TEST_CASE("controllers are named cc0 to cc127, pitch-bend and pressure, and each name "
          "names one") {
  CHECK(ControllerNode::nameOf(0) == "cc0");
  CHECK(ControllerNode::nameOf(64) == "cc64");
  CHECK(ControllerNode::nameOf(127) == "cc127");
  CHECK(ControllerNode::nameOf(ControllerNode::kPitchBend) == "pitch-bend");
  CHECK(ControllerNode::nameOf(ControllerNode::kPressure) == "pressure");
  for (std::size_t c = 0; c < ControllerNode::kControllers; ++c) {
    const auto controller = static_cast<Controller>(c);
    CHECK(ControllerNode::controllerNamed(ControllerNode::nameOf(controller)) ==
          controller);
  }
  for (const auto* name : {"cc", "cc064", "cc128", "cc-1", "CC1", "cc1 ", "pitch", "bend",
                           "cc1000", ""}) {
    CAPTURE(name);
    CHECK_FALSE(ControllerNode::controllerNamed(name));
  }
}

TEST_CASE("follow adds an output per controller, and an output taken off and put back "
          "follows it again") {
  Graph graph;
  const auto id = graph.addNode<ControllerNode>(std::vector<Controller>{64});
  auto& node = nodeAt<ControllerNode>(graph, id);
  const auto bendOut = node.follow(ControllerNode::kPitchBend);
  const auto wheel = node.follow(1);
  CHECK(node.followed() == std::vector<Controller>{64, ControllerNode::kPitchBend, 1});
  REQUIRE(node.outputs().size() == 3);
  CHECK(node.outputs()[1].id == bendOut);
  CHECK(node.outputs()[1].name == "pitch-bend");
  CHECK(node.outputs()[2].name == "cc1");
  CHECK(node.out(1) == wheel);
  CHECK(node.out(7) == kNoPort);
  CHECK(node.controllerOf(bendOut) == ControllerNode::kPitchBend);
  CHECK_THROWS_AS(node.follow(1), std::invalid_argument);
  CHECK_THROWS_AS(node.follow(130), std::invalid_argument);
  CHECK(node.outputs().size() == 3);

  const auto removed = graph.removePort(id, bendOut);
  CHECK(node.followed() == std::vector<Controller>{64, 1});
  CHECK(node.out(ControllerNode::kPitchBend) == kNoPort);
  graph.reinsertPort(id, removed);
  CHECK(node.followed() == std::vector<Controller>{64, ControllerNode::kPitchBend, 1});
  CHECK(node.out(ControllerNode::kPitchBend) == bendOut);
  CHECK_THROWS_AS(graph.addNode<ControllerNode>(std::vector<Controller>{1, 1}),
                  std::invalid_argument);
}

// --- the codec ----------------------------------------------------------------------

namespace {

std::vector<NodeCodec> clientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  for (const auto kinds : {timelineCodecs(), controllerCodecs()})
    codecs.insert(codecs.end(), kinds.begin(), kinds.end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, clientCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, clientCodecs());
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
                        const std::string& content = {}) {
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

// `text` with the first occurrence of `from` after node `id`'s header replaced.
std::string withText(std::string text, NodeId id, const std::string& from,
                     const std::string& to) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto at = text.find(from, node);
  REQUIRE(at != std::string::npos);
  text.replace(at, from.size(), to);
  return text;
}

// A timer driving a controller node that follows the pedal, the pitch bend and
// the mod wheel.
struct ControllerGraph {
  Workspace workspace;
  NodeId timer = kNoNode, node = kNoNode;
  ControllerGraph() {
    auto& graph = workspace.graph();
    timer = graph.addNode<TimerNode>(133.0);
    node = graph.addNode<ControllerNode>(
        std::vector<Controller>{64, ControllerNode::kPitchBend, 1});
    graph.connect(timer, nodeAt<TimerNode>(graph, timer).transport(), node,
                  nodeAt<ControllerNode>(graph, node).transport());
  }
};

void refusesAndKeeps(const std::string& changed) {
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  std::istringstream input(changed);
  CHECK_THROWS_AS(current = openGraph(input, clientCodecs()), std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  CHECK(nodeAt<ConstFloatNode>(current.graph(), id).constant() == 0.625f);
}

} // namespace

TEST_CASE("the controller node saves what it follows, never what its outputs hold, and "
          "reopens with its ports") {
  ControllerGraph authored;
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.node) +
                  " \"modular.controller/1\"\nSETTINGS \"cc64 pitch-bend cc1\"\n"
                  "CONTENT \"\"\n") != std::string::npos);
  auto reopened = reopen(text);
  const auto& node = nodeAt<ControllerNode>(reopened.graph(), authored.node);
  const auto& before = nodeAt<ControllerNode>(authored.workspace.graph(), authored.node);
  CHECK(node.followed() == before.followed());
  for (const auto& [ports, was] : {std::pair{node.inputs(), before.inputs()},
                                   std::pair{node.outputs(), before.outputs()}}) {
    REQUIRE(ports.size() == was.size());
    for (std::size_t i = 0; i < ports.size(); ++i) {
      CHECK(ports[i].id == was[i].id);
      CHECK(ports[i].name == was[i].name);
      CHECK(ports[i].type == was[i].type);
    }
  }
  CHECK(saved(reopened) == text);

  // One that follows nothing saves no names.
  Workspace empty;
  const auto none = empty.graph().addNode<ControllerNode>();
  CHECK(saved(empty).find("NODE " + std::to_string(none) +
                          " \"modular.controller/1\"\nSETTINGS \"\"\n") !=
        std::string::npos);
  CHECK(nodeAt<ControllerNode>(reopen(saved(empty)).graph(), none).followed().empty());
}

TEST_CASE("a reopened controller node plays as the authored one") {
  const std::vector<Sent> sent{{31, change(2, 64, 127)}, {97, bend(1, 1000)},
                               {211, change(1, 1, 3)}};
  const auto play = [&](Workspace& workspace, NodeId timer, NodeId id) {
    auto& graph = workspace.graph();
    const auto source = graph.addNode<MidiSource>(sent);
    auto& node = nodeAt<ControllerNode>(graph, id);
    graph.connect(source, nodeAt<MidiSource>(graph, source).out, id, node.midi());
    std::vector<NodeId> traces;
    for (const auto controller : node.followed()) {
      traces.push_back(graph.addNode<Trace>());
      graph.connect(id, node.out(controller), traces.back(),
                    nodeAt<Trace>(graph, traces.back()).in);
    }
    Engine engine(graph, kRate, 97);
    nodeAt<TimerNode>(graph, timer).play();
    runTo(engine, 97, 401);
    std::vector<std::vector<float>> seen;
    for (const auto trace : traces) seen.push_back(nodeAt<Trace>(graph, trace).seen);
    return seen;
  };
  ControllerGraph authored;
  auto reopened = reopen(saved(authored.workspace));
  const auto first = play(authored.workspace, authored.timer, authored.node);
  CHECK(play(reopened, authored.timer, authored.node) == first);
  CHECK(first.at(0).back() == 1.0f);
}

TEST_CASE("the controller node's codec refuses malformed content and changes nothing") {
  ControllerGraph authored;
  const auto text = saved(authored.workspace);
  for (const auto& settings :
       {"", "cc64 pitch-bend", "cc64 pitch-bend cc1 cc2", "cc64 pitch-bend cc128",
        "cc64 pitch-bend  cc1", " cc64 pitch-bend cc1", "cc64 pitch-bend cc1 ",
        "cc64 pitch-bend cc01", "cc64 pitch-bend cc64", "cc64 cc1 pitch-bend",
        "cc64,pitch-bend,cc1", "64 pitch-bend cc1"}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(text, authored.node, settings));
  }
  refusesAndKeeps(withContent(text, authored.node, "cc64 pitch-bend cc1", "x"));
  // An output named other than its controller.
  refusesAndKeeps(withText(text, authored.node, "\"pitch-bend\"", "\"cc2\""));

  // Saved without the codec, the node is refused.
  std::ostringstream plain;
  CHECK_THROWS_AS(saveGraph(authored.workspace, plain, primitiveCodecs()),
                  std::invalid_argument);
}
