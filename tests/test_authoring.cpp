#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <chrono>
#include <thread>
#include <sstream>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <tuple>

#include "modular/Engine.h"
#include "modular/Workspace.h"
#include "modular/GraphExecution.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/GraphPersistence.h"
#include "modular/NodeWarnings.h"
#include "modular/Constraints.h"
#include "modular/Supernode.h"
#include "modular/nodes/ManualTriggerNode.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/MidiFileNode.h"
#include "modular/nodes/WavRecorderNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "SoundFontTestFiles.h"
#include "WavTestFiles.h"
#ifdef _WIN32
#include "modular/nodes/AudioOutputNode.h"
#endif

using namespace modular;
using namespace modular::nodes;

namespace {
// Test-owned unsigned 8-bit PCM, retained separately from the playback cursor.
// The shared container sees only the codec's opaque bytes.
class StoredAudio : public Node {
public:
  StoredAudio(Graph& graph, std::vector<std::byte> samples)
      : Node(graph), samples_(std::move(samples)) {
    output = addOutput(PortType::audio(1), "out");
  }
  const std::vector<std::byte>& content() const { return samples_; }
  void prepare(const PrepareInfo&) override { cursor_ = 0; }
  void process(ProcessContext& ctx) override {
    auto* outputSamples = ctx.audioOut(output).channels[0];
    for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
      outputSamples[f] = cursor_ < samples_.size()
          ? (std::to_integer<int>(samples_[cursor_++]) - 128) / 128.0f : 0;
  }
  PortId output;
private:
  std::vector<std::byte> samples_;
  std::size_t cursor_ = 0;
};
}

namespace {
// The graph editor's layout annotation, as these tests write and read it: the
// text Open gives a version 1 or 2 position, and the editor gives a moved node.
void place(Workspace& workspace, NodeId node, const std::string& xy) {
  workspace.setAnnotation(node, kGraphEditorPositionKey, xy);
}
std::optional<std::string> placed(const Workspace& workspace, NodeId node) {
  return workspace.annotation(node, kGraphEditorPositionKey);
}

struct GraphFiles {
  std::filesystem::path directory = std::filesystem::temp_directory_path() /
      ("modular-persistence-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  GraphFiles() { std::filesystem::create_directory(directory); }
  ~GraphFiles() {
    std::error_code error;
    std::filesystem::remove_all(directory, error);
  }
};
}

TEST_CASE("the shared container preserves a nodes stored audio independently of its cursor") {
  const NodeCodec codec{"test.stored-audio/1",
      [](const Node& n) { return typeid(n) == typeid(StoredAudio); },
      [](const Node& n) { return NodeContent{"", static_cast<const StoredAudio&>(n).content()}; },
      [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
        return g.restoreNode<StoredAudio>(id, ports, content.stored);
      }};
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.push_back(codec);
  Workspace authored;
  const auto id = authored.graph().addNode<StoredAudio>(std::vector<std::byte>{
      std::byte{0}, std::byte{64}, std::byte{128}, std::byte{192}, std::byte{255}});
  std::stringstream saved;
  {
    Engine engine(authored.graph(), 48000, 3);
    engine.process(3);
    saveGraph(authored, saved, codecs);
  }
  const auto serialized = saved.str();
  for (const std::uint32_t block : {3u, 17u}) {
    std::istringstream file(serialized);
    auto reopened = openGraph(file, codecs);
    auto& graph = reopened.graph();
    const auto sinkId = graph.addNode<CaptureSinkNode>(1);
    auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
    graph.connect(id, static_cast<StoredAudio&>(graph.node(id)).output, sinkId, sink.in());
    Engine engine(graph, 48000, block);
    while (engine.streamTime() < 7)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, 7 - engine.streamTime())));
    CHECK(sink.samples() == std::vector<float>{-1, -0.5f, 0, 0.5f, 127 / 128.0f, 0, 0});
  }
}

TEST_CASE("shared file save replaces complete graphs at Unicode paths and retains files on failure") {
  GraphFiles files;
  const auto path = files.directory / std::filesystem::path(u8"作曲-é.modular");
  Workspace workspace;
  const auto id = workspace.graph().addNode<ConstFloatNode>(0.25f);
  saveGraphFile(workspace, path, primitiveCodecs());
  auto loaded = openGraphFile(path, primitiveCodecs());
  CHECK(static_cast<ConstFloatNode&>(loaded.graph().node(id)).constant() == 0.25f);
  static_cast<ConstFloatNode&>(workspace.graph().node(id)).setConstant(0.5f);
  saveGraphFile(workspace, path, primitiveCodecs());
  loaded = openGraphFile(path, primitiveCodecs());
  CHECK(static_cast<ConstFloatNode&>(loaded.graph().node(id)).constant() == 0.5f);
  workspace.graph().addNode<TriggerAtNode>(0);
  CHECK_THROWS_AS(saveGraphFile(workspace, path, primitiveCodecs()), std::invalid_argument);
  loaded = openGraphFile(path, primitiveCodecs());
  CHECK(loaded.graph().nodeCount() == 1);
  CHECK_THROWS_AS(openGraphFile(files.directory / "missing", primitiveCodecs()),
                  std::invalid_argument);
  CHECK_THROWS_AS(saveGraphFile(loaded, files.directory, primitiveCodecs()),
                  std::invalid_argument);
  CHECK(std::distance(std::filesystem::directory_iterator(files.directory),
                       std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("open rejects corrupt identities ports settings content and references without replacement") {
  const std::string valid =
      "MODULAR_GRAPH 1\nNEXT 99\nNODES 2\n"
      "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
      "POSITION 0 0\nINPUTS 0\nOUTPUTS 1\nPORT 1 1 3 \"value\"\n"
      "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
      "POSITION -17 31\nINPUTS 2\nPORT 3 0 1 \"in\"\nPORT 4 1 3 \"gain\"\n"
      "OUTPUTS 1\nPORT 5 0 1 \"out\"\nWIRES 1\nWIRE 2 1 6 4\nEND\n";
  std::istringstream original(valid);
  auto current = openGraph(original, primitiveCodecs());
  for (const auto& [before, after] : std::vector<std::pair<std::string, std::string>>{
       {"MODULAR_GRAPH 1", "MODULAR_GRAPH 4"},
       {"MODULAR_GRAPH 1", "MODULAR_GRAPH 3"},
       {"modular.const-float/1", "unknown/1"},
       {"NEXT 99", "NEXT 6"}, {"NEXT 99", "NEXT 0"},
       {"NEXT 99", "NEXT 4294967297"}, {"NODES 2", "NODES -1"},
       {"NODE 6", "NODE 2"}, {"PORT 3 0 1", "PORT 1 0 1"},
       {"PORT 3 0 1", "PORT 6 0 1"}, {"PORT 1 1 3", "PORT 0 1 1"},
       {"PORT 1 1 3", "PORT 1 7 1"}, {"PORT 1 1 3", "PORT 1 0 1"},
       {"INPUTS 2\nPORT 3 0 1 \"in\"", "INPUTS 1"},
       {"SETTINGS \"0.5\"", "SETTINGS \"nan\""},
       {"SETTINGS \"1\"", "SETTINGS \"0\""},
       {"SETTINGS \"1\"", "SETTINGS \"1 junk\""},
       {"CONTENT \"\"", "CONTENT \"01\""}, {"CONTENT \"\"", "CONTENT \"0z\""},
       {"CONTENT \"\"", "CONTENT \"0\""}, {"POSITION 0 0", "POSITION nan 0"},
       {"POSITION 0 0", "POSITION 0 inf"}, {"POSITION 0 0\n", ""},
       {"WIRE 2 1 6 4", "WIRE 2 1 66 4"}, {"WIRE 2 1 6 4", "WIRE 2 1 6 3"},
       {"END", "ANNOTATIONS 0\nEND"}, // versions 1 and 2 have no app part
       {"WIRES 1", "WIRES 2\nWIRE 2 1 6 4"}, {"END", "END junk"}, {"END", ""}}) {
    auto corrupt = valid;
    const auto at = corrupt.find(before);
    REQUIRE(at != std::string::npos);
    corrupt.replace(at, before.size(), after);
    std::istringstream input(corrupt);
    INFO(before, " -> ", after);
    CHECK_THROWS_AS(current = openGraph(input, primitiveCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeCount() == 2);
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(2)).constant() == 0.5f);
  }
  const auto next = current.graph().addNode<ConstFloatNode>(1.0f);
  CHECK(next == 100);
}

TEST_CASE("save rejects unsupported and nested content without emitting a partial graph") {
  Workspace workspace;
  workspace.graph().addNode<ConstFloatNode>(1.0f);
  workspace.graph().addNode<TriggerAtNode>(0);
  std::ostringstream output;
  CHECK_THROWS_AS(saveGraph(workspace, output, primitiveCodecs()), std::invalid_argument);
  CHECK(output.str().empty());
  // An unsupported node refuses the save at any depth.
  Workspace nested;
  const auto outer = nested.graph().addNode<Supernode>();
  auto& middle = static_cast<Supernode&>(nested.graph().node(outer)).inner();
  const auto deep = middle.addNode<Supernode>();
  static_cast<Supernode&>(middle.node(deep)).inner().addNode<TriggerAtNode>(0);
  CHECK_THROWS_AS(saveGraph(nested, output, primitiveCodecs()), std::invalid_argument);
  CHECK(output.str().empty());
  Workspace inner;
  inner.graph().addNode<MixNode>(2, 1);
  CHECK_NOTHROW(saveGraph(inner, output, primitiveCodecs()));
}

TEST_CASE("an exhausted saved identity source never wraps or reuses a deleted identity") {
  std::istringstream input("MODULAR_GRAPH 1\nNEXT 4294967296\nNODES 0\nWIRES 0\nEND\n");
  auto loaded = openGraph(input, primitiveCodecs());
  CHECK_THROWS_AS(loaded.graph().addNode<ConstFloatNode>(1.0f), std::invalid_argument);
  CHECK(loaded.graph().nodeCount() == 0);
}

TEST_CASE("mixer growth from a nearly exhausted saved graph fails before changing its configuration") {
  std::istringstream input(
      "MODULAR_GRAPH 1\nNEXT 4294967295\nNODES 1\n"
      "NODE 4 \"modular.mix/1\"\nSETTINGS \"1\"\nCONTENT \"\"\nPOSITION 48 50\n"
      "INPUTS 2\nPORT 1 0 1 \"in0\"\nPORT 2 0 1 \"in1\"\n"
      "OUTPUTS 1\nPORT 3 0 1 \"out\"\nWIRES 0\nEND\n");
  auto loaded = openGraph(input, primitiveCodecs());
  auto& mix = static_cast<MixNode&>(loaded.graph().node(4));
  CHECK_THROWS_AS(mix.configure(loaded.graph(), 4, 4, 2), std::invalid_argument);
  CHECK(mix.inputCount() == 2);
  CHECK(mix.channels() == 1);
  for (const auto& port : mix.inputs()) CHECK(port.type == PortType::audio(1));
  CHECK(mix.outputs()[0].type == PortType::audio(1));
  // A smaller valid edit still gets the last available identity, proving the
  // rejected request did not consume identities or partially change port types.
  mix.configure(loaded.graph(), 4, 3, 1);
  CHECK(mix.in(2) == std::numeric_limits<PortId>::max());
  for (const auto& port : mix.inputs()) CHECK(port.type == PortType::audio(1));
  CHECK(mix.outputs()[0].type == PortType::audio(1));
  std::stringstream saved;
  CHECK_NOTHROW(saveGraph(loaded, saved, primitiveCodecs()));
  CHECK_NOTHROW(openGraph(saved, primitiveCodecs()));
}

TEST_CASE("a client can run and release a graph on a worker before editing and running again") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto gain = graph.addNode<GainNode>(1);
  auto& node = static_cast<GainNode&>(graph.node(gain));
  GraphExecution execution;
  const auto waitFor = [&](GraphExecution::State expected) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (execution.state() != expected && std::chrono::steady_clock::now() < deadline)
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    REQUIRE(execution.state() == expected);
  };
  for (int run = 0; run < 2; ++run) {
    execution.start(graph, 48000, 127);
    waitFor(GraphExecution::State::Running);
    place(workspace, gain, "101 173");
    execution.stop();
    waitFor(GraphExecution::State::Idle);
    node.setChannels(graph, gain, 2);
  }
  graph.connect(gain, node.out(), gain, node.in());
  execution.start(graph, 48000, 127);
  waitFor(GraphExecution::State::Failed);
  CHECK(execution.errorMessage().find("cycle") != std::string::npos);
  graph.disconnect(gain, node.in());
  execution.start(graph, 48000, 127);
  waitFor(GraphExecution::State::Running);
  execution.stop();
  waitFor(GraphExecution::State::Idle);
}

namespace {
class FailedBoundary : public Node {
public:
  explicit FailedBoundary(Graph& graph) : Node(graph) {}
  void process(ProcessContext&) override { failed_ = true; }
  std::string errorMessage() const override { return failed_ ? "boundary: unavailable" : ""; }
private:
  bool failed_ = false;
};
}

TEST_CASE("a worker reports a processing boundary failure and releases execution") {
  Graph graph;
  graph.addNode<FailedBoundary>();
  GraphExecution execution;
  execution.start(graph);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (execution.active() && std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  CHECK(execution.state() == GraphExecution::State::Failed);
  CHECK(execution.errorMessage() == "boundary: unavailable");
}

namespace {
class SteadySignal : public Node {
public:
  SteadySignal(Graph& graph, std::uint32_t channels) : Node(graph) {
    output_ = addOutput(PortType::audio(channels), "out");
  }
  PortId out() const { return output_; }
  void process(ProcessContext& ctx) override {
    const auto output = ctx.audioOut(output_);
    for (std::uint32_t c = 0; c < output.numChannels; ++c)
      for (std::uint32_t f = 0; f < ctx.numFrames(); ++f) output.channels[c][f] = 0.25f;
  }
private:
  PortId output_ = kNoPort;
};

class ValueCapture : public Node {
public:
  explicit ValueCapture(Graph& graph) : Node(graph) {
    input_ = addInput(PortType::value(subtype::Float), "in");
  }
  PortId in() const { return input_; }
  float observed = 0;
  void process(ProcessContext& ctx) override {
    observed = ctx.valueIn(input_).valueAt<float>(0);
  }
private:
  PortId input_ = kNoPort;
};
} // namespace

namespace {
class MidiLog : public Node {
public:
  using Record = std::tuple<std::uint64_t, int, int, int>;
  explicit MidiLog(Graph& graph) : Node(graph) {
    input = addInput(PortType::event(subtype::Midi), "in");
  }
  void process(ProcessContext& ctx) override {
    for (const auto& event : ctx.eventsIn(input)) {
      const auto message = event.as<MidiMsg>();
      records.emplace_back(ctx.blockStartFrame() + event.offset,
                           message.status, message.data1, message.data2);
    }
  }
  PortId input;
  std::vector<Record> records;
};
}

TEST_CASE("saved MIDI file content plays independently of its removed import source") {
  GraphFiles files;
  const auto imported = files.directory / "import.mid";
  std::filesystem::copy_file(std::filesystem::path(MODULAR_TEST_FIXTURES) / "one-note.mid",
                             imported);
  Workspace authored;
  const auto id = authored.graph().addNode<MidiFileNode>(imported);
  const auto saved = files.directory / "owned.modular";
  saveGraphFile(authored, saved, primitiveCodecs());
  REQUIRE(std::filesystem::remove(imported));
  for (const auto rate : {8000.0, 44100.0}) {
    for (const std::uint32_t block : {17u, 127u, 512u}) {
      auto restored = openGraphFile(saved, primitiveCodecs());
      auto& graph = restored.graph();
      auto& midi = static_cast<MidiFileNode&>(graph.node(id));
      REQUIRE(midi.ready());
      const auto start = graph.addNode<TriggerAtNode>(101);
      const auto logId = graph.addNode<MidiLog>();
      auto& log = static_cast<MidiLog&>(graph.node(logId));
      graph.connect(start, static_cast<TriggerAtNode&>(graph.node(start)).trigger(),
                    id, midi.trigger());
      graph.connect(id, midi.midi(), logId, log.input);
      Engine engine(graph, rate, block);
      const auto horizon = static_cast<std::uint64_t>(rate) + 137;
      while (engine.streamTime() < horizon)
        engine.process(static_cast<std::uint32_t>(
            std::min<std::uint64_t>(block, horizon - engine.streamTime())));
      CHECK(log.records == std::vector<MidiLog::Record>{
          {101, 0x90, 60, 100},
          {101 + static_cast<std::uint64_t>(rate / 2), 0x90, 60, 0}});
    }
  }
}

namespace {
struct PlaybackGraph {
  Workspace workspace;
  NodeId start, stop, midi, allocator, mix, gain;
  explicit PlaybackGraph(std::optional<MidiFile> file = {}) {
    auto& graph = workspace.graph();
    start = graph.addNode<ManualTriggerNode>();
    stop = graph.addNode<ManualTriggerNode>(ManualTriggerNode::Label::Stop);
    midi = file ? graph.addNode<MidiFileNode>(std::move(*file))
        : graph.addNode<MidiBlockNode>(std::vector<MidiBlockNode::Entry>{
        {7, {0x90, 60, 100}}, {11, {0xb3, 7, 90}}, {13, {0x91, 64, 80}},
        {181, {0x80, 60, 0}}, {233, {0x81, 64, 0}}});
    allocator = graph.addNode<VoiceAllocatorNode>(3);
    auto& voices = static_cast<VoiceAllocatorNode&>(graph.node(allocator));
    graph.removePort(allocator, voices.voice(1)); // retain private IDs across a gap
    mix = graph.addNode<MixNode>(2, 1);
    auto& mixer = static_cast<MixNode&>(graph.node(mix));
    for (std::uint32_t i = 0; i < 2; ++i) {
      const auto synth = graph.addNode<SineSynthNode>();
      auto& node = static_cast<SineSynthNode&>(graph.node(synth));
      graph.connect(allocator, voices.voice(i), synth, node.midiIn());
      graph.connect(synth, node.out(), mix, mixer.in(i));
    }
    auto& block = static_cast<MidiBlockNode&>(graph.node(midi));
    graph.connect(start, static_cast<ManualTriggerNode&>(graph.node(start)).trigger(),
                  midi, block.trigger());
    graph.connect(stop, static_cast<ManualTriggerNode&>(graph.node(stop)).trigger(),
                  midi, block.stop());
    graph.connect(midi, block.midi(), allocator, voices.midiIn());
    gain = graph.addNode<GainNode>(1);
    auto& level = static_cast<GainNode&>(graph.node(gain));
    const auto constant = graph.addNode<ConstFloatNode>(0.375f);
    graph.connect(constant, static_cast<ConstFloatNode&>(graph.node(constant)).value(),
                  gain, level.gain());
    graph.connect(mix, mixer.out(), gain, level.in());
    place(workspace, midi, "137.25 -81.5");
    const auto deleted = graph.addNode<ManualTriggerNode>();
    graph.removeNode(deleted);
  }
};

struct PlaybackResult {
  std::vector<float> samples;
  std::vector<MidiLog::Record> events;
  friend bool operator==(const PlaybackResult&, const PlaybackResult&) = default;
};

PlaybackResult renderPlayback(Workspace& workspace, const PlaybackGraph& ids,
                              std::uint32_t block, bool signal = true) {
  auto& graph = workspace.graph();
  const auto sinkId = graph.addNode<CaptureSinkNode>(1);
  auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
  graph.connect(ids.gain, static_cast<GainNode&>(graph.node(ids.gain)).out(),
                sinkId, sink.in());
  const auto logId = graph.addNode<MidiLog>();
  auto& log = static_cast<MidiLog&>(graph.node(logId));
  graph.connect(ids.midi, static_cast<MidiBlockNode&>(graph.node(ids.midi)).midi(),
                logId, log.input);
  Engine engine(graph, 48000, block);
  // Explicit input frames are independent of dispatch size, including restart
  // while notes are held and Stop before the sequence's natural completion.
  for (const std::uint64_t boundary : {101u, 149u, 317u, 701u}) {
    while (engine.streamTime() < boundary)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, boundary - engine.streamTime())));
    if (signal && boundary != 701)
      static_cast<ManualTriggerNode&>(graph.node(
          boundary == 317 ? ids.stop : ids.start)).press();
  }
  return {sink.samples(), log.records};
}
}

TEST_CASE("a reopened playback graph preserves sound identities and configuration but no activity") {
  PlaybackGraph authored;
  auto& graph = authored.workspace.graph();
  std::stringstream before;
  saveGraph(authored.workspace, before, primitiveCodecs());
  std::stringstream active;
  {
    Engine engine(graph, 48000, 17);
    static_cast<ManualTriggerNode&>(graph.node(authored.start)).press();
    engine.process(17); // both voices sounding, with scheduled events still ahead
    static_cast<ManualTriggerNode&>(graph.node(authored.stop)).press(); // pending control
    saveGraph(authored.workspace, active, primitiveCodecs());
  }
  CHECK(active.str() == before.str());
  auto idle = openGraph(active, primitiveCodecs());
  CHECK(idle.graph().nodeIds() == graph.nodeIds());
  CHECK(idle.graph().nextIdentity() == graph.nextIdentity());
  CHECK(placed(idle, authored.midi) == "137.25 -81.5");
  std::stringstream resaved;
  saveGraph(idle, resaved, primitiveCodecs());
  CHECK(resaved.str() == before.str()); // includes ordered wires, names and port IDs
  auto& voices = static_cast<VoiceAllocatorNode&>(idle.graph().node(authored.allocator));
  CHECK(voices.voiceCount() == 2);
  CHECK(static_cast<ManualTriggerNode&>(idle.graph().node(authored.stop)).label() ==
        ManualTriggerNode::Label::Stop);
  const auto silent = renderPlayback(idle, authored, 127, false);
  CHECK(silent.events.empty());
  CHECK(std::all_of(silent.samples.begin(), silent.samples.end(),
                    [](float sample) { return sample == 0; }));

  PlaybackGraph reference;
  const auto expected = renderPlayback(reference.workspace, reference, 17);
  REQUIRE(!expected.events.empty());
  REQUIRE(std::any_of(expected.samples.begin(), expected.samples.end(),
                      [](float sample) { return sample != 0; }));
  for (const std::uint32_t block : {17u, 127u, 512u}) {
    std::istringstream saved(before.str());
    auto reopened = openGraph(saved, primitiveCodecs());
    CHECK(renderPlayback(reopened, authored, block) == expected);
  }
}

TEST_CASE("saved parsed MIDI preserves tempo timing channel messages tails and sample-rate preparation") {
  // Format 1, 500 PPQ: two simultaneous notes, all channel-message shapes,
  // running status, skipped SysEx and a tempo change at tick 3.
  const std::vector<std::uint8_t> bytes{
      'M','T','h','d', 0,0,0,6, 0,1, 0,2, 1,244,
      'M','T','r','k', 0,0,0,18,
      0,255,81,3,7,161,32, 3,255,81,3,15,66,64, 7,255,47,0,
      'M','T','r','k', 0,0,0,36,
      1,0x90,60,100, 0,0x91,64,80, 0,0xc3,9, 0,10,
      0,0xd3,12, 0,0xb3,7,90, 0,0xa3,60,45, 0,0xe3,1,64,
      2,0xf0,1,0xf7, 7,0xff,0x2f,0};
  const auto file = MidiFile::parse(bytes);
  CHECK(file.skippedSysExEvents() == 1);
  CHECK(file.durationSeconds() == doctest::Approx(0.017));
  PlaybackGraph authored(file);
  std::stringstream before;
  saveGraph(authored.workspace, before, primitiveCodecs());
  for (const auto rate : {44100.0, 96000.0}) {
    std::istringstream input(before.str());
    auto running = openGraph(input, primitiveCodecs());
    {
      Engine engine(running.graph(), rate, 127);
      static_cast<ManualTriggerNode&>(running.graph().node(authored.start)).press();
      engine.process(127);
      std::stringstream active;
      saveGraph(running, active, primitiveCodecs());
      CHECK(active.str() == before.str());
    }
  }
  PlaybackGraph reference(file);
  const auto expected = renderPlayback(reference.workspace, reference, 17);
  REQUIRE(expected.events.size() > 8);
  // Start at 149 replaces the earlier sequence's event due at that instant.
  CHECK(expected.events.front() == MidiLog::Record{197, 0x90, 60, 100});
  for (const auto block : {17u, 127u, 512u}) {
    std::istringstream input(before.str());
    auto reopened = openGraph(input, primitiveCodecs());
    CHECK(renderPlayback(reopened, authored, block) == expected);
  }
}

