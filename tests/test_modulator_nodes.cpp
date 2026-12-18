#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <numbers>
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
#include "modular/nodes/ModulatorNodes.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/TransportFollower.h"

// The modulators (ModulatorNodes.h): an LFO that follows the beat and an
// envelope follower that hears audio, by the value each writes at every frame,
// worked out here from the tempo, the beat and the samples, not by the code
// under test; the same however frames are cut into blocks; and their codecs,
// behind modulatorCodecs().

using namespace modular;
using namespace modular::nodes;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint32_t kGrid = 48; // a millisecond at 48 kHz
constexpr std::array<std::uint32_t, 6> kBlocks{1, 7, 64, 97, 509, 4096};
constexpr double kTau = 2.0 * std::numbers::pi;

template <class T> T& nodeAt(Graph& graph, NodeId id) {
  return static_cast<T&>(graph.node(id));
}

void runTo(Engine& engine, std::uint32_t block, std::uint64_t end) {
  while (engine.streamTime() < end)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, end - engine.streamTime())));
}

std::uint32_t bits(float value) { return std::bit_cast<std::uint32_t>(value); }

// A value from `start`, stepping to each of `steps` on its stream frame.
struct FloatStep {
  std::uint64_t frame;
  float value;
};
class StepSource : public Node {
public:
  StepSource(Graph& graph, float start, std::vector<FloatStep> steps = {})
      : Node(graph), start_(start), steps_(std::move(steps)) {
    out = addOutput(PortType::value(subtype::Float), "out");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t begin = ctx.blockStartFrame();
    const std::uint64_t end = begin + ctx.numFrames();
    ValueSlot& slot = ctx.valueOut(out);
    float held = start_;
    for (const auto& step : steps_)
      if (step.frame <= begin) held = step.value;
    slot.set(held);
    for (const auto& step : steps_)
      if (step.frame > begin && step.frame < end)
        slot.step(static_cast<std::uint32_t>(step.frame - begin), step.value);
  }
  PortId out;

private:
  float start_;
  std::vector<FloatStep> steps_;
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

// Records the stream frames at which an anchor started its follower.
class StartProbe : public Node {
public:
  explicit StartProbe(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void prepare(const PrepareInfo& info) override { follower.prepare(info.sampleRate); }
  void process(ProcessContext& ctx) override {
    follower.walk(ctx.eventsIn(in), ctx.blockStartFrame(), ctx.numFrames(),
                  [&](TransportFollower::Stretch run) {
                    if (run.started) starts.push_back(ctx.blockStartFrame() + run.from);
                  });
  }
  PortId in;
  TransportFollower follower;
  std::vector<std::uint64_t> starts;
};

// Audio by the stream frame: `channel(c, frame)` on each channel.
class AudioSource : public Node {
public:
  AudioSource(Graph& graph, std::uint32_t channels,
              std::function<float(std::uint32_t, std::uint64_t)> channel)
      : Node(graph), channels_(channels), channel_(std::move(channel)) {
    out = addOutput(PortType::audio(channels), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto audio = ctx.audioOut(out);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
        audio.channels[c][i] = channel_(c, ctx.blockStartFrame() + i);
  }
  PortId out;

private:
  std::uint32_t channels_;
  std::function<float(std::uint32_t, std::uint64_t)> channel_;
};

// What a test does to the timer between blocks, at a frame.
struct Change {
  std::uint64_t frame;
  std::function<void(TimerNode&)> apply;
};

// A timer through a loop node into a modulator `M`, its value inputs fed by
// step sources, its output traced. `build` adds the modulator and wires its
// own inputs, returning its id.
struct Rig {
  Graph graph;
  NodeId timer = kNoNode, loop = kNoNode, modulator = kNoNode, trace = kNoNode,
         probe = kNoNode;

  Rig(double tempo, double loopStart, double loopEnd, bool loopOn) {
    timer = graph.addNode<TimerNode>(tempo);
    loop = graph.addNode<LoopNode>(loopStart, loopEnd, loopOn);
    trace = graph.addNode<Trace>();
    probe = graph.addNode<StartProbe>();
    const auto& loopNode = nodeAt<LoopNode>(graph, loop);
    graph.connect(timer, nodeAt<TimerNode>(graph, timer).transport(), loop,
                  loopNode.transportIn());
    graph.connect(loop, loopNode.transportOut(), probe,
                  nodeAt<StartProbe>(graph, probe).in);
  }
  PortId transportOut() { return nodeAt<LoopNode>(graph, loop).transportOut(); }
  LoopNode& loopNode() { return nodeAt<LoopNode>(graph, loop); }
  void feed(PortId into, float start, std::vector<FloatStep> steps = {}) {
    const auto source = graph.addNode<StepSource>(start, std::move(steps));
    graph.connect(source, nodeAt<StepSource>(graph, source).out, modulator, into);
  }
  void traceOutput(PortId out) {
    graph.connect(modulator, out, trace, nodeAt<Trace>(graph, trace).in);
  }

