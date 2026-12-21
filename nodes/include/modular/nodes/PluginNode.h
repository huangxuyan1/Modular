#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "PluginFormat.h"

namespace modular::nodes {

// What a person can read of a plugin's sound (CONTEXT.md, "Sound sheet"): its preset's
// name when the plugin reports one, and each listed param moved from its default, with
// its value and the plugin's own text for it. Saved beside the state, which only the
// plugin can read, so someone without the plugin can rebuild the sound by hand.
struct SoundSheet {
  struct Param {
    PluginParamId id = 0;
    std::string name;
    double value = 0; // 0 to 1
    std::string text; // the plugin's own words for the value, "1.2 kHz"
    bool operator==(const Param&) const = default;
  };
  std::string preset;       // empty when the plugin reports none
  std::vector<Param> moved; // in the plugin's order
  bool operator==(const SoundSheet&) const = default;
};

// What a plugin node is made from: what a project keeps about it.
struct PluginSetup {
  PluginReference reference;
  // The ports' kind. Absent, the loaded class's own; a missing plugin needs it given.
  std::optional<PluginKind> kind;
  std::uint32_t channels = 2; // the width of its audio ports: 1 or 2
  // The plugin's state in its format's layout; empty for the plugin's own defaults.
  std::vector<std::uint8_t> state;
  // The params with a value input, in the order of their ports.
  std::vector<PluginParamId> paramInputs;
  // The sound sheet a missing node keeps, as it was saved; a loaded one works out its
  // own.
  SoundSheet sheet;
};

// A plugin of any format, hosted in process (docs/node-io.md#pluginnode). It names its
// plugin by a reference and is built by asking a resolver where that class is
// installed; the format behind the seam (PluginFormat.h) loads it.
//
// Ports. An instrument has `midi` (event<midi>), then the seven instrument controls,
// then its param inputs, and an audio output `out`; an effect has an audio input `in`,
// then its param inputs, and `out`. The audio ports have the setup's width. The node
// asks the plugin for that width; a plugin that refuses takes what it will, and a mono
// one hears the average of the channels and is heard on every one. A side-chain bus
// hears silence and has no port; other outputs and any MIDI a plugin sends go unused.
//
// Notes. Note-ons, note-offs and a key's pressure reach the plugin at their frames.
// Controllers, channel pressure, pitch bend and program changes in the MIDI are
// ignored: a controller reaches an instrument through its control inputs alone.
//
// Control inputs: `sustain`, `mod-wheel`, `volume`, `pan`, `expression`, `pitch-bend`
// and `pressure`, in a soundfont instrument's units (SoundFontNode::Control): a flag on
// from one half, 0 to 127, and -8192 to 8191 for the bend. Each reaches the plugin
// through its own MIDI mapping, as a step of the param it maps that controller to on
// any channel; one it maps to nothing does nothing.
//
// Param inputs carry a param's value, 0 to 1, clamped. A step at frame k reaches the
// plugin as its format takes a step: for VST3 the old value at k - 1 and the new at k.
// An input with nothing wired to it changes nothing, so the param keeps its value. A
// param with no input keeps the value it was last set to, which reaches the plugin at
// the start of its next block.
//
// Every run starts the same: its first block sends each wired input's value at frame 0,
// and the plugin is set up afresh (VST3 activates it), so a second Engine on the graph
// renders what the first did. The node is block-size invariant exactly when its plugin
// is.
//
// A missing node. A class the resolver cannot find, or that will not load, leaves the
// node missing: it keeps its reference, its state and its ports, says why in
// warnings() ("cannot find Synth (Vendor 1.2)"), and is otherwise inert: an instrument
// plays silence, an effect passes its input through. A plugin that refuses the rate or
// fails while processing does the same for the rest of its run, with its own warning,
// and the run goes on. No message names a folder.
//
// Threads. Every call that reaches the plugin but process() is made on the thread that
// made the node: an Engine is built and released there. A node prepared on another
// thread refuses, silent, with a warning. That thread pumps its window messages
// (pumpPluginMessages()) between its other work. A plugin crashing takes the process
// with it: hosting in process cannot contain that.
class PluginNode : public Node {
public:
  // Asks `resolver` where the class is and loads it with the setup's state. Throws
  // std::invalid_argument for a width other than 1 or 2, a param named twice, or a
  // plugin not found with no kind given; any other trouble with the plugin itself
  // leaves the node missing instead.
  PluginNode(Graph& graph, const PluginResolver& resolver, PluginSetup setup);
  ~PluginNode() override;
  PluginNode(const PluginNode&) = delete;
  PluginNode& operator=(const PluginNode&) = delete;