namespace {
std::string contentHex(const std::string& text) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string result;
  for (const unsigned char c : text) {
    result += kDigits[c >> 4];
    result += kDigits[c & 15];
  }
  return result;
}

// A saved graph holding one MIDI block or MIDI file node, id 4, with the given content.
std::string midiNodeGraph(const std::string& kind, const std::string& settings,
                          const std::string& content) {
  return "MODULAR_GRAPH 1\nNEXT 5\nNODES 1\nNODE 4 \"modular." + kind +
      "/1\"\nSETTINGS \"" + settings + "\"\nCONTENT \"" + contentHex(content) +
      "\"\nPOSITION 0 0\nINPUTS 2\nPORT 1 2 1 \"start\"\n"
      "PORT 2 2 1 \"stop\"\nOUTPUTS 1\nPORT 3 2 2 \"midi\"\nWIRES 0\nEND\n";
}
}

TEST_CASE("malformed stored MIDI is rejected without replacing the current authored graph") {
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& content : {
       "-1 0 0", "nan 0 0", "inf 0 0", "1 -1 0", "1 0 -1",
       "1 0 999999999999", "1 0 1", "1 0 0 junk",
       "1 0 1 nan 144 60 100", "1 0 1 -0.1 144 60 100", "1 0 1 2 144 60 100",
       "1 0 2 0.5 144 60 100 0.25 128 60 0",
       "1 0 1 0 256 60 100", "1 0 1 0 240 60 100", "1 0 1 0 127 60 100",
       "1 0 1 0 144 128 100", "1 0 1 0 144 60 128", "1 0 1 0 192 9 1"}) {
    INFO(content);
    std::istringstream input(midiNodeGraph("midi-file", "loaded", content));
    CHECK_THROWS_AS(current = openGraph(input, primitiveCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
  for (const auto& content : {"-1", "99999999999", "1 -1 144 60 100",
       "1 18446744073709551616 144 60 100", "2 7 144 60 100 6 128 60 0",
       "1 7 144 128 100", "0 junk"}) {
    std::istringstream input(midiNodeGraph("midi-block", "", content));
    CHECK_THROWS_AS(current = openGraph(input, primitiveCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  }
  for (const auto& settings : {"empty", "missing", "loaded/2"}) {
    std::istringstream input(midiNodeGraph("midi-file", settings, "1 0 0"));
    CHECK_THROWS_AS(openGraph(input, primitiveCodecs()), std::invalid_argument);
  }
}

TEST_CASE("stored MIDI file times keep the digits that recover each double as earlier saves wrote them") {
  // Q:1/4=90 (666,667 us per quarter) at 480 ticks per quarter, a note from tick 40 to
  // tick 15,000: neither time is a short decimal. The expected text is what Save wrote
  // while MIDI times were long doubles, MSVC's 64-bit ones, so a graph saved then
  // reopens to the same times and saves the same bytes.
  const std::vector<std::uint8_t> bytes{
      'M','T','h','d', 0,0,0,6, 0,0, 0,1, 1,224,
      'M','T','r','k', 0,0,0,20,
      0,0xff,0x51,3,0x0a,0x2c,0x2b, 40,0x90,60,100, 0xf4,0x70,0x80,60,0, 0,0xff,0x2f,0};
  const auto file = MidiFile::parse(bytes);
  Workspace authored;
  authored.graph().addNode<MidiFileNode>(file);
  const std::string times = "20.833343750000001 0 2\n0.055555583333333332 144 60 100\n"
      "20.833343750000001 128 60 0\n";
  const auto earlier = midiNodeGraph("midi-file", "loaded", times);
  // Earlier saves wrote container version 1. Save now writes version 3, whose
  // port records differ and whose positions are annotations, and the same CONTENT.
  const auto graphPart =
      "MODULAR_GRAPH 3\nNEXT 5\nNODES 1\nNODE 4 \"modular.midi-file/1\"\n"
      "SETTINGS \"loaded\"\nCONTENT \"" + contentHex(times) + "\"\n"
      "INPUTS 2\nPORT 1 2 1 0 \"start\"\nPORT 2 2 1 0 \"stop\"\n"
      "OUTPUTS 1\nPORT 3 2 2 0 \"midi\"\nWIRES 0\n";
  const auto written = graphPart + "ANNOTATIONS 0\nEND\n";
  std::stringstream saved;
  saveGraph(authored, saved, primitiveCodecs());
  CHECK(saved.str() == written);
  std::istringstream input(earlier);
  const auto reopened = openGraph(input, primitiveCodecs());
  const auto& reopenedFile =
      static_cast<const MidiFileNode&>(reopened.graph().node(4)).file();
  CHECK(reopenedFile.durationSeconds() == file.durationSeconds());
  REQUIRE(reopenedFile.entries().size() == 2);
  for (std::size_t i = 0; i < 2; ++i)
    CHECK(reopenedFile.entries()[i].seconds == file.entries()[i].seconds);
  // The earlier file's POSITION 0 0 comes back as the graph editor's annotation.
  std::stringstream resaved;
  saveGraph(reopened, resaved, primitiveCodecs());
  CHECK(resaved.str() == graphPart +
      "ANNOTATIONS 1\nANNOTATION 0 4 0 \"graph-editor.position\" \"0 0\"\nEND\n");
}

TEST_CASE("an unready MIDI import can be reopened and repaired and failed replacement keeps content") {
  Workspace authored;
  const auto id = authored.graph().addNode<MidiFileNode>();
  auto& midi = static_cast<MidiFileNode&>(authored.graph().node(id));
  CHECK_THROWS_AS(midi.import("missing.mid"), std::invalid_argument);
  CHECK(!midi.ready());
  CHECK(!midi.importError().empty());
  std::stringstream saved;
  saveGraph(authored, saved, primitiveCodecs());
  auto repaired = openGraph(saved, primitiveCodecs());
  auto& node = static_cast<MidiFileNode&>(repaired.graph().node(id));
  CHECK(!node.ready());
  CHECK_THROWS_AS(Engine(repaired.graph(), 48000, 17), std::invalid_argument);
  node.import(std::filesystem::path(MODULAR_TEST_FIXTURES) / "one-note.mid");
  CHECK(node.ready());
  std::stringstream before;
  saveGraph(repaired, before, primitiveCodecs());
  CHECK_THROWS_AS(node.import("missing.mid"), std::invalid_argument);
  CHECK(node.ready());
  std::stringstream after;
  saveGraph(repaired, after, primitiveCodecs());
  CHECK(after.str() == before.str());
  CHECK_NOTHROW(Engine(repaired.graph(), 48000, 17));
}

namespace {
// What a client that saves soundfont nodes passes: the primitives' codecs and,
// beside them, the soundfont node's, which primitiveCodecs() leaves out.
std::vector<NodeCodec> soundFontClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), soundFontCodecs().begin(), soundFontCodecs().end());
  return codecs;
}

std::string bytesHex(const sf2test::Bytes& bytes) {
  return contentHex(std::string(bytes.begin(), bytes.end()));
}

// Two presets, each one zone of a 32 kHz sample: a steady level at bank 0
// program 0, the file's lowest preset, and a sine at bank 1 program 5.
sf2test::Bytes twoPresetSoundFont() {
  using namespace sf2test;
  File file;
  std::vector<std::int16_t> sine(1500);
  for (std::size_t i = 0; i < sine.size(); ++i)
    sine[i] = static_cast<std::int16_t>(std::lround(12000 * std::sin(0.05 * i)));
  file.samples.push_back({"steady", std::vector<std::int16_t>(1500, 3000), 32000});
  file.samples.push_back({"sine", std::move(sine), 32000});
  file.instruments.push_back({"steady", {{{set(gen::kSampleId, 0)}}}});
  file.instruments.push_back({"sine", {{{set(gen::kSampleId, 1)}}}});
  file.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  file.presets.push_back({"sine", 5, 1, {{{set(gen::kInstrument, 1)}}}});
  return build(file);
}

// Start -> a MIDI block of two overlapping notes -> a soundfont node, empty
// until a test loads it. Every node has a codec, so the graph saves as authored.
// A node with control inputs has its volume, pan and expression each fed by a
// constant at rest, so it plays as a node without them: its other controls
// rest at zero, which an unwired input reads.
struct SoundFontGraph {
  Workspace workspace;
  NodeId start = kNoNode, notes = kNoNode, synth = kNoNode;
  explicit SoundFontGraph(
      SoundFontNode::Controls controls = SoundFontNode::Controls::kHeld) {
    auto& graph = workspace.graph();
    start = graph.addNode<ManualTriggerNode>();
    notes = graph.addNode<MidiBlockNode>(std::vector<MidiBlockNode::Entry>{
        {7, {0x90, 60, 100}}, {13, {0x91, 67, 90}}, {1031, {0x80, 60, 0}},
        {1307, {0x81, 67, 0}}});
    synth = graph.addNode<SoundFontNode>(controls);
    auto& midi = static_cast<MidiBlockNode&>(graph.node(notes));
    graph.connect(start, static_cast<ManualTriggerNode&>(graph.node(start)).trigger(),
                  notes, midi.trigger());
    graph.connect(notes, midi.midi(), synth, synthNode().midiIn());
    if (!synthNode().hasControlInputs()) return;
    using Control = SoundFontNode::Control;
    for (const auto& [control, rest] :
         {std::pair{Control::kVolume, 100.0f}, std::pair{Control::kPan, 64.0f},
          std::pair{Control::kExpression, 127.0f}}) {
      const auto source = graph.addNode<ConstFloatNode>(rest);
      graph.connect(source, static_cast<ConstFloatNode&>(graph.node(source)).value(),
                    synth, synthNode().controlIn(control));
    }
  }
  SoundFontNode& synthNode() {
    return static_cast<SoundFontNode&>(workspace.graph().node(synth));
  }
};

// Starts the notes on frame 101 at every block size and captures the stereo
// output, interleaved, to frame 3001.
std::vector<float> renderSoundFont(Workspace& workspace, const SoundFontGraph& ids,
                                   double rate, std::uint32_t block) {
  auto& graph = workspace.graph();
  const auto sinkId = graph.addNode<CaptureSinkNode>(2);
  auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
  graph.connect(ids.synth, static_cast<SoundFontNode&>(graph.node(ids.synth)).out(),
                sinkId, sink.in());
  Engine engine(graph, rate, block);
  const auto runTo = [&](std::uint64_t end) {
    while (engine.streamTime() < end)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, end - engine.streamTime())));
  };
  runTo(101);
  static_cast<ManualTriggerNode&>(graph.node(ids.start)).press();
  runTo(3001);
  return sink.samples();
}

bool sounds(const std::vector<float>& samples) {
  return std::any_of(samples.begin(), samples.end(), [](float s) { return s != 0; });
}
} // namespace

TEST_CASE("a saved soundfont node reopens with its whole file preset and voice limit after the file is deleted") {
  GraphFiles files;
  auto font = twoPresetSoundFont();
  font.insert(font.end(), {7, 0, 9}); // after the RIFF chunk, but part of the file
  const auto source = files.directory / "instrument.sf2";
  std::ofstream(source, std::ios::binary)
      .write(reinterpret_cast<const char*>(font.data()),
             static_cast<std::streamsize>(font.size()));
  const auto author = [](SoundFontNode& node) {
    node.setPreset(1, 5);
    node.setVoiceLimit(1); // the second, overlapping note meets a full pool
  };
  SoundFontGraph authored;
  authored.synthNode().load(source);
  author(authored.synthNode());
  const auto codecs = soundFontClientCodecs();
  const auto saved = files.directory / "instrument.modular";
  saveGraphFile(authored.workspace, saved, codecs);
  REQUIRE(std::filesystem::remove(source));
  std::stringstream text;
  text << std::ifstream(saved, std::ios::binary).rdbuf();
  const auto content = "SETTINGS \"loaded 1 5 1\"\nCONTENT \"" + bytesHex(font) + "\"\n";
  CHECK(text.str().find(content) != std::string::npos);

  for (const double rate : {44100.0, 48000.0}) {
    SoundFontGraph reference;
    reference.synthNode().load(font);
    author(reference.synthNode());
    const auto expected = renderSoundFont(reference.workspace, reference, rate, 17);
    REQUIRE(sounds(expected));
    for (const std::uint32_t block : {1u, 17u, 127u, 512u}) {
      CAPTURE(rate);
      CAPTURE(block);
      auto reopened = openGraphFile(saved, codecs);
      auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
      REQUIRE(node.ready());
      CHECK(node.bank() == 1);
      CHECK(node.program() == 5);
      CHECK(node.voiceLimit() == 1);
      CHECK(renderSoundFont(reopened, authored, rate, block) == expected);
    }
  }
}

TEST_CASE("saving a soundfont node during a run writes only its authored content") {
  SoundFontGraph authored;
  authored.synthNode().load(twoPresetSoundFont());
  authored.synthNode().setPreset(1, 5);
  authored.synthNode().setVoiceLimit(3);
  const auto codecs = soundFontClientCodecs();
  std::stringstream idle;
  saveGraph(authored.workspace, idle, codecs);
  auto& graph = authored.workspace.graph();
  Engine engine(graph, 48000, 127);
  static_cast<ManualTriggerNode&>(graph.node(authored.start)).press();
  engine.process(127); // both notes sounding, with their note-offs still ahead
  std::stringstream running;
  saveGraph(authored.workspace, running, codecs);
  CHECK(running.str() == idle.str());
}

TEST_CASE("an empty soundfont node saves and reopens empty with its voice limit and a load makes it ready") {
  SoundFontGraph authored;
  authored.synthNode().setVoiceLimit(9);
  const auto codecs = soundFontClientCodecs();
  std::stringstream saved;
  saveGraph(authored.workspace, saved, codecs);
  CHECK(saved.str().find("SETTINGS \"empty 9\"\nCONTENT \"\"\n") != std::string::npos);
  auto reopened = openGraph(saved, codecs);
  auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
  CHECK(!node.ready());
  CHECK(node.voiceLimit() == 9);
  CHECK_THROWS_WITH_AS(Engine(reopened.graph(), 48000, 17),
                       "soundfont: load a soundfont first", std::invalid_argument);
  node.load(twoPresetSoundFont());
  CHECK(node.ready());
  CHECK(node.bank() == 0);
  CHECK(node.program() == 0);
  CHECK(node.voiceLimit() == 9);
  CHECK(sounds(renderSoundFont(reopened, authored, 48000, 127)));
}

