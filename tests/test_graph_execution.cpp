#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphExecution.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/ManualTriggerNode.h"
#include "modular/nodes/MidiNodes.h"
#include "modular/nodes/PluginNode.h"
#include "PluginHosting.h"
#ifdef MODULAR_VST3
#include "PluginFixtures.h"
#endif

// GraphExecution, a client's run on a worker (docs/graph-editor.md#run-and-edit): every
// node is prepared and released on the client's thread, and the worker only processes.
// With plugin hosting, the graph editor's own code hosts Test Synth through it, and
// saves and opens it through the editor's codecs. Native only: the web build has no
// threads.

using namespace modular;
using namespace modular::nodes;

namespace {

// Polls the run, as a client's timer does, until `done` or two seconds pass.
bool pollUntil(GraphExecution& execution, const std::function<bool()>& done) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!done()) {
    if (std::chrono::steady_clock::now() > deadline) return false;
    execution.poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

bool settles(GraphExecution& execution, GraphExecution::State expected) {
  return pollUntil(execution, [&] { return execution.state() == expected; });
}

// Waits, without polling, for a worker that fails to end and leave its run Stopping.
bool endsByItself(const GraphExecution& execution) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (execution.state() == GraphExecution::State::Running &&
         std::chrono::steady_clock::now() < deadline)
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return execution.state() == GraphExecution::State::Stopping;
}

// A node that writes down the threads it is prepared, processed and released on.
class ThreadLog : public Node {
public:
  explicit ThreadLog(Graph& graph, bool refuse = false) : Node(graph), refuse_(refuse) {
    addOutput(PortType::audio(1), "out");
  }
  void prepare(const PrepareInfo&) override {
    note(prepared_);
    if (refuse_) throw std::runtime_error("log: refused to prepare");
  }
  void process(ProcessContext&) override {
    std::lock_guard lock(mutex_);
    processedOn_.insert(std::this_thread::get_id());
    ++blocks_;
  }
  void release() noexcept override { note(released_); }

  std::vector<std::thread::id> prepared() const { return read(prepared_); }
  std::vector<std::thread::id> released() const { return read(released_); }
  std::set<std::thread::id> processedOn() const {
    std::lock_guard lock(mutex_);
    return processedOn_;
  }
  int blocks() const {
    std::lock_guard lock(mutex_);
    return blocks_;
  }

private:
  void note(std::vector<std::thread::id>& list) {
    std::lock_guard lock(mutex_);
    list.push_back(std::this_thread::get_id());
  }
  std::vector<std::thread::id> read(const std::vector<std::thread::id>& list) const {
    std::lock_guard lock(mutex_);
    return list;
  }

  bool refuse_;
  mutable std::mutex mutex_;
  std::vector<std::thread::id> prepared_, released_;
  std::set<std::thread::id> processedOn_;
  int blocks_ = 0;
};

// Fails while processing, as a device that went away does, from its first block.
class FailedBoundary : public ThreadLog {
public:
  explicit FailedBoundary(Graph& graph) : ThreadLog(graph) {}
  void process(ProcessContext& ctx) override {
    ThreadLog::process(ctx);
    failed_ = true;
  }
  std::string errorMessage() const override {
    return failed_ ? "boundary: unavailable" : "";
  }

private:
  std::atomic<bool> failed_{false};
};

ThreadLog& logAt(Graph& graph, NodeId id) {
  return static_cast<ThreadLog&>(graph.node(id));
}

const auto kHere = [] { return std::this_thread::get_id(); };

} // namespace

TEST_CASE("a run prepares and releases its nodes on the client's thread, which polls") {
  Graph graph;
  const NodeId id = graph.addNode<ThreadLog>();
  auto& log = logAt(graph, id);
  GraphExecution execution;
  execution.start(graph, 48000, 127);
  // Prepared before start() returns, here; then processed on the worker alone.
  CHECK(log.prepared() == std::vector{kHere()});
  CHECK(execution.state() == GraphExecution::State::Running);
  REQUIRE(pollUntil(execution, [&] { return log.blocks() >= 3; }));
  CHECK(log.processedOn().size() == 1);
  CHECK_FALSE(log.processedOn().contains(kHere()));

  execution.stop();
  CHECK(execution.state() == GraphExecution::State::Stopping);
  CHECK(execution.active());
  // The worker ends by itself, but nothing is released until the client polls.
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(log.released().empty());
  CHECK(execution.active());
  CHECK(execution.poll() == GraphExecution::State::Idle);
  CHECK(log.released() == std::vector{kHere()});
  CHECK(log.prepared().size() == 1);
}

