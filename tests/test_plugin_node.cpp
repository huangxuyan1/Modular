#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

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
  MidiAt(Graph& graph, std::vector<Timed> events)
      : Node(graph), events_(std::move(events)) {
    out = addOutput(PortType::event(subtype::Midi), "midi");
  }
  void process(ProcessContext& ctx) override {
    for (const auto& event : events_)
      if (event.frame >= ctx.blockStartFrame() &&
          event.frame < ctx.blockStartFrame() + ctx.numFrames())
        ctx.eventsOut(out).push(
            Event::make(static_cast<std::uint32_t>(event.frame - ctx.blockStartFrame()),
                        event.message));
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
  explicit Steady(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(1), "out");
  }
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
    graph_.connect(source, static_cast<ValuesAt&>(graph_.node(source)).out, plugin_,
                   input);
    return *this;
  }

  Rig& audio() {
    const auto source = graph_.addNode<Signal>(node().channels());
    graph_.connect(source, static_cast<Signal&>(graph_.node(source)).out, plugin_,
                   node().audioIn());
    return *this;
  }

  Stereo run(std::uint64_t frames, std::uint32_t block = 512, double rate = 48000) {
    const auto from = captured().left.size();
    siblingFrom_ = capture(sibling_).samples().size();
    Engine engine(graph_, rate, block);
    while (engine.streamTime() < frames)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, frames - engine.streamTime())));
    auto all = captured();
    const auto skip = static_cast<std::ptrdiff_t>(from);
    all.left.erase(all.left.begin(), all.left.begin() + skip);
    all.right.erase(all.right.begin(), all.right.begin() + skip);
    return all;
  }

  // Everything the node played in every run so far; a mono node's on both sides.
  Stereo captured() {
    Stereo result;
    const auto& samples = capture(sink_).samples();
    const auto channels = node().channels();
    for (std::size_t i = 0; i + channels - 1 < samples.size(); i += channels) {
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

// Runs an Engine in blocks of `block` frames until stream frame `to`, the last block cut
// short to land there, so a test can act between two blocks at a frame of its choosing.
void runTo(Engine& engine, std::uint32_t block, std::uint64_t to) {
  while (engine.streamTime() < to)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, to - engine.streamTime())));
}

std::vector<float> slice(const std::vector<float>& samples, std::size_t from,
                         std::size_t to) {
  return {samples.begin() + static_cast<std::ptrdiff_t>(from),
          samples.begin() + static_cast<std::ptrdiff_t>(to)};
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

TEST_CASE("an instrument's ports are notes, the seven controls and its sound") {
  const FixtureResolver fixtures;
  Graph graph;
  auto& node = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"))));
  CHECK(node.kind() == PluginKind::kInstrument);
  const auto ins = node.inputs();
  const std::vector<std::string> names = {"midi", "sustain", "mod-wheel", "volume", "pan",
                                          "expression", "pitch-bend", "pressure"};
  REQUIRE(ins.size() == names.size());
  for (std::size_t i = 0; i < names.size(); ++i) CHECK(ins[i].name == names[i]);
  CHECK(ins[0].type == PortType::event(subtype::Midi));
  for (std::size_t i = 1; i < ins.size(); ++i)
    CHECK(ins[i].type == PortType::value(subtype::Float));
  CHECK(node.controlIn(InstrumentControl::kPan) == ins[4].id);
  CHECK(node.audioIn() == kNoPort);
  REQUIRE(node.outputs().size() == 1);
  CHECK(node.outputs()[0].name == "out");
  CHECK(node.outputs()[0].type == PortType::audio(2));
}

TEST_CASE("an effect's ports are its sound in and out, with no side-chain port") {
  const FixtureResolver fixtures;
  Graph graph;
  auto& node = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"))));
  CHECK(node.kind() == PluginKind::kEffect);
  REQUIRE(node.inputs().size() == 1); // Test Gain's side-chain bus has none
  CHECK(node.inputs()[0].name == "in");
  CHECK(node.inputs()[0].type == PortType::audio(2));
  CHECK(node.midiIn() == kNoPort);
  CHECK(node.controlIn(InstrumentControl::kVolume) == kNoPort);
  REQUIRE(node.outputs().size() == 1);
  CHECK(node.outputs()[0].type == PortType::audio(2));
}

TEST_CASE("the output is silent before the first note-on and after the last note-off") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{211, 1009, 60, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    const auto got = rig.run(1500, block);
    CHECK(silent({got.left.begin(), got.left.begin() + 212})); // sin(0) at the note-on
    CHECK(got.left[212] != 0.0f);
    CHECK(got.left[1008] != 0.0f);
    CHECK(silent({got.left.begin() + 1009, got.left.end()}));
  }
}

TEST_CASE("controllers, pressure, the bend and program changes in its MIDI do nothing") {
  // A controller reaches an instrument through its control inputs alone (N6), so CC 7,
  // which Test Synth maps to its volume, does nothing on the MIDI input.
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  auto midi = midiFor(note);
  midi.insert(midi.end(), {{499, {0xb0, 7, 20}}, {503, {0xb0, 64, 127}},
                           {509, {0xe0, 0, 0}}, {521, {0xd0, 100, 0}},
                           {523, {0xc0, 5, 0}}, {541, {0xb1, 1, 90}}});
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midi);
    CHECK(rig.run(1000, block).left == synth(note, 1000).left);
  }
}

