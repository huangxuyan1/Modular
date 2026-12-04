#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"

namespace modular::nodes {

// A VST3 instrument hosted in process (Windows only; built with MODULAR_VST3): notes on
// one event<midi> input, stereo on one audio<2> output, the same face as SoundFontNode.
// docs/node-io.md#vst3instrumentnode is the full contract; what follows is the part a
// caller has to keep.
//
// load() runs on the authoring thread. It loads the bundle (or single file) at a path,
// takes the module's first class whose subcategories contain "Instrument", creates,
// initializes and connects its component and controller, and arranges a stereo main
// output. prepare() sets the plugin up for the Engine's rate and largest block and
// activates it, release() deactivates it, and the destructor (or the next load)
// terminates it and unloads the module, on the authoring thread again.
//
// process() hands the plugin the Engine's blocks unchanged: note-ons, note-offs and
// poly pressure become VST3 events at the same frames, and a CC, channel pressure or
// pitch bend the plugin maps to a param through IMidiMapping becomes a step of that
// param at its frame. The plugin writes straight into the output port's buffers. So
// the node is block-size invariant exactly when the plugin is (provisional decision
// D3). Program changes and every message the plugin maps to nothing are dropped.
//
// A node never loaded, or whose plugin refused the rate in prepare(), renders silence
// and says why in warnings(); it never stops the run. A plugin that crashes or hangs
// takes the process with it: in-process hosting cannot contain that (D5).
//
// Threads: VST3 wants every call but process() on one UI thread. Under an Engine
// built on the authoring thread that holds. Under today's GraphExecution, which builds
// and destroys its Engine on its worker, prepare() and release() run on the worker
// (decision D4, not made here).
class Vst3InstrumentNode : public Node {
public:
  // The most events one block hands the plugin; more are dropped and counted.
  static constexpr std::uint32_t kEventCapacity = 512;

  explicit Vst3InstrumentNode(Graph& graph);
  ~Vst3InstrumentNode() override;
  Vst3InstrumentNode(const Vst3InstrumentNode&) = delete;
  Vst3InstrumentNode& operator=(const Vst3InstrumentNode&) = delete;

  PortId midiIn() const { return midi_; }
  PortId out() const { return out_; }

  // Edit-only, on the authoring thread, and never while an Engine on the graph lives.
  // Throws std::invalid_argument with a message naming the file by its name alone,
  // "vst3: cannot load Name.vst3 (error 193)", and keeps the plugin it had.
  void load(const std::filesystem::path& path);
  bool ready() const { return plugin_ != nullptr; }
  // The loaded class's name as its factory gives it; empty while not ready.
  const std::string& className() const { return class_name_; }

  void prepare(const PrepareInfo& info) override;
  void release() noexcept override;
  void process(ProcessContext& ctx) override;
  // What the plugin reported once it was set up in the last prepare(); 0 before.
  std::uint32_t latencySamples() const override { return latency_.load(); }
  // "vst3: no plugin loaded", or the plugin's refusal in the last prepare().
  std::vector<std::string> warnings() const override;

  // Events the last run could not hand over: beyond kEventCapacity in a block, or
  // controller steps beyond 2 * kEventCapacity + 1 points of one param in a block.
  std::uint64_t droppedEvents() const { return dropped_.load(); }

private:
  struct Plugin; // the SDK's objects, kept out of this header
  enum class Refusal : std::uint8_t { kNone, kSampleSize, kSetup, kActivate };

  PortId midi_ = kNoPort, out_ = kNoPort;
  std::unique_ptr<Plugin> plugin_;
  std::string class_name_;
  // Written by prepare(), read by warnings() and latencySamples() on the authoring
  // thread, which under GraphExecution are different threads.
  std::atomic<Refusal> refusal_{Refusal::kNone};
  std::atomic<std::uint32_t> latency_{0};
  std::atomic<std::uint64_t> dropped_{0};
  bool active_ = false;
};

} // namespace modular::nodes
