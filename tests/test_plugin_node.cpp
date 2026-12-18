#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "PluginFixtures.h"
#include "modular/Engine.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/PluginNode.h"

// The plugin node, tested on Modular's own fixture plugins (tests/fixtures/plugins/).
// Their output is a formula of the frames they are handed, so every expected sample
// here is worked out from that formula, never by asking a plugin. Frames are odd or
// prime, so nothing lines up with a block by chance, and every sound case runs at each
// of kBlockSizes.

using namespace modular;
using namespace modular::nodes;
using modular::test::FixtureResolver;

namespace {

const std::vector<std::uint32_t> kBlockSizes = {1, 7, 64, 97, 509, 512};

struct Timed {
  std::uint64_t frame;
  MidiMsg message;
};

MidiMsg noteOn(int key, int velocity, int channel = 0) {
  return {static_cast<std::uint8_t>(0x90 | channel), static_cast<std::uint8_t>(key),
          static_cast<std::uint8_t>(velocity)};
}

MidiMsg noteOff(int key, int channel = 0) {
  return {static_cast<std::uint8_t>(0x80 | channel), static_cast<std::uint8_t>(key), 0};
}

// MIDI at exact stream frames, in the order listed.
class MidiAt : public Node {
public:
  MidiAt(Graph& graph, std::vector<Timed> events) : Node(graph), events_(std::move(events)) {
    out = addOutput(PortType::event(subtype::Midi), "midi");
  }
  void process(ProcessContext& ctx) override {
    for (const auto& event : events_)
      if (event.frame >= ctx.blockStartFrame() &&
          event.frame < ctx.blockStartFrame() + ctx.numFrames())
        ctx.eventsOut(out).push(Event::make(
            static_cast<std::uint32_t>(event.frame - ctx.blockStartFrame()), event.message));
  }
  PortId out;

private:
  std::vector<Timed> events_;
};

// A float value: `first` from the start, then each step's value from its stream frame.
struct Step {
  std::uint64_t frame;
  float value;
};

class ValuesAt : public Node {
public:
  ValuesAt(Graph& graph, float first, std::vector<Step> steps)
      : Node(graph), first_(first), steps_(std::move(steps)) {
    out = addOutput(PortType::value(subtype::Float), "value");
  }
  void process(ProcessContext& ctx) override {
    const auto start = ctx.blockStartFrame();
    float now = first_;
    for (const auto& step : steps_)
      if (step.frame <= start) now = step.value;
    auto& slot = ctx.valueOut(out);
    slot.set(now);
    for (const auto& step : steps_)
      if (step.frame > start && step.frame < start + ctx.numFrames())
        slot.step(static_cast<std::uint32_t>(step.frame - start), step.value);
  }
  PortId out;

private:
  float first_;
  std::vector<Step> steps_;
};

// A known signal on two channels, a different one on each, every value an exact float.
float signal(std::uint32_t channel, std::uint64_t frame) {
  return channel == 0 ? static_cast<float>(static_cast<int>(frame * 37 % 101) - 50) / 64
                      : static_cast<float>(static_cast<int>(frame * 53 % 97) - 48) / 64;
}

class Signal : public Node {
public:
  Signal(Graph& graph, std::uint32_t channels) : Node(graph), channels_(channels) {
    out = addOutput(PortType::audio(channels), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto view = ctx.audioOut(out);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
        view.channels[c][i] = signal(c, ctx.blockStartFrame() + i);
  }
  PortId out;

private:
  std::uint32_t channels_;
};

// A sibling that always plays: 0.5 on one channel.
class Steady : public Node {
public:
  explicit Steady(Graph& graph) : Node(graph) { out = addOutput(PortType::audio(1), "out"); }
  void process(ProcessContext& ctx) override {
    std::fill_n(ctx.audioOut(out).channels[0], ctx.numFrames(), 0.5f);
  }
  PortId out;
};

struct Stereo {
  std::vector<float> left, right;
};

// A plugin node feeding a capture, beside a steady sibling with its own capture, with
// whatever sources a test wires to it. Each run is a fresh Engine on the same graph.
class Rig {
public:
  Rig(const PluginResolver& resolver, PluginSetup setup) {
    plugin_ = graph_.addNode<PluginNode>(resolver, std::move(setup));
    sink_ = graph_.addNode<CaptureSinkNode>(node().channels());
    graph_.connect(plugin_, node().out(), sink_, capture(sink_).in());
    const auto steady = graph_.addNode<Steady>();
    sibling_ = graph_.addNode<CaptureSinkNode>(1);
    graph_.connect(steady, static_cast<Steady&>(graph_.node(steady)).out, sibling_,
                   capture(sibling_).in());
  }

  PluginNode& node() { return static_cast<PluginNode&>(graph_.node(plugin_)); }
  Graph& graph() { return graph_; }
  NodeId id() const { return plugin_; }

  Rig& midi(std::vector<Timed> events) {
    std::stable_sort(events.begin(), events.end(),
                     [](const Timed& a, const Timed& b) { return a.frame < b.frame; });
    const auto source = graph_.addNode<MidiAt>(std::move(events));
    graph_.connect(source, static_cast<MidiAt&>(graph_.node(source)).out, plugin_,
                   node().midiIn());
    return *this;
  }

