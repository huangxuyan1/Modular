#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <typeinfo>
#include <vector>

#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/PluginNode.h"
#include "modular/nodes/PluginPersistence.h"

// The plugin node's saved form, modular.plugin/1 (docs/graph-persistence.md). The cases
// before the fixture plugins' need no format, so they run in every build, the web
// build's included, where every plugin is missing. Frames are odd or prime, so nothing
// lines up with a block by chance, and every sound case runs at each of kBlockSizes.

using namespace modular;
using namespace modular::nodes;

namespace {

const std::vector<std::uint32_t> kBlockSizes = {1, 7, 64, 97, 509, 512};
constexpr std::uint64_t kFrames = 3000;

// A machine with no plugin installed, as every machine is to a build with no format.
// It counts the plugins it was asked for.
class Nowhere : public PluginResolver {
public:
  std::optional<InstalledPlugin> find(const PluginReference&) const override {
    ++asked;
    return std::nullopt;
  }
  mutable int asked = 0;
};

// Test Synth as a project names it (tests/fixtures/plugins/TestSynth.cpp).
const PluginReference kSynth = {"VST3", "6D6F6475546573740000000100000001",
                                "TestSynth.vst3", "Test Synth", "Modular Tests",
                                "1.0.0"};

// Made-up bytes a missing plugin keeps as its state.
const std::vector<std::uint8_t> kKeptState = {'V', 'S', 'T', '3', 0, 1, 2, 3, 0xfe, 0xff};

// A note Test Synth plays: its frames, key and velocity.
struct Played {
  std::uint64_t on, off;
  int key, velocity;
};

// The tune every synth here plays: two notes, one after the other.
const std::vector<Played> kTune = {{101, 1499, 69, 100}, {1613, 2711, 64, 127}};

// Nodes that play the same in every run, so a saved graph keeps them by their kind
// alone: the tune, a value's steps, a signal, and a sibling that plays on.
class Tune : public Node {
public:
  explicit Tune(Graph& graph) : Node(graph) {
    out = addOutput(PortType::event(subtype::Midi), "midi");
  }
  void process(ProcessContext& ctx) override {
    const auto from = ctx.blockStartFrame(), to = from + ctx.numFrames();
    const auto push = [&](std::uint64_t frame, MidiMsg message) {
      if (frame >= from && frame < to)
        ctx.eventsOut(out).push(
            Event::make(static_cast<std::uint32_t>(frame - from), message));
    };
    for (const auto& note : kTune) {
      push(note.on, {0x90, static_cast<std::uint8_t>(note.key),
                     static_cast<std::uint8_t>(note.velocity)});
      push(note.off, {0x80, static_cast<std::uint8_t>(note.key), 0});
    }
  }
  PortId out;
};

// 0.25, then 0.75 from frame 613 and 0.5 from frame 1301.
double stepsAt(std::uint64_t frame) {
  return frame < 613 ? 0.25 : frame < 1301 ? 0.75 : 0.5;
}

class Steps : public Node {
public:
  explicit Steps(Graph& graph) : Node(graph) {
    out = addOutput(PortType::value(subtype::Float), "value");
  }
  void process(ProcessContext& ctx) override {
    const auto from = ctx.blockStartFrame();
    auto& slot = ctx.valueOut(out);
    slot.set(static_cast<float>(stepsAt(from)));
    for (const std::uint64_t at : {613, 1301})
      if (at > from && at < from + ctx.numFrames())
        slot.step(static_cast<std::uint32_t>(at - from), static_cast<float>(stepsAt(at)));
  }
  PortId out;
};

// A known signal on two channels, a different one on each, every value an exact float.
float signal(std::uint32_t channel, std::uint64_t frame) {
  return channel == 0 ? static_cast<float>(static_cast<int>(frame * 37 % 101) - 50) / 64
                      : static_cast<float>(static_cast<int>(frame * 53 % 97) - 48) / 64;
}

class Signal : public Node {
public:
  explicit Signal(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(2), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto view = ctx.audioOut(out);
    for (std::uint32_t c = 0; c < 2; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
        view.channels[c][i] = signal(c, ctx.blockStartFrame() + i);
  }
  PortId out;
};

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

template <class T>
NodeCodec testCodec(const char* kind) {
  return {kind, [](const Node& n) { return typeid(n) == typeid(T); },
          [](const Node&) { return NodeContent{}; },
          [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent&) {
            return g.restoreNode<T>(id, ports);
          }};
}

// The plugin codec beside the test nodes' and a capture's, whose channel count is its
// settings; what it heard is not saved.
std::vector<NodeCodec> codecs(const PluginResolver& resolver) {
  auto all = pluginCodecs(resolver);
  all.push_back(testCodec<Tune>("test.tune/1"));
  all.push_back(testCodec<Steps>("test.steps/1"));
  all.push_back(testCodec<Signal>("test.signal/1"));
  all.push_back(testCodec<Steady>("test.steady/1"));
  all.push_back(
      {"test.capture/1",
       [](const Node& n) { return typeid(n) == typeid(CaptureSinkNode); },
       [](const Node& n) {
         return NodeContent{
             std::to_string(static_cast<const CaptureSinkNode&>(n).channels()), {}};
       },
       [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
         return g.restoreNode<CaptureSinkNode>(
             id, ports, static_cast<std::uint32_t>(std::stoul(content.settings)));
       }});
  return all;
}

std::string save(const Workspace& workspace, const PluginResolver& resolver) {
  std::ostringstream out;
  saveGraph(workspace, out, codecs(resolver));
  return out.str();
}

Workspace open(const std::string& text, const PluginResolver& resolver) {
  std::istringstream in(text);
  return openGraph(in, codecs(resolver));
}

// Text as the container quotes it.
std::string quoted(const std::string& text) {
  std::ostringstream out;
  out << std::quoted(text);
  return out.str();
}

PluginNode& pluginAt(Workspace& workspace, NodeId id) {
  return static_cast<PluginNode&>(workspace.graph().node(id));
}

template <class T>
T& nodeAt(Workspace& workspace, NodeId id) {
  return static_cast<T&>(workspace.graph().node(id));
}

// A fresh run of the graph, kFrames long in blocks of `block` frames.
void run(Workspace& workspace, std::uint32_t block) {
  Engine engine(workspace.graph(), 48000, block);
  while (engine.streamTime() < kFrames)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, kFrames - engine.streamTime())));
}

