#include "modular/nodes/Vst3InstrumentNode.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "modular/nodes/Payloads.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"

namespace modular::nodes {

namespace sv = Steinberg::Vst;
using Steinberg::FUnknown;
using Steinberg::IPtr;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;

namespace {

// The context every plugin of a node is given. One per node rather than the SDK's
// process-wide one (PluginContextFactory), so nothing here is shared between nodes.
class Host : public sv::HostApplication {
public:
  Steinberg::tresult PLUGIN_API getName(sv::String128 name) override {
    constexpr std::u16string_view kName = u"Modular";
    std::copy(kName.begin(), kName.end(), name);
    name[kName.size()] = 0;
    return kResultTrue;
  }
};

std::string utf8(const std::filesystem::path& path) {
  const auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

// Load errors name the file by its name alone, never by its folder: the SDK's own
// error text embeds absolute paths, user folders included, and the system's message in
// the ANSI code page (.scratch/plugin-hosting/prototype-notes.md, Q5).
[[noreturn]] void fail(const std::string& what) {
  throw std::invalid_argument("vst3: " + what);
}

// The plugin's library, loaded and entered: the part of a VST3 module a host owns.
// Modular loads it itself rather than through the SDK's Module, so each failure
// has its own wording and the loader's error number.
class Library {
public:
  Library(const std::filesystem::path& path, const std::string& shown) {
    try {
      open(path, shown);
    } catch (...) {
      close();
      throw;
    }
  }

  ~Library() { close(); }

  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

  Steinberg::IPluginFactory& factory() const { return *factory_; }

private:
  void open(const std::filesystem::path& path, const std::string& shown) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) fail("cannot find " + shown);
    // A bundle is a folder holding its library at Contents/<architecture>/<name>.
    auto file = std::filesystem::absolute(path, ec);
    if (std::filesystem::is_directory(file, ec)) {
      file = file / "Contents" / "x86_64-win" / path.filename();
      if (!std::filesystem::is_regular_file(file, ec))
        fail(shown + " holds no x86_64-win library");
    }
    // Searching the library's own folder first lets a plugin find its own DLLs.
    handle_ = LoadLibraryExW(file.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!handle_)
      fail("cannot load " + shown + " (error " + std::to_string(GetLastError()) + ")");
    using GetFactory = Steinberg::IPluginFactory*(PLUGIN_API*)();
    const auto getFactory = reinterpret_cast<GetFactory>(
        reinterpret_cast<void*>(GetProcAddress(handle_, "GetPluginFactory")));
    if (!getFactory) fail(shown + " is not a plugin: it has no plugin factory");
    // InitDll is optional; when present it must succeed, and ExitDll is its pair.
    using Entry = bool(PLUGIN_API*)();
    const auto init = reinterpret_cast<Entry>(
        reinterpret_cast<void*>(GetProcAddress(handle_, "InitDll")));
    exit_ = reinterpret_cast<Entry>(
        reinterpret_cast<void*>(GetProcAddress(handle_, "ExitDll")));
    if (init && !init()) fail(shown + " would not start (InitDll failed)");
    entered_ = true;
    factory_ = Steinberg::owned(getFactory());
    if (!factory_) fail(shown + " gave no plugin factory");
  }

  void close() noexcept {
    factory_ = nullptr;
    if (entered_ && exit_) exit_();
    if (handle_) FreeLibrary(handle_);
    entered_ = false;
    handle_ = nullptr;
  }

  HMODULE handle_ = nullptr;
  bool (PLUGIN_API* exit_)() = nullptr;
  bool entered_ = false;
  IPtr<Steinberg::IPluginFactory> factory_;
};

template <typename T>
IPtr<T> createInstance(Steinberg::IPluginFactory& factory, const Steinberg::TUID cid) {
  T* object = nullptr;
  if (factory.createInstance(cid, T::iid, reinterpret_cast<void**>(&object)) != kResultOk)
    return nullptr;
  return Steinberg::owned(object);
}

bool isInstrument(const Steinberg::PClassInfo2& info) {
  if (std::string_view(info.category) != kVstAudioEffectClass) return false;
  std::string_view rest(info.subCategories);
  while (!rest.empty()) {
    const auto bar = rest.find('|');
    if (rest.substr(0, bar) == "Instrument") return true;
    if (bar == std::string_view::npos) break;
    rest.remove_prefix(bar + 1);
  }
  return false;
}

// The MIDI controller numbers a plugin can map to params: CC 0 to 127, then VST3's
// channel pressure (128) and pitch bend (129).
constexpr int kControllers = sv::kCountCtrlNumber;
constexpr int kChannels = 16;
constexpr std::int16_t kNotMapped = -1;
// The most points one param takes in a block: a step for every event the block could
// hand over, each two points, and the reset at a run's start.
constexpr Steinberg::int32 kPointCapacity =
    2 * static_cast<Steinberg::int32>(Vst3InstrumentNode::kEventCapacity) + 1;

// Silence on every channel of `out` for the block.
void silence(const AudioView& out, std::uint32_t frames) {
  for (std::uint32_t c = 0; c < out.numChannels; ++c)
    std::fill_n(out.channels[c], frames, 0.0f);
}

// A 14-bit pitch bend as a normalized value with its centre, 0x2000, exactly 0.5.
double normalizedBend(int bend) {
  return bend <= 0x2000 ? bend / 16384.0 : 0.5 + (bend - 0x2000) / 16382.0;
}

} // namespace

