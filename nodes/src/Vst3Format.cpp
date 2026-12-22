#include "Vst3Format.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <knownfolders.h>
#include <shlobj.h>
#include <wchar.h>

#include "base/source/fbuffer.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmessage.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstunits.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/moduleinfo/moduleinfoparser.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "public.sdk/source/vst/vstpresetfile.h"

namespace modular::nodes {

namespace sv = Steinberg::Vst;
using Steinberg::FUID;
using Steinberg::IPtr;
using Steinberg::int32;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;
using Steinberg::tresult;

namespace {

// Every failure is a reason worded here, never the SDK's text or the system's, which
// carry absolute paths; the node puts the plugin's name before it.
[[noreturn]] void refuse(const std::string& reason) {
  throw std::invalid_argument(reason);
}

std::string utf8(const std::filesystem::path& path) {
  const auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

std::string utf8(const sv::TChar* text) { return sv::StringConvert::convert(text); }

std::string idText(const Steinberg::TUID cid) {
  char text[33] = {};
  FUID::fromTUID(cid).toString(text);
  return text;
}

bool sameId(std::string_view a, std::string_view b) {
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::toupper(static_cast<unsigned char>(x)) ==
                  std::toupper(static_cast<unsigned char>(y));
         });
}

// "Name.vst3\" names the same bundle as "Name.vst3".
std::filesystem::path bundlePath(const std::filesystem::path& given) {
  return given.has_filename() ? given : given.parent_path();
}

// The plugin's library, loaded and entered: the part of a VST3 module a host owns.
// Modular loads it itself rather than through the SDK's Module, so each failure has
// its own wording and the loader's error number.
class Library {
public:
  explicit Library(const std::filesystem::path& given) {
    try {
      open(bundlePath(given));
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
  void open(const std::filesystem::path& path) {
    const std::string shown = utf8(path.filename());
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) refuse(shown + " is not there");
    // A bundle is a folder holding its library at Contents/<architecture>/<name>.
    auto file = std::filesystem::absolute(path, ec);
    if (std::filesystem::is_directory(file, ec)) {
      file = file / "Contents" / "x86_64-win" / path.filename();
      if (!std::filesystem::is_regular_file(file, ec))
        refuse(shown + " holds no x86_64-win library");
    }
    // Searching the library's own folder first lets a plugin find its own DLLs.
    handle_ = LoadLibraryExW(file.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!handle_)
      refuse("Windows cannot load " + shown + " (error " +
             std::to_string(GetLastError()) + ")");
    using GetFactory = Steinberg::IPluginFactory*(PLUGIN_API*)();
    const auto getFactory = reinterpret_cast<GetFactory>(
        reinterpret_cast<void*>(GetProcAddress(handle_, "GetPluginFactory")));
    if (!getFactory) refuse(shown + " is not a plugin: it has no plugin factory");
    // InitDll is optional; when present it must succeed, and ExitDll is its pair.
    using Entry = bool(PLUGIN_API*)();
    const auto entry = [this](const char* name) {
      return reinterpret_cast<Entry>(
          reinterpret_cast<void*>(GetProcAddress(handle_, name)));
    };
    const auto init = entry("InitDll");
    exit_ = entry("ExitDll");
    if (init && !init()) refuse(shown + " would not start");
    entered_ = true;
    factory_ = Steinberg::owned(getFactory());
    if (!factory_) refuse(shown + " gave no plugin factory");
  }

  void close() noexcept {
    factory_ = nullptr;
    if (entered_ && exit_) exit_();
    if (handle_) FreeLibrary(handle_);
    entered_ = false;
    handle_ = nullptr;
  }

  HMODULE handle_ = nullptr;
  bool(PLUGIN_API* exit_)() = nullptr;
  bool entered_ = false;
  IPtr<Steinberg::IPluginFactory> factory_;
};

bool hasWord(std::string_view list, std::string_view word) {
  while (!list.empty()) {
    const auto bar = list.find('|');
    if (list.substr(0, bar) == word) return true;
    if (bar == std::string_view::npos) break;
    list.remove_prefix(bar + 1);
  }
  return false;
}

// What the bundle's moduleinfo.json, where VST3 lists a bundle's classes, says each
// class replaces; nothing when it has no such file, or one that will not parse.
Steinberg::ModuleInfo::CompatibilityList compatibilityOf(
    const std::filesystem::path& bundle) {
  std::error_code ec;
  const auto file = bundle / "Contents" / "Resources" / "moduleinfo.json";
  if (!std::filesystem::is_regular_file(file, ec)) return {};
  std::ifstream in(file, std::ios::binary);
  const std::string text{std::istreambuf_iterator<char>(in), {}};
  const auto info = Steinberg::ModuleInfoLib::parseJson(text, nullptr);
  return info ? info->compatibility : Steinberg::ModuleInfo::CompatibilityList{};
}

// Every audio processor class the factory lists, as this format describes a class.
std::vector<std::pair<Steinberg::PClassInfo2, PluginClass>> classesOf(
    Steinberg::IPluginFactory& factory, const std::filesystem::path& path) {
  const std::string bundle = utf8(path.filename());
  const auto compatibility = compatibilityOf(path);
  Steinberg::PFactoryInfo info{};
  factory.getFactoryInfo(&info);
  const std::string factoryVendor = info.vendor;
  auto factory2 = Steinberg::U::cast<Steinberg::IPluginFactory2>(&factory);
  std::vector<std::pair<Steinberg::PClassInfo2, PluginClass>> found;
  for (int32 i = 0; i < factory.countClasses(); ++i) {
    Steinberg::PClassInfo2 entry{};
    if (factory2) {
      if (factory2->getClassInfo2(i, &entry) != kResultOk) continue;
    } else {
      Steinberg::PClassInfo plain{};
      if (factory.getClassInfo(i, &plain) != kResultOk) continue;
      std::memcpy(entry.cid, plain.cid, sizeof entry.cid);
      std::memcpy(entry.category, plain.category, sizeof entry.category);
      std::memcpy(entry.name, plain.name, sizeof entry.name);
    }
    if (std::string_view(entry.category) != kVstAudioEffectClass) continue;
    PluginClass described;
    described.reference = {"VST3",
                           idText(entry.cid),
                           bundle,
                           entry.name,
                           entry.vendor[0] ? std::string(entry.vendor) : factoryVendor,
                           entry.version};
    described.kind = hasWord(entry.subCategories, "Instrument") ? PluginKind::kInstrument
                                                                : PluginKind::kEffect;
    for (const auto& replacing : compatibility)
      if (sameId(replacing.newCID, described.reference.classId))
        described.replaces.insert(described.replaces.end(), replacing.oldCID.begin(),
                                  replacing.oldCID.end());
    found.emplace_back(entry, std::move(described));
  }
  return found;
}

// The context every plugin of an instance is given. One per instance rather than the
// SDK's process-wide one (PluginContextFactory), so nothing here is shared.
class Context : public sv::HostApplication {
public:
  tresult PLUGIN_API getName(sv::String128 name) override {
    constexpr std::u16string_view kName = u"Modular";
    std::copy(kName.begin(), kName.end(), name);
    name[kName.size()] = 0;
    return kResultTrue;
  }
};

// What the plugin's controller tells the host, handed on to the node's PluginHost.
class Handler
    : public Steinberg::U::Implements<
          Steinberg::U::Directly<sv::IComponentHandler, sv::IComponentHandler2>> {
public:
  explicit Handler(PluginHost& host) : host_(host) {}

  tresult PLUGIN_API beginEdit(sv::ParamID id) override {
    host_.edited({PluginEdit::Kind::kBegin, id, 0});
    return kResultOk;
  }
  tresult PLUGIN_API performEdit(sv::ParamID id, sv::ParamValue value) override {
    host_.edited({PluginEdit::Kind::kValue, id, value});
    return kResultOk;
  }
  tresult PLUGIN_API endEdit(sv::ParamID id) override {
    host_.edited({PluginEdit::Kind::kEnd, id, 0});
    return kResultOk;
  }
  // A new latency, new buses or new params: what the node has to set up again.
  tresult PLUGIN_API restartComponent(int32 flags) override {
    constexpr int32 kRestarts = sv::kReloadComponent | sv::kIoChanged |
                                sv::kParamTitlesChanged | sv::kLatencyChanged |
                                sv::kMidiCCAssignmentChanged;
    if (flags & kRestarts) host_.restartWanted();
    return kResultOk;
  }
  tresult PLUGIN_API setDirty(Steinberg::TBool state) override {
    if (state) host_.edited({PluginEdit::Kind::kChanged, 0, 0});
    return kResultOk;
  }
  tresult PLUGIN_API requestOpenEditor(Steinberg::FIDString) override {
    return Steinberg::kResultFalse;
  }
  tresult PLUGIN_API startGroupEdit() override { return kResultOk; }
  tresult PLUGIN_API finishGroupEdit() override { return kResultOk; }

private:
  PluginHost& host_;
};

// One param's points in a block. The host owns it, so nothing counts references.
class Queue
    : public Steinberg::U::ImplementsNonDestroyable<
          Steinberg::U::Directly<sv::IParamValueQueue>> {
public:
  sv::ParamID id = 0;
  std::vector<std::pair<int32, double>> points;

  sv::ParamID PLUGIN_API getParameterId() override { return id; }
  int32 PLUGIN_API getPointCount() override { return static_cast<int32>(points.size()); }
  tresult PLUGIN_API getPoint(int32 index, int32& offset,
                              sv::ParamValue& value) override {
    if (index < 0 || index >= getPointCount()) return Steinberg::kResultFalse;
    offset = points[index].first;
    value = points[index].second;
    return kResultTrue;
  }
  // A point at a frame already holding one replaces it, as the SDK's queue does.
  tresult PLUGIN_API addPoint(int32 offset, sv::ParamValue value, int32& index) override {
    const auto before = [](const auto& point, int32 o) { return point.first < o; };
    auto at = std::lower_bound(points.begin(), points.end(), offset, before);
    if (at != points.end() && at->first == offset)
      at->second = value;
    else
      at = points.insert(at, {offset, value});
    index = static_cast<int32>(at - points.begin());
    return kResultTrue;
  }
};

// A block's params. Its queues are kept, with what they reserved, from block to block.
class Changes
    : public Steinberg::U::ImplementsNonDestroyable<
          Steinberg::U::Directly<sv::IParameterChanges>> {
public:
  void reserve(std::size_t queues, std::size_t points) {
    while (queues_.size() < queues) queues_.push_back(std::make_unique<Queue>());
    for (auto& queue : queues_) queue->points.reserve(points);
    used_ = 0;
  }
  void clear() { used_ = 0; }
  Queue& queue(sv::ParamID id) {
    for (std::size_t i = 0; i < used_; ++i)
      if (queues_[i]->id == id) return *queues_[i];
    if (used_ == queues_.size()) queues_.push_back(std::make_unique<Queue>());
    Queue& queue = *queues_[used_++];
    queue.id = id;
    queue.points.clear();
    return queue;
  }

  int32 PLUGIN_API getParameterCount() override { return static_cast<int32>(used_); }
  sv::IParamValueQueue* PLUGIN_API getParameterData(int32 index) override {
    return index >= 0 && static_cast<std::size_t>(index) < used_ ? queues_[index].get()
                                                                 : nullptr;
  }
  sv::IParamValueQueue* PLUGIN_API addParameterData(const sv::ParamID& id,
                                                    int32& index) override {
    Queue& added = queue(id);
    for (std::size_t i = 0; i < used_; ++i)
      if (queues_[i].get() == &added) index = static_cast<int32>(i);
    return &added;
  }

private:
  std::vector<std::unique_ptr<Queue>> queues_;
  std::size_t used_ = 0;
};

// The MIDI controller each instrument control is, in InstrumentControl's order.
constexpr std::array<sv::CtrlNumber, kInstrumentControlCount> kControllers = {
    sv::kCtrlSustainOnOff, sv::kCtrlModWheel, sv::kCtrlVolume,   sv::kCtrlPan,
    sv::kCtrlExpression,   sv::kPitchBend,    sv::kAfterTouch};
constexpr int kChannels = 16;

// The plugin's own window, attached to a parent window, and the frame it asks to be
// resized through. It keeps the plugin's library loaded, so its view's code stays.
class OwnWindow : public PluginOwnWindow {
public:
  OwnWindow(IPtr<Steinberg::IPlugView> view, std::shared_ptr<const Library> library)
      : library_(std::move(library)), view_(std::move(view)) {
    frame_ = Steinberg::owned(new Frame(*this));
  }
  ~OwnWindow() override {
    if (attached_) view_->removed();
    view_->setFrame(nullptr);
  }