// One channel of what a capture heard in the last run.
std::vector<float> heard(Workspace& workspace, NodeId capture,
                         std::uint32_t channel = 0) {
  const auto& sink = nodeAt<CaptureSinkNode>(workspace, capture);
  const auto& samples = sink.samples();
  const auto channels = sink.channels();
  std::vector<float> one;
  for (auto i = samples.size() - kFrames * channels + channel; i < samples.size();
       i += channels)
    one.push_back(samples[i]);
  return one;
}

bool silent(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 0.0f; });
}

// Test Synth's left channel for kTune as its source documents it, its Level at each
// frame given and every other param at its default, where the gain is its Level.
template <class LevelAt>
std::vector<float> synthLeft(LevelAt level) {
  std::vector<float> left(kFrames);
  for (std::uint64_t i = 0; i < kFrames; ++i) {
    double sum = 0;
    for (const auto& note : kTune) {
      if (i < note.on || i >= note.off) continue;
      const double f = 440.0 * std::pow(2.0, (note.key - 69) / 12.0);
      const double step = 2.0 * 3.141592653589793 * f / 48000;
      const auto n = static_cast<double>(i - note.on);
      sum += (note.velocity / 127.0f) * 0.25 * std::sin(step * n);
    }
    left[i] = static_cast<float>(level(i) * 1.0 * sum);
  }
  return left;
}

// The one node of the top graph that `is` picks.
template <class Is>
NodeId idOf(Workspace& workspace, Is is) {
  for (const auto id : workspace.graph().nodeIds())
    if (is(workspace.graph().node(id))) return id;
  FAIL("no such node");
  return kNoNode;
}

bool isPlugin(const Node& node) { return dynamic_cast<const PluginNode*>(&node); }