TEST_CASE("a volume step lands on its frame with the old volume up to the frame before") {
  // The volume input reaches Test Synth's CC 7 param, which reads its points as lines:
  // a host that sent only the new value would ramp the volume over the frames before.
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const std::uint64_t at : {1009ULL, 1024ULL, 1ULL, 0ULL})
    for (const auto block : kBlockSizes) {
      CAPTURE(at);
      CAPTURE(block);
      Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
      rig.midi(midiFor(note));
      rig.value(rig.node().controlIn(InstrumentControl::kVolume), 127, {{at, 64}});
      const auto got = rig.run(2000, block);
      const auto want = synth(note, 2000, [at](std::uint64_t i) {
        Knobs k;
        k.volume = i < at ? 1.0 : 64 / 127.0;
        return k;
      });
      CHECK(got.left == want.left);
    }
}

TEST_CASE("of two steps on one frame the later holds and earlier frames keep theirs") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    rig.value(rig.node().controlIn(InstrumentControl::kVolume), 127,
              {{499, 100}, {499, 30}, {701, 90}});
    CHECK(rig.run(1000, block).left == synth(note, 1000, [](std::uint64_t i) {
            Knobs k;
            k.volume = i < 499 ? 1.0 : i < 701 ? 30 / 127.0 : 90 / 127.0;
            return k;
          }).left);
  }
}

TEST_CASE("every step of a sweep within one block lands on its frame") {
  // Far more points than a queue keeps unless the host makes room, in one block.
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  std::vector<Step> sweep;
  for (std::uint64_t frame = 601; frame < 1001; frame += 2)
    sweep.push_back({frame, static_cast<float>((frame - 601) / 4 % 128)});
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    rig.value(rig.node().controlIn(InstrumentControl::kVolume), 127, sweep);
    const auto got = rig.run(1100, block);
    CHECK(rig.node().droppedEvents() == 0);
    CHECK(got.left == synth(note, 1100, [](std::uint64_t i) {
            Knobs k;
            if (i >= 601)
              k.volume = static_cast<double>((std::min<std::uint64_t>(i, 999) - 601) / 2 *
                                             2 / 4 % 128) / 127.0;
            return k;
          }).left);
  }
}

TEST_CASE("each instrument control reaches the param the plugin maps its controller to") {
  // Test Synth maps CC 1, 7, 10, 11, the bend and channel pressure to params it hides,
  // each a factor of its gain (tests/fixtures/plugins/TestSynth.cpp). The controls'
  // values are a soundfont's: 0 to 127, and -8192 to 8191 for the bend, whose ends
  // are 0 and 1 and whose centre is exactly 0.5.
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{5, 1990, 64, 101}};
  struct Case {
    InstrumentControl control;
    float from, to;
    Knobs before, after;
  };
  const auto knobs = [](auto set) {
    Knobs k;
    set(k);
    return k;
  };
  const std::vector<Case> cases = {
      {InstrumentControl::kModWheel, 0, 127, {}, knobs([](Knobs& k) { k.mod = 1; })},
      {InstrumentControl::kVolume, 127, 32, {},
       knobs([](Knobs& k) { k.volume = 32 / 127.0; })},
      {InstrumentControl::kPan, 64, 0, knobs([](Knobs& k) { k.pan = 64 / 127.0; }),
       knobs([](Knobs& k) { k.pan = 0; })},
      {InstrumentControl::kExpression, 127, 96, {},
       knobs([](Knobs& k) { k.expression = 96 / 127.0; })},
      {InstrumentControl::kPitchBend, 0, -8192, {}, knobs([](Knobs& k) { k.bend = 0; })},
      {InstrumentControl::kPitchBend, 0, 8191, {}, knobs([](Knobs& k) { k.bend = 1; })},
      {InstrumentControl::kPressure, 0, 127, {}, knobs([](Knobs& k) { k.pressure = 1; })},
  };
  for (const auto& c : cases)
    for (const auto block : kBlockSizes) {
      CAPTURE(static_cast<int>(c.control));
      CAPTURE(c.to);
      CAPTURE(block);
      Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
      rig.midi(midiFor(note));
      rig.value(rig.node().controlIn(c.control), c.from, {{997, c.to}});
      const auto got = rig.run(2000, block);
      const auto want = synth(note, 2000, [&c](std::uint64_t i) {
        return i < 997 ? c.before : c.after;
      });
      CHECK(got.left == want.left);
      CHECK(got.right == want.right);
    }
}

TEST_CASE("the sustain control holds note-offs until it goes off") {
  // Test Synth holds a note whose note-off comes while its CC 64 param is on, and ends
  // every held note on the frame it goes off.
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor({{11, 401, 69, 127}, {13, 1301, 76, 127}}));
    rig.value(rig.node().controlIn(InstrumentControl::kSustain), 0, {{307, 1}, {907, 0}});
    // The first note's off at 401 comes under the sustain, so it ends at 907; the
    // second's comes after, at 1301.
    CHECK(rig.run(1500, block).left ==
          synth({{11, 907, 69, 127}, {13, 1301, 76, 127}}, 1500).left);
  }
}

TEST_CASE("a second Engine on the same graph renders what the first did") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (std::size_t b = 0; b < kBlockSizes.size(); ++b) {
    const auto block = kBlockSizes[b], other = kBlockSizes[(b + 1) % kBlockSizes.size()];
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    rig.value(rig.node().controlIn(InstrumentControl::kVolume), 127, {{499, 10}});
    const auto first = rig.run(1000, block);
    const auto second = rig.run(1000, other);
    CHECK(first.left[498] == synth(note, 1000).left[498]);
    CHECK(second.left == first.left);
  }
}