struct Vst3InstrumentNode::Plugin {
  // A param some MIDI controller is mapped to.
  struct Mapped {
    sv::ParamID id = 0;
    double initial = 0; // its value when loaded, where every run starts it
    double current = 0; // the value last handed over
    std::uint64_t block = 0;   // the block that last handed one over
    std::int32_t offset = -1;  // and at which frame
  };

  // Declared first, so it is destroyed last, after every object it made.
  std::unique_ptr<Library> library;
  IPtr<Host> host;
  IPtr<sv::IComponent> component;
  IPtr<sv::IAudioProcessor> processor;
  IPtr<sv::IEditController> controller;
  bool separateController = false;
  bool connected = false;

  // Index into `mapped` for each channel and controller number, or kNotMapped.
  std::array<std::int16_t, kChannels * kControllers> mapping{};
  std::vector<Mapped> mapped;

  // Execution state, sized by prepare().
  sv::EventList events{0};
  sv::ParameterChanges params{0};
  sv::ProcessContext context{};
  sv::ProcessData data{};
  std::vector<sv::AudioBusBuffers> inputs, outputs;
  std::vector<float*> pointers;  // the channel pointers every bus above points into
  std::vector<float> quiet;      // what every audio input reads, zeroed each block
  std::vector<float> discard;    // where every output but the main one writes
  std::uint64_t block = 0;
  bool startRun = false;

  ~Plugin() {
    if (connected) {
      auto fromComponent = Steinberg::U::cast<sv::IConnectionPoint>(component);
      auto fromController = Steinberg::U::cast<sv::IConnectionPoint>(controller);
      fromComponent->disconnect(fromController);
      fromController->disconnect(fromComponent);
    }
    if (controller && separateController) controller->terminate();
    controller = nullptr;
    processor = nullptr;
    if (component) component->terminate();
    component = nullptr;
  }

  // Creates, initializes and connects the class's component and controller, and hands
  // the controller the component's state: the sequence the SDK's PlugProvider runs,
  // returning its errors rather than writing them to a process-wide stream.
  void start(const Steinberg::TUID cid, const std::string& name) {
    auto& factory = library->factory();
    if (auto factory3 = Steinberg::U::cast<Steinberg::IPluginFactory3>(&factory))
      factory3->setHostContext(host);
    component = createInstance<sv::IComponent>(factory, cid);
    if (!component) fail("cannot create " + name);
    if (component->initialize(host) != kResultOk) {
      component = nullptr; // never initialized, so never terminated
      fail(name + " would not initialize");
    }
    processor = Steinberg::U::cast<sv::IAudioProcessor>(component);
    if (!processor) fail(name + " has no audio processor");

    Steinberg::TUID controllerCid{};
    if (component->getControllerClassId(controllerCid) == kResultTrue &&
        Steinberg::FUID::fromTUID(controllerCid).isValid()) {
      controller = createInstance<sv::IEditController>(factory, controllerCid);
      if (controller && controller->initialize(host) != kResultOk) {
        controller = nullptr;
        fail(name + "'s controller would not initialize");
      }
      separateController = controller != nullptr;
    }
    if (!controller) controller = Steinberg::U::cast<sv::IEditController>(component);
    if (separateController) {
      // Connected directly rather than through the SDK's ConnectionProxy, which drops
      // every message sent from a thread other than the one that made it.
      auto fromComponent = Steinberg::U::cast<sv::IConnectionPoint>(component);
      auto fromController = Steinberg::U::cast<sv::IConnectionPoint>(controller);
      if (fromComponent && fromController) {
        fromComponent->connect(fromController);
        fromController->connect(fromComponent);
        connected = true;
      }
      Steinberg::MemoryStream state;
      if (component->getState(&state) == kResultTrue) {
        state.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
        controller->setComponentState(&state);
      }
    }
  }