// A capture of `channels`, the plugin's (2) or the sibling's (1).
auto isCapture(std::uint32_t channels) {
  return [channels](const Node& node) {
    const auto* sink = dynamic_cast<const CaptureSinkNode*>(&node);
    return sink && sink->channels() == channels;
  };
}

constexpr PluginParamId kLevel = 1; // Test Synth's
// What Test Synth says of its Level at 0.25: the SDK's own text for a value.
constexpr const char* kLevelText = "0.2500";

// A received project, tests/fixtures/plugin-project.modular opened where Test Synth is
// not installed: the synth is missing and silent, says so, keeps what was done with it,
// and the sibling plays on at every block size.
void checkReceived(Workspace& received) {
  auto& synth = pluginAt(received, idOf(received, isPlugin));
  CHECK_FALSE(synth.loaded());
  CHECK(synth.warnings() ==
        std::vector<std::string>{"cannot find Test Synth (Modular Tests 1.0.0)"});
  CHECK(synth.reference() == kSynth);
  CHECK(synth.paramInputs() == std::vector<PluginParamId>{kLevel});
  CHECK(synth.inputs().back().name == "Level");
  CHECK(synth.paramValue(kLevel) == 0.25);
  CHECK(synth.sheet() == SoundSheet{"", {{kLevel, "Level", 0.25, kLevelText}}});
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    run(received, block);
    CHECK(silent(heard(received, idOf(received, isCapture(2)), 0)));
    CHECK(silent(heard(received, idOf(received, isCapture(2)), 1)));
    CHECK(heard(received, idOf(received, isCapture(1))) ==
          std::vector<float>(kFrames, 0.5f));
  }
}

// A project as Save wrote it, from tests/fixtures/.
std::string fixture(const char* name) {
  std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) / name, std::ios::binary);
  REQUIRE(in);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

} // namespace

TEST_CASE("a missing plugin saves what it was given and reopens with it, byte for byte") {
  const Nowhere nowhere;
  Workspace workspace;
  PluginSetup setup;
  setup.reference = kSynth;
  setup.kind = PluginKind::kInstrument;
  setup.state = kKeptState;
  setup.paramInputs = {1, 5};
  const NodeId id = workspace.graph().addNode<PluginNode>(nowhere, setup);
  pluginAt(workspace, id).setParam(1, 0.25);

  const auto saved = save(workspace, nowhere);
  // The saved form's own lines, which the container quotes as a node's settings.
  const std::string settings =
      "plugin \"VST3\" \"6D6F6475546573740000000100000001\" \"TestSynth.vst3\" "
      "\"Test Synth\" \"Modular Tests\" \"1.0.0\"\n"
      "state 10\n"
      "inputs 2 1 5\n"
      "values 1 1 0.25\n"
      "preset \"\"\n"
      "moved 0\n";
  const std::string expected = R"(MODULAR_GRAPH 3
NEXT 13
NODES 1
NODE 12 "modular.plugin/1"
SETTINGS )" + quoted(settings) + R"(
CONTENT "5653543300010203feff"
INPUTS 10
PORT 1 2 2 0 "midi"
PORT 2 1 3 0 "sustain"
PORT 3 1 3 0 "mod-wheel"
PORT 4 1 3 0 "volume"
PORT 5 1 3 0 "pan"
PORT 6 1 3 0 "expression"
PORT 7 1 3 0 "pitch-bend"
PORT 8 1 3 0 "pressure"
PORT 9 1 3 0 "param 1"
PORT 10 1 3 0 "param 5"
OUTPUTS 1
PORT 11 0 0 2 "out"
WIRES 0
ANNOTATIONS 0
END
)";
  CHECK(saved == expected);

  auto reopened = open(saved, nowhere);
  auto& node = pluginAt(reopened, id);
  CHECK_FALSE(node.loaded());
  CHECK(node.warnings() ==
        std::vector<std::string>{"cannot find Test Synth (Modular Tests 1.0.0)"});
  CHECK(node.reference() == kSynth);
  CHECK(node.kind() == PluginKind::kInstrument);
  CHECK(node.channels() == 2);
  CHECK(node.state() == kKeptState);
  CHECK(node.paramInputs() == std::vector<PluginParamId>{1, 5});
  CHECK(node.paramInput(5) == 10);
  CHECK(node.paramValue(1) == 0.25);
  CHECK(save(reopened, nowhere) == saved);
}

