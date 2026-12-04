#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/Vst3InstrumentNode.h"

// VST3 instrument hosting, tested on Modular's own fixture plugins
// (tests/fixtures/vst3/). Their output is a formula of the frames they are handed, so
// every expected sample here is worked out from that formula, never by asking a plugin.

using namespace modular;
using namespace modular::nodes;

namespace {

// The bundles tests/fixtures/vst3/ builds for this configuration.
std::filesystem::path fixture(const char* name) {
  return std::filesystem::path(MODULAR_PLUGIN_FIXTURES) / name;
}

struct Timed {
  std::uint64_t frame;
  MidiMsg message;
};

MidiMsg noteOn(int channel, int key, int velocity) {
  return {static_cast<std::uint8_t>(0x90 | channel), static_cast<std::uint8_t>(key),
          static_cast<std::uint8_t>(velocity)};
}

MidiMsg noteOff(int channel, int key) {
  return {static_cast<std::uint8_t>(0x80 | channel), static_cast<std::uint8_t>(key), 0};
}

MidiMsg control(int channel, int number, int value) {
  return {static_cast<std::uint8_t>(0xb0 | channel), static_cast<std::uint8_t>(number),
          static_cast<std::uint8_t>(value)};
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

// The block sizes an Engine is driven with, repeated until the run ends.
using Blocks = std::vector<std::uint32_t>;

// An instrument node between MIDI at exact frames and a two-channel capture, beside a
// steady sibling with its own capture. Each run is a fresh Engine on the same graph.
class Rig {
public:
  explicit Rig(std::vector<Timed> midi) {
    const auto source = graph_.addNode<MidiAt>(std::move(midi));
    instrument_ = graph_.addNode<Vst3InstrumentNode>();
    sink_ = graph_.addNode<CaptureSinkNode>(2);
    graph_.connect(source, static_cast<MidiAt&>(graph_.node(source)).out, instrument_,
                   node().midiIn());
    graph_.connect(instrument_, node().out(), sink_, capture(sink_).in());
    const auto steady = graph_.addNode<Steady>();
    sibling_ = graph_.addNode<CaptureSinkNode>(1);
    graph_.connect(steady, static_cast<Steady&>(graph_.node(steady)).out, sibling_,
                   capture(sibling_).in());
  }

  Vst3InstrumentNode& node() {
    return static_cast<Vst3InstrumentNode&>(graph_.node(instrument_));
  }

  Stereo run(std::uint64_t frames, const Blocks& blocks = {128}, double rate = 48000) {
    const auto from = capture(sink_).samples().size();
    siblingFrom_ = capture(sibling_).samples().size();
    const auto largest = *std::max_element(blocks.begin(), blocks.end());
    Engine engine(graph_, rate, largest);
    for (std::size_t i = 0; engine.streamTime() < frames; ++i)
      engine.process(static_cast<std::uint32_t>(std::min<std::uint64_t>(
          blocks[i % blocks.size()], frames - engine.streamTime())));
    Stereo result;
    const auto& samples = capture(sink_).samples();
    for (std::size_t i = from; i + 1 < samples.size(); i += 2) {
      result.left.push_back(samples[i]);
      result.right.push_back(samples[i + 1]);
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
  NodeId instrument_ = kNoNode, sink_ = kNoNode, sibling_ = kNoNode;
  std::size_t siblingFrom_ = 0;
};

// A note the fixture plays: its frames, its velocity, and the volume it is heard at.
struct Played {
  std::uint64_t on, off;
  int key, velocity;
};

// The fixture's documented output (tests/fixtures/vst3/TestInstrument.cpp): each frame
// is float(volume * sum), the sum of every sounding note's level * sin(step * n) in
// double, n counting from the note-on less the latency. `volume` gives the volume
// param's value at each frame. No test sounds more than two notes at once, so the
// order the plugin adds them in cannot change a bit.
template <typename Volume>
std::vector<float> expected(const std::vector<Played>& notes, std::uint64_t frames,
                            Volume volume, double rate = 48000,
                            std::int64_t latency = 0) {
  std::vector<float> out(frames);
  for (std::uint64_t i = 0; i < frames; ++i) {
    double sum = 0;
    for (const auto& note : notes) {
      if (i < note.on || i >= note.off) continue;
      const auto n = static_cast<std::int64_t>(i - note.on) - latency;
      if (n < 0) continue;
      const double level = (note.velocity / 127.0f) * 0.25;
      const double f = 440.0 * std::pow(2.0, (note.key - 69) / 12.0);
      const double step = 2.0 * 3.141592653589793 * f / rate;
      sum += level * std::sin(step * static_cast<double>(n));
    }
    out[i] = static_cast<float>(volume(i) * sum);
  }
  return out;
}

std::vector<float> expected(const std::vector<Played>& notes, std::uint64_t frames) {
  return expected(notes, frames, [](std::uint64_t) { return 1.0; });
}

std::vector<Timed> midiFor(const std::vector<Played>& notes) {
  std::vector<Timed> midi;
  for (const auto& note : notes) {
    midi.push_back({note.on, noteOn(0, note.key, note.velocity)});
    midi.push_back({note.off, noteOff(0, note.key)});
  }
  std::stable_sort(midi.begin(), midi.end(),
                   [](const Timed& a, const Timed& b) { return a.frame < b.frame; });
  return midi;
}

bool silent(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 0.0f; });
}

// The text of what load() throws, or nothing.
std::optional<std::string> loadError(const std::filesystem::path& path) {
  Graph graph;
  auto& node = static_cast<Vst3InstrumentNode&>(
      graph.node(graph.addNode<Vst3InstrumentNode>()));
  try {
    node.load(path);
  } catch (const std::invalid_argument& error) {
    CHECK_FALSE(node.ready());
    return error.what();
  }
  return std::nullopt;
}

// A folder of its own for files a test makes, emptied first.
std::filesystem::path scratch(const char* name) {
  const auto dir = std::filesystem::temp_directory_path() / "modular-plugin-tests" / name;
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  return dir;
}

// Six notes over 6000 frames at odd and prime frames: two overlapping, one ending on
// the frame the next begins, one held to the end.
const std::vector<Played> kTune = {
    {101, 1499, 69, 100}, {863, 2203, 76, 64},  {1499, 2711, 64, 127},
    {2711, 3307, 72, 1},  {3301, 4999, 57, 90}, {4421, 6000, 81, 33}};

} // namespace

TEST_CASE("a VST3 instrument loads from its bundle folder and names its class") {
  Graph graph;
  auto& node = static_cast<Vst3InstrumentNode&>(
      graph.node(graph.addNode<Vst3InstrumentNode>()));
  CHECK_FALSE(node.ready());
  CHECK(node.className().empty());
  node.load(fixture("ModularTestSine.vst3"));
  CHECK(node.ready());
  CHECK(node.className() == "Modular Test Sine");
  CHECK(node.warnings().empty());
}

TEST_CASE("the fixture renders its formula exactly whatever blocks the Engine uses") {
  const Blocks patterns[] = {{1}, {7}, {64}, {512}, {6000}, {1, 7, 64, 512, 100, 3, 333}};
  const auto want = expected(kTune, 6000);
  std::optional<Stereo> first;
  for (const auto& blocks : patterns) {
    CAPTURE(blocks.size());
    CAPTURE(blocks.front());
    Rig rig(midiFor(kTune));
    rig.node().load(fixture("ModularTestSine.vst3"));
    const auto got = rig.run(6000, blocks);
    REQUIRE(got.left.size() == 6000);
    CHECK(got.left == want);
    CHECK(got.right == want);
    CHECK(rig.node().droppedEvents() == 0);
    if (!first) first = got;
    CHECK(got.left == first->left); // the same bits as one frame at a time
  }
}

TEST_CASE("the output is silent before the first note-on and after the last note-off") {
  const std::vector<Played> note = {{211, 1009, 60, 127}};
  Rig rig(midiFor(note));
  rig.node().load(fixture("ModularTestSine.vst3"));
  const auto got = rig.run(1500, {97});
  CHECK(silent({got.left.begin(), got.left.begin() + 212})); // sin(0) at the note-on
  CHECK(got.left[212] != 0.0f);
  CHECK(got.left[1008] != 0.0f);
  CHECK(silent({got.left.begin() + 1009, got.left.end()}));
}

TEST_CASE("a CC 7 step lands on its frame with the old volume up to the frame before") {
  // CC 7 maps to the fixture's volume param, which reads its points as lines. A host
  // that sent only the new value would ramp the volume over the frames before the step.
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  for (const std::uint64_t step : {1009ULL, 1024ULL, 1ULL, 0ULL}) {
    for (const Blocks& blocks : {Blocks{128}, Blocks{1}, Blocks{1009}, Blocks{7, 331}}) {
      CAPTURE(step);
      CAPTURE(blocks.front());
      auto midi = midiFor(note);
      midi.insert(midi.begin(), Timed{step, control(0, 7, 64)});
      std::stable_sort(midi.begin(), midi.end(),
                       [](const Timed& a, const Timed& b) { return a.frame < b.frame; });
      Rig rig(midi);
      rig.node().load(fixture("ModularTestSine.vst3"));
      const auto got = rig.run(2000, blocks);
      const auto want = expected(note, 2000, [step](std::uint64_t i) {
        return i < step ? 1.0 : 64 / 127.0;
      });
      CHECK(got.left == want);
    }
  }
}

TEST_CASE("of two CC 7 values on one frame the later holds and earlier frames keep") {
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  auto midi = midiFor(note);
  midi.insert(midi.begin() + 1, {{499, control(0, 7, 100)}, {499, control(0, 7, 30)},
                                 {701, control(0, 7, 90)}});
  Rig rig(midi);
  rig.node().load(fixture("ModularTestSine.vst3"));
  const auto got = rig.run(1000, {128});
  CHECK(got.left == expected(note, 1000, [](std::uint64_t i) {
          return i < 499 ? 1.0 : i < 701 ? 30 / 127.0 : 90 / 127.0;
        }));
}

TEST_CASE("every CC 7 step of a sweep within one block lands on its frame") {
  // Far more points than the SDK's queue reserves (5), all in one 512-frame block.
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  auto midi = midiFor(note);
  for (std::uint64_t frame = 601; frame < 1001; frame += 2)
    midi.push_back({frame, control(0, 7, static_cast<int>((frame - 601) / 4 % 128))});
  std::stable_sort(midi.begin(), midi.end(),
                   [](const Timed& a, const Timed& b) { return a.frame < b.frame; });
  Rig rig(midi);
  rig.node().load(fixture("ModularTestSine.vst3"));
  const auto got = rig.run(1100, {512});
  CHECK(rig.node().droppedEvents() == 0);
  CHECK(got.left == expected(note, 1100, [](std::uint64_t i) {
          if (i < 601) return 1.0;
          const auto last = std::min<std::uint64_t>(i, 999);
          return static_cast<double>((last - 601) / 2 * 2 / 4 % 128) / 127.0;
        }));
}

TEST_CASE("a control the plugin maps to nothing changes nothing") {
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  auto midi = midiFor(note);
  midi.insert(midi.begin() + 1, {{499, control(0, 11, 20)}, {500, MidiMsg{0xe0, 0, 0}},
                                 {501, MidiMsg{0xc0, 5, 0}}});
  Rig rig(midi);
  rig.node().load(fixture("ModularTestSine.vst3"));
  CHECK(rig.run(1000).left == expected(note, 1000));
}

TEST_CASE("a second Engine on the same graph starts the volume where loading left it") {
  const std::vector<Played> note = {{3, 3000, 69, 127}};
  auto midi = midiFor(note);
  midi.insert(midi.begin() + 1, Timed{499, control(0, 7, 10)});
  Rig rig(midi);
  rig.node().load(fixture("ModularTestSine.vst3"));
  const auto first = rig.run(1000, {128});
  const auto second = rig.run(1000, {61});
  CHECK(first.left[498] == expected(note, 1000)[498]);
  CHECK(second.left == first.left);
}

TEST_CASE("a node never loaded renders silence and gives exactly one warning") {
  Rig rig(midiFor(kTune));
  using Warnings = std::vector<std::string>;
  CHECK(rig.node().warnings() == Warnings{"vst3: no plugin loaded"});
  const auto got = rig.run(3000);
  CHECK(got.left.size() == 3000);
  CHECK(silent(got.left));
  CHECK(silent(got.right));
  CHECK(rig.sibling() == std::vector<float>(3000, 0.5f));
  CHECK(rig.node().warnings() == Warnings{"vst3: no plugin loaded"});
}

TEST_CASE("a plugin refusing the sample rate is silent with a warning as siblings play") {
  using Warnings = std::vector<std::string>;
  Rig rig(midiFor(kTune));
  rig.node().load(fixture("ModularTestSine.vst3"));
  const auto refused = rig.run(3000, {128}, 11025); // the fixture refuses 11025 Hz
  CHECK(refused.left.size() == 3000);
  CHECK(silent(refused.left));
  CHECK(silent(refused.right));
  CHECK(rig.sibling() == std::vector<float>(3000, 0.5f));
  CHECK(rig.node().warnings() ==
        Warnings{"vst3: Modular Test Sine refused the sample rate or block size; "
                 "it is silent"});

  const auto accepted = rig.run(3000, {128}, 48000);
  CHECK(rig.node().warnings().empty());
  CHECK(accepted.left == expected(kTune, 3000));
}

TEST_CASE("latency is what the plugin reports once prepared and the fixture adds it") {
  const std::vector<Played> note = {{211, 1009, 60, 127}};
  Rig rig(midiFor(note));
  rig.node().load(fixture("ModularTestLatent.vst3"));
  CHECK(rig.node().className() == "Modular Test Latent");
  CHECK(rig.node().latencySamples() == 0);
  const auto got = rig.run(1500, {97});
  CHECK(rig.node().latencySamples() == 37);
  CHECK(got.left == expected(note, 1500, [](std::uint64_t) { return 1.0; }, 48000, 37));

  Rig plain(midiFor(note));
  plain.node().load(fixture("ModularTestSine.vst3"));
  plain.run(100);
  CHECK(plain.node().latencySamples() == 0);
}

TEST_CASE("a second load replaces the plugin and the node plays the new one") {
  const std::vector<Played> note = {{211, 1009, 60, 127}};
  Rig rig(midiFor(note));
  rig.node().load(fixture("ModularTestLatent.vst3"));
  rig.node().load(fixture("ModularTestSine.vst3"));
  CHECK(rig.node().className() == "Modular Test Sine");
  CHECK(rig.run(1500).left == expected(note, 1500));
}

TEST_CASE("a failed load names the file alone and keeps the plugin the node had") {
  const auto dir = scratch("failed-load");
  Rig rig(midiFor({{211, 1009, 60, 127}}));
  rig.node().load(fixture("ModularTestSine.vst3"));
  CHECK_THROWS_WITH_AS(rig.node().load(dir / "Missing.vst3"),
                       "vst3: cannot find Missing.vst3", std::invalid_argument);
  CHECK(rig.node().ready());
  CHECK(rig.node().className() == "Modular Test Sine");
  CHECK(rig.run(1500).left == expected({{211, 1009, 60, 127}}, 1500));
}

TEST_CASE("a bundle path ending in a separator loads the same bundle") {
  Graph graph;
  auto& node = static_cast<Vst3InstrumentNode&>(
      graph.node(graph.addNode<Vst3InstrumentNode>()));
  node.load(fixture("ModularTestSine.vst3") / "");
  CHECK(node.className() == "Modular Test Sine");
  CHECK(loadError(fixture("Missing.vst3") / "") == "vst3: cannot find Missing.vst3");
}

TEST_CASE("each kind of file that is not an instrument gives its own load error") {
  const auto dir = scratch("not-instruments");
  std::ofstream(dir / "Text.vst3") << "not a library";
  std::filesystem::create_directories(dir / "Empty.vst3");

  CHECK(loadError(dir / "Missing.vst3") == "vst3: cannot find Missing.vst3");
  // Windows' ERROR_BAD_EXE_FORMAT: the file is no library.
  CHECK(loadError(dir / "Text.vst3") == "vst3: cannot load Text.vst3 (error 193)");
  CHECK(loadError(dir / "Empty.vst3") == "vst3: Empty.vst3 holds no x86_64-win library");
  CHECK(loadError(fixture("NotAPlugin.vst3")) ==
        "vst3: NotAPlugin.vst3 is not a plugin: it has no plugin factory");
  CHECK(loadError(fixture("ModularTestEffect.vst3")) ==
        "vst3: ModularTestEffect.vst3 holds no instrument class");
}

TEST_CASE("a load error never carries the folder the file is in") {
  const auto dir = scratch("folder-kept-out");
  std::ofstream(dir / "Text.vst3") << "not a library";
  for (const auto& path : {dir / "Missing.vst3", dir / "Text.vst3"}) {
    const auto error = loadError(path);
    REQUIRE(error);
    CHECK(error->find(dir.filename().string()) == std::string::npos);
  }
}