TEST_CASE("a client can run and release a graph on a worker, edit it and run it again") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto gain = graph.addNode<GainNode>(1);
  auto& node = static_cast<GainNode&>(graph.node(gain));
  GraphExecution execution;
  for (int run = 0; run < 2; ++run) {
    execution.start(graph, 48000, 127);
    REQUIRE(execution.state() == GraphExecution::State::Running);
    workspace.setAnnotation(gain, kGraphEditorPositionKey, "101 173");
    execution.stop();
    REQUIRE(settles(execution, GraphExecution::State::Idle));
    node.setChannels(graph, gain, 2);
  }
  graph.connect(gain, node.out(), gain, node.in());
  // A compile that fails ends the attempt in start(), with nothing left to release.
  execution.start(graph, 48000, 127);
  CHECK(execution.state() == GraphExecution::State::Failed);
  CHECK(execution.errorMessage().find("cycle") != std::string::npos);
  graph.disconnect(gain, node.in());
  execution.start(graph, 48000, 127);
  CHECK(execution.errorMessage().empty());
  REQUIRE(execution.state() == GraphExecution::State::Running);
  CHECK_THROWS_AS(execution.start(graph), std::invalid_argument);
  execution.stop();
  REQUIRE(settles(execution, GraphExecution::State::Idle));
}

TEST_CASE("a prepare that throws leaves the run Failed, each prepared node released") {
  Graph graph;
  const NodeId first = graph.addNode<ThreadLog>();
  const NodeId refusing = graph.addNode<ThreadLog>(true);
  GraphExecution execution;
  execution.start(graph);
  CHECK(execution.state() == GraphExecution::State::Failed);
  CHECK(execution.errorMessage() == "log: refused to prepare");
  for (const NodeId id : {first, refusing}) {
    const auto& log = logAt(graph, id);
    CHECK(log.blocks() == 0);
    CHECK(log.released().size() == log.prepared().size());
    for (const auto thread : log.released()) CHECK(thread == kHere());
  }
  CHECK(execution.poll() == GraphExecution::State::Failed);
}

TEST_CASE("a worker's processing failure is released at the client's poll, Failed") {
  Graph graph;
  const NodeId id = graph.addNode<FailedBoundary>();
  const auto& log = logAt(graph, id);
  GraphExecution execution;
  execution.start(graph);
  // The worker ends on the failure and waits for the client, still active.
  REQUIRE(endsByItself(execution));
  CHECK(execution.active());
  CHECK(log.released().empty());
  CHECK(execution.poll() == GraphExecution::State::Failed);
  CHECK(execution.errorMessage() == "boundary: unavailable");
  CHECK(log.released() == std::vector{kHere()});
}

TEST_CASE("a run is polled and recompiled only on the thread that started it") {
  Graph graph;
  graph.addNode<ThreadLog>();
  GraphExecution execution;
  execution.start(graph);
  std::thread([&] {
    CHECK_THROWS_AS(execution.poll(), std::invalid_argument);
    CHECK_THROWS_AS(execution.recompile([] {}), std::invalid_argument);
  }).join();
  execution.stop();
  std::thread([&] { CHECK_THROWS_AS(execution.poll(), std::invalid_argument); }).join();
  CHECK(settles(execution, GraphExecution::State::Idle));
  // An idle client has nothing to release, so any thread may ask.
  std::thread([&] { CHECK(execution.poll() == GraphExecution::State::Idle); }).join();
}