  // A stereo main output and an event input, both active; any other bus stays as the
  // plugin has it.
  void arrange(const std::string& name) {
    if (component->getBusCount(sv::kEvent, sv::kInput) < 1)
      fail(name + " takes no notes");
    const auto inputBuses = component->getBusCount(sv::kAudio, sv::kInput);
    const auto outputBuses = component->getBusCount(sv::kAudio, sv::kOutput);
    if (outputBuses < 1) fail(name + " has no audio output");
    std::vector<sv::SpeakerArrangement> ins(inputBuses), outs(outputBuses);
    for (Steinberg::int32 i = 0; i < inputBuses; ++i)
      processor->getBusArrangement(sv::kInput, i, ins[i]);
    for (Steinberg::int32 i = 0; i < outputBuses; ++i)
      processor->getBusArrangement(sv::kOutput, i, outs[i]);
    outs[0] = sv::SpeakerArr::kStereo;
    processor->setBusArrangements(ins.data(), inputBuses, outs.data(), outputBuses);
    sv::SpeakerArrangement main = 0;
    processor->getBusArrangement(sv::kOutput, 0, main);
    if (main != sv::SpeakerArr::kStereo) fail(name + " will not give a stereo output");
    component->activateBus(sv::kEvent, sv::kInput, 0, true);
    component->activateBus(sv::kAudio, sv::kOutput, 0, true);
  }

  // Asks the controller which param each MIDI controller moves, on every channel.
  void mapControllers() {
    mapping.fill(kNotMapped);
    if (!controller) return;
    auto midiMapping = Steinberg::U::cast<sv::IMidiMapping>(controller);
    if (!midiMapping) return;
    for (int channel = 0; channel < kChannels; ++channel)
      for (int number = 0; number < kControllers; ++number) {
        sv::ParamID id = 0;
        if (midiMapping->getMidiControllerAssignment(
                0, static_cast<Steinberg::int16>(channel),
                static_cast<sv::CtrlNumber>(number), id) != kResultTrue)
          continue;
        auto known = std::find_if(mapped.begin(), mapped.end(),
                                  [id](const Mapped& m) { return m.id == id; });
        if (known == mapped.end()) {
          const double value = controller->getParamNormalized(id);
          mapped.push_back({id, value, value});
          known = mapped.end() - 1;
        }
        mapping[channel * kControllers + number] =
            static_cast<std::int16_t>(known - mapped.begin());
      }
  }

  // Points every audio bus at buffers sized for `frames`: inputs read silence, outputs
  // other than the main one write where nothing reads. process() points the main
  // output at the node's own port before each call.
  void buses(std::uint32_t frames) {
    const auto busesOf = [&](sv::BusDirection direction,
                             std::vector<sv::AudioBusBuffers>& out) {
      out.assign(component->getBusCount(sv::kAudio, direction), {});
      for (std::size_t i = 0; i < out.size(); ++i) {
        sv::SpeakerArrangement arrangement = 0;
        processor->getBusArrangement(direction, static_cast<Steinberg::int32>(i),
                                     arrangement);
        out[i].numChannels = sv::SpeakerArr::getChannelCount(arrangement);
      }
    };
    busesOf(sv::kInput, inputs);
    busesOf(sv::kOutput, outputs);
    std::size_t channels = 0;
    for (const auto& bus : inputs) channels += bus.numChannels;
    for (const auto& bus : outputs) channels += bus.numChannels;
    pointers.assign(channels, nullptr);
    quiet.assign(frames, 0.0f);
    discard.assign(frames, 0.0f);
    float** next = pointers.data();
    for (auto& bus : inputs) {
      bus.channelBuffers32 = next;
      for (Steinberg::int32 c = 0; c < bus.numChannels; ++c) *next++ = quiet.data();
    }
    for (auto& bus : outputs) {
      bus.channelBuffers32 = next;
      for (Steinberg::int32 c = 0; c < bus.numChannels; ++c) *next++ = discard.data();
    }
    data = {};
    data.processMode = sv::kRealtime;
    data.symbolicSampleSize = sv::kSample32;
    data.numInputs = static_cast<Steinberg::int32>(inputs.size());
    data.numOutputs = static_cast<Steinberg::int32>(outputs.size());
    data.inputs = inputs.empty() ? nullptr : inputs.data();
    data.outputs = outputs.data();
    data.inputParameterChanges = &params;
    data.inputEvents = &events;
    data.processContext = &context;
  }