  bool attach(void* parent) {
    view_->setFrame(frame_);
    attached_ = view_->attached(parent, Steinberg::kPlatformTypeHWND) == kResultOk;
    return attached_;
  }

  Size size() const override {
    Steinberg::ViewRect rect;
    if (view_->getSize(&rect) != kResultOk) return {};
    return {static_cast<std::uint32_t>(rect.getWidth()),
            static_cast<std::uint32_t>(rect.getHeight())};
  }
  bool resizable() const override { return view_->canResize() == kResultTrue; }
  // The plugin first adjusts the size to one it allows, then takes it, as VST3 asks a
  // host to do while a person drags the window's edge.
  bool resize(Size size) override {
    if (!resizable()) return false;
    Steinberg::ViewRect rect(0, 0, static_cast<int32>(size.width),
                             static_cast<int32>(size.height));
    view_->checkSizeConstraint(&rect); // kNotImplemented leaves the size as asked
    return view_->onSize(&rect) == kResultOk;
  }
  void onResize(std::function<bool(Size)> handler) override {
    handler_ = std::move(handler);
  }

private:
  class Frame
      : public Steinberg::U::Implements<Steinberg::U::Directly<Steinberg::IPlugFrame>> {
  public:
    explicit Frame(OwnWindow& window) : window_(window) {}
    tresult PLUGIN_API resizeView(Steinberg::IPlugView* view,
                                  Steinberg::ViewRect* rect) override {
      if (!rect || !window_.handler_) return Steinberg::kResultFalse;
      const Size wanted{static_cast<std::uint32_t>(rect->getWidth()),
                        static_cast<std::uint32_t>(rect->getHeight())};
      if (!window_.handler_(wanted)) return Steinberg::kResultFalse;
      view->onSize(rect);
      return kResultTrue;
    }

  private:
    OwnWindow& window_;
  };