TEST_CASE("a recompile runs its edit between blocks, preparing and releasing here") {
  Graph graph;
  const NodeId kept = graph.addNode<ThreadLog>();
  GraphExecution execution;
  execution.start(graph, 48000, 64);
  REQUIRE(pollUntil(execution, [&] { return logAt(graph, kept).blocks() >= 2; }));

  NodeId added = kNoNode;
  std::thread::id editedOn;
  bool processedDuringEdit = true;
  CHECK(execution.recompile([&] {
    editedOn = kHere();
    // The worker is held between blocks while the edit runs.
    const int before = logAt(graph, kept).blocks();
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    processedDuringEdit = logAt(graph, kept).blocks() != before;
    added = graph.addNode<ThreadLog>();
  }));
  CHECK(editedOn == kHere());
  CHECK_FALSE(processedDuringEdit);
  // The new node is prepared here; the running one is carried over, not prepared again.
  CHECK(logAt(graph, added).prepared() == std::vector{kHere()});
  CHECK(logAt(graph, kept).prepared().size() == 1);
  REQUIRE(pollUntil(execution, [&] { return logAt(graph, added).blocks() >= 2; }));
  CHECK_FALSE(logAt(graph, added).processedOn().contains(kHere()));

  // A node the edit removes is released here, as the compile drops it.
  const auto removed = graph.removeNode(added);
  const auto& gone = static_cast<const ThreadLog&>(*removed);
  CHECK(gone.released().empty());
  CHECK(execution.recompile([] {}));
  CHECK(gone.released() == std::vector{kHere()});
  CHECK(logAt(graph, kept).released().empty());

  execution.stop();
  REQUIRE(settles(execution, GraphExecution::State::Idle));
  CHECK(logAt(graph, kept).released() == std::vector{kHere()});
}

TEST_CASE("a recompile that fails leaves the worker on the Engine it had") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const NodeId log = graph.addNode<ThreadLog>();
  const auto gain = graph.addNode<GainNode>(1);
  auto& node = static_cast<GainNode&>(graph.node(gain));
  GraphExecution execution;
  execution.start(graph, 48000, 64);
  REQUIRE(execution.state() == GraphExecution::State::Running);
  CHECK_THROWS_WITH_AS(
      execution.recompile([&] { graph.connect(gain, node.out(), gain, node.in()); }),
      doctest::Contains("cycle"), std::invalid_argument);
  const int before = logAt(graph, log).blocks();
  REQUIRE(pollUntil(execution, [&] { return logAt(graph, log).blocks() > before + 2; }));
  CHECK(execution.state() == GraphExecution::State::Running);
  // The caller takes the edit back; an edit that throws changes nothing.
  graph.disconnect(gain, node.in());
  CHECK_THROWS_AS(execution.recompile([] { throw std::invalid_argument("edit: no"); }),
                  std::invalid_argument);
  CHECK(execution.recompile([] {}));
  CHECK(logAt(graph, log).prepared().size() == 1);
  execution.stop();
  REQUIRE(settles(execution, GraphExecution::State::Idle));
}

TEST_CASE("a recompile does nothing once the worker has ended, and needs a run") {
  Graph graph;
  graph.addNode<FailedBoundary>();
  GraphExecution execution;
  CHECK_THROWS_AS(execution.recompile([] {}), std::invalid_argument);
  execution.start(graph);
  REQUIRE(endsByItself(execution));
  bool edited = false;
  CHECK_FALSE(execution.recompile([&] { edited = true; }));
  CHECK_FALSE(edited);
  CHECK(execution.poll() == GraphExecution::State::Failed);
  CHECK_THROWS_AS(execution.recompile([] {}), std::invalid_argument);
}

TEST_CASE("a run destroyed while going releases its nodes on the destroying thread") {
  Graph graph;
  const NodeId id = graph.addNode<ThreadLog>();
  {
    GraphExecution execution;
    execution.start(graph, 48000, 64);
    REQUIRE(pollUntil(execution, [&] { return logAt(graph, id).blocks() >= 1; }));
  }
  CHECK(logAt(graph, id).released() == std::vector{kHere()});
}

#ifdef MODULAR_VST3