  // Gives each mapped param's queue room for kPointCapacity points, so no block's
  // points allocate: the SDK's queue reserves 5, and clearing it keeps what it grew to.
  void reservePoints() {
    params.setMaxParameters(static_cast<Steinberg::int32>(mapped.size()));
    for (const auto& param : mapped) {
      Steinberg::int32 slot = 0, point = 0;
      auto* queue = params.addParameterData(param.id, slot);
      for (Steinberg::int32 i = 0; queue && i < kPointCapacity; ++i)
        queue->addPoint(i, 0, point);
    }
    params.clearQueue();
  }

  // Hands `value` to a mapped param as a step at `offset`; false when its queue is
  // full. The SDK's queue keeps one point per frame (a second at the same frame
  // replaces the first), and a plugin reads its points as a line from the previous
  // one, so a step at k is the old value at k - 1 then the new value at k.
  bool step(Mapped& param, std::int32_t offset, double value) {
    Steinberg::int32 slot = 0, point = 0;
    auto* queue = params.addParameterData(param.id, slot);
    if (!queue) return false;
    const bool thisBlock = param.block == block;
    const bool replaces = thisBlock && param.offset == offset;
    const bool anchor = offset > 0 && !replaces;
    const bool anchorReplaces = anchor && thisBlock && param.offset == offset - 1;
    const int added = (anchor && !anchorReplaces ? 1 : 0) + (replaces ? 0 : 1);
    if (queue->getPointCount() + added > kPointCapacity) return false;
    if (anchor) queue->addPoint(offset - 1, param.current, point);
    queue->addPoint(offset, value, point);
    param.current = value;
    param.block = block;
    param.offset = offset;
    return true;
  }
};

Vst3InstrumentNode::Vst3InstrumentNode(Graph& graph) : Node(graph) {
  midi_ = addInput(PortType::event(subtype::Midi), "midi");
  out_ = addOutput(PortType::audio(2), "out");
}

Vst3InstrumentNode::~Vst3InstrumentNode() = default;

void Vst3InstrumentNode::load(const std::filesystem::path& given) {
  // "Name.vst3\" names the same bundle as "Name.vst3".
  const auto path = given.has_filename() ? given : given.parent_path();
  const std::string shown = utf8(path.filename());
  auto plugin = std::make_unique<Plugin>();
  plugin->library = std::make_unique<Library>(path, shown);
  plugin->host = Steinberg::owned(new Host);

  auto& factory = plugin->library->factory();
  auto factory2 = Steinberg::U::cast<Steinberg::IPluginFactory2>(&factory);
  if (!factory2) fail(shown + " lists no class categories");
  std::optional<Steinberg::PClassInfo2> instrument;
  for (Steinberg::int32 i = 0; i < factory.countClasses() && !instrument; ++i) {
    Steinberg::PClassInfo2 info{};
    if (factory2->getClassInfo2(i, &info) == kResultOk && isInstrument(info))
      instrument = info;
  }
  if (!instrument) fail(shown + " holds no instrument class");

  const std::string name = instrument->name;
  plugin->start(instrument->cid, name);
  plugin->arrange(name);
  plugin->mapControllers();

  plugin_ = std::move(plugin); // the previous plugin, if any, is terminated here
  class_name_ = name;
  refusal_ = Refusal::kNone;
  latency_ = 0;
}

void Vst3InstrumentNode::prepare(const PrepareInfo& info) {
  active_ = false;
  refusal_ = Refusal::kNone;
  latency_ = 0;
  dropped_ = 0;
  if (!plugin_) return; // silence; warnings() says why
  auto& p = *plugin_;
  if (p.processor->canProcessSampleSize(sv::kSample32) != kResultTrue) {
    refusal_ = Refusal::kSampleSize;
    return;
  }
  sv::ProcessSetup setup{sv::kRealtime, sv::kSample32,
                         static_cast<Steinberg::int32>(info.maxBlockFrames),
                         info.sampleRate};
  if (p.processor->setupProcessing(setup) != kResultOk) {
    refusal_ = Refusal::kSetup;
    return;
  }
  // Everything process() touches is sized here.
  p.events.setMaxSize(static_cast<Steinberg::int32>(kEventCapacity));
  p.reservePoints();
  p.buses(info.maxBlockFrames);
  p.context = {};
  p.context.sampleRate = info.sampleRate;
  if (p.component->setActive(true) != kResultOk) {
    refusal_ = Refusal::kActivate;
    return;
  }
  p.processor->setProcessing(true); // kNotImplemented is allowed
  latency_ = p.processor->getLatencySamples();
  p.startRun = true;
  active_ = true;
}