  std::shared_ptr<const Library> library_; // first, so it goes last
  IPtr<Steinberg::IPlugView> view_;
  IPtr<Frame> frame_;
  bool attached_ = false;
  std::function<bool(Size)> handler_;
};

template <typename T>
IPtr<T> createInstance(Steinberg::IPluginFactory& factory, const Steinberg::TUID cid) {
  T* object = nullptr;
  if (factory.createInstance(cid, T::iid, reinterpret_cast<void**>(&object)) != kResultOk)
    return nullptr;
  return Steinberg::owned(object);
}

class Vst3Instance final : public PluginInstance {
public:
  Vst3Instance(const std::filesystem::path& given, const std::string& classId,
               PluginHost& host)
      : library_(std::make_shared<const Library>(given)),
        context_(Steinberg::owned(new Context)),
        handler_(Steinberg::owned(new Handler(host))) {
    const std::string bundle = utf8(bundlePath(given).filename());
    bool found = false;
    for (auto& [entry, described] : classesOf(library_->factory(), bundlePath(given)))
      if (sameId(described.reference.classId, classId)) {
        std::memcpy(cid_, entry.cid, sizeof cid_);
        class_ = std::move(described);
        found = true;
      }
    if (!found) refuse(bundle + " holds no class " + classId);
    try {
      createParts();
    } catch (...) {
      releaseParts();
      throw;
    }
  }