TEST_CASE("a project saved with Test Synth opens where it is not, saved back unchanged") {
  // The project a build with the plugin saved; here no plugin is installed, as in a
  // build with no format, such as the web build's.
  const Nowhere nowhere;
  const auto saved = fixture("plugin-project.modular");
  auto received = open(saved, nowhere);
  checkReceived(received);
  CHECK(save(received, nowhere) == saved);
}

namespace {

// A saved file with one piece of it replaced, which it must hold once.
std::string with(const std::string& file, const std::string& from,
                 const std::string& to) {
  const auto at = file.find(from);
  REQUIRE(at != std::string::npos);
  REQUIRE(file.find(from, at + 1) == std::string::npos);
  return file.substr(0, at) + to + file.substr(at + from.size());
}

} // namespace

TEST_CASE("Open refuses a malformed plugin record before it asks for the plugin") {
  const Nowhere nowhere;
  const auto good = fixture("plugin-project.modular");
  const std::string badId = "open: a VST3 class id is 32 hex digits";
  const std::string badSize = "open: a plugin's state is not the size its record gives";
  const std::string badValue = "open: a plugin param's value is from 0 to 1";
  const std::string malformed = "open: invalid plugin settings";
  const std::string badPorts =
      "open: a plugin node's ports are not an instrument's or an effect's";
  // The settings' quotes are escaped inside the container's quotes.
  const std::string id = R"(\"6D6F6475546573740000000100000001\")";
  struct Case {
    std::string from, to, error;
  };
  const std::vector<Case> cases = {
      // A bad id.
      {id, R"(\"6D6F64755465737400000001\")", badId},
      {id, R"(\"6D6F647554657374000000010000000G\")", badId},
      // A short state, and one longer than its record gives.
      {"0800000000000000\"", "08000000000000\"", badSize},
      {"state 192", "state 191", badSize},
      // An unknown format.
      {R"(\"VST3\")", R"(\"CLAP\")", "open: unknown plugin format CLAP"},
      // A param given two inputs or two values, or named twice on the sheet.
      {"inputs 1 1", "inputs 2 1 1", "open: a plugin param has one value input at most"},
      {"values 1 1 0.25", "values 2 1 0.25 1 0.5",
       "open: a plugin param has one value set at most"},
      {"moved 1\nparam 1 ", "moved 2\nparam 1 \\\"Level\\\" 0.5 \\\"\\\"\nparam 1 ",
       "open: a plugin's sound sheet names a param twice"},
      // A value outside 0 to 1, set or on the sheet.
      {"values 1 1 0.25", "values 1 1 1.5", badValue},
      {"values 1 1 0.25", "values 1 1 nan", badValue},
      {R"(0.25 \"0.2500\")", R"(-0.25 \"0.2500\")", badValue},
      // Malformed, missing or trailing settings.
      {"state 192\n", "", malformed},
      {"inputs 1 1", "inputs 1 one", malformed},
      {R"(\"Test Synth\")", "Test Synth", malformed},
      {"moved 1\n", "moved 2\n", malformed},
      {"\\\"0.2500\\\"\n", "\\\"0.2500\\\"\nmore\n", malformed},
      // Ports that are neither an instrument's nor an effect's: an input more than the
      // record gives, and a sound out three channels wide.
      {"inputs 1 1", "inputs 0", badPorts},
      {"PORT 9 0 0 2", "PORT 9 0 0 3", badPorts},
  };
  for (const auto& c : cases) {
    CAPTURE(c.from);
    CAPTURE(c.to);
    nowhere.asked = 0;
    CHECK_THROWS_WITH_AS(open(with(good, c.from, c.to), nowhere), c.error.c_str(),
                         std::invalid_argument);
    CHECK(nowhere.asked == 0); // nothing was loaded for a record it refused
  }
  open(good, nowhere);
  CHECK(nowhere.asked == 1);
}