TEST_CASE("the primitive codecs alone refuse a graph holding a soundfont node") {
  SoundFontGraph authored;
  authored.synthNode().load(twoPresetSoundFont());
  std::stringstream saved;
  saveGraph(authored.workspace, saved, soundFontClientCodecs());
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  CHECK_THROWS_WITH_AS(current = openGraph(saved, primitiveCodecs()),
                       "open: unsupported node kind modular.soundfont/1",
                       std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  std::ostringstream unsaved;
  CHECK_THROWS_WITH_AS(saveGraph(authored.workspace, unsaved, primitiveCodecs()),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  CHECK(unsaved.str().empty());
}

namespace {

const std::vector<std::pair<SoundFontNode::Control, std::string>> kControlInputs{
    {SoundFontNode::Control::kSustain, "sustain"},
    {SoundFontNode::Control::kModWheel, "mod-wheel"},
    {SoundFontNode::Control::kVolume, "volume"},
    {SoundFontNode::Control::kPan, "pan"},
    {SoundFontNode::Control::kExpression, "expression"},
    {SoundFontNode::Control::kPitchBend, "pitch-bend"},
    {SoundFontNode::Control::kPressure, "pressure"}};

// The head of a hand-written graph holding one soundfont record of `kind` at
// `version`, node 3, up to its settings, and the inputs such a record lists:
// `midi` and, from version 2, the seven controls, as graph version 1 writes
// ports.
std::string soundFontRecordHead(const std::string& kind, int version) {
  return std::string("MODULAR_GRAPH 1\nNEXT ") + (version == 1 ? "4" : "11") +
         "\nNODES 1\nNODE 3 \"" + kind + "/" + std::to_string(version) + "\"\n";
}

std::string soundFontRecordInputs(int version) {
  if (version == 1) return "INPUTS 1\nPORT 1 2 2 \"midi\"\n";
  std::string text = "INPUTS 8\nPORT 1 2 2 \"midi\"\n";
  int id = 4;
  for (const auto& [control, name] : kControlInputs)
    text += "PORT " + std::to_string(id++) + " 1 3 \"" + name + "\"\n";
  return text;
}

} // namespace

TEST_CASE("corrupt saved soundfont content fails open without replacing the current graph") {
  using sf2test::Bytes;
  // Either version of the codec: they share their settings and content.
  int version = 0;
  SUBCASE("version 1") { version = 1; }
  SUBCASE("version 2") { version = 2; }
  const auto encoded = [version](const std::string& settings, const Bytes& content,
                                 const std::string& out = "PORT 2 0 2 \"out\"") {
    return soundFontRecordHead("modular.soundfont", version) +
        "SETTINGS \"" + settings + "\"\nCONTENT \"" + bytesHex(content) + "\"\n"
        "POSITION 0 0\n" + soundFontRecordInputs(version) + "OUTPUTS 1\n" + out +
        "\nWIRES 0\nEND\n";
  };
  const auto codecs = soundFontClientCodecs();
  const auto font = twoPresetSoundFont();
  for (const auto& [settings, content] : std::vector<std::pair<std::string, Bytes>>{
       {"loaded 1 5 7", font}, {"loaded 0 0 65535", font}, {"empty 1", {}}}) {
    std::istringstream input(encoded(settings, content));
    CHECK_NOTHROW(openGraph(input, codecs));
  }

  auto truncated = font;
  truncated.pop_back();
  auto renamed = font;
  renamed[3] = 'X';
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  struct Corrupt {
    std::string settings;
    Bytes content;
    std::string error;
  };
  for (const auto& corrupt : std::vector<Corrupt>{
       // Bytes that no longer parse.
       {"loaded 0 0 256", truncated, "soundfont: truncated chunk"},
       {"loaded 0 0 256", renamed, "soundfont: missing RIFF header"},
       {"loaded 0 0 256", {}, "soundfont: truncated chunk"},
       // A preset the file lacks, and voice limits outside 1 to 65535.
       {"loaded 0 5 256", font, "soundfont: no preset at bank 0 program 5"},
       {"loaded 1 5 0", font, "soundfont: voice limit must be 1 to 65535"},
       {"loaded 1 5 65536", font, "soundfont: voice limit must be 1 to 65535"},
       {"empty 0", {}, "soundfont: voice limit must be 1 to 65535"},
       // Malformed and trailing settings.
       {"", font, "open: invalid soundfont settings"},
       {"loaded", font, "open: invalid soundfont settings"},
       {"loaded 1 5", font, "open: invalid soundfont settings"},
       {"loaded 1 x 256", font, "open: invalid soundfont settings"},
       {"loaded -1 5 256", font, "open: invalid soundfont settings"},
       {"loaded 65536 5 256", font, "open: invalid soundfont settings"},
       {"loaded 1 5 2.5", font, "open: invalid soundfont settings"},
       {"loaded 1 5 4294967296", font, "open: invalid soundfont settings"},
       {"loaded 1 5 256 junk", font, "open: invalid soundfont settings"},
       {"ready 1 5 256", font, "open: invalid soundfont settings"},
       {"empty", {}, "open: invalid soundfont settings"},
       {"empty 0 0 256", {}, "open: invalid soundfont settings"},
       // An empty node carrying content.
       {"empty 256", font, "open: empty soundfont node has content"}}) {
    CAPTURE(corrupt.settings);
    CAPTURE(corrupt.content.size());
    std::istringstream input(encoded(corrupt.settings, corrupt.content));
    CHECK_THROWS_WITH_AS(current = openGraph(input, codecs), corrupt.error.c_str(),
                         std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
  // Ports other than midi in and audio<2> out.
  for (const auto& out : {"PORT 2 0 1 \"out\"", "PORT 2 2 2 \"out\""}) {
    std::istringstream input(encoded("loaded 1 5 7", font, out));
    CHECK_THROWS_AS(current = openGraph(input, codecs), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  }
}

namespace {
// A derived node may own more than its base's codec would save.
class DerivedSoundFontNode : public SoundFontNode {
public:
  using SoundFontNode::SoundFontNode;
};
} // namespace

TEST_CASE("the soundfont codec saves only an exact soundfont node with its own ports") {
  const auto codecs = soundFontClientCodecs();
  std::ostringstream output;
  Workspace derived;
  derived.graph().addNode<DerivedSoundFontNode>();
  CHECK_THROWS_WITH_AS(saveGraph(derived, output, codecs),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  Workspace deaf;
  const auto id = deaf.graph().addNode<SoundFontNode>();
  auto& node = static_cast<SoundFontNode&>(deaf.graph().node(id));
  deaf.graph().removePort(id, node.midiIn());
  CHECK_THROWS_WITH_AS(saveGraph(deaf, output, codecs),
                       "save: unsupported primitive port configuration",
                       std::invalid_argument);
  CHECK(output.str().empty());
}

namespace {
// Linked files served from memory: the bytes for each relative path, and every
// path a codec asked for.
struct MemoryFiles {
  std::map<std::string, sf2test::Bytes> files;
  std::vector<std::string> asked;
};

// What a client that links soundfonts passes: the primitives' codecs and the
// link codec, built for the folder its graph file is in and a loader.
std::vector<NodeCodec> linkClientCodecs(std::shared_ptr<MemoryFiles> memory,
                                        std::filesystem::path folder = "project") {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  const auto link = soundFontLinkCodecs({std::move(folder),
      [memory](const std::string& relative) -> std::optional<std::vector<std::uint8_t>> {
        memory->asked.push_back(relative);
        const auto at = memory->files.find(relative);
        if (at == memory->files.end()) return std::nullopt;
        return at->second;
      }});
  codecs.insert(codecs.end(), link.begin(), link.end());
  return codecs;
}

// A graph whose soundfont node is linked to project/sounds/piano.sf2 and plays
// the sine preset with one voice, so the second note meets a full pool.
struct LinkedGraph : SoundFontGraph {
  explicit LinkedGraph(SoundFontNode::Controls controls = SoundFontNode::Controls::kHeld)
      : SoundFontGraph(controls) {
    synthNode().loadLinked("project/sounds/piano.sf2", twoPresetSoundFont());
    synthNode().setPreset(1, 5);
    synthNode().setVoiceLimit(1);
  }
  std::string saved(const std::vector<NodeCodec>& codecs) const {
    std::stringstream text;
    saveGraph(workspace, text, codecs);
    return text.str();
  }
};

const char* const kLinkRecord = "\"modular.soundfont-link/1\"\n"
    "SETTINGS \"linked \\\"sounds/piano.sf2\\\" 1 5 1\"\nCONTENT \"\"\n";

} // namespace

TEST_CASE("a linked soundfont node saves its relative path and settings and no bytes") {
  const auto memory = std::make_shared<MemoryFiles>();
  LinkedGraph authored;
  CHECK(authored.synthNode().linked());
  CHECK(authored.synthNode().linkedFile() ==
        std::filesystem::path("project/sounds/piano.sf2"));
  CHECK(authored.synthNode().warnings().empty());
  const auto text = authored.saved(linkClientCodecs(memory));
  CHECK(text.find(kLinkRecord) != std::string::npos);
  CHECK(memory->asked.empty()); // Save reads no file

  // The path is relative to the folder of the file being written.
  CHECK(authored.saved(linkClientCodecs(memory, "project/songs"))
            .find("linked \\\"../sounds/piano.sf2\\\" 1 5 1") != std::string::npos);
  CHECK(authored.saved(linkClientCodecs(memory, "elsewhere/deep"))
            .find("linked \\\"../../project/sounds/piano.sf2\\\" 1 5 1") !=
        std::string::npos);
  CHECK(authored.saved(linkClientCodecs(memory, "project/sounds"))
            .find("linked \\\"piano.sf2\\\" 1 5 1") != std::string::npos);
  // An absolute file and an absolute folder give the same relative path.
  const auto root = std::filesystem::temp_directory_path() / "modular-linked";
  authored.synthNode().loadLinked(root / "sounds" / "piano.sf2", twoPresetSoundFont());
  const auto absolute = authored.saved(linkClientCodecs(memory, root / "songs"));
  CHECK(absolute.find("linked \\\"../sounds/piano.sf2\\\" 0 0 1") != std::string::npos);
  CHECK(absolute.find(root.generic_string()) == std::string::npos);
}

#ifdef _WIN32
TEST_CASE("a linked soundfont on another drive refuses to save and names the file") {
  const auto memory = std::make_shared<MemoryFiles>();
  LinkedGraph authored;
  authored.synthNode().loadLinked("D:\\sounds\\piano.sf2", twoPresetSoundFont());
  std::ostringstream output;
  CHECK_THROWS_WITH_AS(
      saveGraph(authored.workspace, output, linkClientCodecs(memory, "C:\\project")),
      "save: no relative path to linked file D:/sounds/piano.sf2", std::invalid_argument);
  CHECK(output.str().empty());
  // Backslashes in a path on the same drive are written as forward slashes.
  authored.synthNode().loadLinked("C:\\project\\sounds\\piano.sf2", twoPresetSoundFont());
  saveGraph(authored.workspace, output, linkClientCodecs(memory, "C:\\project"));
  CHECK(output.str().find("linked \\\"sounds/piano.sf2\\\" 0 0 1") != std::string::npos);
  // One drive spelled in both cases is still one drive.
  std::ostringstream lower;
  saveGraph(authored.workspace, lower, linkClientCodecs(memory, "c:\\project\\songs"));
  CHECK(lower.str().find("linked \\\"../sounds/piano.sf2\\\" 0 0 1") !=
        std::string::npos);
}
#endif

TEST_CASE("the link codec refuses a soundfont node holding a file it was not linked to") {
  const auto memory = std::make_shared<MemoryFiles>();
  SoundFontGraph authored;
  authored.synthNode().load(twoPresetSoundFont());
  std::ostringstream output;
  CHECK_THROWS_WITH_AS(saveGraph(authored.workspace, output, linkClientCodecs(memory)),
                       "save: soundfont node has no linked file", std::invalid_argument);
  CHECK(output.str().empty());
  // A whole load replaces a link.
  LinkedGraph linked;
  linked.synthNode().load(twoPresetSoundFont());
  CHECK(!linked.synthNode().linked());
  CHECK_THROWS_WITH_AS(linked.synthNode().linkedFile(), "soundfont: no linked file",
                       std::invalid_argument);
}

TEST_CASE("a reopened linked soundfont renders the same samples as one saved whole") {
  const auto memory = std::make_shared<MemoryFiles>();
  memory->files["sounds/piano.sf2"] = twoPresetSoundFont();
  LinkedGraph authored;
  const auto linkCodecs = linkClientCodecs(memory);
  const auto linkedText = authored.saved(linkCodecs);
  const auto wholeText = authored.saved(soundFontClientCodecs());
  CHECK(linkedText.size() < 4096);
  for (const double rate : {44100.0, 48000.0}) {
    std::istringstream wholeFile(wholeText);
    auto whole = openGraph(wholeFile, soundFontClientCodecs());
    const auto expected = renderSoundFont(whole, authored, rate, 17);
    REQUIRE(sounds(expected));
    for (const std::uint32_t block : {1u, 17u, 127u, 512u}) {
      CAPTURE(rate);
      CAPTURE(block);
      memory->asked.clear();
      std::istringstream linkedFile(linkedText);
      auto reopened = openGraph(linkedFile, linkCodecs);
      CHECK(memory->asked == std::vector<std::string>{"sounds/piano.sf2"});
      auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
      REQUIRE(node.ready());
      CHECK(node.linked());
      CHECK(node.linkedFile() == std::filesystem::path("project/sounds/piano.sf2"));
      CHECK(node.bank() == 1);
      CHECK(node.program() == 5);
      CHECK(node.voiceLimit() == 1);
      CHECK(node.warnings().empty());
      CHECK(authored.saved(linkCodecs) == linkedText);
      CHECK(renderSoundFont(reopened, authored, rate, block) == expected);
    }
  }
}

TEST_CASE("a linked soundfont whose file is missing opens silent and keeps its link") {
  const auto memory = std::make_shared<MemoryFiles>();
  LinkedGraph authored;
  const auto codecs = linkClientCodecs(memory);
  const auto text = authored.saved(codecs);
  const auto frames = renderSoundFont(authored.workspace, authored, 48000, 17).size();
  for (const double rate : {44100.0, 48000.0}) {
    for (const std::uint32_t block : {1u, 127u, 512u}) {
      CAPTURE(rate);
      CAPTURE(block);
      std::istringstream file(text);
      auto reopened = openGraph(file, codecs);
      auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
      CHECK(!node.ready());
      CHECK(node.linked());
      CHECK(node.bank() == 1);
      CHECK(node.program() == 5);
      CHECK(node.voiceLimit() == 1);
      CHECK(node.warnings() == std::vector<std::string>{
          "soundfont: cannot find project/sounds/piano.sf2"});
      const auto found = nodeWarnings(reopened.graph());
      REQUIRE(found.size() == 1);
      CHECK(found[0].path.empty());
      CHECK(found[0].node == authored.synth);
      CHECK(found[0].text == "soundfont: cannot find project/sounds/piano.sf2");
      // Saving again writes the same link and preset.
      std::stringstream again;
      saveGraph(reopened, again, codecs);
      CHECK(again.str() == text);
      const auto rendered = renderSoundFont(reopened, authored, rate, block);
      CHECK(rendered.size() == frames);
      CHECK(!sounds(rendered));
    }
  }
  // Putting the file back repairs the graph at its next Open.
  memory->files["sounds/piano.sf2"] = twoPresetSoundFont();
  std::istringstream file(text);
  auto repaired = openGraph(file, codecs);
  CHECK(nodeWarnings(repaired.graph()).empty());
  CHECK(sounds(renderSoundFont(repaired, authored, 48000, 127)));
}

TEST_CASE("a linked file that is broken or lacks the preset opens silent and says why") {
  auto truncated = twoPresetSoundFont();
  truncated.pop_back();
  using namespace sf2test;
  File onePreset;
  onePreset.samples.push_back({"steady", std::vector<std::int16_t>(1500, 3000), 32000});
  onePreset.instruments.push_back({"steady", {{{set(gen::kSampleId, 0)}}}});
  onePreset.presets.push_back({"steady", 0, 0, {{{set(gen::kInstrument, 0)}}}});
  struct Broken {
    sf2test::Bytes bytes;
    std::string warning;
  };
  for (const auto& broken : std::vector<Broken>{
       {truncated, "soundfont: cannot use project/sounds/piano.sf2: truncated chunk"},
       {{}, "soundfont: cannot use project/sounds/piano.sf2: truncated chunk"},
       {build(onePreset), "soundfont: cannot use project/sounds/piano.sf2: "
                          "no preset at bank 1 program 5"}}) {
    CAPTURE(broken.warning);
    const auto memory = std::make_shared<MemoryFiles>();
    memory->files["sounds/piano.sf2"] = broken.bytes;
    LinkedGraph authored;
    const auto codecs = linkClientCodecs(memory);
    const auto text = authored.saved(codecs);
    std::istringstream file(text);
    auto reopened = openGraph(file, codecs);
    auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
    CHECK(!node.ready());
    CHECK(node.bank() == 1);
    CHECK(node.program() == 5);
    CHECK(node.warnings() == std::vector<std::string>{broken.warning});
    std::stringstream again;
    saveGraph(reopened, again, codecs);
    CHECK(again.str() == text);
    CHECK(!sounds(renderSoundFont(reopened, authored, 48000, 127)));
  }
}

TEST_CASE("a soundfont node never given a file saves empty as a link and stays unready") {
  const auto memory = std::make_shared<MemoryFiles>();
  SoundFontGraph authored;
  authored.synthNode().setVoiceLimit(9);
  const auto codecs = linkClientCodecs(memory);
  std::stringstream saved;
  saveGraph(authored.workspace, saved, codecs);
  CHECK(saved.str().find("\"modular.soundfont-link/1\"\nSETTINGS \"empty 9\"\n"
                         "CONTENT \"\"\n") != std::string::npos);
  auto reopened = openGraph(saved, codecs);
  auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
  CHECK(!node.ready());
  CHECK(!node.linked());
  CHECK(node.voiceLimit() == 9);
  CHECK(node.warnings().empty());
  CHECK(memory->asked.empty());
  CHECK_THROWS_WITH_AS(Engine(reopened.graph(), 48000, 17),
                       "soundfont: load a soundfont first", std::invalid_argument);
}

TEST_CASE("the whole-file codec refuses a linked soundfont whose file is missing") {
  const auto memory = std::make_shared<MemoryFiles>();
  LinkedGraph authored;
  const auto codecs = linkClientCodecs(memory);
  std::istringstream file(authored.saved(codecs));
  auto reopened = openGraph(file, codecs);
  std::ostringstream output;
  CHECK_THROWS_WITH_AS(saveGraph(reopened, output, soundFontClientCodecs()),
                       "save: linked soundfont file cannot be played",
                       std::invalid_argument);
  CHECK(output.str().empty());
}

TEST_CASE("malformed soundfont link settings fail open and keep the current graph") {
  // Either version of the codec: they share their settings.
  int version = 0;
  SUBCASE("version 1") { version = 1; }
  SUBCASE("version 2") { version = 2; }
  const auto encoded = [version](const std::string& settings,
                                 const std::string& content = "") {
    std::ostringstream text;
    text << soundFontRecordHead("modular.soundfont-link", version)
         << "SETTINGS " << std::quoted(settings) << "\nCONTENT \"" << content << "\"\n"
            "POSITION 0 0\n" << soundFontRecordInputs(version)
         << "OUTPUTS 1\nPORT 2 0 2 \"out\"\nWIRES 0\nEND\n";
    return text.str();
  };
  const auto memory = std::make_shared<MemoryFiles>();
  memory->files["piano.sf2"] = twoPresetSoundFont();
  const auto codecs = linkClientCodecs(memory);
  for (const auto& settings : {"linked \"piano.sf2\" 1 5 7",
                               "linked \"gone.sf2\" 9 9 65535",
                               "linked \"../a b/piano.sf2\" 0 0 1", "empty 1"}) {
    std::istringstream input(encoded(settings));
    CHECK_NOTHROW(openGraph(input, codecs));
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  struct Corrupt {
    std::string settings;
    std::string error;
    std::string content;
  };
  const std::string invalid = "open: invalid soundfont link settings";
  const std::string notRelative = "open: soundfont link is not a relative path";
  for (const auto& corrupt : std::vector<Corrupt>{
       {"", invalid},
       {"linked", invalid},
       {"linked piano.sf2 1 5 256", invalid},
       {"linked \"piano.sf2", invalid},
       {"linked \"piano.sf2\"", invalid},
       {"linked \"piano.sf2\" 1 5", invalid},
       {"linked \"piano.sf2\" 1 x 256", invalid},
       {"linked \"piano.sf2\" -1 5 256", invalid},
       {"linked \"piano.sf2\" 65536 5 256", invalid},
       {"linked \"piano.sf2\" 1 5 2.5", invalid},
       {"linked \"piano.sf2\" 1 5 256 junk", invalid},
       {"loaded 1 5 256", invalid},
       {"empty", invalid},
       {"empty 0 0 256", invalid},
       {"linked \"\" 1 5 256", notRelative},
       {"linked \"/sounds/piano.sf2\" 1 5 256", notRelative},
       {"linked \"C:/sounds/piano.sf2\" 1 5 256", notRelative},
       {"linked \"C:piano.sf2\" 1 5 256", notRelative},
       {"linked \"sounds\\\\piano.sf2\" 1 5 256", notRelative},
       {"linked \"piano.sf2\" 1 5 0", "soundfont: voice limit must be 1 to 65535"},
       {"linked \"piano.sf2\" 1 5 65536", "soundfont: voice limit must be 1 to 65535"},
       {"empty 0", "soundfont: voice limit must be 1 to 65535"},
       {"linked \"piano.sf2\" 1 5 256", "open: soundfont link has stored content", "00"},
       {"empty 256", "open: soundfont link has stored content", "00"}}) {
    CAPTURE(corrupt.settings);
    std::istringstream input(encoded(corrupt.settings, corrupt.content));
    CHECK_THROWS_WITH_AS(current = openGraph(input, codecs), corrupt.error.c_str(),
                         std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
  CHECK_THROWS_WITH_AS(soundFontLinkCodecs({"project", nullptr}),
                       "persistence: a link codec needs a loader", std::invalid_argument);
}

namespace {

// A soundfont codec's two versions as a client passes them, whole or linked,
// with the kind's name and how each saves the linked graph's node.
struct SoundFontForm {
  std::string kind;
  std::vector<NodeCodec> codecs;
  std::string content; // its SETTINGS and CONTENT lines
};

std::vector<SoundFontForm> soundFontForms(std::shared_ptr<MemoryFiles> memory) {
  return {{"modular.soundfont", soundFontClientCodecs(),
           "SETTINGS \"loaded 1 5 1\"\nCONTENT \"" + bytesHex(twoPresetSoundFont()) +
               "\"\n"},
          {"modular.soundfont-link", linkClientCodecs(std::move(memory)),
           "SETTINGS \"linked \\\"sounds/piano.sf2\\\" 1 5 1\"\nCONTENT \"\"\n"}};
}

// `text` with its one `from` replaced by `to`.
std::string swapped(std::string text, const std::string& from, const std::string& to) {
  const auto at = text.find(from);
  REQUIRE(at != std::string::npos);
  REQUIRE(text.find(from, at + 1) == std::string::npos);
  return text.replace(at, from.size(), to);
}

} // namespace

TEST_CASE("a soundfont node with control inputs saves as version 2 of either codec "
          "and reopens with them") {
  const auto memory = std::make_shared<MemoryFiles>();
  memory->files["sounds/piano.sf2"] = twoPresetSoundFont();
  // Its controls rest, so it renders what a node without them renders.
  LinkedGraph plain;
  const auto expected = renderSoundFont(plain.workspace, plain, 48000, 17);
  REQUIRE(sounds(expected));
  for (const auto& form : soundFontForms(memory)) {
    CAPTURE(form.kind);
    LinkedGraph authored(SoundFontNode::Controls::kInputs);
    const auto text = authored.saved(form.codecs);
    CHECK(text.find('"' + form.kind + "/2\"\n" + form.content + "INPUTS 8\n") !=
          std::string::npos);
    CHECK(text.find(form.kind + "/1") == std::string::npos);
    std::istringstream file(text);
    auto reopened = openGraph(file, form.codecs);
    auto& node = static_cast<SoundFontNode&>(reopened.graph().node(authored.synth));
    REQUIRE(node.ready());
    REQUIRE(node.hasControlInputs());
    // Its inputs keep their ids and names, and so their wires.
    const auto inputs = node.inputs();
    REQUIRE(inputs.size() == 1 + kControlInputs.size());
    for (std::size_t i = 0; i < kControlInputs.size(); ++i) {
      const auto& [control, name] = kControlInputs[i];
      CAPTURE(name);
      CHECK(node.controlIn(control) == authored.synthNode().controlIn(control));
      CHECK(inputs[i + 1].id == node.controlIn(control));
      CHECK(inputs[i + 1].name == name);
    }
    CHECK(node.bank() == 1);
    CHECK(node.program() == 5);
    CHECK(node.voiceLimit() == 1);
    std::stringstream again;
    saveGraph(reopened, again, form.codecs);
    CHECK(again.str() == text);
    for (const std::uint32_t block : {17u, 127u}) {
      CAPTURE(block);
      std::istringstream copy(text);
      auto rendered = openGraph(copy, form.codecs);
      CHECK(renderSoundFont(rendered, authored, 48000, block) == expected);
    }
  }
  // An empty node keeps its inputs too.
  SoundFontGraph empty(SoundFontNode::Controls::kInputs);
  empty.synthNode().setVoiceLimit(9);
  for (const auto& form : soundFontForms(memory)) {
    CAPTURE(form.kind);
    std::stringstream saved;
    saveGraph(empty.workspace, saved, form.codecs);
    CHECK(saved.str().find('"' + form.kind + "/2\"\nSETTINGS \"empty 9\"\n") !=
          std::string::npos);
    auto reopened = openGraph(saved, form.codecs);
    const auto& node =
        static_cast<const SoundFontNode&>(reopened.graph().node(empty.synth));
    CHECK(!node.ready());
    CHECK(node.hasControlInputs());
    CHECK(node.voiceLimit() == 9);
  }
}

TEST_CASE("version 1 of either soundfont codec opens as a node without control inputs "
          "and saves as version 1 again") {
  const auto memory = std::make_shared<MemoryFiles>();
  memory->files["sounds/piano.sf2"] = twoPresetSoundFont();
  for (const auto& form : soundFontForms(memory)) {
    CAPTURE(form.kind);
    LinkedGraph authored;
    const auto text = authored.saved(form.codecs);
    CHECK(text.find('"' + form.kind + "/1\"\n" + form.content + "INPUTS 1\n") !=
          std::string::npos);
    std::istringstream file(text);
    auto reopened = openGraph(file, form.codecs);
    const auto& node =
        static_cast<const SoundFontNode&>(reopened.graph().node(authored.synth));
    CHECK(node.ready());
    CHECK(!node.hasControlInputs());
    CHECK(node.inputs().size() == 1);
    std::stringstream again;
    saveGraph(reopened, again, form.codecs);
    CHECK(again.str() == text);
  }
}

TEST_CASE("a soundfont record whose ports do not fit its version fails open and "
          "keeps the current graph") {
  const auto memory = std::make_shared<MemoryFiles>();
  memory->files["sounds/piano.sf2"] = twoPresetSoundFont();
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& form : soundFontForms(memory)) {
    CAPTURE(form.kind);
    const auto with = LinkedGraph(SoundFontNode::Controls::kInputs).saved(form.codecs);
    const auto without = LinkedGraph().saved(form.codecs);
    const auto one = '"' + form.kind + "/1\"", two = '"' + form.kind + "/2\"";
    // The pressure input, which no wire names: its line in the saved list.
    const auto pressureAt = with.find("\"pressure\"");
    REQUIRE(pressureAt != std::string::npos);
    const auto lineAt = with.rfind("PORT ", pressureAt);
    const auto line = with.substr(lineAt, with.find('\n', pressureAt) + 1 - lineAt);
    // The same port as an event<midi> input.
    const auto midi = PortType::event(subtype::Midi);
    std::ostringstream event;
    event << line.substr(0, line.find(' ', 5)) << ' '
          << static_cast<unsigned>(midi.domain) << ' ' << midi.sub << ' '
          << midi.channels << " \"pressure\"\n";
    struct Bad {
      std::string what, text;
    };
    for (const auto& bad : std::vector<Bad>{
             {"version 1 with control inputs", swapped(with, two, one)},
             {"version 2 without them", swapped(without, one, two)},
             {"version 2 an input short",
              swapped(swapped(with, line, ""), "INPUTS 8\n", "INPUTS 7\n")},
             {"version 2 with an event input for a control",
              swapped(with, line, event.str())}}) {
      CAPTURE(bad.what);
      std::istringstream input(bad.text);
      CHECK_THROWS_AS(current = openGraph(input, form.codecs), std::invalid_argument);
      CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    }
  }
}

TEST_CASE("a soundfont node with control inputs saves only with its own ports") {
  const auto memory = std::make_shared<MemoryFiles>();
  for (const auto& form : soundFontForms(memory)) {
    CAPTURE(form.kind);
    std::ostringstream output;
    Workspace derived;
    derived.graph().addNode<DerivedSoundFontNode>(SoundFontNode::Controls::kInputs);
    CHECK_THROWS_WITH_AS(saveGraph(derived, output, form.codecs),
                         "save: unsupported node kind; graph was not saved",
                         std::invalid_argument);
    Workspace short_;
    const auto id =
        short_.graph().addNode<SoundFontNode>(SoundFontNode::Controls::kInputs);
    const auto& node = static_cast<const SoundFontNode&>(short_.graph().node(id));
    short_.graph().removePort(id, node.controlIn(SoundFontNode::Control::kPan));
    CHECK_THROWS_WITH_AS(saveGraph(short_, output, form.codecs),
                         "save: unsupported primitive port configuration",
                         std::invalid_argument);
    CHECK(output.str().empty());
  }
}

TEST_CASE("linked files beside a graph file are read from disk and a deleted one warns") {
  GraphFiles files;
  const auto font = twoPresetSoundFont();
  std::filesystem::create_directory(files.directory / "sounds");
  const auto source = files.directory / "sounds" / "piano.sf2";
  std::ofstream(source, std::ios::binary)
      .write(reinterpret_cast<const char*>(font.data()),
             static_cast<std::streamsize>(font.size()));
  const auto saved = files.directory / "song.modular";
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  const auto link = soundFontLinkCodecs(linkedFilesBeside(saved));
  codecs.insert(codecs.end(), link.begin(), link.end());

  SoundFontGraph authored;
  authored.synthNode().loadLinked(source, font);
  saveGraphFile(authored.workspace, saved, codecs);
  std::stringstream text;
  text << std::ifstream(saved, std::ios::binary).rdbuf();
  CHECK(text.str().find("SETTINGS \"linked \\\"sounds/piano.sf2\\\" 0 0 256\"\n"
                        "CONTENT \"\"\n") != std::string::npos);
  CHECK(text.str().find(files.directory.filename().string()) == std::string::npos);

  auto reopened = openGraphFile(saved, codecs);
  CHECK(nodeWarnings(reopened.graph()).empty());
  CHECK(sounds(renderSoundFont(reopened, authored, 48000, 127)));

  REQUIRE(std::filesystem::remove(source));
  auto silent = openGraphFile(saved, codecs);
  const auto found = nodeWarnings(silent.graph());
  REQUIRE(found.size() == 1);
  CHECK(found[0].text == "soundfont: cannot find " +
        std::filesystem::absolute(source).lexically_normal().generic_string());
  CHECK(!sounds(renderSoundFont(silent, authored, 48000, 127)));

  // Something of that name that is not a file to read is not found either.
  std::filesystem::create_directory(source);
  CHECK(nodeWarnings(openGraphFile(saved, codecs).graph()).size() == 1);
}

namespace {
// A node with something to say about itself, which changes nothing it plays.
class ComplainingNode : public Node {
public:
  ComplainingNode(Graph& graph, std::vector<std::string> complaints)
      : Node(graph), complaints_(std::move(complaints)) {}
  std::vector<std::string> warnings() const override { return complaints_; }
  void process(ProcessContext&) override {}
private:
  std::vector<std::string> complaints_;
};
} // namespace

TEST_CASE("the warnings query finds a warning two supernodes down with its graph path") {
  Workspace workspace;
  auto& top = workspace.graph();
  const auto quiet = top.addNode<ConstFloatNode>(0.5f);
  CHECK(top.node(quiet).warnings().empty());
  CHECK(nodeWarnings(top).empty());

  const auto outerId = top.addNode<Supernode>();
  auto& outer = static_cast<Supernode&>(top.node(outerId)).inner();
  outer.addNode<ConstFloatNode>(0.25f);
  const auto innerId = outer.addNode<Supernode>();
  auto& inner = static_cast<Supernode&>(outer.node(innerId)).inner();
  inner.addNode<BoundaryNode>(BoundaryDirection::Output, PortType::audio(2), "out");
  const auto deep = inner.addNode<ComplainingNode>(
      std::vector<std::string>{"test: first trouble", "test: second trouble"});
  const auto shallow =
      top.addNode<ComplainingNode>(std::vector<std::string>{"test: top trouble"});

  const auto found = nodeWarnings(top);
  REQUIRE(found.size() == 3);
  // Graph order, an inner graph's warnings where its supernode stands.
  CHECK(found[0].path == std::vector<NodeId>{outerId, innerId});
  CHECK(found[0].node == deep);
  CHECK(found[0].text == "test: first trouble");
  CHECK(found[1].path == std::vector<NodeId>{outerId, innerId});
  CHECK(found[1].node == deep);
  CHECK(found[1].text == "test: second trouble");
  CHECK(found[2].path.empty());
  CHECK(found[2].node == shallow);
  CHECK(found[2].text == "test: top trouble");
  // Asking changes nothing and saves nothing: the query is derived each time.
  CHECK(nodeWarnings(top).size() == 3);
  CHECK(nodeWarnings(outer).size() == 2);
  CHECK(nodeWarnings(outer)[0].path == std::vector<NodeId>{innerId});
}

namespace {
// What a client that saves event-merge nodes passes: the primitives' codecs and,
// beside them, the merge's, which primitiveCodecs() leaves out.
std::vector<NodeCodec> eventMergeClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), eventMergeCodecs().begin(), eventMergeCodecs().end());
  return codecs;
}

// (stream frame, status, data1, data2), in the order the events arrived.
using Arrival = std::tuple<std::uint64_t, int, int, int>;

class MidiArrivals : public Node {
public:
  explicit MidiArrivals(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Midi), "in");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto m = e.as<MidiMsg>();
      seen.push_back({ctx.blockStartFrame() + e.offset, m.status, m.data1, m.data2});
    }
  }
  PortId in;
  std::vector<Arrival> seen;
};

// Start -> two MIDI blocks -> a merge whose inputs have been edited: its middle
// input was removed and one appended, so its port ids are neither contiguous nor
// in declaration order with the wires. The second block feeds the first input,
// the first block the last, and the input between them stays unwired.
struct MergeGraph {
  Workspace workspace;
  NodeId start = kNoNode, merge = kNoNode;
  std::vector<PortId> inputs;
  PortId removed = kNoPort;
  MergeGraph() {
    auto& graph = workspace.graph();
    start = graph.addNode<ManualTriggerNode>();
    const auto trigger = static_cast<ManualTriggerNode&>(graph.node(start)).trigger();
    const auto block = [&](std::vector<MidiBlockNode::Entry> entries) {
      const auto id = graph.addNode<MidiBlockNode>(std::move(entries));
      graph.connect(start, trigger, id,
                    static_cast<MidiBlockNode&>(graph.node(id)).trigger());
      return id;
    };
    // A note-off and a note-on share frame 2003 in one block; both blocks start
    // a note on frame 101.
    const auto first = block({{101, {0x90, 60, 100}}, {2003, {0x80, 60, 0}},
                              {2003, {0x90, 64, 90}}, {2999, {0x80, 64, 0}}});
    const auto second = block({{101, {0x91, 67, 80}}, {1499, {0x81, 67, 0}}});
    merge = graph.addNode<EventMergeNode>(subtype::Midi, 3);
    auto& node = mergeNode();
    removed = node.in(1);
    graph.removePort(merge, removed);
    node.appendInput();
    inputs = {node.in(0), node.in(1), node.in(2)};
    graph.connect(second, static_cast<MidiBlockNode&>(graph.node(second)).midi(),
                  merge, inputs[0]);
    graph.connect(first, static_cast<MidiBlockNode&>(graph.node(first)).midi(),
                  merge, inputs[2]);
  }
  EventMergeNode& mergeNode() {
    return static_cast<EventMergeNode&>(workspace.graph().node(merge));
  }
};

// Presses Start on frame 101 at every block size and logs the merge's output to
// frame 4001.
std::vector<Arrival> renderMerge(Workspace& workspace, const MergeGraph& ids,
                                 std::uint32_t block) {
  auto& graph = workspace.graph();
  const auto logId = graph.addNode<MidiArrivals>();
  auto& log = static_cast<MidiArrivals&>(graph.node(logId));
  graph.connect(ids.merge, static_cast<EventMergeNode&>(graph.node(ids.merge)).out(),
                logId, log.in);
  Engine engine(graph, 48000, block);
  const auto runTo = [&](std::uint64_t end) {
    while (engine.streamTime() < end)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, end - engine.streamTime())));
  };
  runTo(101);
  static_cast<ManualTriggerNode&>(graph.node(ids.start)).press();
  runTo(4001);
  return log.seen;
}