namespace {

// Calls one of Fixture.h's hooks in a fixture bundle the node loaded: the library is
// loaded again by its path, which finds the one in use.
template <class... Args>
void hook(const FixtureResolver& fixtures, const char* bundle, const char* name,
          Args... args) {
  const auto library =
      fixtures.bundle(bundle) / "Contents" / "x86_64-win" / bundle;
  HMODULE module = LoadLibraryW(library.c_str());
  REQUIRE(module != nullptr);
  using Hook = void (*)(Args...);
  const auto call =
      reinterpret_cast<Hook>(reinterpret_cast<void*>(GetProcAddress(module, name)));
  REQUIRE(call != nullptr);
  call(args...);
  FreeLibrary(module);
}

constexpr PluginParamId kLevel = 1, kVolumeParam = 4; // Test Synth's
constexpr PluginParamId kGain = 1, kBypass = 2;       // Test Gain's
constexpr PluginParamId kLong = 1;                    // Test Delay's

} // namespace

TEST_CASE("the params are the automatable ones, with their defaults, values and text") {
  const FixtureResolver fixtures;
  Graph graph;
  auto& synthNode = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"))));
  // Its seven controllers' params are hidden, as real plugins keep them.
  const auto synthParams = synthNode.params();
  REQUIRE(synthParams.size() == 1);
  CHECK(synthParams[0].id == kLevel);
  CHECK(synthParams[0].name == "Level");
  CHECK(synthParams[0].defaultValue == 1.0);
  CHECK_FALSE(synthParams[0].bypass);
  CHECK(synthNode.paramValue(kLevel) == 1.0);
  CHECK_FALSE(synthNode.bypassParam());

  auto& gain = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"))));
  const auto gainParams = gain.params();
  REQUIRE(gainParams.size() == 2);
  CHECK(gainParams[0].name == "Gain");
  CHECK(gainParams[0].defaultValue == 0.5);
  CHECK(gainParams[1].name == "Bypass");
  CHECK(gainParams[1].bypass);
  CHECK(gain.bypassParam() == kBypass);
  CHECK_FALSE(gain.openOwnWindow(nullptr)); // it has no window of its own
  // The plugin's own words for a value.
  CHECK(gain.paramText(kGain, 0.25) == "-6.0 dB");
  CHECK(gain.paramText(kGain, 0) == "-inf dB");
  CHECK(gain.paramText(99, 0.5).empty());
  CHECK_FALSE(gain.paramValue(99));
}

TEST_CASE("a param input steps its param on its frame, at frame 0 the new value alone") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    const PortId level = rig.node().addParamInput(kLevel);
    CHECK(rig.node().paramInput(kLevel) == level);
    CHECK(rig.node().paramOf(level) == kLevel);
    CHECK(rig.node().inputs().back().name == "Level");
    rig.midi(midiFor(note));
    rig.value(level, 0.25f, {{613, 0.75f}, {1301, 0.5f}, {1302, 2.0f}});
    const auto got = rig.run(1500, block);
    // Clamped to 1 from 1302.
    CHECK(got.left == synth(note, 1500, [](std::uint64_t i) {
            Knobs k;
            k.level = i < 613 ? 0.25 : i < 1301 ? 0.75 : i < 1302 ? 0.5 : 1.0;
            return k;
          }).left);
  }
}

TEST_CASE("a param input with nothing wired leaves its param as it is") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 900, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.node().addParamInput(kLevel);
    rig.node().setParam(kLevel, 0.5);
    rig.midi(midiFor(note));
    CHECK(rig.run(1000, block).left == synth(note, 1000, [](std::uint64_t) {
            Knobs k;
            k.level = 0.5;
            return k;
          }).left);
  }
}

TEST_CASE("param inputs are added and removed while authoring, and a removal undone") {
  const FixtureResolver fixtures;
  Graph graph;
  const NodeId id = graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"));
  auto& node = static_cast<PluginNode&>(graph.node(id));
  const PortId gain = node.addParamInput(kGain);
  const PortId bypass = node.addParamInput(kBypass);
  CHECK(node.paramInputs() == std::vector<PluginParamId>{kGain, kBypass});
  CHECK_THROWS_WITH_AS(node.addParamInput(kGain), "plugin: Gain already has an input",
                       std::invalid_argument);
  CHECK_THROWS_WITH_AS(node.addParamInput(99), "plugin: Test Gain has no param 99",
                       std::invalid_argument);

  const auto removed = graph.removePort(id, gain);
  CHECK(node.paramInputs() == std::vector<PluginParamId>{kBypass});
  CHECK(node.paramInput(kGain) == kNoPort);
  CHECK_FALSE(node.paramOf(gain));
  graph.reinsertPort(id, removed);
  CHECK(node.paramInputs() == std::vector<PluginParamId>{kGain, kBypass});
  CHECK(node.paramInput(kGain) == gain);
  CHECK(node.paramInput(kBypass) == bypass);
}

TEST_CASE("a param with no input keeps the value set, heard from the next block") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    rig.node().setParam(kLevel, 0.25);
    CHECK(rig.node().paramValue(kLevel) == 0.25);
    CHECK(rig.node().setValues().at(kLevel) == 0.25);
    // Set before the run, it is heard from the run's first frame.
    CHECK(rig.run(700, block).left == synth(note, 700, [](std::uint64_t) {
            Knobs k;
            k.level = 0.25;
            return k;
          }).left);
  }

  // Set between two blocks of a run, at frame 679, it is heard from there.
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    Engine engine(rig.graph(), 48000, block);
    runTo(engine, block, 679);
    rig.node().setParam(kLevel, 2.0); // clamped to 1
    rig.node().setParam(kLevel, 0.5);
    runTo(engine, block, 1500);
    CHECK(rig.node().paramValue(kLevel) == 0.5);
    CHECK(rig.captured().left == synth(note, 1500, [](std::uint64_t i) {
            Knobs k;
            k.level = i < 679 ? 1.0 : 0.5;
            return k;
          }).left);
  }
}

