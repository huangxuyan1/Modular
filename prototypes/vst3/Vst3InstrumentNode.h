#pragma once

// PROTOTYPE, throwaway: the first slice of research section 2, a VST3 instrument as a
// Modular node. One event<midi> input, one audio<2> output, loaded from a path, no
// editor, no params, no state, no persistence. Not for main; see
// .scratch/plugin-hosting/prototype-notes.md.

#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"

namespace modular::prototype {

class Vst3InstrumentNode : public Node {
public:
  explicit Vst3InstrumentNode(Graph& graph);
  ~Vst3InstrumentNode() override;

  PortId midiIn() const { return midi_; }
  PortId out() const { return out_; }

  // Edit-only, on the authoring thread. Loads the bundle (or single DLL) at `path`,
  // takes its first class whose subcategories contain "Instrument", creates,
  // initializes and connects component and controller, arranges a stereo main output
  // and activates the main event input and audio output. Throws std::runtime_error
  // with a "vst3: ..." message on any failure and keeps the previous plugin.
  void load(const std::filesystem::path& path);
  bool ready() const;
  const std::string& className() const { return class_name_; }

  void prepare(const PrepareInfo& info) override;
  void release() noexcept override;
  void process(ProcessContext& ctx) override;
  std::uint32_t latencySamples() const override { return latency_; }
  std::vector<std::string> warnings() const override;

  // Prototype probe: each host-to-plugin call made, with the thread it ran on. Only
  // the first process() call is recorded.
  struct Call {
    std::string what;
    std::thread::id thread;
  };
  std::vector<Call> calls() const;
  // The plugin's getTailSamples() at the last prepare. The fixture uses it as a probe.
  std::uint32_t tailSamples() const { return tail_; }
  std::uint64_t droppedEvents() const { return dropped_; }
  std::uint64_t failedBlocks() const { return failed_blocks_; }

private:
  struct Plugin; // SDK objects, kept out of this header
  void log(const char* what);

  PortId midi_ = kNoPort, out_ = kNoPort;
  std::unique_ptr<Plugin> plugin_;
  std::string class_name_;
  std::string trouble_; // set by prepare() when the plugin refuses setup
  std::uint32_t latency_ = 0, tail_ = 0;
  bool active_ = false, logged_process_ = false;
  std::uint64_t dropped_ = 0, failed_blocks_ = 0;
  mutable std::mutex calls_mutex_;
  std::vector<Call> calls_;
};

} // namespace modular::prototype