std::vector<std::tuple<NodeId, PortId, NodeId, PortId>> wires(const Graph& graph) {
  std::vector<std::tuple<NodeId, PortId, NodeId, PortId>> result;
  for (const auto& c : graph.connections())
    result.push_back({c.srcNode, c.srcPort, c.dstNode, c.dstPort});
  return result;
}
} // namespace

TEST_CASE("a reopened event merge keeps its inputs and port ids and renders the same") {
  MergeGraph authored;
  const auto codecs = eventMergeClientCodecs();
  std::stringstream saved;
  saveGraph(authored.workspace, saved, codecs);
  const auto text = saved.str();
  const auto& in = authored.inputs;
  const auto out = authored.mergeNode().out();
  const auto port = [](PortId id, const char* name) {
    return "PORT " + std::to_string(id) + " 2 2 0 \"" + name + "\"\n";
  };
  CHECK(text.find("NODE " + std::to_string(authored.merge) +
                  " \"modular.event-merge/1\"\nSETTINGS \"2\"\nCONTENT \"\"\n") !=
        std::string::npos);
  CHECK(text.find("INPUTS 3\n" + port(in[0], "in") + port(in[1], "in") +
                  port(in[2], "in") + "OUTPUTS 1\n" + port(out, "out")) !=
        std::string::npos);

  MergeGraph reference;
  const auto expected = renderMerge(reference.workspace, reference, 64);
  // Start reaches both blocks on frame 101, so both notes start on frame 202: the
  // first input's before the last input's, and within one block, order kept.
  REQUIRE(expected.size() >= 6);
  CHECK(expected[0] == Arrival{202, 0x91, 67, 80});
  CHECK(expected[1] == Arrival{202, 0x90, 60, 100});
  CHECK(std::find(expected.begin(), expected.end(), Arrival{2104, 0x80, 60, 0}) + 1 ==
        std::find(expected.begin(), expected.end(), Arrival{2104, 0x90, 64, 90}));
  CHECK(std::is_sorted(expected.begin(), expected.end(),
                       [](const Arrival& a, const Arrival& b) {
                         return std::get<0>(a) < std::get<0>(b);
                       }));

  for (const std::uint32_t block : {64u, 512u, 17u}) {
    CAPTURE(block);
    std::istringstream file(text);
    auto reopened = openGraph(file, codecs);
    auto& graph = reopened.graph();
    auto& node = static_cast<EventMergeNode&>(graph.node(authored.merge));
    REQUIRE(typeid(node) == typeid(EventMergeNode));
    CHECK(node.eventSubtype() == subtype::Midi);
    REQUIRE(node.inputCount() == 3);
    for (std::uint32_t i = 0; i < 3; ++i) {
      CHECK(node.in(i) == in[i]);
      CHECK(node.inputs()[i].name == "in");
      CHECK(node.inputs()[i].type == PortType::event(subtype::Midi));
    }
    CHECK(node.out() == out);
    CHECK(wires(graph) == wires(authored.workspace.graph()));
    CHECK(renderMerge(reopened, authored, block) == expected);
  }

  // Growth after Open resumes minting above the saved history.
  std::istringstream file(text);
  auto reopened = openGraph(file, codecs);
  auto& node = static_cast<EventMergeNode&>(reopened.graph().node(authored.merge));
  const auto grown = node.appendInput();
  CHECK(grown != authored.removed);
  for (const auto id : authored.workspace.graph().nodeIds()) CHECK(grown > id);
  CHECK(grown > out);
  CHECK(grown > in[2]);
}

TEST_CASE("an event merge with no inputs saves and reopens silent") {
  Workspace authored;
  const auto id = authored.graph().addNode<EventMergeNode>(subtype::Midi, 0);
  const auto codecs = eventMergeClientCodecs();
  std::stringstream saved;
  saveGraph(authored, saved, codecs);
  CHECK(saved.str().find("SETTINGS \"2\"\nCONTENT \"\"\n") != std::string::npos);
  CHECK(saved.str().find("INPUTS 0\n") != std::string::npos);
  auto reopened = openGraph(saved, codecs);
  auto& graph = reopened.graph();
  auto& node = static_cast<EventMergeNode&>(graph.node(id));
  CHECK(node.inputCount() == 0);
  CHECK(node.eventSubtype() == subtype::Midi);
  const auto logId = graph.addNode<MidiArrivals>();
  auto& log = static_cast<MidiArrivals&>(graph.node(logId));
  graph.connect(id, node.out(), logId, log.in);
  Engine engine(graph, 48000, 17);
  for (int block = 0; block < 5; ++block) engine.process(17);
  CHECK(log.seen.empty());
}