  // Plays from frame 0 to `last` in blocks of `block`, making each change
  // between blocks at its frame.
  std::vector<float> run(std::uint32_t block, std::uint64_t last,
                         const std::vector<Change>& changes = {}) {
    nodeAt<Trace>(graph, trace).seen.clear();
    nodeAt<StartProbe>(graph, probe).starts.clear();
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
    return nodeAt<Trace>(graph, trace).seen;
  }
  std::vector<std::uint64_t> starts() { return nodeAt<StartProbe>(graph, probe).starts; }
};

// An LFO in a rig: its rate and depth from step sources.
struct LfoRig : Rig {
  LfoRig(double tempo, LfoNode::Wave wave, float rate, float depth,
         std::vector<FloatStep> rateSteps = {}, std::vector<FloatStep> depthSteps = {},
         double loopEnd = 0.0, double loopStart = 0.0)
      : Rig(tempo, loopStart, loopEnd > 0 ? loopEnd : 1000.0, loopEnd > 0) {
    modulator = graph.addNode<LfoNode>(wave);
    auto& lfo = nodeAt<LfoNode>(graph, modulator);
    graph.connect(loop, transportOut(), modulator, lfo.transport());
    feed(lfo.rate(), rate, std::move(rateSteps));
    feed(lfo.depth(), depth, std::move(depthSteps));
    traceOutput(lfo.out());
  }
  LfoNode& lfo() { return nodeAt<LfoNode>(graph, modulator); }
};

// Each wave as this test reads the spec: at the start of a cycle a sine, a
// triangle and a square are at 0, 0 and 1 and rise or hold through the first
// half; a rising saw runs from -1 to 1 and a falling saw from 1 to -1.
double expectedSignal(LfoNode::Wave wave, double phase) {
  const double p = phase - std::floor(phase);
  switch (wave) {
  case LfoNode::Wave::Sine: return std::sin(kTau * p);
  case LfoNode::Wave::Triangle:
    return p < 0.25 ? 4 * p : p < 0.75 ? 1 - 4 * (p - 0.25) : -1 + 4 * (p - 0.75);
  case LfoNode::Wave::Square: return p < 0.5 ? 1.0 : -1.0;
  case LfoNode::Wave::RisingSaw: return -1 + 2 * p;
  case LfoNode::Wave::FallingSaw: return 1 - 2 * p;
  }
  return 0.0;
}

constexpr std::array<LfoNode::Wave, 5> kWaves{
    LfoNode::Wave::Sine, LfoNode::Wave::Triangle, LfoNode::Wave::Square,
    LfoNode::Wave::RisingSaw, LfoNode::Wave::FallingSaw};

// The last grid frame at or before `frame`, the grid counted from `from`.
std::uint64_t gridAtOrBefore(std::uint64_t frame, std::uint64_t from) {
  return from + (frame - from) / kGrid * kGrid;
}

// Every frame of `trace` from `from` to `to` holds the value of the last grid
// frame at or before it, counted from `from`, and each grid frame holds
// `expected(frame)`, to a float's precision.
template <class Expected>
void checkOnGrid(const std::vector<float>& trace, std::uint64_t from, std::uint64_t to,
                 Expected expected) {
  REQUIRE(trace.size() >= to);
  for (std::uint64_t frame = from; frame < to; ++frame) {
    const auto grid = gridAtOrBefore(frame, from);
    if (frame == grid) {
      CAPTURE(frame);
      CHECK(trace[frame] == doctest::Approx(expected(frame)).epsilon(1e-6).scale(1.0));
    } else if (bits(trace[frame]) != bits(trace[grid])) {
      CAPTURE(frame);
      FAIL_CHECK("a frame between grid frames moved");
    }
  }
}

// The same trace at every block size as at block size 1.
template <class Render>
void sameAtEveryBlockSize(Render render) {
  const auto first = render(1u);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(render(block) == first);
  }
}

} // namespace

// --- the LFO ---------------------------------------------------------------------

TEST_CASE("the LFO writes each wave on the grid from Play, at its phases on the beats") {
  // 120 beats a minute: 24000 frames a beat, and a quarter beat is 125 grid
  // frames, so the quarters of each cycle fall on grid frames.
  constexpr double kPerBeat = 24000.0;
  for (const auto wave : kWaves) {
    CAPTURE(LfoNode::nameOf(wave));
    LfoRig rig(120.0, wave, 1.0f, 1.0f);
    const auto trace = rig.run(64, 50000);
    checkOnGrid(trace, 0, 50000, [&](std::uint64_t frame) {
      return expectedSignal(wave, frame / kPerBeat);
    });
    const auto at = [&](double beat) {
      return trace.at(static_cast<std::size_t>(std::llround(beat * kPerBeat)));
    };
    switch (wave) {
    case LfoNode::Wave::Sine:
      CHECK(at(0) == 0.0f);
      CHECK(at(0.25) == doctest::Approx(1.0));
      CHECK(at(0.75) == doctest::Approx(-1.0));
      break;
    case LfoNode::Wave::Triangle:
      CHECK(at(0.25) == 1.0f);
      CHECK(at(0.5) == 0.0f);
      CHECK(at(0.75) == -1.0f);
      CHECK(at(1.1) == doctest::Approx(0.4));
      break;
    case LfoNode::Wave::Square:
      CHECK(at(0) == 1.0f);
      CHECK(at(0.49) == 1.0f);
      CHECK(at(0.5) == -1.0f);
      CHECK(at(1) == 1.0f);
      break;
    case LfoNode::Wave::RisingSaw:
      CHECK(at(0) == -1.0f);
      CHECK(at(0.5) == 0.0f);
      CHECK(at(1.75) == 0.5f);
      break;
    case LfoNode::Wave::FallingSaw:
      CHECK(at(0) == 1.0f);
      CHECK(at(0.5) == 0.0f);
      CHECK(at(1.75) == -0.5f);
      break;
    }
    sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, 30011); });
  }
  Graph graph;
  CHECK(nodeAt<LfoNode>(graph, graph.addNode<LfoNode>()).wave() == LfoNode::Wave::Sine);
}

TEST_CASE("the LFO's phase is the beat times its rate, at several tempos and rates") {
  for (const double tempo : {127.0, 93.0, 200.0}) {
    for (const float rate : {1.0f, 0.25f, 3.0f, 1.0f / 64, 16.0f}) {
      CAPTURE(tempo);
      CAPTURE(rate);
      const double perBeat = kRate * 60.0 / tempo;
      LfoRig rig(tempo, LfoNode::Wave::RisingSaw, rate, 1.0f);
      const auto trace = rig.run(97, 40009);
      checkOnGrid(trace, 0, 40009, [&](std::uint64_t frame) {
        return expectedSignal(LfoNode::Wave::RisingSaw, frame / perBeat * rate);
      });
    }
  }
}

TEST_CASE("the LFO's output is its signal times its depth, and depth 0 writes +0 only") {
  for (const float depth : {0.5f, -2.0f, 6.0f, 0.0f}) {
    CAPTURE(depth);
    LfoRig rig(150.0, LfoNode::Wave::Sine, 1.0f, depth);
    const auto trace = rig.run(64, 20000);
    checkOnGrid(trace, 0, 20000, [&](std::uint64_t frame) {
      return depth * expectedSignal(LfoNode::Wave::Sine, frame / 19200.0);
    });
    if (depth == 0.0f)
      CHECK(std::all_of(trace.begin(), trace.end(),
                        [](float value) { return bits(value) == bits(0.0f); }));
  }
}

TEST_CASE("the LFO starts from the beat an anchor gives it, after a seek, at every block "
          "size") {
  constexpr double kTempo = 127.0;
  const double perBeat = kRate * 60.0 / kTempo;
  constexpr std::uint64_t kSeek = 1001, kLast = 12007;
  constexpr double kTo = 7.25;
  for (const float rate : {1.0f, 0.25f}) {
    CAPTURE(rate);
    LfoRig rig(kTempo, LfoNode::Wave::Sine, rate, 1.0f);
    const std::vector<Change> seek{
        {kSeek, [](TimerNode& timer) { timer.setPosition(kTo); }}};
    const auto trace = rig.run(7, kLast, seek);
    CHECK(rig.starts() == std::vector<std::uint64_t>{0, kSeek});
    checkOnGrid(trace, 0, kSeek, [&](std::uint64_t frame) {
      return expectedSignal(LfoNode::Wave::Sine, frame / perBeat * rate);
    });
    checkOnGrid(trace, kSeek, kLast, [&](std::uint64_t frame) {
      return expectedSignal(LfoNode::Wave::Sine,
                            (kTo + (frame - kSeek) / perBeat) * rate);
    });
    if (rate == 1.0f) CHECK(trace[kSeek] == doctest::Approx(1.0)); // sine at 7.25 cycles
    sameAtEveryBlockSize(
        [&](std::uint32_t block) { return rig.run(block, kLast, seek); });
  }
}