namespace {

using test::FixtureResolver;

constexpr PluginParamId kLevel = 1; // Test Synth's Level
constexpr PluginParamId kLong = 1;  // Test Delay's: its delay is 37 frames, or 101 on
const std::vector<std::uint32_t> kBlockSizes = {1, 7, 64, 97, 509, 512};

PluginNode& pluginAt(Graph& graph, NodeId id) {
  return static_cast<PluginNode&>(graph.node(id));
}

// A param moved in a plugin's window, as a person moves it: a begin, a value, an end.
void move(PluginNode& node, PluginParamId param, double value) {
  node.edit({PluginEdit::Kind::kBegin, param, 0});
  node.edit({PluginEdit::Kind::kValue, param, value});
  node.edit({PluginEdit::Kind::kEnd, param, 0});
}

// Handles this thread's window messages until the plugin asks to be set up again, as
// Test Delay does from a timer once Long moves; two seconds at most.
bool restartArrives(PluginNode& node) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!node.restartWanted() && std::chrono::steady_clock::now() < deadline) {
    pumpPluginMessages();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return node.restartWanted();
}

// A tune for Test Synth from the editor's own nodes: Start, then a MIDI block.
struct Tune {
  NodeId start = kNoNode, block = kNoNode, synth = kNoNode;
};

Tune placeTune(Graph& graph, const FixtureResolver& fixtures) {
  Tune tune;
  tune.start = graph.addNode<ManualTriggerNode>();
  tune.block = graph.addNode<MidiBlockNode>(std::vector<MidiBlockNode::Entry>{
      {101, {0x90, 69, 100}}, {1499, {0x80, 69, 0}}, {1613, {0x90, 64, 127}},
      {2711, {0x80, 64, 0}}});
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Synth");
  tune.synth = graph.addNode<PluginNode>(fixtures, setup);
  auto& start = static_cast<ManualTriggerNode&>(graph.node(tune.start));
  auto& block = static_cast<MidiBlockNode&>(graph.node(tune.block));
  auto& synth = static_cast<PluginNode&>(graph.node(tune.synth));
  graph.connect(tune.start, start.trigger(), tune.block, block.trigger());
  graph.connect(tune.block, block.midi(), tune.synth, synth.midiIn());
  return tune;
}

// What the synth plays from Start, `frames` of it, rendered here in blocks of `block`.
std::vector<float> render(Workspace& workspace, NodeId start, NodeId synth,
                          std::uint32_t block, std::uint64_t frames = 3001) {
  auto& graph = workspace.graph();
  const NodeId capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(synth, static_cast<PluginNode&>(graph.node(synth)).out(), capture,
                static_cast<CaptureSinkNode&>(graph.node(capture)).in());
  std::vector<float> heard;
  {
    Engine engine(graph, 48000, block);
    // Prepared, a trigger forgets a press: Start is pressed once the run is set up.
    static_cast<ManualTriggerNode&>(graph.node(start)).press();
    for (std::uint64_t done = 0; done < frames; done += block)
      engine.process(
          static_cast<std::uint32_t>(std::min<std::uint64_t>(block, frames - done)));
    heard = static_cast<CaptureSinkNode&>(graph.node(capture)).samples();
  }
  graph.disconnect(capture, static_cast<CaptureSinkNode&>(graph.node(capture)).in());
  graph.removeNode(capture);
  return heard;
}

std::string save(const Workspace& workspace, const PluginResolver& resolver) {
  std::ostringstream out;
  saveGraph(workspace, out, editor::editorCodecs(resolver));
  return out.str();
}

Workspace open(const std::string& saved, const PluginResolver& resolver) {
  std::istringstream in(saved);
  return openGraph(in, editor::editorCodecs(resolver));
}

bool silent(const std::vector<float>& samples) {
  return std::all_of(samples.begin(), samples.end(), [](float s) { return s == 0; });
}

// A capture that counts the frames it has heard, which a test may read while it runs.
class CountedCapture : public CaptureSinkNode {
public:
  explicit CountedCapture(Graph& graph) : CaptureSinkNode(graph, 2) {}
  void process(ProcessContext& ctx) override {
    CaptureSinkNode::process(ctx);
    frames += ctx.numFrames();
  }
  std::atomic<std::uint64_t> frames{0};
};

} // namespace