  ~Vst3Instance() override {
    stop();
    releaseParts();
  }

  const PluginClass& loaded() const override { return class_; }

  PluginWidths arrange(PluginKind kind, std::uint32_t channels) override {
    const auto ins = component_->getBusCount(sv::kAudio, sv::kInput);
    const auto outs = component_->getBusCount(sv::kAudio, sv::kOutput);
    if (outs < 1) refuse("it has no audio output");
    const bool mainIn = kind == PluginKind::kEffect && ins > 0 && isMain(sv::kInput, 0);
    std::vector<sv::SpeakerArrangement> inputs(ins), outputs(outs);
    for (int32 i = 0; i < ins; ++i)
      processor_->getBusArrangement(sv::kInput, i, inputs[i]);
    for (int32 i = 0; i < outs; ++i)
      processor_->getBusArrangement(sv::kOutput, i, outputs[i]);
    // The width asked for, and mono where that is refused.
    const auto asked = channels == 1 ? sv::SpeakerArr::kMono : sv::SpeakerArr::kStereo;
    for (const auto wanted : {asked, sv::SpeakerArr::kMono}) {
      if (mainIn) inputs[0] = wanted;
      outputs[0] = wanted;
      if (processor_->setBusArrangements(inputs.data(), ins, outputs.data(), outs) ==
          kResultTrue)
        break;
    }
    PluginWidths widths;
    sv::SpeakerArrangement taken = 0;
    if (mainIn && processor_->getBusArrangement(sv::kInput, 0, taken) == kResultOk)
      widths.in = static_cast<std::uint32_t>(sv::SpeakerArr::getChannelCount(taken));
    if (processor_->getBusArrangement(sv::kOutput, 0, taken) == kResultOk)
      widths.out = static_cast<std::uint32_t>(sv::SpeakerArr::getChannelCount(taken));
    if (widths.out == 0) refuse("it has no audio output");
    if (kind == PluginKind::kInstrument &&
        component_->getBusCount(sv::kEvent, sv::kInput) > 0)
      component_->activateBus(sv::kEvent, sv::kInput, 0, true);
    if (widths.in > 0) component_->activateBus(sv::kAudio, sv::kInput, 0, true);
    component_->activateBus(sv::kAudio, sv::kOutput, 0, true);
    widths_ = widths;
    return widths;
  }