TEST_CASE("the plugin's own edits are reported, the last touched kept and heard") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    std::vector<PluginEdit> edits;
    rig.node().onEdit([&edits](const PluginEdit& edit) { edits.push_back(edit); });
    CHECK_FALSE(rig.node().lastTouched());

    // A person turns Level to 0.375 in the plugin's own window.
    hook(fixtures, "TestSynth.vst3", "ModularFixtureTouch", 1u, 0.375);
    REQUIRE(edits.size() == 3);
    CHECK(edits[0].kind == PluginEdit::Kind::kBegin);
    CHECK(edits[0].param == kLevel);
    CHECK(edits[1].kind == PluginEdit::Kind::kValue);
    CHECK(edits[1].value == 0.375);
    CHECK(edits[2].kind == PluginEdit::Kind::kEnd);
    CHECK(rig.node().editsUnderWay().empty()); // begun and ended
    CHECK(rig.node().lastTouched() == kLevel);
    CHECK(rig.node().paramValue(kLevel) == 0.375);
    CHECK(rig.node().setValues().empty()); // the plugin's own, not set by the host
    // Its processor hears it from the next block.
    CHECK(rig.run(500, block).left == synth(note, 500, [](std::uint64_t) {
            Knobs k;
            k.level = 0.375;
            return k;
          }).left);

    // A change that is no param.
    hook(fixtures, "TestSynth.vst3", "ModularFixtureChanged");
    REQUIRE(edits.size() == 4);
    CHECK(edits[3].kind == PluginEdit::Kind::kChanged);
  }
}

TEST_CASE("an edit an app's window makes moves the plugin as its own window's do") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    std::vector<PluginEdit> edits;
    rig.node().onEdit([&edits](const PluginEdit& edit) { edits.push_back(edit); });

    // A slider of the generic window, dragged past its end and back to 0.375.
    rig.node().edit({PluginEdit::Kind::kBegin, kLevel, 0});
    CHECK(rig.node().lastTouched() == kLevel);
    CHECK(rig.node().editsUnderWay().empty()); // the plugin's own alone, not an app's
    rig.node().edit({PluginEdit::Kind::kValue, kLevel, 1.5});
    CHECK(rig.node().paramValue(kLevel) == 1.0); // clamped, in its controls at once
    rig.node().edit({PluginEdit::Kind::kValue, kLevel, 0.375});
    rig.node().edit({PluginEdit::Kind::kEnd, kLevel, 0});
    REQUIRE(edits.size() == 4);
    CHECK(edits[0].kind == PluginEdit::Kind::kBegin);
    CHECK(edits[1].kind == PluginEdit::Kind::kValue);
    CHECK(edits[1].value == 1.0); // reported as the plugin took it
    CHECK(edits[2].value == 0.375);
    CHECK(edits[3].kind == PluginEdit::Kind::kEnd);
    CHECK(edits[3].param == kLevel);
    CHECK(rig.node().paramValue(kLevel) == 0.375);
    CHECK(rig.node().setValues().empty()); // an edit, as the plugin's own window's
    // Its processor hears the last value from the next block.
    CHECK(rig.run(500, block).left == synth(note, 500, [](std::uint64_t) {
            Knobs k;
            k.level = 0.375;
            return k;
          }).left);
    rig.node().edit({PluginEdit::Kind::kChanged, 0, 0});
    REQUIRE(edits.size() == 5);
    CHECK(edits[4].kind == PluginEdit::Kind::kChanged);
  }

  // Made between two blocks of a run, at frame 683, it is heard from there.
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    Engine engine(rig.graph(), 48000, block);
    runTo(engine, block, 683);
    rig.node().edit({PluginEdit::Kind::kBegin, kLevel, 0});
    rig.node().edit({PluginEdit::Kind::kValue, kLevel, 0.75});
    rig.node().edit({PluginEdit::Kind::kEnd, kLevel, 0});
    runTo(engine, block, 1500);
    CHECK(rig.captured().left == synth(note, 1500, [](std::uint64_t i) {
            Knobs k;
            k.level = i < 683 ? 1.0 : 0.75;
            return k;
          }).left);
  }

  Graph graph;
  auto& node = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"))));
  CHECK(node.thread() == std::this_thread::get_id());
  CHECK_THROWS_WITH_AS(node.edit({PluginEdit::Kind::kBegin, 99, 0}),
                       "plugin: Test Gain has no param 99", std::invalid_argument);
  CHECK_THROWS_AS(node.edit({PluginEdit::Kind::kValue, 99, 0.5}), std::invalid_argument);
  // An end is never refused: a restart may have taken its param away mid-drag.
  std::vector<PluginEdit> ends;
  node.onEdit([&ends](const PluginEdit& edit) { ends.push_back(edit); });
  CHECK_NOTHROW(node.edit({PluginEdit::Kind::kEnd, 99, 0}));
  REQUIRE(ends.size() == 1);
  CHECK(ends[0].param == 99);
  CHECK_THROWS_WITH_AS(node.edit({PluginEdit::Kind::kValue, kGain, std::nan("")}),
                       "plugin: a param's value is a number", std::invalid_argument);
  CHECK(node.paramValue(kGain) == 0.5);
  CHECK_FALSE(node.lastTouched());

  FixtureResolver without;
  auto setup = setupOf(without, "Test Gain");
  setup.kind = PluginKind::kEffect;
  without.remove(setup.reference.classId);
  auto& missing =
      static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(without, setup)));
  CHECK_THROWS_WITH_AS(missing.edit({PluginEdit::Kind::kChanged, 0, 0}),
                       "plugin: cannot find Test Gain (Modular Tests 1.0.0)",
                       std::invalid_argument);
}