TEST_CASE("the primitive codecs alone refuse a graph holding an event merge") {
  MergeGraph authored;
  std::stringstream saved;
  saveGraph(authored.workspace, saved, eventMergeClientCodecs());
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  CHECK_THROWS_WITH_AS(current = openGraph(saved, primitiveCodecs()),
                       "open: unsupported node kind modular.event-merge/1",
                       std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  std::ostringstream unsaved;
  CHECK_THROWS_WITH_AS(saveGraph(authored.workspace, unsaved, primitiveCodecs()),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  CHECK(unsaved.str().empty());
}

TEST_CASE("corrupt saved event merge content fails open and keeps the current graph") {
  const auto encoded = [](const std::string& settings, const std::string& content,
                          const std::string& inputs, const std::string& outputs) {
    return "MODULAR_GRAPH 2\nNEXT 5\nNODES 1\nNODE 1 \"modular.event-merge/1\"\n"
        "SETTINGS \"" + settings + "\"\nCONTENT \"" + content + "\"\n"
        "POSITION 0 0\n" + inputs + outputs + "WIRES 0\nEND\n";
  };
  const std::string twoInputs = "INPUTS 2\nPORT 2 2 7 0 \"in\"\nPORT 3 2 7 0 \"in\"\n";
  const std::string oneOutput = "OUTPUTS 1\nPORT 4 2 7 0 \"out\"\n";
  const auto codecs = eventMergeClientCodecs();
  for (const auto& [settings, inputs] : std::vector<std::pair<std::string, std::string>>{
       {"7", twoInputs}, {"7", "INPUTS 0\n"}}) {
    std::istringstream input(encoded(settings, "", inputs, oneOutput));
    CHECK_NOTHROW(openGraph(input, codecs));
  }

  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  const auto keeps = [&](const std::string& file) {
    std::istringstream input(file);
    CHECK_THROWS_AS(current = openGraph(input, codecs), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  };
  // Malformed and trailing settings, and stored content.
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       {"", ""}, {"x", ""}, {"-7", ""}, {"+7", ""}, {" 7", ""}, {"7 ", ""},
       {"7 junk", ""}, {"7.0", ""}, {"4294967296", ""}, {"7", "00"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(encoded(settings, content, twoInputs, oneOutput));
    CHECK_THROWS_WITH_AS(current = openGraph(input, codecs),
                         "open: invalid primitive authored content",
                         std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  }
  // A port whose saved type is not the settings' subtype, and a missing or extra output.
  keeps(encoded("8", "", twoInputs, oneOutput));
  keeps(encoded("7", "", "INPUTS 2\nPORT 2 2 7 0 \"in\"\nPORT 3 2 1 0 \"in\"\n",
                oneOutput));
  keeps(encoded("7", "", "INPUTS 1\nPORT 2 1 7 0 \"in\"\n", oneOutput));
  keeps(encoded("7", "", twoInputs, "OUTPUTS 1\nPORT 4 0 7 1 \"out\"\n"));
  keeps(encoded("7", "", twoInputs, "OUTPUTS 0\n"));
  keeps(encoded("7", "", "INPUTS 1\nPORT 2 2 7 0 \"in\"\n",
                "OUTPUTS 2\nPORT 3 2 7 0 \"out\"\nPORT 4 2 7 0 \"out\"\n"));
}

namespace {
// A derived node may own more than its base's codec would save.
class DerivedEventMergeNode : public EventMergeNode {
public:
  using EventMergeNode::EventMergeNode;
};
} // namespace

TEST_CASE("the event merge codec saves only an exact merge node with its own ports") {
  const auto codecs = eventMergeClientCodecs();
  std::ostringstream output;
  Workspace derived;
  derived.graph().addNode<DerivedEventMergeNode>(subtype::Midi);
  CHECK_THROWS_WITH_AS(saveGraph(derived, output, codecs),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  Workspace mute;
  const auto id = mute.graph().addNode<EventMergeNode>(subtype::Midi);
  mute.graph().removePort(id, static_cast<EventMergeNode&>(mute.graph().node(id)).out());
  CHECK_THROWS_WITH_AS(saveGraph(mute, output, codecs),
                       "save: unsupported primitive port configuration",
                       std::invalid_argument);
  CHECK(output.str().empty());
}

#ifdef _WIN32
TEST_CASE("saved Windows output settings restore without opening or requiring a device") {
  Workspace authored;
  const auto id = authored.graph().addNode<AudioOutputNode>(2);
  std::stringstream file;
  saveGraph(authored, file, primitiveCodecs());
  auto loaded = openGraph(file, primitiveCodecs());
  auto& output = static_cast<AudioOutputNode&>(loaded.graph().node(id));
  CHECK(output.channels() == 2);
  CHECK(output.inputs()[0].id == authored.graph().node(id).inputs()[0].id);
  CHECK(output.errorMessage().empty());
  output.setChannels(loaded.graph(), id, 1);
  std::stringstream mono;
  saveGraph(loaded, mono, primitiveCodecs());
  auto reopened = openGraph(mono, primitiveCodecs());
  CHECK(static_cast<AudioOutputNode&>(reopened.graph().node(id)).channels() == 1);
}
#endif

TEST_CASE("explicit deletion removes only the selected node and its attached wires") {
  Workspace workspace;
  Graph& graph = workspace.graph();
  const auto constant = graph.addNode<ConstFloatNode>(0.5f);
  const auto gain = graph.addNode<GainNode>(1);
  const auto other = graph.addNode<GainNode>(1);
  const auto mix = graph.addNode<MixNode>(2, 1);
  const auto& source = static_cast<const ConstFloatNode&>(graph.node(constant));
  const auto& level = static_cast<const GainNode&>(graph.node(gain));
  const auto& survivor = static_cast<const GainNode&>(graph.node(other));
  const auto& mixer = static_cast<const MixNode&>(graph.node(mix));
  const auto oldOutput = level.out();
  graph.connect(constant, source.value(), gain, level.gain());
  graph.connect(constant, source.value(), other, survivor.gain());
  graph.connect(gain, level.out(), mix, mixer.in(0));
  graph.connect(gain, level.out(), mix, mixer.in(1));
  place(workspace, gain, "37 59");
  workspace.setAnnotation(gain, level.in(), "test.group", "left");
  place(workspace, other, "401 103");

  CHECK_THROWS_AS(graph.removeNode(gain), std::invalid_argument);
  CHECK_THROWS_AS(graph.removePort(gain, oldOutput), std::invalid_argument);
  workspace.deleteNodeWithConnections(gain);
  CHECK(graph.nodeIds() == std::vector<NodeId>{constant, other, mix});
  REQUIRE(graph.connections().size() == 1);
  CHECK(graph.connections()[0].dstNode == other);
  CHECK(graph.connections()[0].dstPort == survivor.gain());
  CHECK(placed(workspace, other) == "401 103");
  CHECK_THROWS_AS(placed(workspace, gain), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotations(gain), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotation(gain, level.in(), "test.group"),
                  std::invalid_argument);
  // Nothing of the deleted node reaches a file.
  std::ostringstream saved;
  saveGraph(workspace, saved, primitiveCodecs());
  CHECK(saved.str().find("37 59") == std::string::npos);
  CHECK(saved.str().find("test.group") == std::string::npos);
  CHECK(saved.str().find("ANNOTATIONS 1\nANNOTATION 0 " + std::to_string(other) +
                         " 0 \"graph-editor.position\" \"401 103\"\n") !=
        std::string::npos);
  CHECK_THROWS_AS(workspace.deleteNodeWithConnections(gain), std::invalid_argument);
  const auto replacement = graph.addNode<GainNode>(1);
  CHECK(replacement > mix);
  CHECK(static_cast<const GainNode&>(graph.node(replacement)).out() > oldOutput);
}

TEST_CASE("editing a wired constant preserves identity and changes its rendered value") {
  Graph graph;
  const auto id = graph.addNode<ConstFloatNode>(0.5f);
  auto& constant = static_cast<ConstFloatNode&>(graph.node(id));
  const auto sinkId = graph.addNode<ValueCapture>();
  auto& sink = static_cast<ValueCapture&>(graph.node(sinkId));
  const auto port = constant.value();
  graph.connect(id, port, sinkId, sink.in());
  constant.setConstant(-0.25f);
  CHECK(constant.constant() == -0.25f);
  CHECK(constant.value() == port);
  CHECK_THROWS_AS(constant.setConstant(std::numeric_limits<float>::infinity()),
                  std::invalid_argument);
  CHECK(constant.constant() == -0.25f);
  Engine engine(graph, 48000, 17);
  engine.process(13);
  CHECK(sink.observed == -0.25f);
}

TEST_CASE("channel edits preserve ports and reject incompatible wires without partial changes") {
  Graph graph;
  const auto id = graph.addNode<GainNode>(1);
  auto& gain = static_cast<GainNode&>(graph.node(id));
  const auto input = gain.in(), output = gain.out(), control = gain.gain();
  const auto constant = graph.addNode<ConstFloatNode>(0.5f);
  graph.connect(constant, static_cast<ConstFloatNode&>(graph.node(constant)).value(),
                id, control);
  gain.setChannels(graph, id, 2);
  CHECK(gain.channels() == 2);
  CHECK(gain.in() == input);
  CHECK(gain.out() == output);
  CHECK(gain.gain() == control);
  CHECK(gain.inputs()[0].type == PortType::audio(2));
  CHECK(gain.outputs()[0].type == PortType::audio(2));
  const auto sinkId = graph.addNode<CaptureSinkNode>(2);
  auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
  graph.connect(id, output, sinkId, sink.in());
  CHECK_THROWS_AS(gain.setChannels(graph, id, 1), std::invalid_argument);
  CHECK_THROWS_AS(gain.setChannels(graph, id, 0), std::invalid_argument);
  CHECK_THROWS_AS(gain.setChannels(graph, constant, 1), std::invalid_argument);
  CHECK(gain.channels() == 2);
  CHECK(gain.inputs()[0].type == PortType::audio(2));
  CHECK(gain.outputs()[0].type == PortType::audio(2));
  CHECK(graph.connections().size() == 2);
  CHECK_NOTHROW(gain.setChannels(graph, id, 2));
  const auto source = graph.addNode<SteadySignal>(2);
  graph.connect(source, static_cast<const SteadySignal&>(graph.node(source)).out(),
                id, input);
  Engine engine(graph, 48000, 17);
  engine.process(13);
  CHECK(sink.samples() == std::vector<float>(26, 0.125f));
}

TEST_CASE("mixer edits retain surviving ports and reject removal of a wired input atomically") {
  Graph graph;
  const auto id = graph.addNode<MixNode>(3, 1);
  auto& mix = static_cast<MixNode&>(graph.node(id));
  const auto first = mix.in(0), second = mix.in(1), third = mix.in(2);
  const auto output = mix.out();
  const auto sourceId = graph.addNode<GainNode>(1);
  auto& source = static_cast<GainNode&>(graph.node(sourceId));
  graph.connect(sourceId, source.out(), id, third);
  CHECK_THROWS_AS(mix.configure(graph, id, 1, 2), std::invalid_argument);
  CHECK(mix.inputCount() == 3);
  CHECK(mix.channels() == 1);
  CHECK(mix.in(0) == first);
  CHECK(mix.in(1) == second);
  CHECK(mix.in(2) == third);
  CHECK(mix.out() == output);
  REQUIRE(graph.connections().size() == 1);
  CHECK(graph.connections()[0].dstPort == third);

  mix.configure(graph, id, 4, 1);
  const auto fourth = mix.in(3);
  CHECK(fourth > sourceId);
  CHECK(mix.in(2) == third);
  graph.disconnect(id, third);
  mix.configure(graph, id, 1, 2);
  CHECK(mix.inputCount() == 1);
  CHECK(mix.channels() == 2);
  CHECK(mix.in(0) == first);
  CHECK(mix.out() == output);
  CHECK(mix.inputs()[0].type == PortType::audio(2));
  CHECK(mix.outputs()[0].type == PortType::audio(2));
  mix.configure(graph, id, 2, 2);
  CHECK(mix.in(1) > fourth);
  CHECK_THROWS_AS(graph.connect(sourceId, source.out(), id, third),
                  std::invalid_argument);
  CHECK_THROWS_AS(mix.configure(graph, id, 0, 2), std::invalid_argument);
  CHECK_THROWS_AS(mix.configure(graph, id, 2, 0), std::invalid_argument);
  CHECK(mix.inputCount() == 2);
  const auto sinkId = graph.addNode<CaptureSinkNode>(2);
  auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
  graph.connect(id, output, sinkId, sink.in());
  const auto signal = graph.addNode<SteadySignal>(2);
  const auto signalPort = static_cast<const SteadySignal&>(graph.node(signal)).out();
  graph.connect(signal, signalPort, id, mix.in(0));
  graph.connect(signal, signalPort, id, mix.in(1));
  Engine engine(graph, 48000, 17);
  engine.process(13);
  CHECK(sink.samples() == std::vector<float>(26, 0.5f));
}

TEST_CASE("annotations follow the authored graph through moves and leave wiring alone") {
  Workspace original;
  const auto id = original.graph().addNode<ConstFloatNode>(0.5f);
  CHECK(placed(original, id) == std::nullopt);
  place(original, id, "-37 101");
  Workspace moved = std::move(original);
  CHECK(moved.graph().nodeIds() == std::vector<NodeId>{id});
  CHECK(placed(moved, id) == "-37 101");
  const auto next = moved.graph().addNode<GainNode>(1);
  CHECK(next > id);
  CHECK(placed(moved, next) == std::nullopt);
  CHECK(moved.graph().connections().empty());
}

TEST_CASE("an app keeps prefixed entries on a node and on its ports") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto gain = graph.addNode<GainNode>(1);
  const auto other = graph.addNode<GainNode>(1);
  const auto& node = static_cast<const GainNode&>(graph.node(gain));
  const auto& stranger = static_cast<const GainNode&>(graph.node(other));
  CHECK(workspace.annotations(gain).empty());
  CHECK(workspace.annotation(gain, "app.label") == std::nullopt);

  // A value is opaque: empty, quoted, multi-line and non-ASCII text all stay.
  const std::string odd = "Bass \"one\"\\\n  second line \xc3\xa9";
  workspace.setAnnotation(gain, "app.label", odd);
  workspace.setAnnotation(gain, "app.empty", "");
  workspace.setAnnotation(gain, "other-app.label", "theirs");
  workspace.setAnnotation(gain, node.out(), "app.group", "right");
  workspace.setAnnotation(gain, node.in(), "app.group", "left");
  workspace.setAnnotation(other, "app.label", "second");
  CHECK(workspace.annotation(gain, "app.label") == odd);
  CHECK(workspace.annotation(gain, "app.empty") == "");
  CHECK(workspace.annotation(gain, node.in(), "app.group") == "left");
  CHECK(workspace.annotation(gain, node.in(), "app.label") == std::nullopt);
  // The node's own entries by key, then each port's in ascending port id.
  CHECK(workspace.annotations(gain) == std::vector<Annotation>{
      {kNoPort, "app.empty", ""}, {kNoPort, "app.label", odd},
      {kNoPort, "other-app.label", "theirs"},
      {node.in(), "app.group", "left"}, {node.out(), "app.group", "right"}});
  CHECK(workspace.annotations(other) ==
        std::vector<Annotation>{{kNoPort, "app.label", "second"}});

  workspace.setAnnotation(gain, "app.label", "renamed");
  CHECK(workspace.annotation(gain, "app.label") == "renamed");
  CHECK(workspace.removeAnnotation(gain, "app.empty"));
  CHECK_FALSE(workspace.removeAnnotation(gain, "app.empty"));
  CHECK(workspace.removeAnnotation(gain, node.out(), "app.group"));
  CHECK_FALSE(workspace.removeAnnotation(gain, node.out(), "app.group"));
  CHECK(workspace.annotations(gain) == std::vector<Annotation>{
      {kNoPort, "app.label", "renamed"}, {kNoPort, "other-app.label", "theirs"},
      {node.in(), "app.group", "left"}});

  for (const auto* key : {"", "label", ".label", "app."}) {
    INFO("key ", key);
    CHECK_THROWS_AS(workspace.setAnnotation(gain, key, "x"), std::invalid_argument);
  }
  CHECK_THROWS_AS(workspace.setAnnotation(99, "app.label", "x"), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotation(99, "app.label"), std::invalid_argument);
  CHECK_THROWS_AS(workspace.removeAnnotation(99, "app.label"), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotations(99), std::invalid_argument);
  // A port belongs to one node: another node's port id is not a place for an entry.
  CHECK_THROWS_AS(workspace.setAnnotation(gain, stranger.in(), "app.group", "x"),
                  std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotation(gain, stranger.in(), "app.group"),
                  std::invalid_argument);
  CHECK(workspace.annotations(gain).size() == 3);
}

TEST_CASE("a removed port takes its annotations and leaves the rest of its node's") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto mix = graph.addNode<MixNode>(3, 1);
  auto& mixer = static_cast<MixNode&>(graph.node(mix));
  const auto kept = mixer.in(0);
  const auto removed = mixer.in(2);
  workspace.setAnnotation(mix, "app.label", "bus");
  workspace.setAnnotation(mix, kept, "app.group", "kept");
  workspace.setAnnotation(mix, removed, "app.group", "gone");
  mixer.configure(graph, mix, 2, 1); // drops the trailing input through the graph
  CHECK(workspace.annotations(mix) == std::vector<Annotation>{
      {kNoPort, "app.label", "bus"}, {kept, "app.group", "kept"}});
  CHECK_THROWS_AS(workspace.annotation(mix, removed, "app.group"), std::invalid_argument);
  std::stringstream file;
  saveGraph(workspace, file, primitiveCodecs());
  CHECK(file.str().find("gone") == std::string::npos);
  const auto loaded = openGraph(file, primitiveCodecs());
  CHECK(loaded.annotations(mix) == workspace.annotations(mix));
  // A port added later is a new identity and starts with nothing.
  mixer.configure(graph, mix, 3, 1);
  CHECK(workspace.annotation(mix, mixer.in(2), "app.group") == std::nullopt);
}

TEST_CASE("a node removed through the graph itself leaves no annotation behind") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto kept = graph.addNode<ConstFloatNode>(0.5f);
  const auto gone = graph.addNode<GainNode>(1);
  const auto port = static_cast<const GainNode&>(graph.node(gone)).in();
  workspace.setAnnotation(kept, "app.label", "stays");
  workspace.setAnnotation(gone, "app.label", "leaves");
  workspace.setAnnotation(gone, port, "app.group", "leaves too");
  graph.removeNode(gone); // the plain kernel call, not the workspace's delete
  CHECK_THROWS_AS(workspace.annotation(gone, "app.label"), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotations(gone), std::invalid_argument);
  std::stringstream file;
  saveGraph(workspace, file, primitiveCodecs());
  CHECK(file.str().find("leaves") == std::string::npos);
  CHECK(file.str().find("ANNOTATIONS 1\nANNOTATION 0 " + std::to_string(kept) +
                        " 0 \"app.label\" \"stays\"\nEND\n") != std::string::npos);
  const auto loaded = openGraph(file, primitiveCodecs());
  CHECK(loaded.graph().nodeIds() == std::vector<NodeId>{kept});
  // A later node is a new identity and inherits nothing.
  const auto later = graph.addNode<GainNode>(1);
  CHECK(later > gone);
  CHECK(workspace.annotations(later).empty());
}

TEST_CASE("saved annotation ids ignore the global locale") {
  // A locale that groups digits would write id 5001 as "5,001".
  struct Grouped : std::numpunct<char> {
    char do_thousands_sep() const override { return ','; }
    std::string do_grouping() const override { return "\3"; }
  };
  Workspace workspace;
  workspace.graph() = Graph(5000);
  auto& graph = workspace.graph();
  const auto constant = graph.addNode<ConstFloatNode>(0.5f);
  const auto value = static_cast<const ConstFloatNode&>(graph.node(constant)).value();
  REQUIRE(value == 5000);
  REQUIRE(constant == 5001);
  workspace.setAnnotation(constant, value, "app.group", "x");
  std::stringstream file;
  const auto previous =
      std::locale::global(std::locale(std::locale::classic(), new Grouped));
  try {
    saveGraph(workspace, file, primitiveCodecs());
  } catch (...) {
    std::locale::global(previous);
    throw;
  }
  std::locale::global(previous);
  CHECK(file.str().find(
      "ANNOTATIONS 1\nANNOTATION 0 5001 5000 \"app.group\" \"x\"\nEND\n") !=
        std::string::npos);
  CHECK(file.str().find(',') == std::string::npos);
  const auto loaded = openGraph(file, primitiveCodecs());
  CHECK(loaded.annotation(constant, value, "app.group") == "x");
}

TEST_CASE("save writes version 3 with the graph part then every annotation") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto constant = graph.addNode<ConstFloatNode>(0.5f);
  const auto gain = graph.addNode<GainNode>(1);
  const auto& c = static_cast<const ConstFloatNode&>(graph.node(constant));
  const auto& g = static_cast<const GainNode&>(graph.node(gain));
  graph.connect(constant, c.value(), gain, g.gain());
  // Written out of file order: the file follows node order, then port id, then key.
  workspace.setAnnotation(gain, g.out(), "zeta.group", "a \"b\" \\ c");
  workspace.setAnnotation(gain, "zeta.label", "two\nlines");
  place(workspace, gain, "-17 31.5");
  place(workspace, constant, "0 0");
  std::stringstream file;
  saveGraph(workspace, file, primitiveCodecs());
  CHECK(file.str() ==
      "MODULAR_GRAPH 3\nNEXT 7\nNODES 2\n"
      "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
      "INPUTS 0\nOUTPUTS 1\nPORT 1 1 3 0 \"value\"\n"
      "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
      "INPUTS 2\nPORT 3 0 0 1 \"in\"\nPORT 4 1 3 0 \"gain\"\n"
      "OUTPUTS 1\nPORT 5 0 0 1 \"out\"\n"
      "WIRES 1\nWIRE 2 1 6 4\n"
      "ANNOTATIONS 4\n"
      "ANNOTATION 0 2 0 \"graph-editor.position\" \"0 0\"\n"
      "ANNOTATION 0 6 0 \"graph-editor.position\" \"-17 31.5\"\n"
      "ANNOTATION 0 6 0 \"zeta.label\" \"two\nlines\"\n"
      "ANNOTATION 0 6 5 \"zeta.group\" \"a \\\"b\\\" \\\\ c\"\n"
      "END\n");

  const auto text = file.str();
  const auto loaded = openGraph(file, primitiveCodecs());
  CHECK(loaded.graph().nodeIds() == graph.nodeIds());
  for (const auto id : graph.nodeIds())
    CHECK(loaded.annotations(id) == workspace.annotations(id));
  CHECK(loaded.annotation(gain, g.out(), "zeta.group") == "a \"b\" \\ c");
  std::stringstream resaved;
  saveGraph(loaded, resaved, primitiveCodecs());
  CHECK(resaved.str() == text);

  // A graph nobody annotated still has its app part.
  Workspace bare;
  bare.graph().addNode<ConstFloatNode>(1.0f);
  std::stringstream plain;
  saveGraph(bare, plain, primitiveCodecs());
  CHECK(plain.str().find("WIRES 0\nANNOTATIONS 0\nEND\n") != std::string::npos);
  CHECK(openGraph(plain, primitiveCodecs()).annotations(2).empty());
}

TEST_CASE("annotations of an unknown app survive open and the next save unchanged") {
  // Written by hand as another app would: keys this repository never spells,
  // values in that app's own syntax, entries in an order Save would not choose.
  const std::string other =
      "MODULAR_GRAPH 3\nNEXT 7\nNODES 2\n"
      "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
      "INPUTS 0\nOUTPUTS 1\nPORT 1 1 3 0 \"value\"\n"
      "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
      "INPUTS 2\nPORT 3 0 0 1 \"in\"\nPORT 4 1 3 0 \"gain\"\n"
      "OUTPUTS 1\nPORT 5 0 0 1 \"out\"\n"
      "WIRES 0\n"
      "ANNOTATIONS 3\n"
      "ANNOTATION 0 6 4 \"acme.widget\" \"{\\\"depth\\\": [1, 2]}\"\n"
      "ANNOTATION 0 6 0 \"acme.colour\" \"  #ff8800\t\"\n"
      "ANNOTATION 0 2 0 \"acme.colour\" \"\"\n"
      "END\n";
  std::istringstream input(other);
  auto loaded = openGraph(input, primitiveCodecs());
  CHECK(loaded.annotation(6, 4, "acme.widget") == "{\"depth\": [1, 2]}");
  CHECK(loaded.annotation(6, "acme.colour") == "  #ff8800\t");
  CHECK(loaded.annotation(2, "acme.colour") == "");
  place(loaded, 6, "5 7"); // this app adds its own entry beside them
  std::stringstream saved;
  saveGraph(loaded, saved, primitiveCodecs());
  // The other app's keys and values are written back byte for byte, in Save's order.
  CHECK(saved.str().find(
      "ANNOTATIONS 4\n"
      "ANNOTATION 0 2 0 \"acme.colour\" \"\"\n"
      "ANNOTATION 0 6 0 \"acme.colour\" \"  #ff8800\t\"\n"
      "ANNOTATION 0 6 0 \"graph-editor.position\" \"5 7\"\n"
      "ANNOTATION 0 6 4 \"acme.widget\" \"{\\\"depth\\\": [1, 2]}\"\n"
      "END\n") != std::string::npos);
  const auto reopened = openGraph(saved, primitiveCodecs());
  CHECK(reopened.annotations(2) ==
        std::vector<Annotation>{{kNoPort, "acme.colour", ""}});
  CHECK(reopened.annotations(6) == std::vector<Annotation>{
      {kNoPort, "acme.colour", "  #ff8800\t"}, {kNoPort, "graph-editor.position", "5 7"},
      {4, "acme.widget", "{\"depth\": [1, 2]}"}});
}

TEST_CASE("a broken app part fails open with its reason and keeps the current graph") {
  const std::string valid =
      "MODULAR_GRAPH 3\nNEXT 7\nNODES 2\n"
      "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
      "INPUTS 0\nOUTPUTS 1\nPORT 1 1 3 0 \"value\"\n"
      "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
      "INPUTS 2\nPORT 3 0 0 1 \"in\"\nPORT 4 1 3 0 \"gain\"\n"
      "OUTPUTS 1\nPORT 5 0 0 1 \"out\"\n"
      "WIRES 0\n"
      "ANNOTATIONS 2\n"
      "ANNOTATION 0 6 0 \"app.label\" \"level\"\n"
      "ANNOTATION 0 6 4 \"app.group\" \"side\"\n"
      "END\n";
  std::istringstream original(valid);
  auto current = openGraph(original, primitiveCodecs());
  const std::string missing = "open: annotation names a missing node or port";
  const std::vector<std::tuple<std::string, std::string, std::string>> cases{
      // A node or port the graph part lacks.
      {"ANNOTATION 0 6 0", "ANNOTATION 0 7 0", missing},
      {"ANNOTATION 0 6 0", "ANNOTATION 0 4 0", missing}, // 4 is a port, not a node
      {"ANNOTATION 0 6 4", "ANNOTATION 0 6 9", missing},
      {"ANNOTATION 0 6 4", "ANNOTATION 0 6 1", missing}, // node 2's port
      {"ANNOTATION 0 6 4", "ANNOTATION 0 2 4", missing},
      {"ANNOTATION 0 6 0", "ANNOTATION 1 2 6 0", missing}, // a path into no supernode
      // A malformed app part.
      {"ANNOTATIONS 2\n", "", "open: expected ANNOTATIONS"},
      {"ANNOTATIONS 2", "ANNOTATIONS 3", "open: expected ANNOTATION"},
      {"ANNOTATIONS 2", "ANNOTATIONS 1", "open: expected END"},
      {"ANNOTATIONS 2", "ANNOTATIONS -1", "open: invalid number"},
      {"ANNOTATIONS 2", "ANNOTATIONS 4000000000", "open: count exceeds file size"},
      {"ANNOTATION 0 6 0", "ANNOTATION 6 0", "open: invalid number"},
      {"ANNOTATION 0 6 0", "ANNOTATION 0 6", "open: invalid number"},
      {"ANNOTATION 0 6 0", "ANNOTATION 0 six 0", "open: invalid number"},
      {"ANNOTATION 0 6 0", "ANNOTATION 0 -6 0", "open: invalid number"},
      {"\"app.label\"", "app.label", "open: expected quoted text"},
      {"\"level\"", "level", "open: expected quoted text"},
      {" \"level\"", "", "open: expected quoted text"},
      {"\"app.label\"", "\"label\"", "open: annotation key needs an app prefix"},
      {"\"app.label\"", "\".label\"", "open: annotation key needs an app prefix"},
      {"\"app.label\"", "\"app.\"", "open: annotation key needs an app prefix"},
      {"ANNOTATION 0 6 4 \"app.group\"", "ANNOTATION 0 6 0 \"app.label\"",
       "open: duplicate annotation"},
      {"WIRES 0\n", "WIRES 0\nPOSITION 0 0\n", "open: expected ANNOTATIONS"},
      {"CONTENT \"\"\nINPUTS 0", "CONTENT \"\"\nPOSITION 0 0\nINPUTS 0",
       "open: expected INPUTS"},
      // Trailing content.
      {"END\n", "END\nANNOTATIONS 0\n", "open: trailing graph content"},
      {"END\n", "END junk", "open: trailing graph content"},
      {"END\n", "", "open: expected END"}};
  for (const auto& [before, after, reason] : cases) {
    auto corrupt = valid;
    const auto at = corrupt.find(before);
    REQUIRE(at != std::string::npos);
    corrupt.replace(at, before.size(), after);
    std::istringstream input(corrupt);
    INFO(before, " -> ", after);
    CHECK_THROWS_WITH_AS(current = openGraph(input, primitiveCodecs()), reason.c_str(),
                         std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{2, 6});
    CHECK(current.annotations(6) == std::vector<Annotation>{
        {kNoPort, "app.label", "level"}, {4, "app.group", "side"}});
  }
}

TEST_CASE("shared save and open preserve authored identities and later minting") {
  Workspace source;
  auto& graph = source.graph();
  const auto deleted = graph.addNode<ConstFloatNode>(9.0f);
  graph.removeNode(deleted);
  const auto constant = graph.addNode<ConstFloatNode>(0.75f);
  const auto gain = graph.addNode<GainNode>(2);
  const auto mix = graph.addNode<MixNode>(3, 2);
  auto& c = static_cast<ConstFloatNode&>(graph.node(constant));
  auto& g = static_cast<GainNode&>(graph.node(gain));
  auto& m = static_cast<MixNode&>(graph.node(mix));
  const auto removedPort = m.in(1);
  graph.removePort(mix, removedPort);
  m.configure(graph, mix, 3, 2);
  graph.connect(constant, c.value(), gain, g.gain());
  graph.connect(gain, g.out(), mix, m.in(1));
  place(source, mix, "-37.5 193.25");
  const auto lastDeleted = graph.addNode<ConstFloatNode>(7.0f);
  graph.removeNode(lastDeleted);

  std::stringstream file;
  saveGraph(source, file, primitiveCodecs());
  auto loaded = openGraph(file, primitiveCodecs());
  auto& restored = loaded.graph();
  CHECK(restored.nodeIds() == graph.nodeIds());
  CHECK(placed(loaded, mix) == "-37.5 193.25");
  for (const auto id : graph.nodeIds()) {
    for (const auto input : {false, true}) {
      const auto before = input ? graph.node(id).inputs() : graph.node(id).outputs();
      const auto after = input ? restored.node(id).inputs() : restored.node(id).outputs();
      REQUIRE(before.size() == after.size());
      for (std::size_t i = 0; i < before.size(); ++i) {
        CHECK(after[i].id == before[i].id);
        CHECK(after[i].type == before[i].type);
        CHECK(after[i].name == before[i].name);
      }
    }
  }
  REQUIRE(restored.connections().size() == 2);
  CHECK(restored.connections()[0].srcNode == constant);
  CHECK(restored.connections()[0].srcPort == c.value());
  CHECK(restored.connections()[0].dstNode == gain);
  CHECK(restored.connections()[0].dstPort == g.gain());
  CHECK_THROWS_AS(restored.removeNode(gain), std::invalid_argument);
  CHECK_THROWS_AS(restored.removePort(mix, removedPort), std::invalid_argument);
  auto& loadedMix = static_cast<MixNode&>(restored.node(mix));
  loadedMix.configure(restored, mix, 4, 2);
  CHECK(loadedMix.in(3) > lastDeleted);

  // Drive reconstructed private port references through real processing.
  const auto signal = restored.addNode<SteadySignal>(2);
  CHECK(signal > lastDeleted);
  CHECK(static_cast<ConstFloatNode&>(restored.node(constant)).constant() == 0.75f);
  CHECK(static_cast<GainNode&>(restored.node(gain)).channels() == 2);
  const auto sink = restored.addNode<CaptureSinkNode>(2);
  auto& loadedGain = static_cast<GainNode&>(restored.node(gain));
  restored.connect(signal, static_cast<SteadySignal&>(restored.node(signal)).out(),
                   gain, loadedGain.in());
  auto& capture = static_cast<CaptureSinkNode&>(restored.node(sink));
  restored.connect(mix, loadedMix.out(), sink, capture.in());
  Engine engine(restored, 48000, 17);
  engine.process(17);
  REQUIRE(capture.samples().size() == 34);
  for (const auto sample : capture.samples()) CHECK(sample == 0.1875f);
}

TEST_CASE("a graph saved by the version 1 writer opens with its identities port types and wires") {
  // Saved once by the version-1 Save and never edited; tests/fixtures/README.md
  // records how. Expected values are literal, not recomputed: an audio port by
  // its channel count, a value or event port by its subtype (event 1 trigger,
  // event 2 MIDI, value 3 float).
  const auto path =
      std::filesystem::path(MODULAR_TEST_FIXTURES) / "graph-version-1.modular";
  {
    std::ifstream header(path, std::ios::binary);
    std::string version;
    std::getline(header, version);
    REQUIRE(version == "MODULAR_GRAPH 1");
  }
  const auto loaded = openGraphFile(path, primitiveCodecs());
  const auto& graph = loaded.graph();
  CHECK(graph.nextIdentity() == 25); // 23 and 24 belonged to a deleted node
  REQUIRE(graph.nodeIds() == std::vector<NodeId>{2, 6, 9, 11, 15, 19, 22});

  using Ports = std::vector<std::tuple<PortId, std::string, PortType>>;
  const std::vector<std::tuple<NodeId, Ports, Ports>> expected{
      {2, {}, {{1, "trigger", PortType::event(1)}}},
      {6, {{3, "start", PortType::event(1)}, {4, "stop", PortType::event(1)}},
          {{5, "midi", PortType::event(2)}}},
      {9, {{7, "midi", PortType::event(2)}}, {{8, "out", PortType::audio(1)}}},
      {11, {}, {{10, "value", PortType::value(3)}}},
      {15, {{12, "in", PortType::audio(1)}, {13, "gain", PortType::value(3)}},
           {{14, "out", PortType::audio(1)}}},
      {19, {{16, "in", PortType::audio(2)}, {17, "gain", PortType::value(3)}},
           {{18, "out", PortType::audio(2)}}},
      {22, {{20, "in0", PortType::audio(2)}}, {{21, "out", PortType::audio(2)}}}};
  for (const auto& [id, inputs, outputs] : expected) {
    for (const auto input : {true, false}) {
      const auto& want = input ? inputs : outputs;
      const auto got = input ? graph.node(id).inputs() : graph.node(id).outputs();
      INFO("node ", id, input ? " inputs" : " outputs");
      REQUIRE(got.size() == want.size());
      for (std::size_t i = 0; i < want.size(); ++i) {
        const auto& [port, name, type] = want[i];
        CHECK(got[i].id == port);
        CHECK(got[i].name == name);
        CHECK(got[i].type == type);
      }
    }
  }

  std::vector<std::tuple<NodeId, PortId, NodeId, PortId>> wires;
  for (const auto& wire : graph.connections())
    wires.emplace_back(wire.srcNode, wire.srcPort, wire.dstNode, wire.dstPort);
  CHECK(wires == decltype(wires){
      {2, 1, 6, 3},       // event 1: trigger to MIDI block start
      {6, 5, 9, 7},       // event 2: MIDI block to synth
      {9, 8, 15, 12},     // mono audio: synth to gain
      {11, 10, 15, 13},   // value 3: constant to gain level
      {19, 18, 22, 20}}); // stereo audio: gain to mixer

  // Each POSITION record became the graph editor's annotation on its node.
  const std::vector<std::pair<NodeId, std::string>> positions{
      {2, "40 180"}, {6, "200 180"}, {9, "360 60"}, {11, "520 60"},
      {15, "680 60"}, {19, "840 60"}, {22, "1000 180"}};
  for (const auto& [id, position] : positions) {
    INFO("node ", id);
    CHECK(loaded.annotations(id) == std::vector<Annotation>{
        {kNoPort, "graph-editor.position", position}});
  }
}

namespace {
// A test-only id, as in the kernel tests: the node library defines no audio
// subtype yet.
constexpr std::uint32_t kMel = 7;

// A mel spectrogram's output, an N-band spectral stream. Like the mixer's
// arity, its width comes from its saved declaration, and it has no width check
// of its own, so a zero width reaches the kernel's rule.
class Spectrum : public Node {
public:
  Spectrum(Graph& graph, std::uint32_t bands) : Node(graph) {
    output_ = addOutput(PortType::audio(bands, kMel), "spectrum");
  }
  PortId out() const { return output_; }
  void process(ProcessContext&) override {}
private:
  PortId output_ = kNoPort;
};

std::vector<NodeCodec> codecsWithSpectrum() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.push_back({"test.spectrum/1",
      [](const Node& n) { return typeid(n) == typeid(Spectrum); },
      [](const Node&) { return NodeContent{}; },
      [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent&) {
        if (!ports.inputs.empty() || ports.outputs.size() != 1)
          throw std::invalid_argument("open: invalid spectrum ports");
        return g.restoreNode<Spectrum>(id, ports, ports.outputs[0].type.channels);
      }});
  return codecs;
}

std::string fileBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace

TEST_CASE("a saved spectral port reopens with its subtype and refuses a speaker bus") {
  const auto codecs = codecsWithSpectrum();
  Workspace authored;
  const auto id = authored.graph().addNode<Spectrum>(80);
  const auto out = static_cast<Spectrum&>(authored.graph().node(id)).out();
  std::stringstream saved;
  saveGraph(authored, saved, codecs);
  const auto text = saved.str();
  CHECK(text.rfind("MODULAR_GRAPH 3\n", 0) == 0);
  // Subtype, then channel count: kMel is 7, the width 80.
  CHECK(text.find("PORT " + std::to_string(out) + " 0 7 80 \"spectrum\"\n") !=
        std::string::npos);

  auto reopened = openGraph(saved, codecs);
  auto& graph = reopened.graph();
  REQUIRE(graph.node(id).outputs().size() == 1);
  const auto type = graph.node(id).outputs()[0].type;
  CHECK(type == PortType::audio(80, kMel));
  CHECK(type.sub == kMel);
  CHECK(type.channels == 80);
  const auto speakers = graph.addNode<CaptureSinkNode>(80);
  const auto bus = static_cast<CaptureSinkNode&>(graph.node(speakers)).in();
  CHECK_THROWS_AS(graph.connect(id, out, speakers, bus), std::invalid_argument);
  CHECK(graph.connections().empty());
}

TEST_CASE("zero-width or mistyped saved ports fail to open and keep the graph") {
  const auto codecs = codecsWithSpectrum();
  const std::string valid =
      "MODULAR_GRAPH 2\nNEXT 99\nNODES 3\n"
      "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
      "POSITION 0 0\nINPUTS 0\nOUTPUTS 1\nPORT 1 1 3 0 \"value\"\n"
      "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
      "POSITION -17 31\nINPUTS 2\nPORT 3 0 0 1 \"in\"\nPORT 4 1 3 0 \"gain\"\n"
      "OUTPUTS 1\nPORT 5 0 0 1 \"out\"\n"
      "NODE 8 \"test.spectrum/1\"\nSETTINGS \"\"\nCONTENT \"\"\n"
      "POSITION 0 0\nINPUTS 0\nOUTPUTS 1\nPORT 7 0 7 80 \"spectrum\"\n"
      "WIRES 1\nWIRE 2 1 6 4\nEND\n";
  std::istringstream original(valid);
  auto current = openGraph(original, codecs);
  REQUIRE(current.graph().nodeCount() == 3);
  CHECK(current.graph().node(6).inputs()[0].type == PortType::audio(1));
  CHECK(current.graph().node(6).inputs()[1].type == PortType::value(subtype::Float));
  CHECK(current.graph().node(8).outputs()[0].type == PortType::audio(80, kMel));
  for (const auto& [before, after] : std::vector<std::pair<std::string, std::string>>{
       {"PORT 3 0 0 1", "PORT 3 0 0 0"},     // the gain declares audio<1>
       {"PORT 7 0 7 80", "PORT 7 0 7 0"},    // declared as saved: the kernel's rule
       {"PORT 7 0 7 80", "PORT 7 0 0 80"},   // the subtype cannot be lost
       {"PORT 3 0 0 1", "PORT 3 0 7 1"},     // nor gained
       {"PORT 1 1 3 0", "PORT 1 1 3 1"},     // a value port has no channels
       {"PORT 1 1 3 0", "PORT 1 1 3"},       // a version 1 record in version 2
       {"PORT 3 0 0 1", "PORT 3 0 0 -1"}}) {
    auto corrupt = valid;
    const auto at = corrupt.find(before);
    REQUIRE(at != std::string::npos);
    corrupt.replace(at, before.size(), after);
    std::istringstream input(corrupt);
    INFO(before, " -> ", after);
    CHECK_THROWS_AS(current = openGraph(input, codecs), std::invalid_argument);
    CHECK(current.graph().nodeCount() == 3);
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(2)).constant() == 0.5f);
  }

  // A version 1 audio port's one number is its width, so a zero there fails too:
  // against the gain's declaration, and through the kernel's rule for a node that
  // declares the width it was saved with.
  const auto version1 = [](const std::string& kind, const std::string& ports) {
    return "MODULAR_GRAPH 1\nNEXT 9\nNODES 1\nNODE 4 \"" + kind + "\"\nSETTINGS \"" +
        (kind == "modular.gain/1" ? "1" : "") + "\"\nCONTENT \"\"\nPOSITION 0 0\n" +
        ports + "WIRES 0\nEND\n";
  };
  const std::string gainPorts = "INPUTS 2\nPORT 1 0 1 \"in\"\nPORT 2 1 3 \"gain\"\n"
      "OUTPUTS 1\nPORT 3 0 1 \"out\"\n";
  std::istringstream mono(version1("modular.gain/1", gainPorts));
  CHECK_NOTHROW(openGraph(mono, codecs));
  auto zeroGain = gainPorts;
  zeroGain.replace(zeroGain.find("PORT 1 0 1"), 10, "PORT 1 0 0");
  std::istringstream zeroIn(version1("modular.gain/1", zeroGain));
  CHECK_THROWS_WITH_AS(current = openGraph(zeroIn, codecs),
                       "restore: port declaration does not match node",
                       std::invalid_argument);
  std::istringstream zeroSpectrum(version1("test.spectrum/1",
      "INPUTS 0\nOUTPUTS 1\nPORT 1 0 0 \"spectrum\"\n"));
  CHECK_THROWS_WITH_AS(current = openGraph(zeroSpectrum, codecs),
                       "declare: an audio port needs at least one channel",
                       std::invalid_argument);
  CHECK(current.graph().nodeCount() == 3);
  CHECK(static_cast<ConstFloatNode&>(current.graph().node(2)).constant() == 0.5f);
}