TEST_CASE("Test Synth plays on the worker, prepared and released on the client's") {
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto tune = placeTune(graph, fixtures);
  auto& synth = static_cast<PluginNode&>(graph.node(tune.synth));
  const NodeId capture = graph.addNode<CountedCapture>();
  auto& counted = static_cast<CountedCapture&>(graph.node(capture));
  graph.connect(tune.synth, synth.out(), capture, counted.in());
  GraphExecution execution;
  execution.start(graph, 48000, 97);
  REQUIRE(execution.state() == GraphExecution::State::Running);
  // Start lands at the next block, and the first note sounds from 101 frames on.
  const std::uint64_t pressed = counted.frames;
  static_cast<ManualTriggerNode&>(graph.node(tune.start)).press();
  CHECK(pollUntil(execution, [&] { return counted.frames >= pressed + 97 + 1499; }));
  execution.stop();
  REQUIRE(settles(execution, GraphExecution::State::Idle));
  CHECK(synth.warnings().empty()); // not refused as prepared on another thread
  const auto& heard = counted.samples();
  REQUIRE(heard.size() >= 2 * (pressed + 1499));
  const auto at = [&](std::uint64_t frame) {
    return heard.begin() + static_cast<std::ptrdiff_t>(2 * frame);
  };
  CHECK(silent({heard.begin(), at(pressed + 101)}));
  CHECK_FALSE(silent({at(pressed), heard.end()}));
}

TEST_CASE("the editor's codecs reopen Test Synth with its value and input, and it plays "
          "the same") {
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto tune = placeTune(graph, fixtures);
  auto& synth = static_cast<PluginNode&>(graph.node(tune.synth));
  synth.setParam(kLevel, 0.375);
  synth.addParamInput(kLevel);
  const auto saved = save(workspace, fixtures);
  auto reopened = open(saved, fixtures);
  CHECK(save(reopened, fixtures) == saved);
  auto& again = static_cast<PluginNode&>(reopened.graph().node(tune.synth));
  CHECK(again.loaded());
  CHECK(again.warnings().empty());
  CHECK(again.paramInputs() == std::vector<PluginParamId>{kLevel});
  CHECK(again.paramValue(kLevel) == 0.375);
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    const auto first = render(workspace, tune.start, tune.synth, block);
    CHECK_FALSE(silent(first));
    CHECK(render(reopened, tune.start, tune.synth, block) == first);
  }
}

TEST_CASE("with Test Synth missing, the editor's codecs save its bytes back unchanged") {
  FixtureResolver fixtures;
  Workspace workspace;
  const auto tune = placeTune(workspace.graph(), fixtures);
  static_cast<PluginNode&>(workspace.graph().node(tune.synth)).setParam(kLevel, 0.625);
  const auto saved = save(workspace, fixtures);

  for (const bool noFormat : {false, true}) {
    CAPTURE(noFormat);
    FixtureResolver elsewhere;
    elsewhere.remove(fixtures.reference("Test Synth").classId);
    const editor::NoPlugins nowhere;
    const PluginResolver& resolver =
        noFormat ? static_cast<const PluginResolver&>(nowhere) : elsewhere;
    auto missing = open(saved, resolver);
    auto& node = static_cast<PluginNode&>(missing.graph().node(tune.synth));
    CHECK_FALSE(node.loaded());
    REQUIRE(node.warnings().size() == 1);
    CHECK(node.warnings()[0] == "cannot find Test Synth (Modular Tests 1.0.0)");
    CHECK(save(missing, resolver) == saved);
    for (const auto block : kBlockSizes) {
      CAPTURE(block);
      CHECK(silent(render(missing, tune.start, tune.synth, block)));
    }
  }
}

namespace {
// A known signal on both channels, every value an exact float.
class Signal : public Node {
public:
  explicit Signal(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(2), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto view = ctx.audioOut(out);
    for (std::uint32_t c = 0; c < 2; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) {
        const auto frame = ctx.blockStartFrame() + i;
        const int step = static_cast<int>(frame * (37 + 16 * c) % 101) - 50;
        view.channels[c][i] = static_cast<float>(step) / 64;
      }
  }
  PortId out;
};
} // namespace