  std::vector<PluginParam> params() override {
    std::vector<PluginParam> found;
    const int32 count = controller_->getParameterCount();
    found.reserve(static_cast<std::size_t>(std::max(count, 0)));
    for (int32 i = 0; i < count; ++i) {
      sv::ParameterInfo info{};
      if (controller_->getParameterInfo(i, info) != kResultOk) continue;
      const bool hidden = info.flags & (sv::ParameterInfo::kIsReadOnly |
                                        sv::ParameterInfo::kIsHidden);
      found.push_back({info.id, utf8(info.title), info.defaultNormalizedValue,
                       (info.flags & sv::ParameterInfo::kCanAutomate) && !hidden,
                       (info.flags & sv::ParameterInfo::kIsBypass) != 0});
    }
    return found;
  }

  double paramValue(PluginParamId id) override {
    return controller_->getParamNormalized(id);
  }

  std::string paramText(PluginParamId id, double value) override {
    sv::String128 text{};
    if (controller_->getParamStringByValue(id, value, text) != kResultOk) return {};
    return utf8(text);
  }

  void setParamValue(PluginParamId id, double value) override {
    controller_->setParamNormalized(id, value);
  }

  // VST3's way for a plugin to say its preset (IUnitInfo): the root unit names a
  // program list, and the root unit's program change param picks a program in it.
  std::string presetName() override {
    auto units = Steinberg::U::cast<sv::IUnitInfo>(controller_);
    if (!units) return {};
    sv::ProgramListID list = sv::kNoProgramListId;
    for (int32 i = 0; i < units->getUnitCount(); ++i) {
      sv::UnitInfo unit{};
      if (units->getUnitInfo(i, unit) == kResultOk && unit.id == sv::kRootUnitId)
        list = unit.programListId;
    }
    int32 programs = 0;
    for (int32 i = 0; i < units->getProgramListCount(); ++i) {
      sv::ProgramListInfo info{};
      if (units->getProgramListInfo(i, info) == kResultOk && info.id == list)
        programs = info.programCount;
    }
    if (list == sv::kNoProgramListId || programs < 1) return {};
    for (int32 i = 0; i < controller_->getParameterCount(); ++i) {
      sv::ParameterInfo info{};
      if (controller_->getParameterInfo(i, info) != kResultOk ||
          !(info.flags & sv::ParameterInfo::kIsProgramChange) ||
          info.unitId != sv::kRootUnitId)
        continue;
      // A discrete param's step from its value, as VST3 reads one: its steps, or one
      // per program where it gives none.
      const int32 steps = info.stepCount > 0 ? info.stepCount : programs - 1;
      const double value = controller_->getParamNormalized(info.id);
      const auto program = std::min(steps, static_cast<int32>(value * (steps + 1)));
      sv::String128 name{};
      if (units->getProgramName(list, program, name) != kResultOk) return {};
      return utf8(name);
    }
    return {};
  }

  std::vector<std::uint8_t> state() override {
    Steinberg::MemoryStream stream;
    if (!sv::PresetFile::savePreset(&stream, FUID::fromTUID(cid_), component_,
                                    controller_))
      refuse("it would not give its state");
    const auto* data = reinterpret_cast<const std::uint8_t*>(stream.getData());
    return {data, data + stream.getSize()};
  }

  void setState(std::span<const std::uint8_t> state,
                const std::string& savedClassId) override {
    Steinberg::MemoryStream stream(const_cast<std::uint8_t*>(state.data()),
                                   static_cast<Steinberg::TSize>(state.size()));
    sv::PresetFile file(&stream);
    if (state.empty() || !file.readChunkList())
      refuse("its state is not in the .vstpreset layout");
    char text[33] = {};
    file.getClassID().toString(text);
    if (!sameId(text, idText(cid_)) && !sameId(text, savedClassId))
      refuse("its state is another plugin's");
    if (!file.contains(sv::kComponentState) || !file.restoreComponentState(component_))
      refuse("it refused its state");
    if (!file.restoreComponentState(controller_))
      refuse("its controls refused its state");
    if (file.contains(sv::kControllerState) && !file.restoreControllerState(controller_))
      refuse("its controls refused their own state");
  }

  std::optional<std::string> start(const PrepareInfo& info) override {
    stop();
    if (processor_->canProcessSampleSize(sv::kSample32) != kResultTrue)
      return "cannot process 32-bit samples";
    sv::ProcessSetup setup{sv::kRealtime, sv::kSample32,
                           static_cast<int32>(info.maxBlockFrames), info.sampleRate};
    if (processor_->setupProcessing(setup) != kResultOk)
      return "refused the sample rate or block size";
    mapControls();
    pointBuses(info.maxBlockFrames);
    events_.setMaxSize(static_cast<int32>(kPluginEventCapacity));
    // Room for kReservedQueues params to step on every frame of a block, each step two
    // points. A block that moves more params than that allocates.
    changes_.reserve(kReservedQueues, 2 * std::size_t{info.maxBlockFrames} + 2);
    timing_ = {};
    timing_.sampleRate = info.sampleRate;
    dropped_ = 0;
    if (component_->setActive(true) != kResultOk) return "would not start";
    processor_->setProcessing(true); // kNotImplemented is allowed
    active_ = true;
    return std::nullopt;
  }