TEST_CASE("a graph saved by version 2 opens with its nodes ports wires and positions") {
  // Saved once by the version-2 Save and never edited; tests/fixtures/README.md
  // records how. Expected values are literal, not recomputed: an audio port by
  // its channel count, a value or event port by its subtype (event 1 trigger,
  // event 2 MIDI, value 3 float).
  const auto path =
      std::filesystem::path(MODULAR_TEST_FIXTURES) / "graph-version-2.modular";
  {
    std::ifstream header(path, std::ios::binary);
    std::string version;
    std::getline(header, version);
    REQUIRE(version == "MODULAR_GRAPH 2");
  }
  const auto loaded = openGraphFile(path, primitiveCodecs());
  const auto& graph = loaded.graph();
  CHECK(graph.nextIdentity() == 24); // 9 and 10 belonged to a deleted node
  REQUIRE(graph.nodeIds() == std::vector<NodeId>{2, 4, 8, 13, 15, 19, 23});
  CHECK(dynamic_cast<const ManualTriggerNode*>(&graph.node(2)));
  CHECK(dynamic_cast<const ManualTriggerNode*>(&graph.node(4)));
  CHECK(dynamic_cast<const MidiBlockNode*>(&graph.node(8)));
  CHECK(dynamic_cast<const SineSynthNode*>(&graph.node(13)));
  CHECK(dynamic_cast<const ConstFloatNode*>(&graph.node(15)));
  CHECK(dynamic_cast<const GainNode*>(&graph.node(19)));
  CHECK(dynamic_cast<const MixNode*>(&graph.node(23)));

  using Ports = std::vector<std::tuple<PortId, std::string, PortType>>;
  const std::vector<std::tuple<NodeId, Ports, Ports>> expected{
      {2, {}, {{1, "trigger", PortType::event(1)}}},
      {4, {}, {{3, "trigger", PortType::event(1)}}},
      {8, {{5, "start", PortType::event(1)}, {6, "stop", PortType::event(1)}},
          {{7, "midi", PortType::event(2)}}},
      {13, {{11, "midi", PortType::event(2)}}, {{12, "out", PortType::audio(1)}}},
      {15, {}, {{14, "value", PortType::value(3)}}},
      {19, {{16, "in", PortType::audio(1)}, {17, "gain", PortType::value(3)}},
           {{18, "out", PortType::audio(1)}}},
      {23, {{20, "in0", PortType::audio(1)}, {21, "in1", PortType::audio(1)}},
           {{22, "out", PortType::audio(1)}}}};
  for (const auto& [id, inputs, outputs] : expected) {
    for (const auto input : {true, false}) {
      const auto& want = input ? inputs : outputs;
      const auto got = input ? graph.node(id).inputs() : graph.node(id).outputs();
      INFO("node ", id, input ? " inputs" : " outputs");
      REQUIRE(got.size() == want.size());
      for (std::size_t i = 0; i < want.size(); ++i) {
        const auto& [port, name, type] = want[i];
        CHECK(got[i].id == port);
        CHECK(got[i].name == name);
        CHECK(got[i].type == type);
      }
    }
  }

  std::vector<std::tuple<NodeId, PortId, NodeId, PortId>> wires;
  for (const auto& wire : graph.connections())
    wires.emplace_back(wire.srcNode, wire.srcPort, wire.dstNode, wire.dstPort);
  CHECK(wires == decltype(wires){
      {2, 1, 8, 5},       // event 1: start trigger to MIDI block start
      {4, 3, 8, 6},       // event 1: stop trigger to MIDI block stop
      {8, 7, 13, 11},     // event 2: MIDI block to synth
      {13, 12, 19, 16},   // mono audio: synth to gain
      {15, 14, 19, 17},   // value 3: constant to gain level
      {19, 18, 23, 21}}); // mono audio: gain to the mixer's second input

  // Each POSITION record became the graph editor's annotation on its node, and
  // the nodes carry nothing else.
  const std::vector<std::pair<NodeId, std::string>> positions{
      {2, "40 60"}, {4, "40 180"}, {8, "220.5 120"}, {13, "400 120"},
      {15, "-37.25 300"}, {19, "580 200"}, {23, "760 180.75"}};
  for (const auto& [id, position] : positions) {
    INFO("node ", id);
    CHECK(loaded.annotations(id) == std::vector<Annotation>{
        {kNoPort, "graph-editor.position", position}});
  }
}

TEST_CASE("a reopened version 2 graph saves as version 3 with app-part positions") {
  const auto path =
      std::filesystem::path(MODULAR_TEST_FIXTURES) / "graph-version-2.modular";
  const auto original = fileBytes(path);
  const auto first = openGraphFile(path, primitiveCodecs());
  CHECK(fileBytes(path) == original); // only the user's next Save changes it

  std::stringstream saved;
  saveGraph(first, saved, primitiveCodecs());
  const auto text = saved.str();
  // The graph part is the fixture's own, less its POSITION records.
  auto expected = original;
  expected.replace(0, std::string("MODULAR_GRAPH 2").size(), "MODULAR_GRAPH 3");
  for (auto at = expected.find("POSITION "); at != std::string::npos;
       at = expected.find("POSITION "))
    expected.erase(at, expected.find('\n', at) + 1 - at);
  REQUIRE(expected.size() > 4);
  expected.erase(expected.size() - 4); // "END\n"
  expected +=
      "ANNOTATIONS 7\n"
      "ANNOTATION 0 2 0 \"graph-editor.position\" \"40 60\"\n"
      "ANNOTATION 0 4 0 \"graph-editor.position\" \"40 180\"\n"
      "ANNOTATION 0 8 0 \"graph-editor.position\" \"220.5 120\"\n"
      "ANNOTATION 0 13 0 \"graph-editor.position\" \"400 120\"\n"
      "ANNOTATION 0 15 0 \"graph-editor.position\" \"-37.25 300\"\n"
      "ANNOTATION 0 19 0 \"graph-editor.position\" \"580 200\"\n"
      "ANNOTATION 0 23 0 \"graph-editor.position\" \"760 180.75\"\n"
      "END\n";
  CHECK(text == expected);

  const auto second = openGraph(saved, primitiveCodecs());
  CHECK(second.graph().nextIdentity() == 24);
  CHECK(second.graph().connections().size() == 6);
  for (const auto id : first.graph().nodeIds())
    CHECK(second.annotations(id) == first.annotations(id));
  std::stringstream resaved;
  saveGraph(second, resaved, primitiveCodecs());
  CHECK(resaved.str() == text);
}

TEST_CASE("a reopened version 1 graph saves as version 3 and reopens unchanged") {
  const auto path =
      std::filesystem::path(MODULAR_TEST_FIXTURES) / "graph-version-1.modular";
  const auto original = fileBytes(path);
  REQUIRE(original.rfind("MODULAR_GRAPH 1\n", 0) == 0);
  const auto first = openGraphFile(path, primitiveCodecs());
  CHECK(fileBytes(path) == original); // only the user's next Save changes it

  std::stringstream saved;
  saveGraph(first, saved, primitiveCodecs());
  const auto text = saved.str();
  CHECK(text.rfind("MODULAR_GRAPH 3\n", 0) == 0);
  CHECK(text.find("POSITION") == std::string::npos);
  // The fixture's PORT 16 0 2, PORT 17 1 3 and PORT 5 2 2, as versions 2 and 3
  // write them: subtype, then channel count.
  CHECK(text.find("PORT 16 0 0 2 \"in\"\n") != std::string::npos);
  CHECK(text.find("PORT 17 1 3 0 \"gain\"\n") != std::string::npos);
  CHECK(text.find("PORT 5 2 2 0 \"midi\"\n") != std::string::npos);

  const auto second = openGraph(saved, primitiveCodecs());
  const auto& before = first.graph();
  const auto& after = second.graph();
  CHECK(after.nextIdentity() == before.nextIdentity());
  REQUIRE(after.nodeIds() == before.nodeIds());
  for (const auto id : before.nodeIds()) {
    for (const auto input : {true, false}) {
      const auto want = input ? before.node(id).inputs() : before.node(id).outputs();
      const auto got = input ? after.node(id).inputs() : after.node(id).outputs();
      INFO("node ", id, input ? " inputs" : " outputs");
      REQUIRE(got.size() == want.size());
      for (std::size_t i = 0; i < want.size(); ++i) {
        CHECK(got[i].id == want[i].id);
        CHECK(got[i].name == want[i].name);
        CHECK(got[i].type == want[i].type);
      }
    }
  }
  REQUIRE(after.connections().size() == before.connections().size());
  for (std::size_t i = 0; i < before.connections().size(); ++i) {
    const auto& want = before.connections()[i];
    const auto& got = after.connections()[i];
    CHECK(std::tie(got.srcNode, got.srcPort, got.dstNode, got.dstPort) ==
          std::tie(want.srcNode, want.srcPort, want.dstNode, want.dstPort));
  }
  for (const auto id : before.nodeIds()) {
    REQUIRE(first.annotations(id).size() == 1); // its saved position
    CHECK(second.annotations(id) == first.annotations(id));
  }
  std::stringstream resaved;
  saveGraph(second, resaved, primitiveCodecs());
  CHECK(resaved.str() == text);
}

TEST_CASE("recording graphs reopen with owned MIDI and settings but no transient take") {
  WavTestFiles files;
  const auto imported = files.directory / "import.mid";
  std::filesystem::copy_file(std::filesystem::path(MODULAR_TEST_FIXTURES) / "one-note.mid",
                              imported);
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto start = graph.addNode<ManualTriggerNode>();
  const auto stop = graph.addNode<ManualTriggerNode>(ManualTriggerNode::Label::Stop);
  const auto midi = graph.addNode<MidiFileNode>(imported);
  const auto synth = graph.addNode<SineSynthNode>();
  const auto recorder = graph.addNode<WavRecorderNode>(files.directory / L"录音-é", "session");
  auto& recording = static_cast<WavRecorderNode&>(graph.node(recorder));
  auto& playback = static_cast<MidiFileNode&>(graph.node(midi));
  auto& instrument = static_cast<SineSynthNode&>(graph.node(synth));
  const auto trigger = [&](NodeId id) -> ManualTriggerNode& {
    return static_cast<ManualTriggerNode&>(graph.node(id));
  };
  graph.connect(start, trigger(start).trigger(), midi, playback.trigger());
  graph.connect(stop, trigger(stop).trigger(), midi, playback.stop());
  graph.connect(midi, playback.midi(), synth, instrument.midiIn());
  graph.connect(synth, instrument.out(), recorder, recording.in());
  graph.connect(start, trigger(start).trigger(), recorder, recording.start());
  graph.connect(stop, trigger(stop).trigger(), recorder, recording.stop());
  place(workspace, recorder, "437 -19");
  const auto retired = graph.addNode<ConstFloatNode>(1.0f);
  graph.removeNode(retired);
  std::filesystem::remove(imported);
  std::stringstream baseline;
  saveGraph(workspace, baseline, primitiveCodecs());
  {
    Engine engine(graph, 48000, 127);
    trigger(start).press(); engine.process(113);
    CHECK(recording.state() == WavRecorderNode::State::Recording);
    for (const bool failed : {false, true}) {
      if (failed) {
        trigger(stop).press(); engine.process(17);
        CHECK(recording.state() == WavRecorderNode::State::Failed);
      }
      const auto file = files.directory / "recording.modular";
      saveGraphFile(workspace, file, primitiveCodecs());
      auto loaded = openGraphFile(file, primitiveCodecs());
      auto& restored = loaded.graph();
      auto& take = static_cast<WavRecorderNode&>(restored.node(recorder));
      CHECK(take.state() == WavRecorderNode::State::Idle);
      CHECK(take.directory() == files.directory / L"录音-é");
      CHECK(take.prefix() == "session");
      CHECK(take.channels() == 1);
      CHECK(take.start() == recording.start());
      CHECK(take.stop() == recording.stop());
      CHECK(take.in() == recording.in());
      CHECK(placed(loaded, recorder) == "437 -19");
      CHECK(restored.nodeIds() == graph.nodeIds());
      CHECK(restored.connections().size() == 6);
      std::stringstream saved;
      saveGraph(loaded, saved, primitiveCodecs());
      CHECK(saved.str() == baseline.str());
      CHECK(restored.addNode<ConstFloatNode>(1.0f) > retired);
      std::filesystem::create_directory(take.directory());
      Engine run(restored, 48000, 127);
      run.process(113);
      CHECK(take.state() == WavRecorderNode::State::Idle);
      static_cast<ManualTriggerNode&>(restored.node(start)).press();
      run.process(113);
      static_cast<ManualTriggerNode&>(restored.node(stop)).press();
      run.process(17);
      const auto wav = readTestWav(take.directory() / "session-1.wav");
      REQUIRE(wav.samples.size() == 113);
      CHECK(std::any_of(wav.samples.begin(), wav.samples.end(),
                       [](auto sample) { return sample != 0; }));
      std::filesystem::remove(take.directory() / "session-1.wav");
      std::filesystem::remove(take.directory());
    }
  }
  CHECK(recording.state() == WavRecorderNode::State::Idle);
}

// --- Supernodes and boundary nodes in version 3 -----------------------------

namespace {
Graph& innerOf(Graph& graph, NodeId supernode) {
  return dynamic_cast<Supernode&>(graph.node(supernode)).inner();
}

std::vector<NodeCodec> withStoredAudio() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.push_back({"test.stored-audio/1",
      [](const Node& n) { return typeid(n) == typeid(StoredAudio); },
      [](const Node& n) {
        return NodeContent{"", static_cast<const StoredAudio&>(n).content()};
      },
      [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
        return g.restoreNode<StoredAudio>(id, ports, content.stored);
      }});
  return codecs;
}

// A constant at the top feeds supernode 3 through an exposed input. Inside it,
// supernode 7 exposes a gain's input and output; the outer gain at 6 takes its
// level from the exposed input and leaves through supernode 3's exposed output.
// One annotation sits at every depth, and one on an exposed port.
Workspace nestedWorkspace() {
  Workspace workspace;
  auto& top = workspace.graph();
  const auto constant = top.addNode<ConstFloatNode>(0.5f); // port 1, node 2
  const auto level = top.node(constant).outputs()[0].type;
  const auto outer = top.addNode<Supernode>(); // node 3
  auto& middle = innerOf(top, outer);
  middle.addNode<BoundaryNode>(BoundaryDirection::Input, level, "level"); // 1, 2
  middle.addNode<GainNode>(1); // ports 3 4 5, node 6
  const auto deep = middle.addNode<Supernode>(); // node 7
  auto& bottom = innerOf(middle, deep);
  bottom.addNode<GainNode>(1); // ports 1 2 3, node 4
  bottom.addNode<BoundaryNode>(BoundaryDirection::Output, PortType::audio(1),
                               "out"); // 5, 6
  bottom.addNode<BoundaryNode>(BoundaryDirection::Input, PortType::audio(1),
                               "in"); // 7, 8
  bottom.connect(4, 3, 6, 5);
  bottom.connect(8, 7, 4, 1);
  middle.addNode<BoundaryNode>(BoundaryDirection::Output, PortType::audio(1),
                               "out"); // 8, 9
  middle.connect(7, 5, 6, 3);
  middle.connect(2, 1, 6, 4);
  middle.connect(6, 5, 9, 8);
  top.connect(constant, 1, outer, 1);
  workspace.setAnnotation(constant, "app.top", "c");
  workspace.setAnnotation(outer, 1, "app.port", "level");
  workspace.setAnnotation({outer}, deep, kNoPort, "app.inner", "t");
  workspace.setAnnotation({outer, deep}, 4, 2, "app.deep", "two down");
  return workspace;
}

const std::string kNestedText =
    "MODULAR_GRAPH 3\nNEXT 4\nNODES 2\n"
    "NODE 2 \"modular.const-float/1\"\nSETTINGS \"0.5\"\nCONTENT \"\"\n"
    "INPUTS 0\nOUTPUTS 1\nPORT 1 1 3 0 \"value\"\n"
    "SUPERNODE 3\nNEXT 10\nNODES 4\n"
    "BOUNDARY 2 input\nPORT 1 1 3 0 \"level\"\n"
    "NODE 6 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
    "INPUTS 2\nPORT 3 0 0 1 \"in\"\nPORT 4 1 3 0 \"gain\"\n"
    "OUTPUTS 1\nPORT 5 0 0 1 \"out\"\n"
    "SUPERNODE 7\nNEXT 9\nNODES 3\n"
    "NODE 4 \"modular.gain/1\"\nSETTINGS \"1\"\nCONTENT \"\"\n"
    "INPUTS 2\nPORT 1 0 0 1 \"in\"\nPORT 2 1 3 0 \"gain\"\n"
    "OUTPUTS 1\nPORT 3 0 0 1 \"out\"\n"
    "BOUNDARY 6 output\nPORT 5 0 0 1 \"out\"\n"
    "BOUNDARY 8 input\nPORT 7 0 0 1 \"in\"\n"
    "WIRES 2\nWIRE 4 3 6 5\nWIRE 8 7 4 1\n"
    "END_SUPERNODE\n"
    "BOUNDARY 9 output\nPORT 8 0 0 1 \"out\"\n"
    "WIRES 3\nWIRE 7 5 6 3\nWIRE 2 1 6 4\nWIRE 6 5 9 8\n"
    "END_SUPERNODE\n"
    "WIRES 1\nWIRE 2 1 3 1\n"
    "ANNOTATIONS 4\n"
    "ANNOTATION 0 2 0 \"app.top\" \"c\"\n"
    "ANNOTATION 0 3 1 \"app.port\" \"level\"\n"
    "ANNOTATION 1 3 7 0 \"app.inner\" \"t\"\n"
    "ANNOTATION 2 3 7 4 2 \"app.deep\" \"two down\"\n"
    "END\n";

std::string savedText(const Workspace& workspace, std::span<const NodeCodec> codecs) {
  std::ostringstream output;
  saveGraph(workspace, output, codecs);
  return output.str();
}

Workspace openText(const std::string& text, std::span<const NodeCodec> codecs) {
  std::istringstream input(text);
  return openGraph(input, codecs);
}
} // namespace

TEST_CASE("annotations are keyed by graph path and id at any depth") {
  auto workspace = nestedWorkspace();
  const std::vector<NodeId> twoDown{3, 7};
  CHECK(workspace.annotation(twoDown, 4, 2, "app.deep") == "two down");
  CHECK(workspace.annotation({3}, 7, kNoPort, "app.inner") == "t");
  // The same ids in another graph are other nodes.
  CHECK(workspace.annotation({3}, 6, kNoPort, "app.deep") == std::nullopt);
  CHECK_THROWS_AS(workspace.annotation({}, 4, kNoPort, "app.deep"),
                  std::invalid_argument);
  CHECK(workspace.annotations(twoDown, 4) ==
        std::vector<Annotation>{{2, "app.deep", "two down"}});
  workspace.setAnnotation(twoDown, 4, kNoPort, "app.label", "gain");
  CHECK(workspace.annotations(twoDown, 4) == std::vector<Annotation>{
      {kNoPort, "app.label", "gain"}, {2, "app.deep", "two down"}});
  CHECK(workspace.removeAnnotation(twoDown, 4, kNoPort, "app.label"));
  CHECK_FALSE(workspace.removeAnnotation(twoDown, 4, kNoPort, "app.label"));
  // A path that leads through a primitive, or to nothing, names no graph.
  CHECK_THROWS_AS(workspace.setAnnotation({3, 6}, 4, kNoPort, "app.x", "y"),
                  std::invalid_argument);
  CHECK_THROWS_AS(workspace.setAnnotation({3, 9, 1}, 4, kNoPort, "app.x", "y"),
                  std::invalid_argument);
  CHECK_THROWS_AS(workspace.setAnnotation({5}, 4, kNoPort, "app.x", "y"),
                  std::invalid_argument);
  CHECK_THROWS_AS(workspace.setAnnotation(twoDown, 4, 9, "app.x", "y"),
                  std::invalid_argument);
  CHECK_THROWS_AS(workspace.setAnnotation(twoDown, 4, kNoPort, "nodot", "y"),
                  std::invalid_argument);
}