TEST_CASE("with Test Gain missing, the editor's codecs open it passing its input on") {
  FixtureResolver fixtures;
  Workspace workspace;
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Gain");
  const NodeId gain = workspace.graph().addNode<PluginNode>(fixtures, setup);
  const auto saved = save(workspace, fixtures);
  fixtures.remove(setup.reference.classId);
  auto missing = open(saved, fixtures);
  auto& graph = missing.graph();
  CHECK_FALSE(pluginAt(graph, gain).loaded());
  CHECK(save(missing, fixtures) == saved);
  const NodeId signal = graph.addNode<Signal>();
  const NodeId capture = graph.addNode<CaptureSinkNode>(2);
  graph.connect(signal, static_cast<Signal&>(graph.node(signal)).out, gain,
                pluginAt(graph, gain).audioIn());
  graph.connect(gain, pluginAt(graph, gain).out(), capture,
                static_cast<CaptureSinkNode&>(graph.node(capture)).in());
  const NodeId heard = graph.addNode<CaptureSinkNode>(2);
  graph.connect(signal, static_cast<Signal&>(graph.node(signal)).out, heard,
                static_cast<CaptureSinkNode&>(graph.node(heard)).in());
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    std::vector<float> through, plain;
    {
      Engine engine(graph, 48000, block);
      for (std::uint64_t done = 0; done < 1499; done += block)
        engine.process(
            static_cast<std::uint32_t>(std::min<std::uint64_t>(block, 1499 - done)));
      through = static_cast<CaptureSinkNode&>(graph.node(capture)).samples();
      plain = static_cast<CaptureSinkNode&>(graph.node(heard)).samples();
    }
    CHECK_FALSE(silent(plain));
    CHECK(through == plain);
  }
}

TEST_CASE("a constant wired to Test Synth's Level input drives it") {
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto tune = placeTune(graph, fixtures);
  const auto full = render(workspace, tune.start, tune.synth, 97);
  const PortId level = pluginAt(graph, tune.synth).addParamInput(kLevel);
  const NodeId constant = graph.addNode<ConstFloatNode>(0.25f);
  graph.connect(constant, static_cast<ConstFloatNode&>(graph.node(constant)).value(),
                tune.synth, level);
  // Level scales the output, and a quarter is exact in floats.
  std::vector<float> quarter;
  for (const float sample : full) quarter.push_back(sample * 0.25f);
  CHECK_FALSE(silent(full));
  for (const auto block : kBlockSizes) {
    CAPTURE(block);
    CHECK(render(workspace, tune.start, tune.synth, block) == quarter);
  }
}

TEST_CASE("a plugin that asks to be set up again is, in Run between blocks and in Edit") {
  const FixtureResolver fixtures;
  Graph graph;
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Delay");
  const NodeId id = graph.addNode<PluginNode>(fixtures, setup);
  auto& delay = pluginAt(graph, id);
  const NodeId log = graph.addNode<ThreadLog>();
  GraphExecution execution;
  execution.start(graph, 48000, 64);
  REQUIRE(execution.state() == GraphExecution::State::Running);
  // Long reaches the processor at its next block; the plugin then asks from a timer.
  move(delay, kLong, 1);
  const int heard = logAt(graph, log).blocks() + 2;
  REQUIRE(pollUntil(execution, [&] { return logAt(graph, log).blocks() >= heard; }));
  REQUIRE(restartArrives(delay));
  CHECK(delay.latencySamples() == 37);
  editor::answerRestarts(graph, execution);
  CHECK_FALSE(delay.restartWanted());
  CHECK(delay.latencySamples() == 101);
  const int after = logAt(graph, log).blocks() + 2;
  REQUIRE(pollUntil(execution, [&] { return logAt(graph, log).blocks() >= after; }));
  CHECK(execution.state() == GraphExecution::State::Running);
  CHECK(delay.warnings().empty());
  CHECK(logAt(graph, log).prepared().size() == 1); // carried over by the recompile

  // A run that is ending is left alone, and its request answered once it is released.
  execution.stop();
  move(delay, kLong, 0);
  REQUIRE(restartArrives(delay));
  editor::answerRestarts(graph, execution);
  if (execution.active()) CHECK(delay.restartWanted());
  REQUIRE(settles(execution, GraphExecution::State::Idle));
  editor::answerRestarts(graph, execution);
  CHECK_FALSE(delay.restartWanted());
}