TEST_CASE("a rate that steps changes the LFO's speed from its frame, without a jump in "
          "the wave") {
  constexpr double kTempo = 120.0, kPerBeat = 24000.0;
  // From 1 cycle a beat to 2 at an odd frame between grid frames, then to 0.5.
  constexpr std::uint64_t kFirst = 10007, kSecond = 30011, kLast = 40000;
  LfoRig rig(kTempo, LfoNode::Wave::Sine, 1.0f, 1.0f,
             {{kFirst, 2.0f}, {kSecond, 0.5f}});
  const auto trace = rig.run(64, kLast);
  const auto phase = [&](std::uint64_t frame) {
    const double first = kFirst / kPerBeat;
    if (frame < kFirst) return frame / kPerBeat;
    const double second = first + (kSecond - kFirst) / kPerBeat * 2;
    if (frame < kSecond) return first + (frame - kFirst) / kPerBeat * 2;
    return second + (frame - kSecond) / kPerBeat * 0.5;
  };
  // The steps are taken on their own frames.
  CHECK(trace[kFirst] ==
        doctest::Approx(expectedSignal(LfoNode::Wave::Sine, phase(kFirst))));
  CHECK(trace[kFirst - 1] ==
        trace[gridAtOrBefore(kFirst - 1, 0)]);
  CHECK(trace[kSecond] ==
        doctest::Approx(expectedSignal(LfoNode::Wave::Sine, phase(kSecond))));
  for (std::uint64_t g = 0; g < kLast; g += kGrid) {
    CAPTURE(g);
    CHECK(trace[g] == doctest::Approx(expectedSignal(LfoNode::Wave::Sine, phase(g)))
                          .epsilon(1e-6)
                          .scale(1.0));
  }
  // No jump: neighbouring grid frames stay close, as a wave of at most two
  // cycles a beat moves in a millisecond.
  for (std::uint64_t g = kGrid; g < kLast; g += kGrid)
    CHECK(std::abs(trace[g] - trace[g - kGrid]) < 0.03f);
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, kLast); });
}

TEST_CASE("after its rate has stepped, an anchor starts the LFO again at the beat times "
          "the rate, at every block size") {
  constexpr double kTempo = 120.0, kPerBeat = 24000.0;
  // The rate doubles at an odd frame; a seek later starts the phase afresh.
  constexpr std::uint64_t kStep = 3001, kSeek = 9007, kLast = 15000;
  constexpr double kTo = 1.3;
  LfoRig rig(kTempo, LfoNode::Wave::RisingSaw, 1.0f, 1.0f, {{kStep, 2.0f}});
  const std::vector<Change> seek{
      {kSeek, [](TimerNode& timer) { timer.setPosition(kTo); }}};
  const auto trace = rig.run(64, kLast, seek);
  checkOnGrid(trace, kSeek, kLast, [&](std::uint64_t frame) {
    return expectedSignal(LfoNode::Wave::RisingSaw,
                          (kTo + (frame - kSeek) / kPerBeat) * 2);
  });
  sameAtEveryBlockSize(
      [&](std::uint32_t block) { return rig.run(block, kLast, seek); });
}

TEST_CASE("the LFO holds its rate from 1/64 to 16 cycles a beat, and a non-number reads "
          "as 1") {
  const auto render = [](float rate) {
    LfoRig rig(150.0, LfoNode::Wave::Triangle, rate, 1.0f);
    return rig.run(64, 20000);
  };
  CHECK(render(100.0f) == render(16.0f));
  CHECK(render(16.0f) != render(15.0f));
  CHECK(render(0.0f) == render(1.0f / 64));
  CHECK(render(-5.0f) == render(1.0f / 64));
  CHECK(render(std::numeric_limits<float>::infinity()) == render(16.0f));
  CHECK(render(std::numeric_limits<float>::quiet_NaN()) == render(1.0f));
  CHECK(LfoNode::heldRate(0.001f) == LfoNode::kSlowest);
  CHECK(LfoNode::heldRate(17.0f) == LfoNode::kFastest);
}

TEST_CASE("a depth that steps is taken on its own frame") {
  constexpr std::uint64_t kStep = 1003, kLast = 4001;
  LfoRig rig(120.0, LfoNode::Wave::RisingSaw, 1.0f, 1.0f, {}, {{kStep, 0.5f}});
  const auto trace = rig.run(64, kLast);
  CHECK(trace[kStep - 1] == trace[960]);
  CHECK(trace[kStep] == doctest::Approx(0.5 * (-1 + 2 * (kStep / 24000.0))));
  CHECK(trace[kStep + 1] == trace[kStep]);
  CHECK(trace[1008] == doctest::Approx(0.5 * (-1 + 2 * (1008 / 24000.0))));
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, kLast); });
}

TEST_CASE("the LFO moves alike on every pass of a loop, from each wrap") {
  // A loop of 1.3 beats at 127 beats a minute: no whole number of frames, so
  // the passes start on frames the test finds from the anchors.
  constexpr double kTempo = 127.0;
  const double perBeat = kRate * 60.0 / kTempo;
  LfoRig rig(kTempo, LfoNode::Wave::Sine, 0.75f, 1.0f, {}, {}, 1.3);
  const auto last = static_cast<std::uint64_t>(3.9 * perBeat) + 101;
  const auto trace = rig.run(97, last);
  const auto starts = rig.starts();
  REQUIRE(starts.size() == 4);
  CHECK(starts[0] == 0);
  std::size_t shortest = last - starts[3];
  for (std::size_t pass = 0; pass + 1 < starts.size(); ++pass)
    shortest = std::min<std::size_t>(shortest, starts[pass + 1] - starts[pass]);
  for (std::size_t pass = 1; pass < starts.size(); ++pass) {
    CAPTURE(pass);
    const auto from = static_cast<std::ptrdiff_t>(starts[pass]);
    CHECK(std::equal(trace.begin(), trace.begin() + static_cast<std::ptrdiff_t>(shortest),
                     trace.begin() + from));
    checkOnGrid(trace, starts[pass], starts[pass] + shortest, [&](std::uint64_t frame) {
      return expectedSignal(LfoNode::Wave::Sine, (frame - starts[pass]) / perBeat * 0.75);
    });
  }
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, last); });
}

TEST_CASE("while stopped the LFO holds its last value, and Play starts it again") {
  constexpr std::uint64_t kStop = 5003, kPlay = 9001, kLast = 12000;
  LfoRig rig(120.0, LfoNode::Wave::RisingSaw, 1.0f, 1.0f);
  const std::vector<Change> changes{
      {kStop, [](TimerNode& timer) { timer.stop(); }},
      {kPlay, [](TimerNode& timer) { timer.play(); }}};
  const auto trace = rig.run(1, kLast, changes);
  const auto held = trace[gridAtOrBefore(kStop - 1, 0)];
  for (auto frame = kStop; frame < kPlay; ++frame) REQUIRE(trace[frame] == held);
  // Play goes on from the beat it stopped at.
  const double stopped = kStop / 24000.0;
  checkOnGrid(trace, kPlay, kLast, [&](std::uint64_t frame) {
    return -1 + 2 * (stopped + (frame - kPlay) / 24000.0);
  });
  sameAtEveryBlockSize(
      [&](std::uint32_t block) { return rig.run(block, kLast, changes); });
}

