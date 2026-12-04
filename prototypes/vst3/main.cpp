// PROTOTYPE, throwaway. Drives Vst3InstrumentNode through the questions in
// .scratch/plugin-hosting/prototype-notes.md and prints what happened. Exit code 0
// only when every check it makes holds.

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/GraphExecution.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MidiNodes.h"
#include "Vst3InstrumentNode.h"

using namespace modular;
using namespace modular::nodes;
using modular::prototype::Vst3InstrumentNode;
namespace fs = std::filesystem;

namespace {

const fs::path kFixtures = MODULAR_VST3_FIXTURES;
const fs::path kSine = kFixtures / "ModularTestSine.vst3";
constexpr double kRate = 48000;
constexpr std::uint32_t kFrames = 6000;
int failures = 0;

void check(bool ok, const std::string& what) {
  std::printf("  [%s] %s\n", ok ? "ok" : "FAIL", what.c_str());
  if (!ok) ++failures;
}

// The notes every render plays, frame offsets from the start trigger at frame 0.
std::vector<MidiBlockNode::Entry> notes() {
  return {{100, {0x90, 69, 100}}, {600, {0x90, 76, 64}}, {1100, {0x80, 69, 0}},
          {1100, {0x90, 81, 127}}, {2999, {0x80, 76, 0}}, {4000, {0x80, 81, 0}},
          {4500, {0x80, 81, 0}}};
}

// What the fixture should play for notes(), worked out here from its formula.
std::vector<float> expected() {
  struct Held { int pitch; double level; std::uint64_t start; };
  std::vector<Held> held;
  std::vector<float> out;
  const auto entries = notes();
  std::size_t next = 0;
  for (std::uint64_t i = 0; i < kFrames; ++i) {
    for (; next < entries.size() && entries[next].offsetFrames == i; ++next) {
      const auto& m = entries[next].msg;
      if (m.isNoteOn()) {
        held.push_back({m.data1, (m.data2 / 127.0f) * 0.25, i});
      } else {
        for (auto it = held.begin(); it != held.end(); ++it)
          if (it->pitch == m.data1) { held.erase(it); break; }
      }
    }
    double sum = 0;
    for (const auto& h : held) {
      const double f = 440.0 * std::pow(2.0, (h.pitch - 69) / 12.0);
      sum += h.level * std::sin(2.0 * 3.141592653589793 * f / kRate * static_cast<double>(i - h.start));
    }
    out.push_back(static_cast<float>(sum));
    out.push_back(static_cast<float>(sum));
  }
  return out;
}

struct Rig {
  Graph graph;
  NodeId trigger, block, synth, sink;
  Rig() {
    trigger = graph.addNode<TriggerAtNode>(0);
    block = graph.addNode<MidiBlockNode>(notes());
    synth = graph.addNode<Vst3InstrumentNode>();
    sink = graph.addNode<CaptureSinkNode>(2);
    auto& t = static_cast<TriggerAtNode&>(graph.node(trigger));
    auto& b = static_cast<MidiBlockNode&>(graph.node(block));
    auto& s = static_cast<Vst3InstrumentNode&>(graph.node(synth));
    auto& k = static_cast<CaptureSinkNode&>(graph.node(sink));
    graph.connect(trigger, t.trigger(), block, b.trigger());
    graph.connect(block, b.midi(), synth, s.midiIn());
    graph.connect(synth, s.out(), sink, k.in());
  }
  Vst3InstrumentNode& node() { return static_cast<Vst3InstrumentNode&>(graph.node(synth)); }
};

// Renders kFrames through a fresh Engine and returns the sink's samples since.
std::vector<float> render(Rig& rig, std::uint32_t maxBlock, const std::vector<std::uint32_t>& sizes) {
  auto& sink = static_cast<CaptureSinkNode&>(rig.graph.node(rig.sink));
  const std::size_t before = sink.samples().size();
  {
    Engine engine(rig.graph, kRate, maxBlock);
    std::uint32_t done = 0;
    for (std::size_t i = 0; done < kFrames; ++i) {
      const auto n = std::min(sizes[i % sizes.size()], kFrames - done);
      engine.process(n);
      done += n;
    }
  }
  return {sink.samples().begin() + static_cast<std::ptrdiff_t>(before), sink.samples().end()};
}

double seconds(std::chrono::steady_clock::duration d) {
  return std::chrono::duration<double>(d).count();
}

std::string loadError(const fs::path& path) {
  Graph graph;
  auto& node = static_cast<Vst3InstrumentNode&>(graph.node(graph.addNode<Vst3InstrumentNode>()));
  try {
    node.load(path);
    return "(loaded: " + node.className() + ")";
  } catch (const std::exception& e) {
    return e.what();
  }
}

} // namespace