  void stop() noexcept override {
    if (!active_) return;
    processor_->setProcessing(false);
    component_->setActive(false);
    active_ = false;
  }

  std::uint32_t latency() override { return processor_->getLatencySamples(); }

  void beginBlock() noexcept override {
    events_.clear();
    changes_.clear();
  }

  void note(std::uint32_t frame, const MidiMsg& msg) noexcept override {
    const auto channel = static_cast<Steinberg::int16>(msg.status & 0x0f);
    sv::Event e{};
    e.sampleOffset = static_cast<int32>(frame);
    if (msg.isNoteOn()) {
      e.type = sv::Event::kNoteOnEvent;
      e.noteOn = {channel, msg.data1, 0.0f, msg.data2 / 127.0f, 0, -1};
    } else if (msg.isNoteOff()) {
      e.type = sv::Event::kNoteOffEvent;
      e.noteOff = {channel, msg.data1, msg.data2 / 127.0f, -1, 0.0f};
    } else if ((msg.status & 0xf0) == 0xa0) {
      e.type = sv::Event::kPolyPressureEvent;
      e.polyPressure = {channel, msg.data1, msg.data2 / 127.0f, -1};
    } else {
      return;
    }
    if (events_.addEvent(e) != kResultOk) ++dropped_;
  }

  // A step is the old value at the frame before and the new value on the frame, since
  // VST3 reads a param's points as a line from each to the next (ADR-0012); a step on
  // a block's first frame is the new value alone.
  void paramStep(PluginParamId id, std::uint32_t frame, double before,
                 double value) noexcept override {
    Queue& queue = changes_.queue(id);
    int32 index = 0;
    if (frame > 0) queue.addPoint(static_cast<int32>(frame) - 1, before, index);
    queue.addPoint(static_cast<int32>(frame), value, index);
  }

  void controlStep(InstrumentControl control, std::uint32_t frame, double before,
                   double value) noexcept override {
    for (const auto id : mapped_[static_cast<std::size_t>(control)])
      paramStep(id, frame, before, value);
  }

  bool process(std::uint32_t frames, std::uint64_t streamFrame,
               std::span<float* const> in,
               std::span<float* const> out) noexcept override {
    if (!active_) return false;
    data_.numSamples = static_cast<int32>(frames);
    for (std::size_t c = 0; c < in.size() && c < widths_.in; ++c)
      inputs_[0].channelBuffers32[c] = in[c];
    for (std::size_t c = 0; c < out.size() && c < widths_.out; ++c)
      outputs_[0].channelBuffers32[c] = out[c];
    // A plugin may write to the buses it reads; each block they read silence again.
    for (auto& channel : quiet_) std::fill_n(channel.begin(), frames, 0.0f);
    timing_.projectTimeSamples = static_cast<Steinberg::int64>(streamFrame);
    timing_.continousTimeSamples = static_cast<Steinberg::int64>(streamFrame);
    timing_.state = sv::ProcessContext::kPlaying | sv::ProcessContext::kContTimeValid;
    try {
      return processor_->process(data_) == kResultOk;
    } catch (...) {
      return false;
    }
  }

  std::uint64_t dropped() const noexcept override { return dropped_; }

  // VST3 tells no more than this: the controls make a view of the plugin's own window
  // to ask, which is put away unopened.
  bool hasOwnWindow() override { return ownView() != nullptr; }

  // A plugin with no view that draws in a Windows window has no window here; one whose
  // view will not attach to the window it is given is a window that would not open.
  std::unique_ptr<PluginOwnWindow> openOwnWindow(void* parent) override {
    IPtr<Steinberg::IPlugView> view = ownView();
    if (!view) return nullptr;
    auto window = std::make_unique<OwnWindow>(std::move(view), library_);
    if (!parent) throw std::runtime_error("it was given no window to open in");
    if (!window->attach(parent))
      throw std::runtime_error("it refused the window it was given");
    return window;
  }

private:
  // A view of the plugin's own window that opens in a Windows window, if it has one.
  IPtr<Steinberg::IPlugView> ownView() {
    IPtr<Steinberg::IPlugView> view =
        Steinberg::owned(controller_->createView(sv::ViewType::kEditor));
    if (!view ||
        view->isPlatformTypeSupported(Steinberg::kPlatformTypeHWND) != kResultTrue)
      return nullptr;
    return view;
  }