namespace {

// The bytes of a .vstpreset's header and chunk list, read as the VST3 SDK lays them
// out: "VST3", a version, the class id in 32 ASCII characters, the chunk list's
// offset, then at that offset "List", a count, and per chunk its id, offset and size.
struct Preset {
  std::string classId;
  std::map<std::string, std::vector<std::uint8_t>> chunks;
};

template <class T>
T readAt(const std::vector<std::uint8_t>& bytes, std::size_t at) {
  REQUIRE(at + sizeof(T) <= bytes.size());
  T value{};
  std::memcpy(&value, bytes.data() + at, sizeof(T));
  return value;
}

Preset readPreset(const std::vector<std::uint8_t>& bytes) {
  REQUIRE(bytes.size() >= 48);
  CHECK(std::string(bytes.begin(), bytes.begin() + 4) == "VST3");
  CHECK(readAt<std::int32_t>(bytes, 4) == 1);
  Preset preset;
  preset.classId.assign(bytes.begin() + 8, bytes.begin() + 40);
  const auto list = static_cast<std::size_t>(readAt<std::int64_t>(bytes, 40));
  REQUIRE(list + 8 <= bytes.size());
  CHECK(std::string(bytes.begin() + list, bytes.begin() + list + 4) == "List");
  const auto count = readAt<std::int32_t>(bytes, list + 4);
  for (std::int32_t i = 0; i < count; ++i) {
    const auto entry = list + 8 + static_cast<std::size_t>(i) * 20;
    const std::string id(bytes.begin() + entry, bytes.begin() + entry + 4);
    const auto offset = static_cast<std::size_t>(readAt<std::int64_t>(bytes, entry + 4));
    const auto size = static_cast<std::size_t>(readAt<std::int64_t>(bytes, entry + 12));
    REQUIRE(offset + size <= bytes.size());
    preset.chunks[id].assign(bytes.begin() + offset, bytes.begin() + offset + size);
  }
  return preset;
}

} // namespace

TEST_CASE("the state is the processor's and the controls' chunks in a .vstpreset") {
  const FixtureResolver fixtures;
  Graph graph;
  auto& node = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"))));
  const auto preset = readPreset(node.state());
  CHECK(preset.classId == node.reference().classId);
  REQUIRE(preset.chunks.contains("Comp"));
  REQUIRE(preset.chunks.contains("Cont"));
  // Test Synth's own layouts (tests/fixtures/plugins/TestSynth.cpp).
  const auto& processor = preset.chunks.at("Comp");
  REQUIRE(processor.size() == 4 + 4 + 8 * 8 + 16);
  CHECK(std::string(processor.begin(), processor.begin() + 4) == "TSYN");
  CHECK(std::string(processor.end() - 16, processor.end()) == "Modular fixture.");
  const auto& controls = preset.chunks.at("Cont");
  CHECK(std::string(controls.begin(), controls.begin() + 4) == "TSYC");
}

TEST_CASE("a state read from one node plays the same in a new one") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 900, 69, 127}};
  std::vector<std::uint8_t> state;
  {
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.node().setParam(kLevel, 0.625);
    rig.run(64); // its processor hears the value, which its state then holds
    state = rig.node().state();
  }
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    auto setup = setupOf(fixtures, "Test Synth");
    setup.state = state;
    Rig rig(fixtures, setup);
    CHECK(rig.node().warnings().empty());
    CHECK(rig.node().paramValue(kLevel) == 0.625);
    CHECK(rig.node().state() == state);
    rig.midi(midiFor(note));
    CHECK(rig.run(1000, block).left == synth(note, 1000, [](std::uint64_t) {
            Knobs k;
            k.level = 0.625;
            return k;
          }).left);
  }
}

TEST_CASE("a state that is not the plugin's is refused and changes nothing") {
  const FixtureResolver fixtures;
  Graph graph;
  auto& gain = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"))));
  auto& synthNode = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"))));
  const auto before = synthNode.state();
  CHECK_THROWS_WITH_AS(synthNode.setState(gain.state()),
                       "plugin: cannot set the state of Test Synth "
                       "(Modular Tests 1.0.0): its state is another plugin's",
                       std::invalid_argument);
  const std::vector<std::uint8_t> junk = {'n', 'o', 't', ' ', 'a', ' ', 's', 't'};
  CHECK_THROWS_WITH_AS(synthNode.setState(junk),
                       "plugin: cannot set the state of Test Synth "
                       "(Modular Tests 1.0.0): its state is not in the .vstpreset layout",
                       std::invalid_argument);
  CHECK(synthNode.state() == before);
}

TEST_CASE("Test Delay hears its input 37 frames later and says so") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Delay"));
    CHECK(rig.node().latencySamples() == 37);
    rig.audio();
    const auto got = rig.run(1500, block);
    CHECK(rig.node().latencySamples() == 37);
    CHECK_FALSE(rig.node().restartWanted());
    for (std::uint64_t i = 0; i < 1500; ++i) {
      CAPTURE(i);
      REQUIRE(got.left[i] == (i < 37 ? 0.0f : signal(0, i - 37)));
      REQUIRE(got.right[i] == (i < 37 ? 0.0f : signal(1, i - 37)));
    }
  }
}