TEST_CASE("a value a window set that no block heard is kept as one set by hand") {
  const FixtureResolver fixtures;
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto tune = placeTune(graph, fixtures);
  auto& synth = pluginAt(graph, tune.synth);
  GraphExecution execution;
  editor::UnheardValues unheard;

  // In Edit, at once.
  synth.edit({PluginEdit::Kind::kValue, kLevel, 0.5});
  unheard.edited(tune.synth, kLevel, execution.state());
  unheard.keep(graph, execution);
  CHECK(synth.setValues() == std::map<PluginParamId, double>{{kLevel, 0.5}});

  // In Run the next block hears it, and nothing is kept.
  execution.start(graph, 48000, 64);
  synth.edit({PluginEdit::Kind::kValue, kLevel, 0.75});
  unheard.edited(tune.synth, kLevel, execution.state());
  unheard.keep(graph, execution);
  // While the run is ending no block will hear it: kept once the run is released.
  execution.stop();
  synth.edit({PluginEdit::Kind::kValue, kLevel, 0.125});
  unheard.edited(tune.synth, kLevel, execution.state());
  unheard.keep(graph, execution);
  CHECK(synth.setValues() == std::map<PluginParamId, double>{{kLevel, 0.5}});
  REQUIRE(settles(execution, GraphExecution::State::Idle));
  unheard.keep(graph, execution);
  CHECK(synth.setValues() == std::map<PluginParamId, double>{{kLevel, 0.125}});

  // A node deleted since is skipped.
  unheard.edited(tune.synth, kLevel, execution.state());
  graph.disconnect(tune.synth, synth.midiIn());
  graph.removeNode(tune.synth);
  CHECK_NOTHROW(unheard.keep(graph, execution));
}

TEST_CASE("Add param input offers each param with no input, the last touched first") {
  const FixtureResolver fixtures;
  Graph graph;
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Gain");
  const NodeId id = graph.addNode<PluginNode>(fixtures, setup);
  auto& gain = static_cast<PluginNode&>(graph.node(id));
  const auto names = [&] {
    std::vector<std::string> listed;
    for (const auto& param : editor::paramChoices(gain)) listed.push_back(param.name);
    return listed;
  };
  CHECK(names() == std::vector<std::string>{"Gain", "Bypass"});
  const auto bypass = *gain.bypassParam();
  gain.edit({PluginEdit::Kind::kBegin, bypass, 0});
  gain.edit({PluginEdit::Kind::kEnd, bypass, 0});
  CHECK(names() == std::vector<std::string>{"Bypass", "Gain"});
  gain.addParamInput(bypass);
  CHECK(names() == std::vector<std::string>{"Gain"});
}

TEST_CASE("the inspector names a plugin, its ports and, when missing, what it does") {
  FixtureResolver fixtures;
  Graph graph;
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Synth");
  const NodeId synth = graph.addNode<PluginNode>(fixtures, setup);
  static_cast<PluginNode&>(graph.node(synth)).addParamInput(kLevel);
  CHECK(editor::describePlugin(static_cast<PluginNode&>(graph.node(synth))) ==
        "Test Synth by Modular Tests, version 1.0.0 (VST3 instrument).\r\n"
        "Inputs: midi, sustain, mod-wheel, volume, pan, expression, pitch-bend, "
        "pressure, Level.\r\nOutput: out.");
  fixtures.remove(setup.reference.classId);
  PluginSetup gone = setup;
  gone.kind = PluginKind::kInstrument;
  const NodeId missing = graph.addNode<PluginNode>(fixtures, gone);
  CHECK(editor::describePlugin(static_cast<PluginNode&>(graph.node(missing))) ==
        "Test Synth by Modular Tests, version 1.0.0 (VST3 instrument), missing: it plays "
        "silence, and Save keeps it as it was.\r\n"
        "cannot find Test Synth (Modular Tests 1.0.0)\r\n"
        "Inputs: midi, sustain, mod-wheel, volume, pan, expression, pitch-bend, pressure."
        "\r\nOutput: out.");
  setup.reference = fixtures.reference("Test Gain");
  fixtures.remove(setup.reference.classId);
  setup.kind = PluginKind::kEffect;
  const NodeId effect = graph.addNode<PluginNode>(fixtures, setup);
  CHECK(editor::describePlugin(static_cast<PluginNode&>(graph.node(effect))).find(
            "missing: it passes its input through") != std::string::npos);
}

#endif