  // The reference a project saves: the installed class's own once loaded (a newer
  // version, or a class replacing the saved one), the given one while missing.
  const PluginReference& reference() const { return reference_; }
  PluginKind kind() const { return kind_; }
  std::uint32_t channels() const { return channels_; }
  bool loaded() const { return instance_ != nullptr; }

  PortId midiIn() const { return midi_; } // kNoPort on an effect
  PortId audioIn() const { return in_; }  // kNoPort on an instrument
  PortId out() const { return out_; }
  // kNoPort on an effect.
  PortId controlIn(InstrumentControl control) const {
    return controls_[static_cast<std::size_t>(control)];
  }

  // The automatable params in the plugin's order; none while missing.
  std::vector<PluginParam> params() const;
  // A param's value, 0 to 1: the plugin's own once loaded, the value last set while
  // missing; nothing for a param it does not know.
  std::optional<double> paramValue(PluginParamId id) const;
  // The plugin's own text for a value of a param, "1.2 kHz"; empty while missing.
  std::string paramText(PluginParamId id, double value) const;
  // Edit-only. Sets a param, clamped to 0 to 1: the plugin's controls at once, its
  // processor at the start of its next block. Throws for a param the plugin lacks.
  void setParam(PluginParamId id, double value);
  // The values set by setParam(), the last of each.
  const std::map<PluginParamId, double>& setValues() const { return setValues_; }
  // The param the plugin's own window touched last.
  std::optional<PluginParamId> lastTouched() const;
  // The plugin's bypass param, its own on/off, if it has one.
  std::optional<PluginParamId> bypassParam() const;

  // Edit-only. Gives a param a value input, named by the param, after the others.
  // Throws for a param the plugin lacks or one that has an input. graph.removePort()
  // removes one, and a removal undone puts it back.
  PortId addParamInput(PluginParamId id);
  PortId paramInput(PluginParamId id) const; // kNoPort when it has none
  std::optional<PluginParamId> paramOf(PortId port) const;
  // The params with an input, in the order of their ports.
  std::vector<PluginParamId> paramInputs() const;

  // The plugin's state as it is now, in its format's layout (for VST3 a .vstpreset);
  // while missing, the state it was given, byte for byte.
  std::vector<std::uint8_t> state() const;
  // Edit-only. Throws for bytes that are not this plugin's state, and while missing.
  void setState(std::span<const std::uint8_t> state);
  // The sound sheet: worked out from the plugin as it is now once loaded; while
  // missing, the one it was given, as it was given.
  SoundSheet sheet() const;

  // What the plugin last said it lags by, which it may change at a restart.
  std::uint32_t latencySamples() const override { return latency_.load(); }

  // Whether the plugin asked to be set up again (a new latency, params or buses).
  // Read between blocks, on the node's thread.
  bool restartWanted() const { return restart_.load(); }
  // Edit-only, between blocks: sets the plugin up again, running or not, reads its
  // latency and params afresh, and clears the request. A client recompiles after.
  void restart();