TEST_CASE("Save refuses a plugin node whose ports or reference it cannot write") {
  const Nowhere nowhere;
  Workspace workspace;
  PluginSetup setup;
  setup.reference = kSynth;
  setup.kind = PluginKind::kInstrument;
  const NodeId id = workspace.graph().addNode<PluginNode>(nowhere, setup);
  // A control input taken off by the graph, not by the node.
  workspace.graph().removePort(
      id, pluginAt(workspace, id).controlIn(InstrumentControl::kSustain));
  CHECK_THROWS_WITH_AS(save(workspace, nowhere),
                       "save: a plugin node's ports are not its own",
                       std::invalid_argument);

  struct Case {
    PluginReference reference;
    std::string error;
  };
  const std::vector<Case> cases = {
      {{"CLAP", "com.example.synth", "", "Synth", "", ""},
       "save: unknown plugin format CLAP"},
      {{"VST3", "5A1F", "", "Synth", "", ""}, "save: a VST3 class id is 32 hex digits"}};
  for (const auto& c : cases) {
    Workspace other;
    setup.reference = c.reference;
    other.graph().addNode<PluginNode>(nowhere, setup);
    CHECK_THROWS_WITH_AS(save(other, nowhere), c.error.c_str(), std::invalid_argument);
  }
}

TEST_CASE("a missing effect reopens as an effect and passes its input through") {
  const Nowhere nowhere;
  Workspace workspace;
  auto& graph = workspace.graph();
  PluginSetup setup;
  setup.reference = {"VST3", "0123456789ABCDEF0123456789ABCDEF", "Reverb.vst3", "Reverb",
                     "Vendor", "1.2"};
  setup.kind = PluginKind::kEffect;
  setup.state = kKeptState;
  setup.paramInputs = {7};
  const NodeId effect = graph.addNode<PluginNode>(nowhere, setup);
  const NodeId source = graph.addNode<Signal>();
  graph.connect(source, nodeAt<Signal>(workspace, source).out, effect,
                pluginAt(workspace, effect).audioIn());
  const NodeId capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(effect, pluginAt(workspace, effect).out(), capture,
                nodeAt<CaptureSinkNode>(workspace, capture).in());

  const auto saved = save(workspace, nowhere);
  auto reopened = open(saved, nowhere);
  auto& node = pluginAt(reopened, effect);
  CHECK(node.kind() == PluginKind::kEffect);
  CHECK(node.warnings() == std::vector<std::string>{"cannot find Reverb (Vendor 1.2)"});
  CHECK(node.paramInputs() == std::vector<PluginParamId>{7});
  CHECK(save(reopened, nowhere) == saved);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    run(reopened, block);
    for (std::uint32_t c = 0; c < 2; ++c) {
      const auto got = heard(reopened, capture, c);
      for (std::uint64_t i = 0; i < kFrames; ++i) {
        CAPTURE(i);
        REQUIRE(got[i] == signal(c, i));
      }
    }
  }
}

#ifndef MODULAR_VST3
TEST_CASE("a build with no format has none") { CHECK(pluginFormats().empty()); }
#endif

#ifdef MODULAR_VST3

// The cases on Modular's own fixture plugins (tests/fixtures/plugins/), in a build with
// the VST3 format.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "PluginFixtures.h"

using modular::test::FixtureResolver;