void Vst3InstrumentNode::release() noexcept {
  if (!active_) return;
  plugin_->processor->setProcessing(false);
  plugin_->component->setActive(false);
  active_ = false;
}

void Vst3InstrumentNode::process(ProcessContext& ctx) {
  const AudioView out = ctx.audioOut(out_);
  const auto frames = ctx.numFrames();
  if (!active_) {
    silence(out, frames);
    return;
  }
  auto& p = *plugin_;
  // A plugin may write to its inputs; each block they read silence again.
  if (!p.inputs.empty()) std::fill_n(p.quiet.begin(), frames, 0.0f);
  ++p.block;
  p.events.clear();
  p.params.clearQueue();
  // Each run starts every mapped param where loading left it, so a fresh Engine on
  // the same graph renders what the last one did.
  if (p.startRun) {
    for (auto& param : p.mapped)
      if (param.current != param.initial && !p.step(param, 0, param.initial)) ++dropped_;
    p.startRun = false;
  }

  std::uint64_t dropped = 0;
  for (const Event& event : ctx.eventsIn(midi_)) {
    const auto msg = event.as<MidiMsg>();
    if (!msg.isValidChannelMessage()) continue;
    const auto offset = static_cast<Steinberg::int32>(event.offset);
    const auto channel = static_cast<Steinberg::int16>(msg.status & 0x0f);
    sv::Event e{};
    e.sampleOffset = offset;
    int controllerNumber = -1;
    double value = 0;
    switch (msg.status & 0xf0) {
    case 0x90:
    case 0x80:
      if (msg.isNoteOn()) {
        e.type = sv::Event::kNoteOnEvent;
        e.noteOn = {channel, msg.data1, 0.0f, msg.data2 / 127.0f, 0, -1};
      } else {
        e.type = sv::Event::kNoteOffEvent;
        e.noteOff = {channel, msg.data1, msg.data2 / 127.0f, -1, 0.0f};
      }
      break;
    case 0xa0:
      e.type = sv::Event::kPolyPressureEvent;
      e.polyPressure = {channel, msg.data1, msg.data2 / 127.0f, -1};
      break;
    case 0xb0:
      controllerNumber = msg.data1;
      value = msg.data2 / 127.0;
      break;
    case 0xd0:
      controllerNumber = sv::kAfterTouch;
      value = msg.data1 / 127.0;
      break;
    case 0xe0:
      controllerNumber = sv::kPitchBend;
      value = normalizedBend((msg.data2 << 7) | msg.data1);
      break;
    default: // program change: not handed over (docs/node-io.md)
      continue;
    }
    if (controllerNumber >= 0) {
      const auto index = p.mapping[channel * kControllers + controllerNumber];
      if (index != kNotMapped && !p.step(p.mapped[index], offset, value)) ++dropped;
      continue;
    }
    if (p.events.addEvent(e) != kResultOk) ++dropped;
  }
  if (dropped) dropped_ += dropped;

  p.data.numSamples = static_cast<Steinberg::int32>(frames);
  p.outputs[0].channelBuffers32[0] = out.channels[0];
  p.outputs[0].channelBuffers32[1] = out.channels[1];
  p.context.projectTimeSamples = static_cast<Steinberg::int64>(ctx.blockStartFrame());
  p.context.continousTimeSamples = static_cast<Steinberg::int64>(ctx.blockStartFrame());
  p.context.state = sv::ProcessContext::kPlaying | sv::ProcessContext::kContTimeValid;
  if (p.processor->process(p.data) != kResultOk) silence(out, frames);
}

std::vector<std::string> Vst3InstrumentNode::warnings() const {
  if (!plugin_) return {"vst3: no plugin loaded"};
  switch (refusal_.load()) {
  case Refusal::kNone: return {};
  case Refusal::kSampleSize:
    return {"vst3: " + class_name_ + " cannot process 32-bit samples; it is silent"};
  case Refusal::kSetup:
    return {"vst3: " + class_name_ +
            " refused the sample rate or block size; it is silent"};
  case Refusal::kActivate:
    return {"vst3: " + class_name_ + " would not activate; it is silent"};
  }
  return {};
}

} // namespace modular::nodes