TEST_CASE("a wave set between blocks is taken from the next block's first frame, and an "
          "LFO that follows nothing writes 0") {
  LfoRig rig(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  const auto trace = rig.run(100, 1100, {{1000, [&](TimerNode&) {
                                            rig.lfo().setWave(LfoNode::Wave::Square);
                                          }}});
  CHECK(trace[999] == doctest::Approx(std::sin(kTau * 960 / 24000.0)));
  CHECK(trace[1000] == 1.0f);
  CHECK(trace[1047] == 1.0f);

  Graph alone;
  const auto lfo = alone.addNode<LfoNode>(LfoNode::Wave::Square);
  const auto source = alone.addNode<StepSource>(1.0f);
  const auto probe = alone.addNode<Trace>();
  alone.connect(source, nodeAt<StepSource>(alone, source).out, lfo,
                nodeAt<LfoNode>(alone, lfo).depth());
  alone.connect(lfo, nodeAt<LfoNode>(alone, lfo).out(), probe,
                nodeAt<Trace>(alone, probe).in);
  Engine still(alone, kRate, 64);
  runTo(still, 64, 640);
  const auto& none = nodeAt<Trace>(alone, probe).seen;
  REQUIRE(none.size() == 640);
  CHECK(std::all_of(none.begin(), none.end(), [](float value) { return value == 0.0f; }));
}

// --- the LFO's length and phase ------------------------------------------------------

namespace {

using Length = LfoNode::Length;

// Sine at a cycle count, for the tests below, which use a wave with no jump.
double sineAt(double cycles) { return expectedSignal(LfoNode::Wave::Sine, cycles); }

// How many seconds a cycle of 350 ms has passed in at a stream frame.
double cyclesOf350(double seconds) { return seconds * 1000.0 / 350.0; }

} // namespace

TEST_CASE("a new LFO is one beat long at phase 0, and writes what an LFO wrote before "
          "it had a length") {
  Graph graph;
  const auto& lfo = nodeAt<LfoNode>(graph, graph.addNode<LfoNode>());
  CHECK(lfo.length() == Length::beats(1.0));
  CHECK(lfo.length().unit == Length::Unit::Beats);
  CHECK(lfo.phase() == 0.0);
  // The rate counts cycles in each length: one beat long, 0.25 is a cycle
  // every four beats, the phase the beat times the rate, bit for bit.
  LfoRig quarter(120.0, LfoNode::Wave::Sine, 0.25f, 1.0f);
  LfoRig fourBeats(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  fourBeats.lfo().setLength(Length::beats(4.0));
  const auto trace = quarter.run(64, 30011);
  CHECK(fourBeats.run(64, 30011) == trace);
  checkOnGrid(trace, 0, 30011,
              [](std::uint64_t frame) { return sineAt(frame / 24000.0 * 0.25); });
}

TEST_CASE("in beats, the length is how many beats a cycle takes, and it stays on the "
          "beat through a tempo change") {
  // A dotted half beat, 0.75 of a beat, at 120 beats a minute and then at 90
  // from frame 30000: 24000 frames a beat, then 32000.
  constexpr std::uint64_t kChange = 30000, kLast = 70000;
  const auto beatAt = [](std::uint64_t frame) {
    if (frame < kChange) return frame / 24000.0;
    return kChange / 24000.0 + static_cast<double>(frame - kChange) / 32000.0;
  };
  const std::vector<Change> slower{
      {kChange, [](TimerNode& timer) { timer.setTempo(90.0); }}};
  for (const float rate : {1.0f, 2.0f}) {
    CAPTURE(rate);
    LfoRig rig(120.0, LfoNode::Wave::Sine, rate, 1.0f);
    rig.lfo().setLength(Length::beats(0.75));
    const auto trace = rig.run(64, kLast, slower);
    checkOnGrid(trace, 0, kLast, [&](std::uint64_t frame) {
      return sineAt(beatAt(frame) / 0.75 * rate);
    });
    sameAtEveryBlockSize(
        [&](std::uint32_t block) { return rig.run(block, kLast, slower); });
  }
  // Each length of a musician's list, straight, dotted and triplet.
  for (const double straight : {0.125, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0, 16.0})
    for (const double length : {straight, straight * 1.5, straight * 2.0 / 3.0}) {
      CAPTURE(length);
      LfoRig rig(133.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
      rig.lfo().setLength(Length::beats(length));
      const double perBeat = kRate * 60.0 / 133.0;
      checkOnGrid(rig.run(97, 9001), 0, 9001, [&](std::uint64_t frame) {
        return sineAt(frame / perBeat / length);
      });
    }
}

TEST_CASE("in milliseconds, the length is a cycle's time, and a tempo change does not "
          "alter it") {
  // 350 ms is 16800 frames at 48 kHz, at 120, then 90, then 200 beats a minute.
  constexpr std::uint64_t kSlower = 30000, kFaster = 50000, kLast = 70000;
  const std::vector<Change> tempos{
      {kSlower, [](TimerNode& timer) { timer.setTempo(90.0); }},
      {kFaster, [](TimerNode& timer) { timer.setTempo(200.0); }}};
  for (const float rate : {1.0f, 0.5f}) {
    CAPTURE(rate);
    LfoRig rig(120.0, LfoNode::Wave::Sine, rate, 1.0f);
    rig.lfo().setLength(Length::milliseconds(350.0));
    CHECK(rig.lfo().length().unit == Length::Unit::Milliseconds);
    const auto trace = rig.run(64, kLast, tempos);
    checkOnGrid(trace, 0, kLast,
                [&](std::uint64_t frame) { return sineAt(frame / 16800.0 * rate); });
    sameAtEveryBlockSize(
        [&](std::uint32_t block) { return rig.run(block, kLast, tempos); });
  }
}

TEST_CASE("in milliseconds, Play at a later beat and a seek start the wave where it "
          "would be had the song played from bar 1") {
  // 120 beats a minute: beat 32 is 16 seconds after beat 0, beat 6.5 is 3.25.
  constexpr std::uint64_t kSeek = 20011, kLast = 40000;
  const std::vector<Change> changes{
      {0, [](TimerNode& timer) { timer.setPosition(32.0); }},
      {kSeek, [](TimerNode& timer) { timer.setPosition(6.5); }}};
  LfoRig rig(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  rig.lfo().setLength(Length::milliseconds(350.0));
  const auto trace = rig.run(64, kLast, changes);
  CHECK(rig.starts() == std::vector<std::uint64_t>{0, kSeek});
  checkOnGrid(trace, 0, kSeek, [](std::uint64_t frame) {
    return sineAt(cyclesOf350(16.0 + frame / kRate));
  });
  checkOnGrid(trace, kSeek, kLast, [](std::uint64_t frame) {
    return sineAt(cyclesOf350(3.25 + (frame - kSeek) / kRate));
  });
  sameAtEveryBlockSize(
      [&](std::uint32_t block) { return rig.run(block, kLast, changes); });

  // And the song played from bar 1 is there when it reaches beat 6.5, frame
  // 156000, a grid frame.
  const auto fromBar1 = rig.run(509, 156000 + 9600);
  const auto fromBeat = rig.run(509, 9600, {{0, [](TimerNode& timer) {
                                               timer.setPosition(6.5);
                                             }}});
  for (std::uint64_t frame = 0; frame < 9600; frame += kGrid) {
    CAPTURE(frame);
    CHECK(fromBeat[frame] ==
          doctest::Approx(fromBar1[156000 + frame]).epsilon(1e-6).scale(1.0));
  }
}

TEST_CASE("in milliseconds over a tempo line, Play at a later beat starts the wave where "
          "it would be had the song played from bar 1") {
  // Held at 120 to beat 2, then at 60: beat 4 is 1 + 2 = 3 seconds after beat 0.
  // The timer's own tempo, 133, is not heard.
  const std::vector<Change> fromBeat4{
      {0, [](TimerNode& timer) { timer.setPosition(4.0); }}};
  LfoRig held(133.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  held.loopNode().setTempoLine({{0.0, 120.0, LineShape::Hold},
                                {2.0, 60.0, LineShape::Hold}});
  held.lfo().setLength(Length::milliseconds(350.0));
  checkOnGrid(held.run(64, 30000, fromBeat4), 0, 30000, [](std::uint64_t frame) {
    return sineAt(cyclesOf350(3.0 + frame / kRate));
  });
  sameAtEveryBlockSize(
      [&](std::uint32_t block) { return held.run(block, 20011, fromBeat4); });
  // Played from bar 1, the LFO is at each frame's time.
  checkOnGrid(held.run(97, 200000), 0, 200000,
              [](std::uint64_t frame) { return sineAt(cyclesOf350(frame / kRate)); });

  // A straight ramp from 120 down to 60 over four beats, then held: Play at
  // beat 4 starts where bar 1's frames put beat 4, as the loop node plays the
  // line (framesToBeat).
  const std::vector<LinePoint> ramp{{0.0, 120.0, LineShape::Straight},
                                    {4.0, 60.0, LineShape::Hold}};
  LfoRig ramped(133.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  ramped.loopNode().setTempoLine(ramp);
  ramped.lfo().setLength(Length::milliseconds(350.0));
  const double beat4 = framesToBeat(ramp, 133.0, 4.0, kRate) / kRate;
  // About 4 ln 2 seconds, the ramp's time.
  CHECK(beat4 == doctest::Approx(4.0 * std::log(2.0)).epsilon(1e-3));
  checkOnGrid(ramped.run(64, 30000, fromBeat4), 0, 30000, [&](std::uint64_t frame) {
    return sineAt(cyclesOf350(beat4 + frame / kRate));
  });
}

TEST_CASE("in milliseconds, every pass of a loop starts the wave where it would be had "
          "the song played from bar 1") {
  // A loop from beat 2 to 3.3 at 120: each wrap plays from beat 2, one second
  // after beat 0; a pass is 31200 frames, the first 79200.
  LfoRig rig(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f, {}, {}, 3.3, 2.0);
  rig.lfo().setLength(Length::milliseconds(350.0));
  constexpr std::uint64_t kLast = 79200 + 3 * 31200 + 101;
  const auto trace = rig.run(97, kLast);
  const auto starts = rig.starts();
  REQUIRE(starts == std::vector<std::uint64_t>{0, 79200, 110400, 141600, 172800});
  checkOnGrid(trace, 0, 79200,
              [](std::uint64_t frame) { return sineAt(cyclesOf350(frame / kRate)); });
  for (std::size_t pass = 1; pass < starts.size(); ++pass) {
    CAPTURE(pass);
    const auto from = starts[pass];
    const auto to = std::min<std::uint64_t>(from + 31200, kLast);
    checkOnGrid(trace, from, to, [&](std::uint64_t frame) {
      return sineAt(cyclesOf350(1.0 + (frame - from) / kRate));
    });
  }
  for (std::size_t pass = 2; pass + 1 < starts.size(); ++pass)
    CHECK(std::equal(trace.begin() + 79200, trace.begin() + 110400,
                     trace.begin() + static_cast<std::ptrdiff_t>(starts[pass])));
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, 120011); });
}

TEST_CASE("the phase moves the wave along its cycle, in beats and in milliseconds") {
  const std::vector<std::pair<Length, double>> lengths{
      {Length::beats(1.0), 24000.0},
      {Length::beats(0.5), 12000.0},
      {Length::milliseconds(350.0), 16800.0}};
  for (const auto& each : lengths) {
    const Length length = each.first;
    const double perCycle = each.second; // frames
    for (const double degrees : {0.0, 90.0, 180.0, 270.0, 360.0, 33.3}) {
      CAPTURE(length.amount);
      CAPTURE(degrees);
      LfoRig rig(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
      rig.lfo().setLength(length);
      rig.lfo().setPhase(degrees);
      CHECK(rig.lfo().phase() == degrees);
      const auto trace = rig.run(64, 20000);
      checkOnGrid(trace, 0, 20000, [&](std::uint64_t frame) {
        return sineAt(frame / perCycle + degrees / 360.0);
      });
    }
  }
  // A pan's sway that starts from the left: a sine a quarter turn short of a
  // whole one starts at -1; a square half a turn on starts low.
  LfoRig left(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  left.lfo().setPhase(270.0);
  CHECK(left.run(64, 64)[0] == doctest::Approx(-1.0));
  LfoRig low(120.0, LfoNode::Wave::Square, 1.0f, 1.0f);
  low.lfo().setPhase(180.0);
  const auto square = low.run(64, 24000);
  CHECK(square[0] == -1.0f);
  CHECK(square[12000] == 1.0f);
}

TEST_CASE("a length, a phase or a unit set between blocks is taken from the next block's "
          "first frame, a length without a jump in the wave") {
  // One beat long at 120, then half a beat at 4800, a quarter turn on at
  // 9600, 350 ms at 14400 and a quarter beat at 19200.
  const auto cycles = [](std::uint64_t f) {
    const double frame = static_cast<double>(f);
    if (f < 4800) return frame / 24000;
    if (f < 14400) return 0.2 + (frame - 4800) / 12000;
    if (f < 19200) return 1.0 + (frame - 14400) / 16800;
    return 1.0 + 4800.0 / 16800 + (frame - 19200) / 6000;
  };
  const auto expected = [&](std::uint64_t f) {
    return sineAt(cycles(f) + (f < 9600 ? 0.0 : 0.25));
  };
  LfoRig rig(120.0, LfoNode::Wave::Sine, 1.0f, 1.0f);
  const std::vector<Change> changes{
      {4800, [&](TimerNode&) { rig.lfo().setLength(Length::beats(0.5)); }},
      {9600, [&](TimerNode&) { rig.lfo().setPhase(90.0); }},
      {14400, [&](TimerNode&) { rig.lfo().setLength(Length::milliseconds(350.0)); }},
      {19200, [&](TimerNode&) { rig.lfo().setLength(Length::beats(0.25)); }}};
  const auto reset = [&] {
    rig.lfo().setLength(Length::beats(1.0));
    rig.lfo().setPhase(0.0);
  };
  reset();
  const auto trace = rig.run(100, 24000, changes);
  checkOnGrid(trace, 0, 24000, expected);
  // A length that changes keeps the wave where it was: no jump at 4800,
  // 14400 or 19200; the phase jumps a quarter of a cycle at 9600.
  for (const std::uint64_t at : {4800u, 14400u, 19200u})
    CHECK(std::abs(trace[at] - trace[at - kGrid]) < 0.06f);
  CHECK(trace[9600] == doctest::Approx(expected(9600)));
  sameAtEveryBlockSize([&](std::uint32_t block) {
    reset();
    return rig.run(block, 24000, changes);
  });
}

TEST_CASE("the LFO refuses a length or a phase it cannot take, changing nothing") {
  Graph graph;
  auto& lfo = nodeAt<LfoNode>(graph, graph.addNode<LfoNode>());
  lfo.setLength(Length::milliseconds(350.0));
  lfo.setPhase(45.0);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const double inf = std::numeric_limits<double>::infinity();
  for (const auto& bad :
       {Length::beats(0.0), Length::beats(-1.0), Length::beats(1.0 / 32),
        Length::beats(64.5), Length::beats(nan), Length::beats(inf),
        Length::milliseconds(0.0), Length::milliseconds(9.99),
        Length::milliseconds(60000.5), Length::milliseconds(nan),
        Length::milliseconds(-350.0)}) {
    CAPTURE(bad.amount);
    CHECK_FALSE(LfoNode::validLength(bad));
    CHECK_THROWS_AS(lfo.setLength(bad), std::invalid_argument);
    CHECK(lfo.length() == Length::milliseconds(350.0));
  }
  for (const double bad : {-0.1, 360.1, nan, inf, -inf}) {
    CAPTURE(bad);
    CHECK_FALSE(LfoNode::validPhase(bad));
    CHECK_THROWS_AS(lfo.setPhase(bad), std::invalid_argument);
    CHECK(lfo.phase() == 45.0);
  }
  for (const auto& good : {Length::beats(1.0 / 16), Length::beats(64.0),
                           Length::milliseconds(10.0), Length::milliseconds(60000.0)}) {
    CHECK(LfoNode::validLength(good));
    lfo.setLength(good);
    CHECK(lfo.length() == good);
  }
  for (const double good : {0.0, 360.0, 0.5}) {
    lfo.setPhase(good);
    CHECK(lfo.phase() == good);
  }
}

// --- the envelope follower ---------------------------------------------------------

namespace {

// An envelope follower in a rig, hearing `audio` on `channels` channels.
struct FollowerRig : Rig {
  FollowerRig(std::uint32_t channels,
              std::function<float(std::uint32_t, std::uint64_t)> audio, float depth,
              std::vector<FloatStep> depthSteps = {}, double attack = 10.0,
              double release = 150.0)
      : Rig(120.0, 0.0, 1000.0, false) {
    modulator = graph.addNode<EnvelopeFollowerNode>(channels, attack, release);
    auto& follower = nodeAt<EnvelopeFollowerNode>(graph, modulator);
    graph.connect(loop, transportOut(), modulator, follower.transport());
    const auto source = graph.addNode<AudioSource>(channels, std::move(audio));
    graph.connect(source, nodeAt<AudioSource>(graph, source).out, modulator,
                  follower.in());
    feed(follower.depth(), depth, std::move(depthSteps));
    traceOutput(follower.out());
  }
};

// The envelope the spec describes, frame by frame from `from`, at rest there:
// each frame moves it 1 - e^(-1 / frames) of the way to its magnitude, the
// attack's frames toward a louder one and the release's toward a quieter one.
std::vector<double> envelope(const std::function<double(std::uint64_t)>& magnitude,
                             std::uint64_t from, std::uint64_t to, double attack,
                             double release) {
  const double up = 1 - std::exp(-1 / (attack / 1000 * kRate));
  const double down = 1 - std::exp(-1 / (release / 1000 * kRate));
  std::vector<double> result;
  double level = 0;
  for (auto frame = from; frame < to; ++frame) {
    const double heard = magnitude(frame);
    level += (heard - level) * (heard > level ? up : down);
    result.push_back(level);
  }
  return result;
}

// A burst: 0.8 from frame 1000 to 20000 on its one channel, silence around it.
float burst(std::uint32_t, std::uint64_t frame) {
  return frame >= 1000 && frame < 20000 ? 0.8f : 0.0f;
}

} // namespace

TEST_CASE("the envelope follower rises with its attack and falls with its release, on "
          "the grid, at every block size") {
  constexpr std::uint64_t kLast = 40000;
  for (const auto& [attack, release] :
       std::vector<std::pair<double, double>>{{10, 150}, {1, 500}, {0, 0}}) {
    CAPTURE(attack);
    CAPTURE(release);
    FollowerRig rig(1, burst, 2.0f, {}, attack, release);
    const auto trace = rig.run(64, kLast);
    const auto expected = envelope([](std::uint64_t f) { return burst(0, f); }, 0, kLast,
                                   attack, release);
    checkOnGrid(trace, 0, kLast,
                [&](std::uint64_t frame) { return 2 * expected[frame]; });
    sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, 25013); });
  }
  // By ear: about ten milliseconds after the burst begins, on the grid frame
  // 1488, 489 frames of it heard, the default attack has come about 1 - 1/e of
  // the way.
  FollowerRig rig(1, burst, 1.0f);
  const auto trace = rig.run(64, 2000);
  CHECK(trace[1488] == doctest::Approx(0.8 * (1 - std::exp(-489.0 / 480))).epsilon(1e-4));
  CHECK(trace[1487] == trace[1440]);
  CHECK(trace[960] == 0.0f);
}

TEST_CASE("the envelope follower hears the largest magnitude across channels, a louder "
          "sample as full scale and a non-number as silence") {
  const auto stereo = [](std::uint32_t channel, std::uint64_t frame) {
    if (frame < 3000) return channel == 0 ? 0.2f : -0.6f;
    if (frame < 6000) return channel == 0 ? 3.0f : 0.1f;
    return channel == 0 ? std::numeric_limits<float>::quiet_NaN() : 0.0f;
  };
  FollowerRig rig(2, stereo, 1.0f, {}, 2.0, 30.0);
  const auto trace = rig.run(97, 9000);
  const auto expected = envelope(
      [](std::uint64_t frame) { return frame < 3000 ? 0.6 : frame < 6000 ? 1.0 : 0.0; },
      0, 9000, 2.0, 30.0);
  checkOnGrid(trace, 0, 9000, [&](std::uint64_t frame) { return expected[frame]; });
  CHECK(trace[5952] <= 1.0f);
}

TEST_CASE("the envelope follower starts at rest at each anchor that starts it") {
  constexpr std::uint64_t kSeek = 10007, kLast = 16000;
  FollowerRig rig(1, burst, 1.0f);
  const std::vector<Change> seek{
      {kSeek, [](TimerNode& timer) { timer.setPosition(3.0); }}};
  const auto trace = rig.run(97, kLast, seek);
  const auto magnitude = [](std::uint64_t f) { return double(burst(0, f)); };
  const auto before = envelope(magnitude, 0, kSeek, 10, 150);
  const auto after = envelope(magnitude, kSeek, kLast, 10, 150);
  checkOnGrid(trace, 0, kSeek, [&](std::uint64_t frame) { return before[frame]; });
  checkOnGrid(trace, kSeek, kLast,
              [&](std::uint64_t frame) { return after[frame - kSeek]; });
  // At rest: the first frame after the seek hears one frame of the burst.
  CHECK(trace[kSeek] < 0.01f);
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, kLast, seek); });
}