TEST_CASE("a restart a plugin posts to itself arrives once its thread pumps messages") {
  // Moving Test Delay's Long param makes its controller ask for a restart from a
  // Windows timer, as a plugin posting work to itself does.
  const FixtureResolver fixtures;
  Rig rig(fixtures, setupOf(fixtures, "Test Delay"));
  rig.audio();
  rig.node().setParam(kLong, 1);
  rig.run(64); // its processor hears the value
  CHECK_FALSE(rig.node().restartWanted());
  for (int tries = 0; tries < 2000 && !rig.node().restartWanted(); ++tries) {
    pumpPluginMessages();
    Sleep(1);
  }
  REQUIRE(rig.node().restartWanted());
  CHECK(rig.node().latencySamples() == 37);
  rig.node().restart();
  CHECK_FALSE(rig.node().restartWanted());
  CHECK(rig.node().latencySamples() == 101);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    const auto got = rig.run(700, block);
    for (std::uint64_t i = 0; i < 700; ++i) {
      CAPTURE(i);
      REQUIRE(got.left[i] == (i < 101 ? 0.0f : signal(0, i - 101)));
    }
  }
}

TEST_CASE("a restart while running sets the plugin up again with its new latency") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Delay"));
    rig.audio();
    Engine engine(rig.graph(), 48000, block);
    rig.node().setParam(kLong, 1);
    runTo(engine, block, 191);
    rig.node().restart(); // between two blocks, as a client answers a request
    CHECK(rig.node().latencySamples() == 101);
    runTo(engine, block, 700);
    // 37 frames late until frame 191; set up again there, its delay starts empty.
    const auto got = rig.captured();
    for (std::uint64_t i = 0; i < 700; ++i) {
      CAPTURE(i);
      const float want = i < 191   ? (i < 37 ? 0.0f : signal(0, i - 37))
                         : i < 292 ? 0.0f
                                   : signal(0, i - 101);
      REQUIRE(got.left[i] == want);
    }
  }
}

TEST_CASE("a value set before a restart reaches the plugin after it") {
  const FixtureResolver fixtures;
  const std::vector<Played> note = {{3, 900, 69, 127}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(note));
    rig.node().setParam(kLevel, 0.5);
    rig.node().restart(); // before any block has handed the value over
    CHECK(rig.run(1000, block).left == synth(note, 1000, [](std::uint64_t) {
            Knobs k;
            k.level = 0.5;
            return k;
          }).left);
  }
}

TEST_CASE("a mono plugin on a stereo node hears the average and is heard on both sides") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Mono"));
    rig.audio();
    const auto got = rig.run(1000, block);
    for (std::uint64_t i = 0; i < 1000; ++i) {
      CAPTURE(i);
      // Test Mono plays float(0.5 * in) of the average it hears.
      const float average = static_cast<float>(
          (static_cast<double>(signal(0, i)) + signal(1, i)) / 2);
      const float want = static_cast<float>(0.5 * static_cast<double>(average));
      REQUIRE(got.left[i] == want);
      REQUIRE(got.right[i] == want);
    }
  }
}

TEST_CASE("a side-chain bus hears silence and the gain applies to the input alone") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Gain"));
    rig.node().setParam(kGain, 0.125);
    rig.audio();
    const auto got = rig.run(1000, block);
    for (std::uint64_t i = 0; i < 1000; ++i) {
      CAPTURE(i);
      // float(2 * Gain * (in + side)), with side silent.
      REQUIRE(got.left[i] == static_cast<float>(0.25 * double{signal(0, i)}));
      REQUIRE(got.right[i] == static_cast<float>(0.25 * double{signal(1, i)}));
    }
  }
}

namespace {

// A made-up state a project kept for a plugin, whatever its format would make of it.
const std::vector<std::uint8_t> kKeptState = {'V', 'S', 'T', '3', 0, 1, 2, 3, 0xfe, 0xff};

// A folder of its own for files a test makes, emptied first.
std::filesystem::path scratch(const char* name) {
  const auto dir = std::filesystem::temp_directory_path() / "modular-plugin-tests" / name;
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}

} // namespace

TEST_CASE("a plugin not installed makes a missing instrument that keeps what it was "
          "given") {
  FixtureResolver fixtures;
  auto setup = setupOf(fixtures, "Test Synth");
  fixtures.remove(setup.reference.classId);
  setup.kind = PluginKind::kInstrument;
  setup.state = kKeptState;
  setup.paramInputs = {kLevel, 5};
  const auto reference = setup.reference;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setup);
    auto& node = rig.node();
    CHECK_FALSE(node.loaded());
    CHECK(node.warnings() ==
          std::vector<std::string>{"cannot find Test Synth (Modular Tests 1.0.0)"});
    CHECK(node.reference() == reference);
    CHECK(node.state() == kKeptState);
    CHECK(node.paramInputs() == std::vector<PluginParamId>{kLevel, 5});
    REQUIRE(node.inputs().size() == 10);
    CHECK(node.inputs()[0].name == "midi");
    CHECK(node.inputs()[8].name == "param 1");
    CHECK(node.inputs()[9].name == "param 5");
    CHECK(node.params().empty());
    CHECK(node.latencySamples() == 0);
    rig.midi(midiFor(kTune));
    const auto got = rig.run(3000, block);
    CHECK(silent(got.left));
    CHECK(silent(got.right));
    CHECK(rig.sibling() == std::vector<float>(3000, 0.5f)); // the rest plays on
  }

  Graph graph;
  auto& node =
      static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, setup)));
  node.setParam(kLevel, 0.5); // kept, to be saved back
  CHECK(node.paramValue(kLevel) == 0.5);
  CHECK_FALSE(node.paramValue(2));
  CHECK_THROWS_WITH_AS(node.setState(kKeptState),
                       "plugin: cannot find Test Synth (Modular Tests 1.0.0)",
                       std::invalid_argument);
  CHECK_THROWS_AS(node.addParamInput(2), std::invalid_argument);
  CHECK(node.state() == kKeptState);
  CHECK_FALSE(node.openOwnWindow(nullptr));
}