namespace {

constexpr PluginParamId kGain = 1;               // Test Gain's
constexpr PluginParamId kLong = 1;                // Test Delay's
constexpr PluginParamId kSize = 1, kPresets = 2;  // Test Big State's

PluginSetup setupOf(const FixtureResolver& fixtures, std::string_view name) {
  PluginSetup setup;
  setup.reference = fixtures.reference(name);
  return setup;
}

// The project tests/fixtures/plugin-project.modular holds: Test Synth playing the tune,
// its Level set to 0.25 by hand and given an input that nothing feeds, into a capture,
// beside a steady sibling into its own.
Workspace synthProject(const FixtureResolver& fixtures) {
  Workspace workspace;
  auto& graph = workspace.graph();
  const NodeId synth =
      graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"));
  auto& node = pluginAt(workspace, synth);
  node.setParam(kLevel, 0.25);
  node.addParamInput(kLevel);
  const NodeId tune = graph.addNode<Tune>();
  graph.connect(tune, nodeAt<Tune>(workspace, tune).out, synth, node.midiIn());
  const NodeId capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(synth, node.out(), capture,
                nodeAt<CaptureSinkNode>(workspace, capture).in());
  const NodeId steady = graph.addNode<Steady>();
  const NodeId sink = graph.addNode<CaptureSinkNode>(1);
  graph.connect(steady, nodeAt<Steady>(workspace, steady).out, sink,
                nodeAt<CaptureSinkNode>(workspace, sink).in());
  return workspace;
}

// Calls one of the fixtures' hooks (tests/fixtures/plugins/Fixture.h) in a bundle a node
// loaded, standing in for a person at the plugin's own window.
template <class... Args>
void hook(const FixtureResolver& fixtures, const char* bundle, const char* name,
          Args... args) {
  const auto library = fixtures.bundle(bundle) / "Contents" / "x86_64-win" / bundle;
  HMODULE module = LoadLibraryW(library.c_str());
  REQUIRE(module != nullptr);
  using Hook = void (*)(Args...);
  const auto call =
      reinterpret_cast<Hook>(reinterpret_cast<void*>(GetProcAddress(module, name)));
  REQUIRE(call != nullptr);
  call(args...);
  FreeLibrary(module);
}

// The settings Save wrote for the node with this id in a saved file.
std::string settingsIn(const std::string& file, NodeId id) {
  std::istringstream in(file);
  std::string word;
  while (in >> word)
    if (word == "NODE") {
      NodeId at = 0;
      std::string kind, settings;
      in >> at >> std::quoted(kind) >> word >> std::quoted(settings);
      if (at == id) return settings;
    }
  FAIL("no node " << id);
  return {};
}

} // namespace

TEST_CASE("Test Synth reopens with its value set and its inputs, and plays the same") {
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  // One synth whose Level is set by hand, with an input for it that nothing feeds, and
  // one whose Level input follows a value's steps.
  const NodeId set = graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"));
  const NodeId fed = graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Synth"));
  pluginAt(workspace, set).setParam(kLevel, 0.25);
  pluginAt(workspace, set).addParamInput(kLevel);
  const PortId level = pluginAt(workspace, fed).addParamInput(kLevel);
  const NodeId tune = graph.addNode<Tune>();
  const NodeId steps = graph.addNode<Steps>();
  graph.connect(steps, nodeAt<Steps>(workspace, steps).out, fed, level);
  std::vector<NodeId> captures;
  for (const NodeId synth : {set, fed}) {
    graph.connect(tune, nodeAt<Tune>(workspace, tune).out, synth,
                  pluginAt(workspace, synth).midiIn());
    captures.push_back(graph.addNode<CaptureSinkNode>(2));
    graph.connect(synth, pluginAt(workspace, synth).out(), captures.back(),
                  nodeAt<CaptureSinkNode>(workspace, captures.back()).in());
  }

  const auto saved = save(workspace, fixtures);
  auto reopened = open(saved, fixtures);
  CHECK(save(reopened, fixtures) == saved); // nothing has run: the same bytes
  auto& again = pluginAt(reopened, set);
  CHECK(again.loaded());
  CHECK(again.warnings().empty());
  CHECK(again.paramInputs() == std::vector<PluginParamId>{kLevel});
  CHECK(again.setValues() == std::map<PluginParamId, double>{{kLevel, 0.25}});
  CHECK(pluginAt(reopened, fed).paramInput(kLevel) == level);

  const auto wantSet = synthLeft([](std::uint64_t) { return 0.25; });
  const auto wantFed = synthLeft(stepsAt);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    for (auto* project : {&workspace, &reopened}) {
      run(*project, block);
      CHECK(heard(*project, captures[0]) == wantSet);
      CHECK(heard(*project, captures[1]) == wantFed);
    }
  }
}