TEST_CASE("deleting a supernode drops every annotation under it and no other") {
  auto workspace = nestedWorkspace();
  auto& top = workspace.graph();
  // A second supernode whose inner graph reuses the first one's ids.
  const auto twin = top.addNode<Supernode>();
  innerOf(top, twin).addNode<ConstFloatNode>(0.25f); // port 1, node 2
  const auto twinDeep = innerOf(top, twin).addNode<Supernode>(); // node 3
  innerOf(innerOf(top, twin), twinDeep).addNode<ConstFloatNode>(1.0f); // 1, 2
  workspace.setAnnotation({twin}, 2, kNoPort, "app.inner", "kept");
  workspace.setAnnotation({twin, twinDeep}, 2, 1, "app.deep", "kept too");
  workspace.deleteNodeWithConnections(3);
  CHECK(top.connections().empty());
  CHECK(workspace.annotation(2, "app.top") == "c");
  CHECK(workspace.annotation({twin}, 2, kNoPort, "app.inner") == "kept");
  CHECK(workspace.annotation({twin, twinDeep}, 2, 1, "app.deep") == "kept too");
  const auto text = savedText(workspace, primitiveCodecs());
  CHECK(text.find("two down") == std::string::npos);
  CHECK(text.find("\"t\"") == std::string::npos);
  CHECK(text.find("\"level\"") == std::string::npos);
  CHECK(text.find("ANNOTATIONS 3\n") != std::string::npos);
}

TEST_CASE("save writes supernodes and boundary nodes nested with annotation paths") {
  const auto workspace = nestedWorkspace();
  CHECK(savedText(workspace, primitiveCodecs()) == kNestedText);
}

TEST_CASE("a reopened nested graph keeps every inner node port wire and id history") {
  auto reopened = openText(kNestedText, primitiveCodecs());
  auto& top = reopened.graph();
  REQUIRE(top.nodeIds() == std::vector<NodeId>{2, 3});
  const auto& outer = dynamic_cast<const Supernode&>(top.node(3));
  CHECK(outer.inputs().size() == 1);
  CHECK(outer.inputs()[0].id == 1);
  CHECK(outer.inputs()[0].name == "level");
  CHECK(outer.outputs().size() == 1);
  CHECK(outer.outputs()[0].id == 8);
  CHECK(outer.outputs()[0].type == PortType::audio(1));
  auto& middle = innerOf(top, 3);
  CHECK(middle.nextIdentity() == 10);
  CHECK(middle.nodeIds() == std::vector<NodeId>{2, 6, 7, 9});
  const auto& in = dynamic_cast<const BoundaryNode&>(middle.node(2));
  CHECK(in.direction() == BoundaryDirection::Input);
  CHECK(in.port() == 1);
  CHECK(dynamic_cast<const BoundaryNode&>(middle.node(9)).direction() ==
        BoundaryDirection::Output);
  CHECK(dynamic_cast<const GainNode&>(middle.node(6)).gain() == 4);
  auto& bottom = innerOf(middle, 7);
  CHECK(bottom.nextIdentity() == 9);
  CHECK(bottom.nodeIds() == std::vector<NodeId>{4, 6, 8});
  CHECK(bottom.connections().size() == 2);
  CHECK(middle.connections().size() == 3);
  REQUIRE(top.connections().size() == 1);
  CHECK(top.connections()[0].dstPort == 1);
  CHECK(reopened.annotation({3, 7}, 4, 2, "app.deep") == "two down");
  CHECK(reopened.annotation({3}, 7, kNoPort, "app.inner") == "t");
  CHECK(reopened.annotation(3, 1, "app.port") == "level");
  CHECK(savedText(reopened, primitiveCodecs()) == kNestedText);
  // Each inner graph mints above its own saved history, not the top graph's.
  const auto added = bottom.addNode<ConstFloatNode>(1.0f);
  CHECK(bottom.node(added).outputs()[0].id == 9);
  CHECK(added == 10);
  CHECK(top.addNode<ConstFloatNode>(1.0f) == 5);
}

TEST_CASE("a reopened graph with nested supernodes renders the same samples") {
  const auto codecs = withStoredAudio();
  std::vector<std::byte> samples;
  for (int i = 0; i < 40; ++i) samples.push_back(static_cast<std::byte>(i * 6 + 7));
  Workspace authored;
  auto& top = authored.graph();
  const auto constant = top.addNode<ConstFloatNode>(0.75f);
  const auto level = top.node(constant).outputs()[0].type;
  const auto outer = top.addNode<Supernode>();
  auto& middle = innerOf(top, outer);
  const auto levelIn =
      middle.addNode<BoundaryNode>(BoundaryDirection::Input, level, "level");
  const auto gain = middle.addNode<GainNode>(1);
  const auto deep = middle.addNode<Supernode>();
  auto& bottom = innerOf(middle, deep);
  const auto source = bottom.addNode<StoredAudio>(samples);
  const auto deepOut = bottom.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                    PortType::audio(1), "out");
  bottom.connect(source, static_cast<StoredAudio&>(bottom.node(source)).output, deepOut,
                 static_cast<BoundaryNode&>(bottom.node(deepOut)).port());
  const auto out = middle.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                PortType::audio(1), "out");
  auto& gainNode = static_cast<GainNode&>(middle.node(gain));
  middle.connect(deep, static_cast<BoundaryNode&>(bottom.node(deepOut)).port(), gain,
                 gainNode.in());
  middle.connect(levelIn, static_cast<BoundaryNode&>(middle.node(levelIn)).port(), gain,
                 gainNode.gain());
  middle.connect(gain, gainNode.out(), out,
                 static_cast<BoundaryNode&>(middle.node(out)).port());
  top.connect(constant, top.node(constant).outputs()[0].id, outer,
              static_cast<BoundaryNode&>(middle.node(levelIn)).port());
  const auto saved = savedText(authored, codecs);
  const auto outerOut = static_cast<BoundaryNode&>(middle.node(out)).port();

  const auto render = [&](Workspace& workspace, std::uint32_t block) {
    auto& graph = workspace.graph();
    const auto sinkId = graph.addNode<CaptureSinkNode>(1);
    auto& sink = static_cast<CaptureSinkNode&>(graph.node(sinkId));
    graph.connect(outer, outerOut, sinkId, sink.in());
    Engine engine(graph, 48000, block);
    while (engine.streamTime() < 50)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, 50 - engine.streamTime())));
    return sink.samples();
  };
  const auto expected = render(authored, 7);
  REQUIRE(expected.size() == 50);
  CHECK(expected[1] == doctest::Approx(0.75f * ((13 - 128) / 128.0f)));
  CHECK(expected[45] == 0.0f);
  for (const std::uint32_t block : {1u, 5u, 64u}) {
    auto reopened = openText(saved, codecs);
    INFO("block ", block);
    CHECK(render(reopened, block) == expected);
  }
}

TEST_CASE("a version 3 file saved before supernodes opens and saves the same bytes") {
  const auto fixture =
      std::filesystem::path(MODULAR_TEST_FIXTURES) / "graph-version-3.modular";
  std::ifstream file(fixture, std::ios::binary);
  const std::string bytes{std::istreambuf_iterator<char>(file), {}};
  REQUIRE(bytes.size() == 1481);
  auto workspace = openText(bytes, primitiveCodecs());
  CHECK(workspace.graph().nodeCount() == 7);
  CHECK(workspace.graph().connections().size() == 6);
  CHECK(workspace.graph().nextIdentity() == 24);
  CHECK(placed(workspace, 8) == "220.5 120");
  CHECK(workspace.annotation(19, "other-app.label") == "level \"quoted\"");
  CHECK(workspace.annotation(23, 21, "other-app.group") == "side");
  CHECK(savedText(workspace, primitiveCodecs()) == bytes);
}

TEST_CASE("malformed nesting and boundaries fail open and keep the current graph") {
  auto current = openText(kNestedText, primitiveCodecs());
  const auto before = savedText(current, primitiveCodecs());
  const std::string exposes = "open: wire names a port no boundary node exposes";
  const std::string missing = "open: annotation names a missing node or port";
  const std::vector<std::tuple<std::string, std::string, std::string>> cases{
      // Nesting that does not close, or closes where nothing opened.
      {"WIRE 8 7 4 1\nEND_SUPERNODE\n", "WIRE 8 7 4 1\n", "open: expected END_SUPERNODE"},
      {"WIRES 1\nWIRE 2 1 3 1\n", "END_SUPERNODE\nWIRES 1\nWIRE 2 1 3 1\n",
       "open: expected WIRES"},
      {"NODES 2\n", "NODES 3\n", "open: expected a node record"},
      {"SUPERNODE 7\nNEXT 9\nNODES 3\n", "SUPERNODE 7\nNEXT 9\nNODES 4\n",
       "open: expected a node record"},
      {"SUPERNODE 7\nNEXT 9\n", "SUPERNODE 7\n", "open: expected NEXT"},
      // A boundary node belongs to a supernode's inner graph.
      {"NODES 2\n", "NODES 3\nBOUNDARY 3 input\nPORT 1 1 3 0 \"x\"\n",
       "open: boundary node outside a supernode"},
      {"BOUNDARY 2 input", "BOUNDARY 2 sideways", "open: unknown boundary direction"},
      {"BOUNDARY 2 input\nPORT 1 1 3 0", "BOUNDARY 2 input\nPORT 1 0 0 0",
       "declare: an audio port needs at least one channel"},
      {"SUPERNODE 7", "SUPERNODE 6", "restore: nodes must have increasing identities"},
      {"SUPERNODE 3\nNEXT 10", "SUPERNODE 3\nNEXT 9",
       "restore: duplicate or unreserved identity"},
      // A wire to a supernode port that no boundary node inside exposes.
      {"WIRE 2 1 3 1", "WIRE 2 1 3 4", exposes},
      {"WIRE 7 5 6 3", "WIRE 7 3 6 3", exposes},
      {"WIRE 7 5 6 3", "WIRE 7 7 6 3", exposes}, // 7 is an input of supernode 7
      // An annotation path that leads nowhere.
      {"ANNOTATION 2 3 7 4", "ANNOTATION 2 3 6 4", missing}, // 6 is a gain
      {"ANNOTATION 2 3 7 4", "ANNOTATION 2 3 5 4", missing},
      {"ANNOTATION 2 3 7 4", "ANNOTATION 2 2 7 4", missing},
      {"ANNOTATION 1 3 7 0", "ANNOTATION 1 3 4 0", missing},
      {"ANNOTATION 1 3 7 0", "ANNOTATION 1 2 7 0", missing}, // 2 is a constant
      {"ANNOTATION 0 3 1", "ANNOTATION 0 3 5", missing}};
  for (const auto& [from, to, reason] : cases) {
    auto corrupt = kNestedText;
    const auto at = corrupt.find(from);
    REQUIRE(at != std::string::npos);
    corrupt.replace(at, from.size(), to);
    INFO(from, " -> ", to);
    std::istringstream input(corrupt);
    CHECK_THROWS_WITH_AS(current = openGraph(input, primitiveCodecs()), reason.c_str(),
                         std::invalid_argument);
    CHECK(savedText(current, primitiveCodecs()) == before);
  }
}

TEST_CASE("supernodes nest to the format's depth limit and no further") {
  const auto nested = [](std::size_t depth) {
    Workspace workspace;
    Graph* graph = &workspace.graph();
    for (std::size_t level = 0; level < depth; ++level)
      graph = &innerOf(*graph, graph->addNode<Supernode>());
    graph->addNode<ConstFloatNode>(0.5f);
    return workspace;
  };
  const auto deepest = savedText(nested(64), primitiveCodecs());
  auto reopened = openText(deepest, primitiveCodecs());
  CHECK(savedText(reopened, primitiveCodecs()) == deepest);
  std::ostringstream output;
  CHECK_THROWS_WITH_AS(saveGraph(nested(65), output, primitiveCodecs()),
                       "save: supernodes nested too deeply", std::invalid_argument);
  CHECK(output.str().empty());
  // A hand-written file one level deeper fails Open the same way.
  std::string text = "MODULAR_GRAPH 3\nNEXT 2\nNODES 1\n";
  for (int level = 0; level < 65; ++level) text += "SUPERNODE 1\nNEXT 2\nNODES 1\n";
  text.replace(text.rfind("NODES 1\n"), 8, "NODES 0\n");
  for (int level = 0; level < 65; ++level) text += "WIRES 0\nEND_SUPERNODE\n";
  text += "WIRES 0\nANNOTATIONS 0\nEND\n";
  CHECK_THROWS_WITH_AS(openText(text, primitiveCodecs()),
                       "open: supernodes nested too deeply", std::invalid_argument);
}

TEST_CASE("save refuses a boundary node in the top graph") {
  Workspace workspace;
  workspace.graph().addNode<BoundaryNode>(BoundaryDirection::Input, PortType::audio(1),
                                          "in");
  std::ostringstream output;
  CHECK_THROWS_WITH_AS(saveGraph(workspace, output, primitiveCodecs()),
                       "save: boundary node outside a supernode", std::invalid_argument);
  CHECK(output.str().empty());
}

TEST_CASE("versions 1 and 2 hold no supernode or boundary records") {
  for (const auto& record :
       {std::string("SUPERNODE 2\nNEXT 1\nNODES 0\nWIRES 0\nEND_SUPERNODE\n"),
        std::string("BOUNDARY 2 input\nPORT 1 1 3 0 \"x\"\n")}) {
    const auto text = "MODULAR_GRAPH 2\nNEXT 3\nNODES 1\n" + record + "WIRES 0\nEND\n";
    INFO(record);
    CHECK_THROWS_WITH_AS(openText(text, primitiveCodecs()), "open: expected NODE",
                         std::invalid_argument);
  }
}

TEST_CASE("constraint checks an app supplies receive the project and their violations "
          "come back") {
  Workspace project;
  auto& graph = project.graph();
  const auto lone = graph.addNode<GainNode>(1u);
  const auto group = graph.addNode<Supernode>();
  auto& inner = static_cast<Supernode&>(graph.node(group)).inner();
  const auto deep = inner.addNode<GainNode>(1u);
  project.setAnnotation(lone, "test.kind", "odd");

  std::vector<const Workspace*> seen;
  const Constraint first = [&](const Workspace& checked) {
    seen.push_back(&checked);
    std::vector<Violation> found;
    if (checked.annotation(lone, "test.kind") == "odd")
      found.push_back({"test: an odd node", {{{}, lone}}});
    return found;
  };
  const Constraint second = [&](const Workspace& checked) {
    seen.push_back(&checked);
    return std::vector<Violation>{{"test: two nodes", {{{group}, deep}, {{}, lone}}}};
  };
  const Constraint none = [&](const Workspace& checked) {
    seen.push_back(&checked);
    return std::vector<Violation>{};
  };

  const std::vector<Constraint> checks{first, none, second};
  const auto found = checkConstraints(project, checks);
  CHECK(seen == std::vector<const Workspace*>{&project, &project, &project});
  REQUIRE(found.size() == 2);
  CHECK(found[0].text == "test: an odd node");
  CHECK(found[0].nodes == std::vector<NodeRef>{{{}, lone}});
  CHECK(found[1].text == "test: two nodes");
  CHECK(found[1].nodes == std::vector<NodeRef>{{{group}, deep}, {{}, lone}});

  // A project that keeps every rule has no violations.
  project.removeAnnotation(lone, "test.kind");
  CHECK(checkConstraints(project, std::vector<Constraint>{first, none}).empty());
  CHECK(checkConstraints(project, {}).empty());
}

TEST_CASE("a violation naming a node the project does not hold is a fault of its check") {
  Workspace project;
  const auto lone = project.graph().addNode<GainNode>(1u);
  const std::vector<Constraint> checks{[&](const Workspace&) {
    return std::vector<Violation>{{"test: a ghost", {{{}, lone + 100}}}};
  }};
  CHECK_THROWS_AS(checkConstraints(project, checks), std::logic_error);
  const std::vector<Constraint> deep{[&](const Workspace&) {
    return std::vector<Violation>{{"test: inside a gain", {{{lone}, lone}}}};
  }};
  CHECK_THROWS_AS(checkConstraints(project, deep), std::logic_error);
}

// --- the journal (ADR-0010) -------------------------------------------------------

namespace {
// A test-only node with one audio input per lane and a weight on each: what it
// plays is the weighted sum. A lane is a port with content of its own, so a
// lane that goes and comes back shows in the saved bytes and in the render.
class Lanes : public Node {
public:
  Lanes(Graph& graph, std::vector<float> weights) : Node(graph) {
    for (const float weight : weights) addLane(weight);
    out_ = addOutput(PortType::audio(1), "out");
  }
  PortId addLane(float weight) {
    lanes_.reserve(lanes_.size() + 1);
    weights_.reserve(weights_.size() + 1);
    lanes_.push_back(addInput(PortType::audio(1), "lane"));
    weights_.push_back(weight);
    return lanes_.back();
  }
  PortId lane(std::size_t index) const { return lanes_[index]; }
  PortId out() const { return out_; }
  const std::vector<float>& weights() const { return weights_; }
  void setWeight(PortId lane, float weight) { weights_[indexOf(lane)] = weight; }
  float weight(PortId lane) const { return weights_[indexOf(lane)]; }
  void process(ProcessContext& ctx) override {
    const auto out = ctx.audioOut(out_);
    for (std::uint32_t f = 0; f < ctx.numFrames(); ++f) out.channels[0][f] = 0.0f;
    for (std::size_t i = 0; i < lanes_.size(); ++i) {
      const auto in = ctx.audioIn(lanes_[i]);
      for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
        out.channels[0][f] += weights_[i] * in.channels[0][f];
    }
  }

protected:
  void portRemoved(PortId port) override {
    const auto index = indexOf(port);
    dropped_[port] = weights_[index];
    lanes_.erase(lanes_.begin() + static_cast<std::ptrdiff_t>(index));
    weights_.erase(weights_.begin() + static_cast<std::ptrdiff_t>(index));
  }
  // The weight was kept aside when the lane went: the graph hands back the
  // port, and what the node knew about it is the node's to keep.
  void portRestored(PortId port) override {
    const auto ports = inputs();
    for (std::size_t i = 0; i < ports.size(); ++i) {
      if (ports[i].id != port) continue;
      lanes_.insert(lanes_.begin() + static_cast<std::ptrdiff_t>(i), port);
      weights_.insert(weights_.begin() + static_cast<std::ptrdiff_t>(i),
                      dropped_.at(port));
    }
  }

private:
  std::size_t indexOf(PortId lane) const {
    const auto at = std::find(lanes_.begin(), lanes_.end(), lane);
    if (at == lanes_.end()) throw std::invalid_argument("lanes: no such lane");
    return static_cast<std::size_t>(at - lanes_.begin());
  }
  std::vector<PortId> lanes_;
  std::vector<float> weights_; // parallel to lanes_
  std::map<PortId, float> dropped_;
  PortId out_ = kNoPort;
};

Lanes& lanesAt(Graph& graph, NodeId node) {
  return dynamic_cast<Lanes&>(graph.node(node));
}

std::vector<NodeCodec> journalCodecs() {
  auto codecs = withStoredAudio();
  codecs.push_back({"test.lanes/1",
      [](const Node& n) { return typeid(n) == typeid(Lanes); },
      [](const Node& n) {
        std::string settings;
        for (const float weight : static_cast<const Lanes&>(n).weights())
          settings += std::to_string(weight) + ' ';
        return NodeContent{settings, {}};
      },
      [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
        std::istringstream text(content.settings);
        std::vector<float> weights;
        for (float weight; text >> weight;) weights.push_back(weight);
        return g.restoreNode<Lanes>(id, ports, weights);
      }});
  return codecs;
}

// Two supernodes deep: stored audio feeds the first of two lanes, and the sum
// leaves through both faces. Everything a journal case edits is in the bottom
// graph, at `path`. Built on the graph directly, before any batch.
struct Journaled {
  Workspace workspace;
  NodeId outer = kNoNode, deep = kNoNode;
  NodeId source = kNoNode, lanes = kNoNode, spare = kNoNode, deepOut = kNoNode;
  NodeId sink = kNoNode; // only with a sink: a capture sink has no codec
  GraphPath path;

  explicit Journaled(bool withSink = false) {
    std::vector<std::byte> samples;
    for (int i = 0; i < 40; ++i) samples.push_back(static_cast<std::byte>(i * 5 + 11));
    auto& top = workspace.graph();
    outer = top.addNode<Supernode>();
    auto& middle = innerOf(top, outer);
    deep = middle.addNode<Supernode>();
    auto& bottom = innerOf(middle, deep);
    source = bottom.addNode<StoredAudio>(samples);
    lanes = bottom.addNode<Lanes>(std::vector<float>{0.5f, 2.0f});
    spare = bottom.addNode<ConstFloatNode>(0.125f);
    deepOut = bottom.addNode<BoundaryNode>(BoundaryDirection::Output,
                                           PortType::audio(1), "out");
    const auto deepPort = static_cast<BoundaryNode&>(bottom.node(deepOut)).port();
    bottom.connect(source, sourceOut(), lanes, mixer().lane(0));
    bottom.connect(lanes, mixer().out(), deepOut, deepPort);
    const auto middleOut = middle.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                        PortType::audio(1), "out");
    const auto outerPort = static_cast<BoundaryNode&>(middle.node(middleOut)).port();
    middle.connect(deep, deepPort, middleOut, outerPort);
    path = {outer, deep};
    workspace.setAnnotation(path, spare, kNoPort, "app.label", "spare");
    workspace.setAnnotation(path, lanes, mixer().lane(1), "app.colour", "red");
    if (withSink) {
      sink = top.addNode<CaptureSinkNode>(1);
      top.connect(outer, outerPort, sink,
                  static_cast<CaptureSinkNode&>(top.node(sink)).in());
    }
  }
  Graph& bottom() { return workspace.graphAt(path); }
  Lanes& mixer() {
    return lanesAt(innerOf(innerOf(workspace.graph(), outer), deep), lanes);
  }
  PortId sourceOut() {
    return static_cast<StoredAudio&>(
        innerOf(innerOf(workspace.graph(), outer), deep).node(source)).output;
  }
  std::string saved() const { return savedText(workspace, journalCodecs()); }
  // The samples one more run of 50 frames plays.
  std::vector<float> render(std::uint32_t block) {
    auto& capture = static_cast<CaptureSinkNode&>(workspace.graph().node(sink));
    const auto already = capture.samples().size();
    Engine engine(workspace.graph(), 48000, block);
    while (engine.streamTime() < 50)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, 50 - engine.streamTime())));
    return {capture.samples().begin() + static_cast<std::ptrdiff_t>(already),
            capture.samples().end()};
  }
};

// Runs the edit as one batch and walks it both ways, twice: the saved bytes
// before the batch are those after its undo, and those after it are those
// after its redo.
template <class Edit>
void checkUndoAndRedo(Journaled& project, Edit edit) {
  auto& workspace = project.workspace;
  const auto before = project.saved();
  workspace.beginBatch("the edit");
  edit();
  workspace.commitBatch();
  const auto after = project.saved();
  CHECK(after != before);
  for (int round = 0; round < 2; ++round) {
    CHECK(workspace.undo() == "the edit");
    CHECK(project.saved() == before);
    CHECK(workspace.redo() == "the edit");
    CHECK(project.saved() == after);
  }
  CHECK(workspace.undo());
  CHECK(project.saved() == before);
}
} // namespace