  static constexpr std::size_t kReservedQueues = 16;

  bool isMain(sv::BusDirection direction, int32 index) {
    sv::BusInfo info{};
    return component_->getBusInfo(sv::kAudio, direction, index, info) == kResultOk &&
           info.busType == sv::kMain;
  }

  // Creates, initializes and connects the class's component and controller, and hands
  // the controller the component's state: the sequence the SDK's PlugProvider runs,
  // returning its errors rather than writing them to a process-wide stream.
  void createParts() {
    auto& factory = library_->factory();
    if (auto factory3 = Steinberg::U::cast<Steinberg::IPluginFactory3>(&factory))
      factory3->setHostContext(context_);
    component_ = createInstance<sv::IComponent>(factory, cid_);
    if (!component_) refuse("it would not be created");
    if (component_->initialize(context_) != kResultOk) {
      component_ = nullptr; // never initialized, so never terminated
      refuse("it would not initialize");
    }
    processor_ = Steinberg::U::cast<sv::IAudioProcessor>(component_);
    if (!processor_) refuse("it has no audio processor");

    Steinberg::TUID controllerCid{};
    if (component_->getControllerClassId(controllerCid) == kResultTrue &&
        FUID::fromTUID(controllerCid).isValid()) {
      controller_ = createInstance<sv::IEditController>(factory, controllerCid);
      if (controller_ && controller_->initialize(context_) != kResultOk) {
        controller_ = nullptr;
        refuse("its controls would not initialize");
      }
      separate_ = controller_ != nullptr;
    }
    if (!controller_) controller_ = Steinberg::U::cast<sv::IEditController>(component_);
    if (!controller_) refuse("it has no controls");
    controller_->setComponentHandler(handler_);
    if (separate_) {
      // Connected directly rather than through the SDK's ConnectionProxy, which drops
      // every message sent from a thread other than the one that made it.
      auto fromComponent = Steinberg::U::cast<sv::IConnectionPoint>(component_);
      auto fromController = Steinberg::U::cast<sv::IConnectionPoint>(controller_);
      if (fromComponent && fromController) {
        fromComponent->connect(fromController);
        fromController->connect(fromComponent);
        connected_ = true;
      }
      Steinberg::MemoryStream state;
      if (component_->getState(&state) == kResultTrue) {
        state.seek(0, Steinberg::IBStream::kIBSeekSet, nullptr);
        controller_->setComponentState(&state);
      }
    }
  }

  void releaseParts() noexcept {
    if (connected_) {
      auto fromComponent = Steinberg::U::cast<sv::IConnectionPoint>(component_);
      auto fromController = Steinberg::U::cast<sv::IConnectionPoint>(controller_);
      fromComponent->disconnect(fromController);
      fromController->disconnect(fromComponent);
      connected_ = false;
    }
    if (controller_) controller_->setComponentHandler(nullptr);
    if (controller_ && separate_) controller_->terminate();
    controller_ = nullptr;
    processor_ = nullptr;
    if (component_) component_->terminate();
    component_ = nullptr;
  }

  // Asks the controller which params each instrument control's MIDI controller moves,
  // on any channel.
  void mapControls() {
    for (auto& ids : mapped_) ids.clear();
    auto mapping = Steinberg::U::cast<sv::IMidiMapping>(controller_);
    if (!mapping) return;
    for (std::size_t c = 0; c < kControllers.size(); ++c)
      for (int channel = 0; channel < kChannels; ++channel) {
        sv::ParamID id = 0;
        const auto on = static_cast<Steinberg::int16>(channel);
        const auto controller = kControllers[c];
        if (mapping->getMidiControllerAssignment(0, on, controller, id) != kResultTrue)
          continue;
        if (std::find(mapped_[c].begin(), mapped_[c].end(), id) == mapped_[c].end())
          mapped_[c].push_back(id);
      }
  }