TEST_CASE("the envelope follower takes a depth step on its own frame and holds while "
          "stopped") {
  constexpr std::uint64_t kStep = 5003, kStop = 8009, kLast = 12000;
  FollowerRig rig(1, burst, 1.0f, {{kStep, -3.0f}});
  const std::vector<Change> stop{{kStop, [](TimerNode& timer) { timer.stop(); }}};
  const auto trace = rig.run(64, kLast, stop);
  const auto expected =
      envelope([](std::uint64_t f) { return double(burst(0, f)); }, 0, kLast, 10, 150);
  CHECK(trace[kStep] == doctest::Approx(-3 * expected[kStep]));
  CHECK(trace[kStep - 1] == doctest::Approx(expected[4992]));
  const auto held = trace[gridAtOrBefore(kStop - 1, 0)];
  for (auto frame = kStop; frame < kLast; ++frame) REQUIRE(trace[frame] == held);
  sameAtEveryBlockSize([&](std::uint32_t block) { return rig.run(block, kLast, stop); });
}

TEST_CASE("the envelope follower refuses a time it cannot take, changing nothing") {
  Graph graph;
  CHECK_THROWS_AS(graph.addNode<EnvelopeFollowerNode>(0u), std::invalid_argument);
  CHECK_THROWS_AS(graph.addNode<EnvelopeFollowerNode>(2u, -1.0), std::invalid_argument);
  CHECK_THROWS_AS(graph.addNode<EnvelopeFollowerNode>(2u, 10.0, 10001.0),
                  std::invalid_argument);
  auto& follower =
      nodeAt<EnvelopeFollowerNode>(graph, graph.addNode<EnvelopeFollowerNode>(2u));
  CHECK(follower.attack() == 10.0);
  CHECK(follower.release() == 150.0);
  CHECK_THROWS_AS(follower.setAttack(std::numeric_limits<double>::quiet_NaN()),
                  std::invalid_argument);
  CHECK_THROWS_AS(follower.setRelease(-0.5), std::invalid_argument);
  CHECK(follower.attack() == 10.0);
  CHECK(follower.release() == 150.0);
  follower.setAttack(0.0);
  follower.setRelease(10000.0);
  CHECK(follower.attack() == 0.0);
  CHECK(follower.release() == 10000.0);
}