TEST_CASE("Test Delay reopens with its value set and its input, and delays the same") {
  // Long, set by hand and heard, is in the state: reopened, the plugin delays by 101.
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const NodeId delay =
      graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Delay"));
  auto& node = pluginAt(workspace, delay);
  node.addParamInput(kLong);
  node.setParam(kLong, 1.0);
  const NodeId source = graph.addNode<Signal>();
  graph.connect(source, nodeAt<Signal>(workspace, source).out, delay, node.audioIn());
  const NodeId capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(delay, node.out(), capture,
                nodeAt<CaptureSinkNode>(workspace, capture).in());
  run(workspace, 64); // its processor hears Long

  const auto saved = save(workspace, fixtures);
  auto reopened = open(saved, fixtures);
  CHECK(pluginAt(reopened, delay).latencySamples() == 101);
  CHECK(pluginAt(reopened, delay).paramInputs() == std::vector<PluginParamId>{kLong});
  CHECK(pluginAt(reopened, delay).paramValue(kLong) == 1.0);
  CHECK(save(reopened, fixtures) == saved);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    for (auto* project : {&workspace, &reopened})
      for (std::uint32_t c = 0; c < 2; ++c) {
        run(*project, block);
        const auto got = heard(*project, capture, c);
        for (std::uint64_t i = 0; i < kFrames; ++i) {
          CAPTURE(i);
          REQUIRE(got[i] == (i < 101 ? 0.0f : signal(c, i - 101)));
        }
      }
  }
}

TEST_CASE("a project whose synth is not installed plays the rest, saved back unchanged") {
  FixtureResolver fixtures;
  auto project = synthProject(fixtures);
  const auto first = save(project, fixtures);
  // The fixture the web build opens is this Save's.
  CHECK(first == fixture("plugin-project.modular"));

  FixtureResolver elsewhere;
  elsewhere.remove(kSynth.classId);
  auto received = open(first, elsewhere);
  checkReceived(received);
  const auto returned = save(received, elsewhere);
  CHECK(returned == first);

  // Back where Test Synth is installed, it sounds as before.
  auto back = open(returned, fixtures);
  CHECK(pluginAt(back, idOf(back, isPlugin)).loaded());
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    run(back, block);
    CHECK(heard(back, idOf(back, isCapture(2))) ==
          synthLeft([](std::uint64_t) { return 0.25; }));
  }
}

TEST_CASE("Save past the 256 MiB limit names the largest node and its size") {
  // 10 MiB of state at the top, then 120 MiB inside a supernode, then 1 MiB at the top
  // again: 131 MiB, twice that as hex, so the file would pass 256 MiB. The node inside
  // is the largest, neither the first nor the last.
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto bigState = [&](Graph& in, double mebibytes) {
    const NodeId id =
        in.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Big State"));
    static_cast<PluginNode&>(in.node(id)).setParam(kSize, mebibytes / 255);
    return id;
  };
  bigState(graph, 10);
  const NodeId outer = graph.addNode<Supernode>();
  auto& inner = static_cast<Supernode&>(graph.node(outer)).inner();
  const NodeId big = bigState(inner, 120);
  bigState(graph, 1);
  auto& bigNode = static_cast<PluginNode&>(inner.node(big));
  CHECK(bigNode.paramText(kSize, 120.0 / 255) == "120 MiB");
  const auto error = "save: graph exceeds 256 MiB format limit; its largest node is "
                     "node " + std::to_string(big) + " in supernode " +
                     std::to_string(outer) + ", at 240.0 MiB";
  CHECK_THROWS_WITH_AS(save(workspace, fixtures), error.c_str(), std::invalid_argument);

  // At 2 MiB inside, it saves and reopens with its state.
  bigNode.setParam(kSize, 2.0 / 255);
  const auto saved = save(workspace, fixtures);
  auto reopened = open(saved, fixtures);
  auto& again = static_cast<PluginNode&>(
      static_cast<Supernode&>(reopened.graph().node(outer)).inner().node(big));
  CHECK(again.loaded());
  CHECK(again.paramValue(kSize) == 2.0 / 255);
  CHECK(again.state() == bigNode.state());
}

