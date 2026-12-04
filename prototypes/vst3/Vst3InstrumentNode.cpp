// PROTOTYPE, throwaway. See Vst3InstrumentNode.h.

#include "Vst3InstrumentNode.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

#include "modular/nodes/Payloads.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/plugprovider.h"
#include "public.sdk/source/vst/hosting/processdata.h"

namespace modular::prototype {

namespace sv = Steinberg::Vst;
using Steinberg::IPtr;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;

namespace {

std::string utf8(const std::filesystem::path& path) {
  const auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

// One host context for the process: PlugProvider reads it from a global
// (PluginContextFactory), so every plugin shares it.
sv::HostApplication& hostApplication() {
  static auto* host = new sv::HostApplication; // never released: plugins may keep it
  return *host;
}

constexpr Steinberg::int32 kEventCapacity = 512;

} // namespace

struct Vst3InstrumentNode::Plugin {
  VST3::Hosting::Module::Ptr module;
  IPtr<sv::PlugProvider> provider;
  IPtr<sv::IComponent> component;
  IPtr<sv::IAudioProcessor> processor;
  IPtr<sv::IEditController> controller;
  sv::HostProcessData data;
  sv::EventList events{kEventCapacity};
  sv::ParameterChanges params;
  sv::ProcessContext context{};