int main() {

  // --- Q3: load, prepare, render through a real Engine, block sizes ---
  std::printf("\nQ3 load and render\n");
  Rig rig;
  const auto t0 = std::chrono::steady_clock::now();
  rig.node().load(kSine);
  const auto t1 = std::chrono::steady_clock::now();
  std::printf("  loaded '%s' in %.1f ms\n", rig.node().className().c_str(), seconds(t1 - t0) * 1e3);
  check(rig.node().className() == "Modular Test Sine", "class name read from the factory");

  const auto want = expected();
  struct Case { const char* name; std::uint32_t max; std::vector<std::uint32_t> sizes; };
  const std::vector<Case> cases = {
      {"block 1", 1, {1}},        {"block 7", 7, {7}},       {"block 64", 64, {64}},
      {"block 512", 512, {512}},  {"block 6000", 6000, {6000}},
      {"varied, max 512", 512, {1, 7, 64, 512, 100, 3, 333}}};
  std::vector<float> first;
  for (const auto& c : cases) {
    const auto got = render(rig, c.max, c.sizes);
    double maxDiff = 0;
    for (std::size_t i = 0; i < want.size() && i < got.size(); ++i)
      maxDiff = std::max(maxDiff, std::abs(static_cast<double>(got[i]) - want[i]));
    if (first.empty()) first = got;
    const bool same = got == first;
    std::printf("  %-16s frames %zu, max |got - expected| %.3g, bit-identical to block 1: %s\n",
                c.name, got.size() / 2, maxDiff, same ? "yes" : "no");
    check(got.size() == want.size() && maxDiff == 0, std::string(c.name) + " renders exactly the expected samples");
    check(same, std::string(c.name) + " equals block 1 bit for bit");
  }
  {
    float peakBefore = 0, peakAt = 0;
    for (std::uint32_t i = 0; i < 100; ++i) peakBefore = std::max(peakBefore, std::abs(first[2 * i]));
    for (std::uint32_t i = 101; i < 200; ++i) peakAt = std::max(peakAt, std::abs(first[2 * i]));
    check(peakBefore == 0 && peakAt > 0.1f, "silent before the note-on at frame 100, sounding after");
    check(first[2 * 100] == 0 && first[2 * 101] != 0, "the note starts exactly at its sample offset");
  }
  check(rig.node().droppedEvents() == 0 && rig.node().failedBlocks() == 0, "no dropped events, no failed blocks");
  std::printf("  latencySamples %u, tail probe %u (1 = processor->controller message delivered)\n",
              rig.node().latencySamples(), rig.node().tailSamples());

  // --- Q4: threads, Engine built on the calling thread vs under GraphExecution ---
  std::printf("\nQ4 threads\n");
  const auto mainThread = std::this_thread::get_id();
  auto describe = [&](const std::vector<Vst3InstrumentNode::Call>& calls, std::size_t from) {
    std::map<std::thread::id, std::string> names{{mainThread, "authoring"}};
    for (std::size_t i = from; i < calls.size(); ++i) {
      auto it = names.find(calls[i].thread);
      if (it == names.end()) it = names.emplace(calls[i].thread, "worker").first;
      std::printf("    %-9s %s\n", it->second.c_str(), calls[i].what.c_str());
    }
  };
  std::printf("  offline Engine on the authoring thread (load + the block-1 render):\n");
  describe(rig.node().calls(), 0);
  check(rig.node().tailSamples() == 1, "offline: the activation message reaches the controller");

  {
    Rig live;
    live.node().load(kSine);
    const auto mark = live.node().calls().size();
    GraphExecution execution;
    execution.start(live.graph, kRate, 256);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    execution.stop();
    while (execution.active()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    std::printf("  under GraphExecution (state %s, error '%s'):\n",
                execution.state() == GraphExecution::State::Idle ? "Idle" : "not Idle",
                execution.errorMessage().c_str());
    describe(live.node().calls(), mark);
    const auto& samples = static_cast<CaptureSinkNode&>(live.graph.node(live.sink)).samples();
    float peak = 0;
    for (float s : samples) peak = std::max(peak, std::abs(s));
    std::printf("  rendered %zu frames on the worker, peak %.3f; tail probe %u\n",
                samples.size() / 2, peak, live.node().tailSamples());
    check(execution.state() == GraphExecution::State::Idle && peak > 0.1f,
          "GraphExecution runs the plugin and stops cleanly");
    check(live.node().tailSamples() == 2,
          "worker prepare: the SDK's ConnectionProxy refuses the activation message (expected 2)");
  }

  // --- Q5: failures ---
  std::printf("\nQ5 failures\n");
  fs::create_directories(kFixtures / "Empty.vst3");
  { std::ofstream(kFixtures / "Text.vst3") << "not a plugin\n"; }
  const std::vector<std::pair<const char*, fs::path>> bad = {
      {"missing path", kFixtures / "Missing.vst3"},
      {"text file named .vst3", kFixtures / "Text.vst3"},
      {"empty bundle folder", kFixtures / "Empty.vst3"},
      {"DLL with no factory", kFixtures / "NotAPlugin.vst3"},
      {"module with no instrument", kFixtures / "ModularTestEffect.vst3"}};
  for (const auto& [what, path] : bad) {
    const auto message = loadError(path);
    std::printf("  %-26s -> %s\n", what, message.c_str());
    check(message.rfind("vst3: ", 0) == 0, std::string(what) + " gives a vst3: message, no crash");
  }
  {
    Rig empty; // never loaded: the Engine still runs, the node is silent and says why
    const auto out = render(empty, 512, {512});
    bool silent = true;
    for (float s : out) silent = silent && s == 0;
    const auto w = empty.node().warnings();
    std::printf("  unloaded node: warnings '%s'\n", w.empty() ? "" : w[0].c_str());
    check(silent && !w.empty(), "an unloaded node renders silence and warns");
  }

  std::printf("\n%s (%d failed)\n", failures ? "SOME CHECKS FAILED" : "ALL CHECKS HELD", failures);
  return failures ? 1 : 0;
}