  Rig& value(PortId input, float first, std::vector<Step> steps = {}) {
    const auto source = graph_.addNode<ValuesAt>(first, std::move(steps));
    graph_.connect(source, static_cast<ValuesAt&>(graph_.node(source)).out, plugin_, input);
    return *this;
  }

  Rig& audio() {
    const auto source = graph_.addNode<Signal>(node().channels());
    graph_.connect(source, static_cast<Signal&>(graph_.node(source)).out, plugin_,
                   node().audioIn());
    return *this;
  }

  Stereo run(std::uint64_t frames, std::uint32_t block = 512, double rate = 48000) {
    const auto from = capture(sink_).samples().size();
    siblingFrom_ = capture(sibling_).samples().size();
    Engine engine(graph_, rate, block);
    while (engine.streamTime() < frames)
      engine.process(
          static_cast<std::uint32_t>(std::min<std::uint64_t>(block, frames - engine.streamTime())));
    Stereo result;
    const auto& samples = capture(sink_).samples();
    const auto channels = node().channels();
    for (std::size_t i = from; i + channels - 1 < samples.size(); i += channels) {
      result.left.push_back(samples[i]);
      result.right.push_back(samples[i + channels - 1]);
    }
    return result;
  }

  // What the sibling played in the last run.
  std::vector<float> sibling() {
    const auto& samples = capture(sibling_).samples();
    return {samples.begin() + static_cast<std::ptrdiff_t>(siblingFrom_), samples.end()};
  }

private:
  CaptureSinkNode& capture(NodeId id) {
    return static_cast<CaptureSinkNode&>(graph_.node(id));
  }

  Graph graph_;
  NodeId plugin_ = kNoNode, sink_ = kNoNode, sibling_ = kNoNode;
  std::size_t siblingFrom_ = 0;
};

// A note Test Synth plays: its frames, key and velocity.
struct Played {
  std::uint64_t on, off;
  int key, velocity;
};

std::vector<Timed> midiFor(const std::vector<Played>& notes) {
  std::vector<Timed> midi;
  for (const auto& note : notes) {
    midi.push_back({note.on, noteOn(note.key, note.velocity)});
    midi.push_back({note.off, noteOff(note.key)});
  }
  return midi;
}

// Test Synth's params at a frame, normalized, as tests/fixtures/plugins/TestSynth.cpp
// names them; the defaults until a test says otherwise.
struct Knobs {
  double level = 1, sustain = 0, mod = 0, volume = 1, pan = 0.5, expression = 1,
         bend = 0.5, pressure = 0;
};

// Test Synth's documented output for notes held from `on` to `off` (no sustain), at a
// frame's knobs. No test sounds more than two notes at once, so the order the plugin
// adds them in cannot change a bit.
template <class KnobsAt>
Stereo synth(const std::vector<Played>& notes, std::uint64_t frames, KnobsAt knobsAt,
             double rate = 48000) {
  Stereo out{std::vector<float>(frames), std::vector<float>(frames)};
  for (std::uint64_t i = 0; i < frames; ++i) {
    double sum = 0;
    for (const auto& note : notes) {
      if (i < note.on || i >= note.off) continue;
      const double level = (note.velocity / 127.0f) * 0.25;
      const double f = 440.0 * std::pow(2.0, (note.key - 69) / 12.0);
      const double step = 2.0 * 3.141592653589793 * f / rate;
      sum += level * std::sin(step * static_cast<double>(i - note.on));
    }
    const Knobs k = knobsAt(i);
    const double gain = k.level * k.volume * k.expression * (1 - k.mod / 2) *
                        (1 - k.pressure / 4) * (0.5 + k.bend);
    out.left[i] = static_cast<float>(gain * std::min(1.0, 2 * (1 - k.pan)) * sum);
    out.right[i] = static_cast<float>(gain * std::min(1.0, 2 * k.pan) * sum);
  }
  return out;
}

Stereo synth(const std::vector<Played>& notes, std::uint64_t frames) {
  return synth(notes, frames, [](std::uint64_t) { return Knobs{}; });
}

bool silent(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 0.0f; });
}

PluginSetup setupOf(const FixtureResolver& fixtures, std::string_view name) {
  PluginSetup setup;
  setup.reference = fixtures.reference(name);
  return setup;
}

// Six notes over 6000 frames at odd and prime frames: two overlapping, one ending on
// the frame the next begins, one held to the end.
const std::vector<Played> kTune = {
    {101, 1499, 69, 100}, {863, 2203, 76, 64},  {1499, 2711, 64, 127},
    {2711, 3307, 72, 1},  {3301, 4999, 57, 90}, {4421, 6000, 81, 33}};

} // namespace

TEST_CASE("Test Synth loads by its class id and plays its formula at every block size") {
  const FixtureResolver fixtures;
  const auto want = synth(kTune, 6000);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(kTune));
    REQUIRE(rig.node().loaded());
    CHECK(rig.node().warnings().empty());
    const auto got = rig.run(6000, block);
    REQUIRE(got.left.size() == 6000);
    CHECK(got.left == want.left);
    CHECK(got.right == want.right);
    CHECK(rig.node().droppedEvents() == 0);
  }
}