// --- the codecs ----------------------------------------------------------------------

namespace {

std::vector<NodeCodec> modulatorClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  for (const auto kinds : {timelineCodecs(), modulatorCodecs()})
    codecs.insert(codecs.end(), kinds.begin(), kinds.end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, modulatorClientCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, modulatorClientCodecs());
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

// `text` with the saved port's numeric type fields replaced.
std::string withPortType(std::string text, PortId port, const std::string& from,
                         const std::string& to) {
  const auto field = "PORT " + std::to_string(port) + " " + from + " ";
  const auto at = text.find(field);
  REQUIRE(at != std::string::npos);
  text.replace(at, field.size(), "PORT " + std::to_string(port) + " " + to + " ");
  return text;
}

// A timer driving an LFO on a falling saw and a follower on three channels at
// 2.5 ms and 1234.5678 ms.
struct ModulatorGraph {
  Workspace workspace;
  NodeId timer = kNoNode, lfo = kNoNode, follower = kNoNode;
  ModulatorGraph() {
    auto& graph = workspace.graph();
    timer = graph.addNode<TimerNode>(133.0);
    lfo = graph.addNode<LfoNode>(LfoNode::Wave::FallingSaw);
    follower = graph.addNode<EnvelopeFollowerNode>(3u, 2.5, 1234.5678);
    const auto transport = nodeAt<TimerNode>(graph, timer).transport();
    graph.connect(timer, transport, lfo, nodeAt<LfoNode>(graph, lfo).transport());
    graph.connect(timer, transport, follower,
                  nodeAt<EnvelopeFollowerNode>(graph, follower).transport());
  }
};

template <class Check>
void refusesAndKeeps(const std::string& changed, Check check) {
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  std::istringstream input(changed);
  CHECK_THROWS_AS(current = openGraph(input, modulatorClientCodecs()),
                  std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  CHECK(nodeAt<ConstFloatNode>(current.graph(), id).constant() == 0.625f);
  check();
}

} // namespace

TEST_CASE("the modulators save their settings, never what they write, and reopen with "
          "their ports") {
  ModulatorGraph authored;
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.lfo) +
                  " \"modular.lfo/1\"\nSETTINGS \"falling-saw\"\nCONTENT \"\"\n") !=
        std::string::npos);
  CHECK(text.find("NODE " + std::to_string(authored.follower) +
                  " \"modular.envelope-follower/1\"\nSETTINGS \"3 2.5 1234.5678\"\n"
                  "CONTENT \"\"\n") != std::string::npos);

  auto reopened = reopen(text);
  auto& graph = reopened.graph();
  const auto& before = authored.workspace.graph();
  for (const auto id : {authored.lfo, authored.follower}) {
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
  CHECK(nodeAt<LfoNode>(graph, authored.lfo).wave() == LfoNode::Wave::FallingSaw);
  const auto& follower = nodeAt<EnvelopeFollowerNode>(graph, authored.follower);
  CHECK(follower.channels() == 3);
  CHECK(follower.attack() == 2.5);
  CHECK(follower.release() == 1234.5678);
  CHECK(saved(reopened) == text);

  // Every wave by its name; a time saved exactly.
  for (const auto wave : kWaves) {
    nodeAt<LfoNode>(authored.workspace.graph(), authored.lfo).setWave(wave);
    auto again = reopen(saved(authored.workspace));
    CHECK(nodeAt<LfoNode>(again.graph(), authored.lfo).wave() == wave);
  }
  nodeAt<EnvelopeFollowerNode>(authored.workspace.graph(), authored.follower)
      .setAttack(0.1 + 0.2);
  auto exact = reopen(saved(authored.workspace));
  CHECK(nodeAt<EnvelopeFollowerNode>(exact.graph(), authored.follower).attack() ==
        0.1 + 0.2);
  CHECK(LfoNode::waveNamed("rising-saw") == LfoNode::Wave::RisingSaw);
  CHECK_FALSE(LfoNode::waveNamed("saw"));
}