  ~Plugin() {
    data.unprepare();
    processor = nullptr;
    component = nullptr;
    controller = nullptr;
    provider = nullptr; // terminates and disconnects
    module = nullptr;   // ExitDll, FreeLibrary
  }
};

Vst3InstrumentNode::Vst3InstrumentNode(Graph& graph) : Node(graph) {
  midi_ = addInput(PortType::event(nodes::subtype::Midi), "midi");
  out_ = addOutput(PortType::audio(2), "out");
}

Vst3InstrumentNode::~Vst3InstrumentNode() {
  if (plugin_) log("destroy (terminate, ExitDll)");
  plugin_.reset();
}

bool Vst3InstrumentNode::ready() const { return plugin_ != nullptr; }

void Vst3InstrumentNode::log(const char* what) {
  std::lock_guard lock(calls_mutex_);
  calls_.push_back({what, std::this_thread::get_id()});
}

std::vector<Vst3InstrumentNode::Call> Vst3InstrumentNode::calls() const {
  std::lock_guard lock(calls_mutex_);
  return calls_;
}

void Vst3InstrumentNode::load(const std::filesystem::path& path) {
  const std::string shown = utf8(path.filename());
  auto plugin = std::make_unique<Plugin>();

  std::string error;
  log("Module::create (LoadLibrary, InitDll, GetPluginFactory)");
  plugin->module = VST3::Hosting::Module::create(utf8(path), error);
  if (!plugin->module)
    throw std::runtime_error("vst3: cannot load " + shown + ": " +
                             (error.empty() ? "unknown error" : error));

  std::optional<VST3::Hosting::ClassInfo> instrument;
  for (const auto& info : plugin->module->getFactory().classInfos()) {
    if (info.category() != kVstAudioEffectClass) continue;
    const auto& subs = info.subCategories();
    if (std::find(subs.begin(), subs.end(), "Instrument") != subs.end()) {
      instrument = info;
      break;
    }
  }
  if (!instrument) throw std::runtime_error("vst3: " + shown + " holds no instrument class");

  sv::PluginContextFactory::instance().setPluginContext(&hostApplication());
  std::ostringstream providerErrors; // PlugProvider reports through a global stream
  sv::PlugProvider::setErrorStream(&providerErrors);
  plugin->provider = Steinberg::owned(new sv::PlugProvider(plugin->module->getFactory(),
                                                           *instrument, true));
  log("PlugProvider::initialize (createInstance, initialize, connect)");
  const bool initialized = plugin->provider->initialize();
  sv::PlugProvider::setErrorStream(nullptr);
  if (!initialized)
    throw std::runtime_error("vst3: " + instrument->name() + " would not start: " +
                             providerErrors.str());
  plugin->component = plugin->provider->getComponentPtr();
  plugin->controller = plugin->provider->getControllerPtr();
  plugin->processor = Steinberg::U::cast<sv::IAudioProcessor>(plugin->component);
  if (!plugin->processor)
    throw std::runtime_error("vst3: " + instrument->name() + " has no audio processor");

  auto& component = *plugin->component;
  if (component.getBusCount(sv::kEvent, sv::kInput) < 1)
    throw std::runtime_error("vst3: " + instrument->name() + " takes no events");
  if (component.getBusCount(sv::kAudio, sv::kOutput) < 1)
    throw std::runtime_error("vst3: " + instrument->name() + " has no audio output");

  // Stereo main output; any audio inputs stay as the plugin has them.
  const auto inputBuses = component.getBusCount(sv::kAudio, sv::kInput);
  const auto outputBuses = component.getBusCount(sv::kAudio, sv::kOutput);
  std::vector<sv::SpeakerArrangement> ins(inputBuses), outs(outputBuses);
  for (Steinberg::int32 i = 0; i < inputBuses; ++i)
    plugin->processor->getBusArrangement(sv::kInput, i, ins[i]);
  for (Steinberg::int32 i = 0; i < outputBuses; ++i)
    plugin->processor->getBusArrangement(sv::kOutput, i, outs[i]);
  outs[0] = sv::SpeakerArr::kStereo;
  log("setBusArrangements");
  plugin->processor->setBusArrangements(ins.data(), inputBuses, outs.data(), outputBuses);
  sv::SpeakerArrangement main = 0;
  plugin->processor->getBusArrangement(sv::kOutput, 0, main);
  if (main != sv::SpeakerArr::kStereo)
    throw std::runtime_error("vst3: " + instrument->name() + " will not give stereo out");
  log("activateBus");
  component.activateBus(sv::kEvent, sv::kInput, 0, true);
  component.activateBus(sv::kAudio, sv::kOutput, 0, true);

  class_name_ = instrument->name();
  plugin_ = std::move(plugin);
  trouble_.clear();
}

void Vst3InstrumentNode::prepare(const PrepareInfo& info) {
  active_ = false;
  logged_process_ = false;
  dropped_ = failed_blocks_ = 0;
  if (!plugin_) return; // silence; warnings() says why
  auto& p = *plugin_;
  log("canProcessSampleSize");
  if (p.processor->canProcessSampleSize(sv::kSample32) != kResultTrue) {
    trouble_ = "vst3: " + class_name_ + " cannot process 32-bit samples";
    return;
  }
  sv::ProcessSetup setup{sv::kRealtime, sv::kSample32,
                         static_cast<Steinberg::int32>(info.maxBlockFrames), info.sampleRate};
  log("setupProcessing");
  if (p.processor->setupProcessing(setup) != kResultOk) {
    trouble_ = "vst3: " + class_name_ + " refused to set up processing";
    return;
  }
  p.data.prepare(*p.component, 0, sv::kSample32); // the node supplies the buffers
  p.data.inputEvents = &p.events;
  p.data.inputParameterChanges = &p.params;
  p.data.processContext = &p.context;
  p.data.processMode = sv::kRealtime;
  p.context = {};
  p.context.sampleRate = info.sampleRate;
  log("setActive(true)");
  if (p.component->setActive(true) != kResultOk) {
    trouble_ = "vst3: " + class_name_ + " refused to activate";
    return;
  }
  log("setProcessing(true)");
  p.processor->setProcessing(true); // kNotImplemented is allowed
  log("getLatencySamples");
  latency_ = p.processor->getLatencySamples();
  log("getTailSamples");
  tail_ = p.processor->getTailSamples();
  trouble_.clear();
  active_ = true;
}

void Vst3InstrumentNode::release() noexcept {
  if (!plugin_ || !active_) return;
  log("setProcessing(false)");
  plugin_->processor->setProcessing(false);
  log("setActive(false)");
  plugin_->component->setActive(false);
  active_ = false;
}

void Vst3InstrumentNode::process(ProcessContext& ctx) {
  const AudioView out = ctx.audioOut(out_);
  const auto frames = ctx.numFrames();
  if (!active_) {
    for (std::uint32_t c = 0; c < out.numChannels; ++c)
      std::fill_n(out.channels[c], frames, 0.0f);
    return;
  }
  auto& p = *plugin_;
  p.events.clear();
  for (const Event& event : ctx.eventsIn(midi_)) {
    const auto msg = event.as<nodes::MidiMsg>();
    sv::Event e{};
    e.busIndex = 0;
    e.sampleOffset = static_cast<Steinberg::int32>(event.offset);
    const auto channel = static_cast<Steinberg::int16>(msg.status & 0x0f);
    if (msg.isNoteOn()) {
      e.type = sv::Event::kNoteOnEvent;
      e.noteOn = {channel, msg.data1, 0.0f, msg.data2 / 127.0f, 0, -1};
    } else if (msg.isNoteOff()) {
      e.type = sv::Event::kNoteOffEvent;
      e.noteOff = {channel, msg.data1, msg.data2 / 127.0f, -1, 0.0f};
    } else {
      continue; // CC, pressure, bend, program: IMidiMapping is not in the prototype
    }
    if (p.events.addEvent(e) != kResultOk) ++dropped_;
  }
  p.data.numSamples = static_cast<Steinberg::int32>(frames);
  p.data.outputs[0].channelBuffers32[0] = out.channels[0];
  p.data.outputs[0].channelBuffers32[1] = out.channels[1];
  p.context.projectTimeSamples = static_cast<Steinberg::int64>(ctx.blockStartFrame());
  p.context.continousTimeSamples = static_cast<Steinberg::int64>(ctx.blockStartFrame());
  p.context.state = sv::ProcessContext::kPlaying | sv::ProcessContext::kContTimeValid;
  if (!logged_process_) {
    log("process (first block)");
    logged_process_ = true;
  }
  if (p.processor->process(p.data) != kResultOk) {
    ++failed_blocks_;
    for (std::uint32_t c = 0; c < out.numChannels; ++c)
      std::fill_n(out.channels[c], frames, 0.0f);
  }
}

std::vector<std::string> Vst3InstrumentNode::warnings() const {
  if (!plugin_) return {"vst3: no plugin loaded"};
  if (!trouble_.empty()) return {trouble_};
  return {};
}

} // namespace modular::prototype