TEST_CASE("a missing effect passes its input through") {
  FixtureResolver fixtures;
  auto setup = setupOf(fixtures, "Test Delay");
  fixtures.remove(setup.reference.classId);
  setup.kind = PluginKind::kEffect;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setup);
    CHECK_FALSE(rig.node().loaded());
    rig.audio();
    const auto got = rig.run(1000, block);
    for (std::uint64_t i = 0; i < 1000; ++i) {
      CAPTURE(i);
      REQUIRE(got.left[i] == signal(0, i));
      REQUIRE(got.right[i] == signal(1, i));
    }
  }
}

TEST_CASE("a missing plugin cannot be laid out without its kind") {
  FixtureResolver fixtures;
  auto setup = setupOf(fixtures, "Test Synth");
  fixtures.remove(setup.reference.classId);
  Graph graph;
  CHECK_THROWS_WITH_AS(graph.addNode<PluginNode>(fixtures, setup),
                       "plugin: cannot find Test Synth (Modular Tests 1.0.0), so its "
                       "kind must be given",
                       std::invalid_argument);
}

TEST_CASE("a plugin failing while it processes goes silent with a warning, and the run "
          "goes on") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(kTune));
    {
      Engine engine(rig.graph(), 48000, block);
      runTo(engine, block, 1069);
      hook(fixtures, "TestSynth.vst3", "ModularFixtureFail", 1);
      runTo(engine, block, 2137);
      hook(fixtures, "TestSynth.vst3", "ModularFixtureFail", 0);
      runTo(engine, block, 3000);
      CHECK(engine.errorMessage().empty());
    }
    CHECK(rig.node().warnings() ==
          std::vector<std::string>{"Test Synth failed while processing; it is silent"});
    // Its formula, then silence for the rest of the run once failed, as the rest plays.
    const auto got = rig.captured();
    CHECK(slice(got.left, 0, 1069) == slice(synth(kTune, 3000).left, 0, 1069));
    CHECK(silent(slice(got.left, 1069, 3000)));
    CHECK(rig.sibling() == std::vector<float>(3000, 0.5f));

    // A new run tries it again.
    CHECK(rig.run(3000, block).left == synth(kTune, 3000).left);
    CHECK(rig.node().warnings().empty());
  }
}

TEST_CASE("a failing effect passes its input through") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Gain"));
    rig.node().setParam(kGain, 0.25);
    rig.audio();
    hook(fixtures, "TestGain.vst3", "ModularFixtureFail", 1);
    const auto got = rig.run(500, block);
    hook(fixtures, "TestGain.vst3", "ModularFixtureFail", 0);
    CHECK(rig.node().warnings() ==
          std::vector<std::string>{
              "Test Gain failed while processing; its input passes through"});
    for (std::uint64_t i = 0; i < 500; ++i) {
      CAPTURE(i);
      REQUIRE(got.left[i] == signal(0, i));
      REQUIRE(got.right[i] == signal(1, i));
    }
  }
}

TEST_CASE("a plugin refusing the sample rate is silent with a warning as siblings play") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(kTune));
    const auto refused = rig.run(3000, block, 11025); // Test Synth refuses 11025 Hz
    CHECK(refused.left.size() == 3000);
    CHECK(silent(refused.left));
    CHECK(rig.sibling() == std::vector<float>(3000, 0.5f));
    CHECK(rig.node().warnings() ==
          std::vector<std::string>{
              "Test Synth refused the sample rate or block size; it is silent"});

    CHECK(rig.run(3000, block, 48000).left == synth(kTune, 3000).left);
    CHECK(rig.node().warnings().empty());
  }
}

TEST_CASE("each load failure names the plugin and why, never a folder") {
  const auto dir = scratch("load-failures");
  std::ofstream(dir / "Text.vst3") << "not a library";
  std::filesystem::create_directories(dir / "Empty.vst3");
  struct Case {
    std::filesystem::path bundle;
    std::string why;
  };
  FixtureResolver fixtures;
  const std::vector<Case> cases = {
      {dir / "Missing.vst3", "Missing.vst3 is not there"},
      {dir / "Missing.vst3" / "", "Missing.vst3 is not there"},
      // Windows' ERROR_BAD_EXE_FORMAT: the file is no library.
      {dir / "Text.vst3", "Windows cannot load Text.vst3 (error 193)"},
      {dir / "Empty.vst3", "Empty.vst3 holds no x86_64-win library"},
      {fixtures.bundle("NotAPlugin.vst3"),
       "NotAPlugin.vst3 is not a plugin: it has no plugin factory"},
      {fixtures.bundle("TestGain.vst3"), "TestGain.vst3 holds no class "},
  };
  auto setup = setupOf(fixtures, "Test Synth");
  setup.kind = PluginKind::kInstrument;
  for (const auto& c : cases) {
    CAPTURE(c.bundle.string());
    fixtures.move(setup.reference.classId, c.bundle);
    Graph graph;
    auto& node =
        static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, setup)));
    CHECK_FALSE(node.loaded());
    REQUIRE(node.warnings().size() == 1);
    const std::string warning = node.warnings()[0];
    const std::string start = "cannot load Test Synth (Modular Tests 1.0.0): " + c.why;
    CHECK(warning.rfind(start, 0) == 0);
    CHECK(warning.find(dir.filename().string()) == std::string::npos);
    CHECK(warning.find(":\\") == std::string::npos);
    CHECK(node.reference() == setup.reference);
  }
}