  // Each edit the plugin's own window makes, as it makes it, on the node's thread, and
  // each edit() a window the app draws for it makes.
  void onEdit(std::function<void(const PluginEdit&)> handler);
  // Opens the plugin's own window into a native parent window; null while missing,
  // or when the plugin has none. Throws std::runtime_error, saying why without the
  // plugin's name, when it has one that would not open. Close it before the node goes.
  std::unique_ptr<PluginOwnWindow> openOwnWindow(void* parent);
  // An edit made in a window an app draws for the plugin, such as the generic one
  // (PluginWindow.h), taken as an edit in the plugin's own window is: a value moves
  // the param, clamped, in the plugin's controls at once and its processor at its next
  // block, leaving setValues() as it is; a begin or a value makes the param the last
  // touched; and each edit reaches onEdit()'s handler. Throws while missing, and for a
  // begin or a value of a param the plugin lacks or a value that is no number; an end
  // is never refused, so a gesture whose param a restart took away still ends.
  void edit(PluginEdit edit);
  // The params whose edit the plugin itself began and nobody has ended, in the order
  // they began: a gesture under way in its own window, which a window that closes
  // ends for a plugin that leaves it open.
  std::vector<PluginParamId> editsUnderWay() const;
  // The thread that made the node, and so its plugin.
  std::thread::id thread() const { return thread_; }

  // Events the last run could not hand over, beyond kPluginEventCapacity in a block.
  std::uint64_t droppedEvents() const;

  void prepare(const PrepareInfo& info) override;
  void release() noexcept override;
  void portsChanged(const PrepareInfo& info) override;
  void process(ProcessContext& ctx) override;
  // Why the node is missing or silent, an older version, a refusal or a failure.
  std::vector<std::string> warnings() const override;

protected:
  void portRemoved(PortId port) override;
  void portRestored(PortId port) override;

private:
  class Host;     // the PluginHost the instance tells its news to
  struct Pending; // values set or edited that the processor has not heard yet

  void load(const PluginResolver& resolver, const PluginSetup& setup);
  void readParams();
  void edited(const PluginEdit& edit, bool byPlugin);
  static double checkedValue(double value);
  void start(const PrepareInfo& info);
  void sizeBuffers(std::uint32_t frames);
  void forgetValues();
  void steps(const ProcessContext& ctx);
  void inert(ProcessContext& ctx) const;
  void listParamInputs();
  PortId declareParamInput(PluginParamId id, std::string name);
  const PluginParam* findParam(PluginParamId id) const;
  const PluginParam& requireParam(PluginParamId id) const;
  void requireLoaded() const;
  void setRefusal(std::string reason);

  PluginReference reference_;
  PluginKind kind_ = PluginKind::kInstrument;
  std::uint32_t channels_ = 2;
  std::thread::id thread_; // the one that made the node, and so its plugin

  PortId midi_ = kNoPort, in_ = kNoPort, out_ = kNoPort;
  std::array<PortId, kInstrumentControlCount> controls_{};
  // Every param input the node has made, kept after a removal so it can come back.
  std::map<PortId, PluginParamId> paramPorts_;
  std::vector<PortId> paramIns_; // the live ones, in port order

  std::vector<std::uint8_t> keptState_; // a missing node's, as it was given
  SoundSheet keptSheet_;                // likewise
  std::string trouble_;                  // why it is missing, or an older version
  std::map<PluginParamId, double> setValues_;
  std::function<void(const PluginEdit&)> editHandler_;
  std::atomic<std::int64_t> touched_{-1}; // the last param touched, -1 for none
  // A careless plugin may edit from another thread than its own.
  mutable std::mutex underWayMutex_;
  std::vector<PluginParamId> underWay_; // see editsUnderWay()

  std::unique_ptr<Host> host_;
  std::unique_ptr<Pending> pending_;
  std::vector<PluginParam> params_; // every param, automatable or not
  PluginWidths widths_;
  std::unique_ptr<PluginInstance> instance_; // after host_, so it goes first
  std::atomic<std::uint32_t> latency_{0};
  std::atomic<bool> restart_{false};

  // A run, set up by prepare().
  PrepareInfo info_;
  bool active_ = false;
  std::atomic<bool> failed_{false};
  mutable std::mutex refusalMutex_;
  std::string refusal_; // why the plugin would not run
  // The last value each wired control and param input sent, NaN for none: a control's
  // normalized, then each param input's in port order.
  std::vector<double> sent_;
  std::vector<PortId> valuePorts_; // the wired ones, this block
  std::vector<float> inBuffer_, outBuffer_;
  std::vector<float*> inChannels_, outChannels_;
};

} // namespace modular::nodes