TEST_CASE("a batch commits whole and undo and redo walk it by its label") {
  Workspace workspace;
  CHECK_FALSE(workspace.canUndo());
  CHECK(workspace.undo() == std::nullopt);
  CHECK(workspace.redo() == std::nullopt);
  const auto empty = savedText(workspace, primitiveCodecs());

  workspace.beginBatch("add a level");
  CHECK(workspace.batchOpen());
  const auto constant = workspace.addNode<ConstFloatNode>({}, 0.5f);
  const auto gain = workspace.addNode<GainNode>({}, 1);
  auto& graph = workspace.graph();
  workspace.connect({}, constant, graph.node(constant).outputs()[0].id, gain,
                    static_cast<GainNode&>(graph.node(gain)).gain());
  workspace.setAnnotation(gain, "app.label", "level");
  workspace.commitBatch();
  CHECK_FALSE(workspace.batchOpen());
  const auto built = savedText(workspace, primitiveCodecs());
  CHECK(graph.nodeCount() == 2);
  CHECK(workspace.canUndo());
  CHECK_FALSE(workspace.canRedo());

  CHECK(workspace.undo() == "add a level");
  CHECK(graph.nodeCount() == 0);
  CHECK(graph.connections().empty());
  CHECK(savedText(workspace, primitiveCodecs()) == empty); // the id counter too
  CHECK_FALSE(workspace.canUndo());
  CHECK(workspace.canRedo());

  CHECK(workspace.redo() == "add a level");
  CHECK(savedText(workspace, primitiveCodecs()) == built);
  CHECK(workspace.annotation(gain, "app.label") == "level");
  CHECK(workspace.redo() == std::nullopt);
}

TEST_CASE("a batch rolls back whole, also after an edit call inside it threw") {
  Journaled project;
  auto& workspace = project.workspace;
  const auto before = project.saved();

  workspace.beginBatch("half an edit");
  const auto added = workspace.addNode<ConstFloatNode>(project.path, 0.75f);
  workspace.setAnnotation(project.path, added, kNoPort, "app.label", "new");
  workspace.removeAnnotation(project.path, project.spare, kNoPort, "app.label");
  workspace.disconnect(project.path, project.lanes, project.mixer().lane(0));
  workspace.removePort(project.path, project.lanes, project.mixer().lane(0));
  workspace.removeNode(project.path, project.spare);
  workspace.changeSetting(
      project.path, added,
      [](Graph& g, NodeId n) { static_cast<ConstFloatNode&>(g.node(n)).setConstant(9); },
      [](Graph& g, NodeId n) {
        static_cast<ConstFloatNode&>(g.node(n)).setConstant(0.75f);
      });
  // A step that adds one port and then throws: the port is there, and recorded.
  CHECK_THROWS_AS(workspace.addPorts(project.path, project.lanes,
                                     [](Graph& g, NodeId n) {
                                       lanesAt(g, n).addLane(5.0f);
                                       throw std::invalid_argument("after one");
                                     }),
                  std::invalid_argument);
  CHECK(project.bottom().node(project.lanes).inputs().size() == 2);
  // A build step that adds its supernode and throws while filling it.
  CHECK_THROWS_AS(workspace.addNode(project.path, [](Graph& g) -> NodeId {
                    const auto id = g.addNode<Supernode>();
                    innerOf(g, id).addNode<ConstFloatNode>(1.0f);
                    throw std::invalid_argument("half filled");
                  }),
                  std::invalid_argument);
  // Writing the value an entry has is no change.
  workspace.setAnnotation(project.path, project.lanes, project.mixer().lane(0),
                          "app.colour", "red");
  // A value into an audio input: the kernel refuses, the call throws and the
  // batch is still open with everything before it recorded.
  CHECK_THROWS_AS(workspace.connect(project.path, added,
                                    project.bottom().node(added).outputs()[0].id,
                                    project.lanes, project.mixer().lane(0)),
                  std::invalid_argument);
  // A node whose constructor throws has already minted a port id.
  CHECK_THROWS_AS(workspace.addNode<GainNode>(project.path, 0), std::invalid_argument);
  CHECK(workspace.batchOpen());
  CHECK(project.saved() != before);
  workspace.rollbackBatch();

  CHECK_FALSE(workspace.batchOpen());
  CHECK(project.saved() == before);
  CHECK_FALSE(workspace.canUndo());
  CHECK_FALSE(workspace.canRedo());
}

TEST_CASE("undo and redo give back the saved bytes for each kind of change two "
          "supernodes deep") {
  const auto& path = Journaled().path;
  SUBCASE("add a node") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.addNode<ConstFloatNode>(path, 0.25f);
    });
  }
  SUBCASE("remove a node") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.removeNode(path, project.spare);
    });
  }
  SUBCASE("make a wire") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.connect(path, project.source, project.sourceOut(),
                                project.lanes, project.mixer().lane(1));
    });
  }
  SUBCASE("cut a wire that is not the last one made") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.disconnect(path, project.lanes, project.mixer().lane(0));
    });
  }
  SUBCASE("add a port") {
    Journaled project;
    std::vector<PortId> added;
    checkUndoAndRedo(project, [&] {
      added = project.workspace.addPorts(path, project.lanes, [](Graph& g, NodeId n) {
        lanesAt(g, n).addLane(3.0f);
        lanesAt(g, n).addLane(4.0f);
      });
    });
    CHECK(added.size() == 2);
    // Back once more: the same ids, and the weights the node kept for them.
    CHECK(project.workspace.redo());
    CHECK(project.mixer().lane(2) == added[0]);
    CHECK(project.mixer().lane(3) == added[1]);
    CHECK(project.mixer().weight(added[1]) == 4.0f);
  }
  SUBCASE("remove a port that is not the last") {
    Journaled project;
    project.workspace.setAnnotation(path, project.lanes, project.mixer().lane(0),
                                    "app.colour", "blue");
    project.bottom().disconnect(project.lanes, project.mixer().lane(0));
    const auto lane = project.mixer().lane(0);
    checkUndoAndRedo(project, [&] {
      project.workspace.removePort(path, project.lanes, lane);
    });
    CHECK(project.mixer().lane(0) == lane);
    CHECK(project.mixer().weight(lane) == 0.5f);
    CHECK(project.workspace.annotation(path, project.lanes, lane, "app.colour") ==
          "blue");
  }
  SUBCASE("change a setting") {
    Journaled project;
    const auto lane = project.mixer().lane(0);
    checkUndoAndRedo(project, [&] {
      project.workspace.changeSetting(
          path, project.lanes,
          [lane](Graph& g, NodeId n) { lanesAt(g, n).setWeight(lane, 0.25f); },
          [lane](Graph& g, NodeId n) { lanesAt(g, n).setWeight(lane, 0.5f); });
    });
  }
  SUBCASE("write a new annotation") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.setAnnotation(path, project.source, kNoPort, "app.label", "s");
    });
  }
  SUBCASE("write over an annotation") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.setAnnotation(path, project.spare, kNoPort, "app.label",
                                      "renamed");
    });
    CHECK(project.workspace.annotation(path, project.spare, kNoPort, "app.label") ==
          "spare");
  }
  SUBCASE("remove an annotation") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      CHECK(project.workspace.removeAnnotation(path, project.spare, kNoPort,
                                               "app.label"));
      CHECK_FALSE(project.workspace.removeAnnotation(path, project.spare, kNoPort,
                                                     "app.label"));
    });
  }
  SUBCASE("delete a node with its wires") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      project.workspace.deleteNodeWithConnections(path, project.lanes);
    });
  }
  SUBCASE("several kinds in one batch") {
    Journaled project;
    checkUndoAndRedo(project, [&] {
      auto& workspace = project.workspace;
      const auto extra = workspace.addNode<Lanes>(path, std::vector<float>{1.0f});
      const auto lane = workspace.addPorts(path, extra, [](Graph& g, NodeId n) {
        lanesAt(g, n).addLane(7.0f);
      })[0];
      workspace.connect(path, project.source, project.sourceOut(), extra, lane);
      workspace.setAnnotation(path, extra, lane, "app.colour", "green");
      workspace.deleteNodeWithConnections(path, project.spare);
    });
  }
}

TEST_CASE("a removed node returns as the same object with its ids content and "
          "annotations") {
  Journaled project;
  auto& workspace = project.workspace;
  auto& bottom = project.bottom();
  const Node* const source = &bottom.node(project.source);
  const auto port = project.sourceOut();
  const auto content = static_cast<const StoredAudio&>(*source).content();
  workspace.setAnnotation(project.path, project.source, port, "app.colour", "blue");
  workspace.setAnnotation(project.path, project.source, kNoPort, "app.label", "tape");
  const auto order = bottom.nodeIds();

  workspace.beginBatch("remove the source");
  workspace.deleteNodeWithConnections(project.path, project.source);
  workspace.commitBatch();
  CHECK_THROWS_AS(bottom.node(project.source), std::invalid_argument);
  CHECK_THROWS_AS(workspace.annotations(project.path, project.source),
                  std::invalid_argument);

  CHECK(workspace.undo() == "remove the source");
  CHECK(&bottom.node(project.source) == source); // never built again
  CHECK(bottom.nodeIds() == order);
  CHECK(project.sourceOut() == port);
  CHECK(static_cast<const StoredAudio&>(bottom.node(project.source)).content() ==
        content);
  CHECK(workspace.annotations(project.path, project.source) == std::vector<Annotation>{
      {kNoPort, "app.label", "tape"}, {port, "app.colour", "blue"}});
  CHECK(bottom.connectionsOf(project.source).size() == 1);

  SUBCASE("a supernode comes back with everything inside it") {
    const Node* const deep = &workspace.graphAt({project.outer}).node(project.deep);
    const auto before = project.saved();
    workspace.beginBatch("remove the inner supernode");
    workspace.deleteNodeWithConnections({project.outer}, project.deep);
    workspace.commitBatch();
    CHECK_THROWS_AS(workspace.graphAt(project.path), std::invalid_argument);
    CHECK(workspace.undo());
    CHECK(&workspace.graphAt({project.outer}).node(project.deep) == deep);
    CHECK(&project.bottom().node(project.source) == source);
    CHECK(workspace.annotation(project.path, project.spare, kNoPort, "app.label") ==
          "spare");
    CHECK(project.saved() == before);
  }
  SUBCASE("redo of an add puts the same object back") {
    workspace.beginBatch("add");
    const auto added = workspace.addNode<StoredAudio>(project.path, content);
    workspace.commitBatch();
    const Node* const object = &bottom.node(added);
    const auto output = static_cast<const StoredAudio&>(*object).output;
    CHECK(workspace.undo());
    CHECK(workspace.redo());
    CHECK(&bottom.node(added) == object);
    CHECK(static_cast<const StoredAudio&>(bottom.node(added)).output == output);
  }
}

TEST_CASE("a setting change is the caller's two steps, run as given") {
  Workspace workspace;
  const auto constant = workspace.graph().addNode<ConstFloatNode>(1.0f);
  std::vector<std::string> ran;
  const auto step = [&ran, constant](const char* name) {
    return [&ran, constant, name](Graph&, NodeId node) {
      CHECK(node == constant);
      ran.push_back(name);
    };
  };
  workspace.beginBatch("a setting");
  workspace.changeSetting({}, constant, step("apply"), step("revert"));
  CHECK(ran == std::vector<std::string>{"apply"});
  workspace.commitBatch();
  workspace.undo();
  workspace.redo();
  workspace.undo();
  CHECK(ran == std::vector<std::string>{"apply", "revert", "apply", "revert"});

  // A step that throws on its first run records nothing.
  workspace.beginBatch("refused");
  CHECK_THROWS_AS(workspace.changeSetting(
                      {}, constant,
                      [](Graph&, NodeId) { throw std::invalid_argument("no"); },
                      step("never")),
                  std::invalid_argument);
  workspace.commitBatch();
  CHECK(workspace.canRedo()); // an empty batch is no step and drops nothing
  // Ports are not a setting's to add: they would get new ids at every redo.
  workspace.beginBatch("ports as a setting");
  const auto lanes = workspace.addNode<Lanes>({}, std::vector<float>{1.0f});
  CHECK_THROWS_AS(workspace.changeSetting(
                      {}, lanes,
                      [](Graph& g, NodeId n) { lanesAt(g, n).addLane(1.0f); },
                      [](Graph&, NodeId) {}),
                  std::logic_error);
  workspace.rollbackBatch();
  CHECK_THROWS_AS(workspace.changeSetting({}, 99, step("x"), step("y")),
                  std::invalid_argument);
}

TEST_CASE("batches committed with one merge key are one undo step") {
  Workspace workspace;
  const auto constant = workspace.graph().addNode<ConstFloatNode>(0.0f);
  auto& node = static_cast<ConstFloatNode&>(workspace.graph().node(constant));
  const auto moveTo = [&](float value, const std::string& key) {
    const float from = node.constant();
    workspace.beginBatch("level " + std::to_string(static_cast<int>(value)), key);
    workspace.changeSetting(
        {}, constant,
        [value](Graph& g, NodeId n) {
          static_cast<ConstFloatNode&>(g.node(n)).setConstant(value);
        },
        [from](Graph& g, NodeId n) {
          static_cast<ConstFloatNode&>(g.node(n)).setConstant(from);
        });
    workspace.commitBatch();
  };
  moveTo(1, "drag 1");
  moveTo(2, "drag 1");
  moveTo(3, "drag 1");
  moveTo(4, "drag 2"); // another key: its own step
  moveTo(5, "");       // no key never joins
  moveTo(6, "");

  CHECK(workspace.undo() == "level 6");
  CHECK(workspace.undo() == "level 5");
  CHECK(workspace.undo() == "level 4");
  CHECK(node.constant() == 3.0f);
  CHECK(workspace.undo() == "level 3"); // the joined step carries the last label
  CHECK(node.constant() == 0.0f);
  CHECK_FALSE(workspace.canUndo());
  CHECK(workspace.redo() == "level 3");
  CHECK(node.constant() == 3.0f);
  // Nothing joins a step that undo or redo has walked.
  moveTo(7, "drag 1");
  CHECK(workspace.undo() == "level 7");
  CHECK(node.constant() == 3.0f);
}

TEST_CASE("a new batch after an undo drops what could have been redone") {
  Workspace workspace;
  workspace.beginBatch("first");
  const auto first = workspace.addNode<ConstFloatNode>({}, 1.0f);
  workspace.commitBatch();
  workspace.beginBatch("second");
  workspace.addNode<ConstFloatNode>({}, 2.0f);
  workspace.commitBatch();
  CHECK(workspace.undo() == "second");
  const auto next = workspace.graph().nextIdentity();

  // A batch that changed nothing is no step: redo is still there.
  workspace.beginBatch("looked only");
  workspace.commitBatch();
  CHECK(workspace.canRedo());

  workspace.beginBatch("third");
  const auto third = workspace.addNode<GainNode>({}, 1);
  workspace.commitBatch();
  CHECK_FALSE(workspace.canRedo());
  CHECK(workspace.redo() == std::nullopt);
  // The undone batch is gone for good, so the ids it had are minted again.
  CHECK(workspace.graph().node(third).inputs()[0].id == next);
  CHECK(workspace.undo() == "third");
  CHECK(workspace.undo() == "first");
  CHECK_THROWS_AS(workspace.graph().node(first), std::invalid_argument);
  CHECK(workspace.graph().nextIdentity() == 1);
}

TEST_CASE("an edit call outside a batch is not recorded and empties the journal") {
  Workspace workspace;
  workspace.beginBatch("recorded");
  const auto constant = workspace.addNode<ConstFloatNode>({}, 1.0f);
  workspace.commitBatch();
  CHECK(workspace.canUndo());

  // What the journal held no longer describes the project it would be played on.
  workspace.setAnnotation(constant, "app.label", "outside");
  CHECK_FALSE(workspace.canUndo());
  CHECK(workspace.undo() == std::nullopt);
  CHECK(workspace.annotation(constant, "app.label") == "outside");

  workspace.beginBatch("again");
  workspace.addNode<ConstFloatNode>({}, 2.0f);
  workspace.commitBatch();
  workspace.clearJournal();
  CHECK_FALSE(workspace.canUndo());
  CHECK(workspace.graph().nodeCount() == 2);
}

TEST_CASE("the journal is not saved and goes when the workspace is replaced") {
  Journaled project;
  auto& workspace = project.workspace;
  const auto plain = project.saved();
  workspace.beginBatch("one");
  workspace.setAnnotation(project.path, project.source, kNoPort, "app.label", "s");
  workspace.commitBatch();
  workspace.undo();
  CHECK(project.saved() == plain); // a redo is waiting, and the bytes do not say so
  CHECK(workspace.canRedo());

  workspace = openText(plain, journalCodecs());
  CHECK_FALSE(workspace.canUndo());
  CHECK_FALSE(workspace.canRedo());
  CHECK(project.saved() == plain);
  workspace.beginBatch("two");
  workspace.setAnnotation(project.path, project.source, kNoPort, "app.label", "s");
  workspace.commitBatch();
  workspace = Workspace();
  CHECK_FALSE(workspace.canUndo());
}

TEST_CASE("a render is the same before a batch and after its undo") {
  for (const std::uint32_t block : {1u, 7u, 64u}) {
    INFO("block ", block);
    Journaled project(true);
    auto& workspace = project.workspace;
    const auto before = project.render(block);
    REQUIRE(before.size() == 50);
    REQUIRE(std::any_of(before.begin(), before.end(), [](float s) { return s != 0; }));

    workspace.beginBatch("rework the bottom graph");
    const auto lane = project.mixer().lane(0);
    workspace.changeSetting(
        project.path, project.lanes,
        [lane](Graph& g, NodeId n) { lanesAt(g, n).setWeight(lane, 0.25f); },
        [lane](Graph& g, NodeId n) { lanesAt(g, n).setWeight(lane, 0.5f); });
    workspace.connect(project.path, project.source, project.sourceOut(), project.lanes,
                      project.mixer().lane(1));
    const auto extra = workspace.addPorts(project.path, project.lanes,
        [](Graph& g, NodeId n) { lanesAt(g, n).addLane(-1.0f); })[0];
    const auto second = workspace.addNode<StoredAudio>(
        project.path, std::vector<std::byte>(30, std::byte{200}));
    workspace.connect(project.path, second,
                      static_cast<StoredAudio&>(project.bottom().node(second)).output,
                      project.lanes, extra);
    workspace.deleteNodeWithConnections(project.path, project.source);
    workspace.removePort(project.path, project.lanes, lane);
    workspace.commitBatch();
    const auto after = project.render(block);
    CHECK(after != before);

    workspace.undo();
    CHECK(project.render(block) == before);
    workspace.redo();
    CHECK(project.render(block) == after);
    workspace.undo();
    CHECK(project.render(block) == before);
  }
}

TEST_CASE("removing a boundary node cuts the wires on the port it exposed, in one "
          "edit") {
  Journaled project;
  auto& workspace = project.workspace;
  const auto before = project.saved();
  const auto exposed =
      static_cast<BoundaryNode&>(project.bottom().node(project.deepOut)).port();
  // Its own graph's RESTRICT comes first, and nothing outside is cut for it.
  CHECK_THROWS_AS(workspace.removeNode(project.path, project.deepOut),
                  std::invalid_argument);
  CHECK(project.saved() == before);

  workspace.beginBatch("drop the face");
  workspace.disconnect(project.path, project.deepOut, exposed);
  // The bottom graph cannot see the wire on the face it backs; the workspace can.
  const auto cut = workspace.removeNode(project.path, project.deepOut);
  workspace.commitBatch();
  REQUIRE(cut.size() == 1);
  CHECK(cut[0].srcNode == project.deep);
  CHECK(cut[0].srcPort == exposed);
  CHECK(workspace.graphAt({project.outer}).connectionsOf(project.deep).empty());
  CHECK_NOTHROW(Engine(workspace.graph(), 48000, 16)); // no wire names a lost port
  CHECK(workspace.removeNode(project.path, project.spare).empty());

  workspace = openText(before, journalCodecs());
  workspace.beginBatch("drop the face");
  workspace.deleteNodeWithConnections(project.path, project.deepOut);
  workspace.commitBatch();
  const auto dropped = project.saved();
  CHECK(workspace.undo() == "drop the face");
  CHECK(project.saved() == before);
  CHECK(workspace.redo() == "drop the face");
  CHECK(project.saved() == dropped);
}

TEST_CASE("batch calls out of turn throw and change nothing") {
  Workspace workspace;
  CHECK_THROWS_AS(workspace.commitBatch(), std::logic_error);
  CHECK_THROWS_AS(workspace.rollbackBatch(), std::logic_error);
  workspace.beginBatch("open");
  workspace.addNode<ConstFloatNode>({}, 1.0f);
  CHECK_THROWS_AS(workspace.beginBatch("nested"), std::logic_error);
  CHECK_THROWS_AS(workspace.undo(), std::logic_error);
  CHECK_THROWS_AS(workspace.redo(), std::logic_error);
  CHECK_THROWS_AS(workspace.clearJournal(), std::logic_error);
  CHECK(workspace.batchOpen());
  workspace.commitBatch();
  CHECK(workspace.undo() == "open");

  // An add step that adds two nodes, or none, is not one node's add.
  CHECK_THROWS_AS(workspace.addNode({}, [](Graph& g) {
                    g.addNode<ConstFloatNode>(1.0f);
                    return g.addNode<ConstFloatNode>(2.0f);
                  }),
                  std::logic_error);
}

TEST_CASE("an undo that cannot finish leaves the project as it stood") {
  Workspace workspace;
  workspace.beginBatch("two nodes");
  const auto constant = workspace.addNode<ConstFloatNode>({}, 0.5f);
  const auto gain = workspace.addNode<GainNode>({}, 1);
  workspace.setAnnotation(gain, "app.label", "level");
  workspace.commitBatch();
  auto& graph = workspace.graph();
  // An edit made on the graph itself, which the journal knows nothing of: the
  // gain can no longer be taken out, and undo reaches it after the annotation.
  graph.connect(constant, graph.node(constant).outputs()[0].id, gain,
                static_cast<GainNode&>(graph.node(gain)).gain());
  const auto stood = savedText(workspace, primitiveCodecs());

  CHECK_THROWS_AS(workspace.undo(), std::invalid_argument);
  CHECK(savedText(workspace, primitiveCodecs()) == stood);
  CHECK(workspace.annotation(gain, "app.label") == "level");
  CHECK(workspace.canUndo());
}

TEST_CASE("undoing a removal across a recompile brings back the same object, heard "
          "again") {
  Journaled project(true);
  auto& workspace = project.workspace;
  auto& top = workspace.graph();
  auto& capture = static_cast<CaptureSinkNode&>(top.node(project.sink));
  const Node* const source = &project.bottom().node(project.source);
  const auto run = [&](Engine& engine) {
    const auto already = capture.samples().size();
    for (int block = 0; block < 5; ++block) engine.process(7);
    return std::vector<float>(
        capture.samples().begin() + static_cast<std::ptrdiff_t>(already),
        capture.samples().end());
  };
  const auto sounding = [](const std::vector<float>& samples) {
    return std::any_of(samples.begin(), samples.end(), [](float s) { return s != 0; });
  };
  auto engine = std::make_unique<Engine>(top, 48000, 7);
  const auto first = run(*engine);
  REQUIRE(sounding(first));

  // Edits fall between two blocks; the next Engine is built from the last.
  workspace.beginBatch("remove the source");
  workspace.deleteNodeWithConnections(project.path, project.source);
  workspace.commitBatch();
  engine = std::make_unique<Engine>(top, std::move(*engine));
  CHECK_FALSE(sounding(run(*engine)));

  // The Engine released the node; the journal kept it. It returns as the same
  // object and starts a new running life, so it plays from its start again.
  CHECK(workspace.undo() == "remove the source");
  CHECK(&project.bottom().node(project.source) == source);
  engine = std::make_unique<Engine>(top, std::move(*engine));
  CHECK(run(*engine) == first);
}