TEST_CASE("a reopened LFO and follower play as the authored ones") {
  const auto play = [](Workspace& workspace, const ModulatorGraph& ids) {
    auto& graph = workspace.graph();
    const auto depth = graph.addNode<StepSource>(0.5f);
    const auto rate = graph.addNode<StepSource>(3.0f);
    const auto audio =
        graph.addNode<AudioSource>(3u, [](std::uint32_t c, std::uint64_t f) {
          return static_cast<float>(((f * (c + 3)) % 17)) / 17.0f;
        });
    auto& lfo = nodeAt<LfoNode>(graph, ids.lfo);
    auto& follower = nodeAt<EnvelopeFollowerNode>(graph, ids.follower);
    const auto out = nodeAt<StepSource>(graph, depth).out;
    graph.connect(depth, out, ids.lfo, lfo.depth());
    graph.connect(depth, out, ids.follower, follower.depth());
    graph.connect(rate, nodeAt<StepSource>(graph, rate).out, ids.lfo, lfo.rate());
    graph.connect(audio, nodeAt<AudioSource>(graph, audio).out, ids.follower,
                  follower.in());
    const auto lfoTrace = graph.addNode<Trace>();
    const auto followerTrace = graph.addNode<Trace>();
    graph.connect(ids.lfo, lfo.out(), lfoTrace, nodeAt<Trace>(graph, lfoTrace).in);
    graph.connect(ids.follower, follower.out(), followerTrace,
                  nodeAt<Trace>(graph, followerTrace).in);
    Engine engine(graph, kRate, 97);
    nodeAt<TimerNode>(graph, ids.timer).play();
    runTo(engine, 97, 6001);
    return std::pair{nodeAt<Trace>(graph, lfoTrace).seen,
                     nodeAt<Trace>(graph, followerTrace).seen};
  };
  ModulatorGraph authored;
  auto reopened = reopen(saved(authored.workspace));
  const auto first = play(authored.workspace, authored);
  CHECK(play(reopened, authored) == first);
  CHECK(first.first != std::vector<float>(first.first.size(), 0.0f));
  CHECK(first.second != std::vector<float>(first.second.size(), 0.0f));
}