  // Points every audio bus at buffers sized for `frames`: inputs other than the main
  // one read silence, outputs other than the main one write where nothing reads.
  // process() points the main buses at the node's channels before each block.
  void pointBuses(std::uint32_t frames) {
    quiet_.clear();
    const auto busesOf = [&](sv::BusDirection direction,
                             std::vector<sv::AudioBusBuffers>& buffers) {
      buffers.assign(component_->getBusCount(sv::kAudio, direction), {});
      for (std::size_t i = 0; i < buffers.size(); ++i) {
        sv::SpeakerArrangement arrangement = 0;
        processor_->getBusArrangement(direction, static_cast<int32>(i), arrangement);
        buffers[i].numChannels = sv::SpeakerArr::getChannelCount(arrangement);
      }
    };
    busesOf(sv::kInput, inputs_);
    busesOf(sv::kOutput, outputs_);
    std::size_t channels = 0;
    for (const auto& bus : inputs_) channels += bus.numChannels;
    for (const auto& bus : outputs_) channels += bus.numChannels;
    pointers_.assign(channels, nullptr);
    discard_.assign(frames, 0.0f);
    float** next = pointers_.data();
    for (std::size_t b = 0; b < inputs_.size(); ++b) {
      inputs_[b].channelBuffers32 = next;
      for (int32 c = 0; c < inputs_[b].numChannels; ++c) {
        if (b == 0 && static_cast<std::uint32_t>(c) < widths_.in) {
          *next++ = nullptr; // the node's, each block
          continue;
        }
        quiet_.emplace_back(frames, 0.0f);
        *next++ = quiet_.back().data();
      }
    }
    for (auto& bus : outputs_) {
      bus.channelBuffers32 = next;
      for (int32 c = 0; c < bus.numChannels; ++c) *next++ = discard_.data();
    }
    data_ = {};
    data_.processMode = sv::kRealtime;
    data_.symbolicSampleSize = sv::kSample32;
    data_.numInputs = static_cast<int32>(inputs_.size());
    data_.numOutputs = static_cast<int32>(outputs_.size());
    data_.inputs = inputs_.empty() ? nullptr : inputs_.data();
    data_.outputs = outputs_.data();
    data_.inputParameterChanges = &changes_;
    data_.inputEvents = &events_;
    data_.processContext = &timing_;
  }

  // Declared first, so it is destroyed last, after every object it made. Shared with
  // the plugin's own window while one is open.
  std::shared_ptr<const Library> library_;
  IPtr<Context> context_;
  IPtr<Handler> handler_;
  PluginClass class_;
  Steinberg::TUID cid_{};
  IPtr<sv::IComponent> component_;
  IPtr<sv::IAudioProcessor> processor_;
  IPtr<sv::IEditController> controller_;
  bool separate_ = false;
  bool connected_ = false;
  PluginWidths widths_;
  std::array<std::vector<sv::ParamID>, kInstrumentControlCount> mapped_;

  // A run, set up by start().
  bool active_ = false;
  sv::EventList events_{0};
  Changes changes_;
  sv::ProcessContext timing_{};
  sv::ProcessData data_{};
  std::vector<sv::AudioBusBuffers> inputs_, outputs_;
  std::vector<float*> pointers_;
  std::vector<std::vector<float>> quiet_; // what each input but the main one reads
  std::vector<float> discard_;            // where each output but the main one writes
  std::atomic<std::uint64_t> dropped_{0};
};

class Vst3 final : public PluginFormat {
public:
  std::string_view name() const override { return "VST3"; }

  // The folders VST3 names for 64-bit plugins on Windows, as its SDK's own host
  // searches them: the user's Programs\Common\VST3, then Common Files\VST3. Not the
  // host's own VST3 folder, since Modular installs no plugin of its own.
  std::vector<std::filesystem::path> folders() const override {
    const KNOWNFOLDERID* const known[] = {&FOLDERID_UserProgramFilesCommon,
                                          &FOLDERID_ProgramFilesCommon};
    std::vector<std::filesystem::path> found;
    for (const auto* id : known) {
      PWSTR folder = nullptr;
      if (SUCCEEDED(SHGetKnownFolderPath(*id, KF_FLAG_DONT_VERIFY, nullptr, &folder)))
        found.push_back(std::filesystem::path(folder) / "VST3");
      CoTaskMemFree(folder);
    }
    return found;
  }

  // A file or a folder named Name.vst3, as VST3 lays a bundle out either way.
  bool isBundle(const std::filesystem::path& path) const override {
    return _wcsicmp(path.extension().c_str(), L".vst3") == 0;
  }

  std::vector<PluginClass> classes(const std::filesystem::path& bundle) const override {
    Library library(bundle);
    std::vector<PluginClass> found;
    for (auto& [entry, described] : classesOf(library.factory(), bundlePath(bundle)))
      found.push_back(std::move(described));
    return found;
  }

  std::unique_ptr<PluginInstance> load(const std::filesystem::path& bundle,
                                       const std::string& classId,
                                       PluginHost& host) const override {
    return std::make_unique<Vst3Instance>(bundle, classId, host);
  }
};

} // namespace

const PluginFormat& vst3Format() {
  static const Vst3 format;
  return format;
}

} // namespace modular::nodes