TEST_CASE("a bundle named with a trailing separator loads the same bundle") {
  FixtureResolver fixtures;
  auto setup = setupOf(fixtures, "Test Synth");
  fixtures.move(setup.reference.classId, fixtures.bundle("TestSynth.vst3") / "");
  Rig rig(fixtures, setup);
  REQUIRE(rig.node().loaded());
  CHECK(rig.node().reference().bundle == "TestSynth.vst3");
}

TEST_CASE("an older installed version warns with both, a newer one loads silently") {
  const FixtureResolver fixtures;
  auto newer = setupOf(fixtures, "Test Synth"); // the fixtures are 1.0.0
  newer.reference.version = "1.2";
  Graph graph;
  auto& older =
      static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, newer)));
  REQUIRE(older.loaded());
  CHECK(older.warnings() ==
        std::vector<std::string>{
            "Test Synth is version 1.0.0 here, older than the 1.2 it was saved with"});
  CHECK(older.reference().version == "1.0.0"); // it now names what is installed

  for (const auto* saved : {"0.9", "1.0", "0.10.3", "1.0.0"}) {
    CAPTURE(saved);
    auto setup = setupOf(fixtures, "Test Synth");
    setup.reference.version = saved;
    auto& node =
        static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, setup)));
    CHECK(node.warnings().empty());
  }
  auto later = setupOf(fixtures, "Test Synth");
  later.reference.version = "1.0.10";
  auto& node =
      static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, later)));
  CHECK(node.warnings().size() == 1);
}

TEST_CASE("a class that replaces the saved one is accepted and named from then on") {
  FixtureResolver fixtures;
  const auto installed = fixtures.reference("Test Synth");
  PluginSetup setup;
  setup.reference = {"VST3", "0123456789ABCDEF0123456789ABCDEF", "OldSynth.vst3",
                     "Old Synth", "Modular Tests", "0.5"};
  fixtures.replace(setup.reference.classId, installed.classId);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setup);
    REQUIRE(rig.node().loaded());
    CHECK(rig.node().warnings().empty());
    CHECK(rig.node().reference() == installed);
    rig.midi(midiFor(kTune));
    CHECK(rig.run(3000, block).left == synth(kTune, 3000).left);
  }
}

TEST_CASE("a node prepared off the thread that made it is silent with a warning") {
  const FixtureResolver fixtures;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(kTune));
    std::thread elsewhere([&rig, block] { rig.run(1000, block); });
    elsewhere.join();
    CHECK(silent(rig.captured().left));
    CHECK(rig.sibling() == std::vector<float>(1000, 0.5f));
    CHECK(rig.node().warnings() ==
          std::vector<std::string>{"Test Synth was prepared on another thread than the "
                                   "one that made it; it is silent"});
    CHECK(rig.run(1000, block).left == synth(kTune, 1000).left);
  }
}

TEST_CASE("two plugin nodes play side by side, each its own") {
  // One host context per node: two instances of one class in one graph, each with its
  // own notes and its own Level.
  const FixtureResolver fixtures;
  const std::vector<Played> other = {{307, 2203, 62, 77}};
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setupOf(fixtures, "Test Synth"));
    rig.midi(midiFor(kTune));
    rig.node().setParam(kLevel, 0.5);
    Graph& graph = rig.graph();
    const NodeId id =
        graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"));
    auto& second = static_cast<PluginNode&>(graph.node(id));
    const NodeId notes = graph.addNode<MidiAt>(midiFor(other));
    graph.connect(notes, static_cast<MidiAt&>(graph.node(notes)).out, id,
                  second.midiIn());
    const NodeId sink = graph.addNode<CaptureSinkNode>(2);
    auto& capture = static_cast<CaptureSinkNode&>(graph.node(sink));
    graph.connect(id, second.out(), sink, capture.in());
    CHECK(rig.run(3000, block).left == synth(kTune, 3000, [](std::uint64_t) {
            Knobs k;
            k.level = 0.5;
            return k;
          }).left);
    CHECK(second.paramValue(kLevel) == 1.0);
    std::vector<float> left;
    for (std::size_t i = 0; i < capture.samples().size(); i += 2)
      left.push_back(capture.samples()[i]);
    CHECK(left == synth(other, 3000).left);
  }
}

TEST_CASE("a plugin that refuses its saved state is missing, and keeps the state") {
  // Its kind known from the plugin, though none was given, so its ports are an
  // instrument's; the state it refused is what a Save writes back.
  const FixtureResolver fixtures;
  auto setup = setupOf(fixtures, "Test Synth");
  setup.state = kKeptState;
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    Rig rig(fixtures, setup);
    CHECK_FALSE(rig.node().loaded());
    CHECK(rig.node().kind() == PluginKind::kInstrument);
    CHECK(rig.node().warnings() ==
          std::vector<std::string>{"cannot load Test Synth (Modular Tests 1.0.0): its "
                                   "state is not in the .vstpreset layout"});
    CHECK(rig.node().state() == kKeptState);
    rig.midi(midiFor(kTune));
    CHECK(silent(rig.run(1000, block).left));
  }
}