TEST_CASE("a value set by hand reopens as the plugin holds it, after a knob or a state") {
  // Test Gain's Gain set by hand, then moved again: by a knob turned in the plugin's own
  // window, or by a whole state set after it. What reopens is the later value, as the
  // plugin held it, never the one set first.
  const FixtureResolver fixtures;
  std::vector<std::uint8_t> threeQuarters;
  {
    Workspace other;
    const NodeId id =
        other.graph().addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"));
    pluginAt(other, id).setParam(kGain, 0.75);
    run(other, 64); // its processor hears it, so its state holds it
    threeQuarters = pluginAt(other, id).state();
  }
  for (const bool byKnob : {true, false}) {
    CAPTURE(byKnob);
    Workspace workspace;
    auto& graph = workspace.graph();
    const NodeId gain =
        graph.addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"));
    auto& node = pluginAt(workspace, gain);
    const NodeId source = graph.addNode<Signal>();
    graph.connect(source, nodeAt<Signal>(workspace, source).out, gain, node.audioIn());
    const NodeId capture = graph.addNode<CaptureSinkNode>(2);
    graph.connect(gain, node.out(), capture,
                  nodeAt<CaptureSinkNode>(workspace, capture).in());
    node.setParam(kGain, 0.25);
    run(workspace, 64);
    if (byKnob)
      hook(fixtures, "TestGain.vst3", "ModularFixtureTouch", 1u, 0.125);
    else
      node.setState(threeQuarters);
    const double want = byKnob ? 0.125 : 0.75;

    auto reopened = open(save(workspace, fixtures), fixtures);
    CHECK(pluginAt(reopened, gain).paramValue(kGain) == want);
    for (const auto block : kBlockSizes) {
      CAPTURE(block);
      run(reopened, block);
      // Test Gain's documented output with its side-chain silent: 2 * Gain * in.
      for (std::uint32_t c = 0; c < 2; ++c) {
        const auto got = heard(reopened, capture, c);
        for (std::uint64_t i = 0; i < kFrames; ++i) {
          CAPTURE(i);
          REQUIRE(got[i] == static_cast<float>(2 * want * signal(c, i)));
        }
      }
    }
  }
}

TEST_CASE("the sound sheet lists each param moved from its default in its own words") {
  const FixtureResolver fixtures;
  Workspace workspace;
  const NodeId id =
      workspace.graph().addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"));
  auto& gain = pluginAt(workspace, id);
  CHECK(gain.sheet() == SoundSheet{}); // as its maker set it

  gain.setParam(kGain, 0.25);
  CHECK(gain.sheet() ==
        SoundSheet{"", {{kGain, "Gain", 0.25, "-6.0 dB"}}}); // Bypass is at its default
  CHECK(settingsIn(save(workspace, fixtures), id).ends_with(
      "preset \"\"\nmoved 1\nparam 1 \"Gain\" 0.25 \"-6.0 dB\"\n"));

  // A knob a person turns in the plugin's own window, which no value set says.
  hook(fixtures, "TestGain.vst3", "ModularFixtureTouch", 1u, 0.125);
  CHECK(gain.sheet() == SoundSheet{"", {{kGain, "Gain", 0.125, "-12.0 dB"}}});
  CHECK(settingsIn(save(workspace, fixtures), id).ends_with(
      "moved 1\nparam 1 \"Gain\" 0.125 \"-12.0 dB\"\n"));
}

TEST_CASE("the sound sheet names the preset when the plugin reports one") {
  const FixtureResolver fixtures;
  Workspace workspace;
  const NodeId id = workspace.graph().addNode<PluginNode>(
      fixtures, setupOf(fixtures, "Test Big State"));
  auto& node = pluginAt(workspace, id);
  CHECK(node.sheet() == SoundSheet{"Init", {}});
  node.setParam(kPresets, 1.0); // its second preset, as its own browser would choose it
  CHECK(node.sheet() == SoundSheet{"Bright", {{kPresets, "Presets", 1.0, "Bright"}}});
  CHECK(settingsIn(save(workspace, fixtures), id).ends_with(
      "preset \"Bright\"\nmoved 1\nparam 2 \"Presets\" 1 \"Bright\"\n"));
}

#endif