TEST_CASE("an LFO saves its length and phase as version 2, and one beat long at phase 0 "
          "as version 1") {
  ModulatorGraph authored;
  auto& lfo = nodeAt<LfoNode>(authored.workspace.graph(), authored.lfo);
  const auto record = [&](const std::string& text) {
    const auto at = text.find("NODE " + std::to_string(authored.lfo) + " ");
    REQUIRE(at != std::string::npos);
    return text.substr(at, text.find("CONTENT", at) - at);
  };
  const auto nodeOf = [&](Workspace& workspace) -> const LfoNode& {
    return nodeAt<LfoNode>(workspace.graph(), authored.lfo);
  };
  lfo.setLength(Length::milliseconds(350.0));
  lfo.setPhase(90.0);
  auto text = saved(authored.workspace);
  CHECK(record(text) == "NODE " + std::to_string(authored.lfo) +
                            " \"modular.lfo/2\"\nSETTINGS \"falling-saw ms 350 90\"\n");
  auto reopened = reopen(text);
  CHECK(nodeOf(reopened).wave() == LfoNode::Wave::FallingSaw);
  CHECK(nodeOf(reopened).length() == Length::milliseconds(350.0));
  CHECK(nodeOf(reopened).phase() == 90.0);
  CHECK(saved(reopened) == text);

  // A length and a phase saved exactly.
  lfo.setLength(Length::beats(16.0 * 2.0 / 3.0));
  lfo.setPhase(0.1 + 0.2);
  text = saved(authored.workspace);
  CHECK(record(text).find("\"modular.lfo/2\"\nSETTINGS \"falling-saw beats ") !=
        std::string::npos);
  reopened = reopen(text);
  CHECK(nodeOf(reopened).length() == Length::beats(16.0 * 2.0 / 3.0));
  CHECK(nodeOf(reopened).phase() == 0.1 + 0.2);
  CHECK(saved(reopened) == text);

  // Back to one beat at phase 0, it saves the bytes an LFO saved before.
  lfo.setLength(Length::beats(1.0));
  lfo.setPhase(0.0);
  CHECK(record(saved(authored.workspace)) ==
        "NODE " + std::to_string(authored.lfo) +
            " \"modular.lfo/1\"\nSETTINGS \"falling-saw\"\n");
  lfo.setPhase(45.0);
  CHECK(record(saved(authored.workspace)).find("\"modular.lfo/2\"\nSETTINGS "
                                                "\"falling-saw beats 1 45\"\n") !=
        std::string::npos);
}

TEST_CASE("a reopened LFO in milliseconds at a phase plays as the authored one") {
  const auto play = [](Workspace& workspace, NodeId timer, NodeId id) {
    auto& graph = workspace.graph();
    const auto depth = graph.addNode<StepSource>(0.5f);
    const auto rate = graph.addNode<StepSource>(3.0f);
    auto& lfo = nodeAt<LfoNode>(graph, id);
    graph.connect(depth, nodeAt<StepSource>(graph, depth).out, id, lfo.depth());
    graph.connect(rate, nodeAt<StepSource>(graph, rate).out, id, lfo.rate());
    const auto trace = graph.addNode<Trace>();
    graph.connect(id, lfo.out(), trace, nodeAt<Trace>(graph, trace).in);
    Engine engine(graph, kRate, 97);
    nodeAt<TimerNode>(graph, timer).setPosition(5.5);
    nodeAt<TimerNode>(graph, timer).play();
    runTo(engine, 97, 6001);
    return nodeAt<Trace>(graph, trace).seen;
  };
  ModulatorGraph authored;
  auto& lfo = nodeAt<LfoNode>(authored.workspace.graph(), authored.lfo);
  lfo.setLength(Length::milliseconds(123.25));
  lfo.setPhase(200.0);
  auto reopened = reopen(saved(authored.workspace));
  const auto first = play(authored.workspace, authored.timer, authored.lfo);
  CHECK(play(reopened, authored.timer, authored.lfo) == first);
  // At 133 beats a minute, beat 5.5 is 5.5 * 60 / 133 seconds after beat 0.
  CHECK(first[0] == doctest::Approx(0.5 * expectedSignal(
                                              LfoNode::Wave::FallingSaw,
                                              5.5 * 60 / 133.0 * 3 * 1000 / 123.25 +
                                                  200.0 / 360)));
}

TEST_CASE("the modulators' codecs refuse malformed content and change nothing") {
  ModulatorGraph authored;
  const auto text = saved(authored.workspace);
  for (const auto& settings : {"", "saw", "sine ", "Sine", "sine square", "0"}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(text, authored.lfo, settings), [] {});
  }
  refusesAndKeeps(withContent(text, authored.lfo, "sine", "x"), [] {});
  // Version 1 holds the wave alone.
  refusesAndKeeps(withContent(text, authored.lfo, "sine beats 1 0"), [] {});
  // Version 2: a wave, a unit, a length and a phase the LFO takes, and nothing
  // more.
  nodeAt<LfoNode>(authored.workspace.graph(), authored.lfo).setPhase(30.0);
  const auto second = saved(authored.workspace);
  REQUIRE(second.find("\"modular.lfo/2\"") != std::string::npos);
  CHECK_NOTHROW(reopen(withContent(second, authored.lfo, "square ms 10 360")));
  for (const auto& settings :
       {"", "sine", "sine beats", "sine beats 1", "sine beats 1 0 0", "saw beats 1 0",
        "sine bars 1 0", "sine Beats 1 0", "sine beats 0 0", "sine beats 65 0",
        "sine beats 1/2 0", "sine ms 9 0", "sine ms 60001 0", "sine ms 350ms 0",
        "sine beats nan 0", "sine beats inf 0", "sine beats 1 -1", "sine beats 1 361",
        "sine beats 1 nan", "sine beats 1 x"}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(second, authored.lfo, settings), [] {});
  }
  refusesAndKeeps(withContent(second, authored.lfo, "sine beats 1 30", "x"), [] {});
  for (const auto& settings :
       {"", "3", "3 2.5", "3 2.5 1 4", "0 10 150", "3 -1 150", "3 10 10001", "3 nan 150",
        "3 10 inf", "x 10 150", "3 10ms 150", "-3 10 150"}) {
    CAPTURE(settings);
    refusesAndKeeps(withContent(text, authored.follower, settings), [] {});
  }
  refusesAndKeeps(withContent(text, authored.follower, "3 2.5 1234.5678", "x"), [] {});

  // Ports that are not the node's. Audio "0 0 n", value float "1 3 0", event
  // transport "2 5 0".
  auto& graph = authored.workspace.graph();
  const auto& lfo = nodeAt<LfoNode>(graph, authored.lfo);
  const auto& follower = nodeAt<EnvelopeFollowerNode>(graph, authored.follower);
  for (const auto& [port, from, to] :
       std::vector<std::tuple<PortId, std::string, std::string>>{
           {lfo.transport(), "2 5 0", "2 2 0"}, {lfo.rate(), "1 3 0", "0 0 1"},
           {lfo.depth(), "1 3 0", "1 4 0"}, {lfo.out(), "1 3 0", "2 5 0"},
           {follower.transport(), "2 5 0", "1 3 0"}, {follower.in(), "0 0 3", "0 0 2"},
           {follower.depth(), "1 3 0", "2 2 0"}, {follower.out(), "1 3 0", "0 0 1"}}) {
    CAPTURE(port);
    refusesAndKeeps(withPortType(text, port, from, to), [] {});
  }
  // A channel count other than its input's.
  refusesAndKeeps(withContent(text, authored.follower, "2 2.5 1234.5678"), [] {});

  // Saved without the codecs, the nodes are refused.
  std::ostringstream plain;
  CHECK_THROWS_AS(saveGraph(authored.workspace, plain, primitiveCodecs()),
                  std::invalid_argument);
}
