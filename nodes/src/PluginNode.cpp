#include "modular/nodes/PluginNode.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "modular/nodes/ValueRuns.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef MODULAR_PLUGIN_VST3
#include "Vst3Format.h"
#endif

namespace modular::nodes {

std::string describe(const PluginReference& reference) {
  std::string about = reference.vendor;
  if (!reference.version.empty())
    about += (about.empty() ? "" : " ") + reference.version;
  return about.empty() ? reference.name : reference.name + " (" + about + ")";
}

std::span<const PluginFormat* const> pluginFormats() {
#ifdef MODULAR_PLUGIN_VST3
  static const PluginFormat* const formats[] = {&vst3Format()};
  return formats;
#else
  return {};
#endif
}

void pumpPluginMessages() {
#ifdef _WIN32
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    if (message.message == WM_QUIT) { // the thread's own loop's to see, not ours
      PostQuitMessage(static_cast<int>(message.wParam));
      return;
    }
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
#endif
}

namespace {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

constexpr std::array<const char*, kInstrumentControlCount> kControlNames = {
    "sustain", "mod-wheel", "volume", "pan", "expression", "pitch-bend", "pressure"};
// Each control's resting value in its own units, which a non-number stands for.
constexpr std::array<double, kInstrumentControlCount> kResting = {0,   0, 100, 64,
                                                                   127, 0, 0};

// A control's value, in a soundfont instrument's units, as its MIDI controller's,
// normalized: a flag on from one half, 0 to 127 over 127, and a 14-bit bend whose
// centre is exactly 0.5.
double normalized(InstrumentControl control, float given) {
  const auto c = static_cast<std::size_t>(control);
  const double value = std::isnan(given) ? kResting[c] : given;
  switch (control) {
  case InstrumentControl::kSustain:
    return value >= 0.5 ? 1.0 : 0.0;
  case InstrumentControl::kPitchBend: {
    const double bend = std::clamp(value, -8192.0, 8191.0) + 8192;
    return bend <= 8192 ? bend / 16384 : 0.5 + (bend - 8192) / 16382;
  }
  default:
    return std::clamp(value, 0.0, 127.0) / 127;
  }
}

// Negative when version a is older than b, positive when newer: dotted parts compared
// as numbers where both are digits and as text otherwise, a missing part as "0".
int compareVersions(std::string_view a, std::string_view b) {
  const auto digits = [](std::string_view part) {
    return !part.empty() && std::all_of(part.begin(), part.end(), [](char c) {
      return c >= '0' && c <= '9';
    });
  };
  while (!a.empty() || !b.empty()) {
    const auto take = [](std::string_view& text) {
      const auto dot = text.find('.');
      std::string_view part = text.substr(0, dot);
      text = dot == std::string_view::npos ? std::string_view{} : text.substr(dot + 1);
      return part.empty() ? std::string_view("0") : part;
    };
    std::string_view x = take(a), y = take(b);
    if (digits(x) && digits(y)) {
      x.remove_prefix(std::min(x.find_first_not_of('0'), x.size() - 1));
      y.remove_prefix(std::min(y.find_first_not_of('0'), y.size() - 1));
      if (x.size() != y.size()) return x.size() < y.size() ? -1 : 1;
    }
    if (const int order = x.compare(y); order != 0) return order < 0 ? -1 : 1;
  }
  return 0;
}

} // namespace

// Values set by hand or edited in the plugin's own window that its processor has not
// heard yet, one slot per param, handed over at the start of the next block. Lock-free,
// since a plugin's window edits while its node processes.
struct PluginNode::Pending {
  explicit Pending(const std::vector<PluginParam>& params)
      : ids(params.size()), values(params.size()), flags(params.size()) {
    std::transform(params.begin(), params.end(), ids.begin(),
                   [](const PluginParam& param) { return param.id; });
    std::sort(ids.begin(), ids.end());
  }

  void put(PluginParamId id, double value) {
    const auto at = std::lower_bound(ids.begin(), ids.end(), id);
    if (at == ids.end() || *at != id) return;
    const auto i = static_cast<std::size_t>(at - ids.begin());
    values[i].store(value, std::memory_order_relaxed);
    flags[i].store(true, std::memory_order_release);
    any.store(true, std::memory_order_release);
  }

  template <class Take>
  void take(Take&& handOver) {
    if (!any.exchange(false, std::memory_order_acquire)) return;
    for (std::size_t i = 0; i < ids.size(); ++i)
      if (flags[i].exchange(false, std::memory_order_acquire))
        handOver(ids[i], values[i].load(std::memory_order_relaxed));
  }

  std::vector<PluginParamId> ids; // sorted
  std::vector<std::atomic<double>> values;
  std::vector<std::atomic<bool>> flags;
  std::atomic<bool> any{false};
};

class PluginNode::Host final : public PluginHost {
public:
  explicit Host(PluginNode& node) : node_(node) {}

  void edited(const PluginEdit& edit) override {
    if (edit.kind == PluginEdit::Kind::kBegin || edit.kind == PluginEdit::Kind::kValue)
      node_.touched_.store(edit.param);
    if (edit.kind == PluginEdit::Kind::kValue && node_.pending_)
      node_.pending_->put(edit.param, edit.value);
    if (node_.editHandler_) node_.editHandler_(edit);
  }

  void restartWanted() override { node_.restart_.store(true); }

private:
  PluginNode& node_;
};

PluginNode::PluginNode(Graph& graph, const PluginResolver& resolver, PluginSetup setup)
    : Node(graph), reference_(setup.reference), channels_(setup.channels),
      thread_(std::this_thread::get_id()), host_(std::make_unique<Host>(*this)) {
  if (channels_ != 1 && channels_ != 2)
    throw std::invalid_argument("plugin: a plugin node is mono or stereo");
  for (std::size_t i = 0; i < setup.paramInputs.size(); ++i)
    if (std::count(setup.paramInputs.begin(), setup.paramInputs.end(),
                   setup.paramInputs[i]) > 1)
      throw std::invalid_argument("plugin: a param has one value input at most");
  load(resolver, setup);
  if (!instance_) {
    if (!setup.kind)
      throw std::invalid_argument("plugin: " + trouble_ + ", so its kind must be given");
    kind_ = *setup.kind;
    kept_ = std::move(setup.state);
  }

  controls_.fill(kNoPort);
  if (kind_ == PluginKind::kInstrument) {
    midi_ = addInput(PortType::event(subtype::Midi), "midi");
    for (std::size_t c = 0; c < kInstrumentControlCount; ++c)
      controls_[c] = addInput(PortType::value(subtype::Float), kControlNames[c]);
  } else {
    in_ = addInput(PortType::audio(channels_), "in");
  }
  for (const auto id : setup.paramInputs) {
    const auto* param = findParam(id);
    declareParamInput(id, param ? param->name : "param " + std::to_string(id));
  }
  out_ = addOutput(PortType::audio(channels_), "out");
}

PluginNode::~PluginNode() {
  // The plugin goes before the host it tells its news to.
  if (instance_) instance_->stop();
  instance_.reset();
}

void PluginNode::load(const PluginResolver& resolver, const PluginSetup& setup) {
  const auto installed = resolver.find(reference_);
  if (!installed || !installed->format) {
    trouble_ = "cannot find " + describe(reference_);
    return;
  }
  const auto failed = [&](const std::string& reason) {
    instance_.reset();
    trouble_ = "cannot load " + describe(reference_) + ": " + reason;
  };
  try {
    instance_ = installed->format->load(installed->bundle, installed->classId, *host_);
    kind_ = setup.kind.value_or(instance_->loaded().kind);
    widths_ = instance_->arrange(kind_, channels_);
    if (!setup.state.empty()) instance_->setState(setup.state, reference_.classId);
    readParams();
  } catch (const std::invalid_argument& error) {
    failed(error.what());
    return;
  } catch (const std::exception&) {
    failed("it failed while loading");
    return;
  }
  // A newer version loads silently; an older one says so (N12). Either way the node
  // now names what is installed, which is what its state comes from.
  const PluginReference& found = instance_->loaded().reference;
  if (compareVersions(found.version, reference_.version) < 0 &&
      !reference_.version.empty())
    trouble_ = found.name + " is version " + found.version + " here, older than the " +
               reference_.version + " it was saved with";
  reference_ = found;
  latency_ = instance_->latency();
}

void PluginNode::readParams() {
  params_ = instance_->params();
  pending_ = std::make_unique<Pending>(params_);
}

const PluginParam* PluginNode::findParam(PluginParamId id) const {
  const auto at = std::find_if(params_.begin(), params_.end(),
                               [id](const PluginParam& param) { return param.id == id; });
  return at == params_.end() ? nullptr : &*at;
}

std::vector<PluginParam> PluginNode::params() const {
  std::vector<PluginParam> listed;
  std::copy_if(params_.begin(), params_.end(), std::back_inserter(listed),
               [](const PluginParam& param) { return param.automatable; });
  return listed;
}

std::optional<double> PluginNode::paramValue(PluginParamId id) const {
  if (instance_) {
    if (!findParam(id)) return std::nullopt;
    return instance_->paramValue(id);
  }
  const auto at = set_.find(id);
  return at == set_.end() ? std::nullopt : std::optional<double>(at->second);
}

std::string PluginNode::paramText(PluginParamId id, double value) const {
  if (!instance_ || !findParam(id)) return {};
  return instance_->paramText(id, value);
}

void PluginNode::setParam(PluginParamId id, double value) {
  if (std::isnan(value))
    throw std::invalid_argument("plugin: a param's value is a number");
  value = std::clamp(value, 0.0, 1.0);
  if (instance_) {
    if (!findParam(id))
      throw std::invalid_argument("plugin: " + reference_.name + " has no param " +
                                  std::to_string(id));
    instance_->setParamValue(id, value);
    pending_->put(id, value);
  }
  set_[id] = value;
}

std::optional<PluginParamId> PluginNode::lastTouched() const {
  const auto id = touched_.load();
  if (id < 0) return std::nullopt;
  return static_cast<PluginParamId>(id);
}

std::optional<PluginParamId> PluginNode::bypassParam() const {
  for (const auto& param : params_)
    if (param.bypass) return param.id;
  return std::nullopt;
}

PortId PluginNode::declareParamInput(PluginParamId id, std::string name) {
  const PortId port = addInput(PortType::value(subtype::Float), std::move(name));
  paramPorts_[port] = id;
  paramIns_.push_back(port);
  return port;
}

PortId PluginNode::addParamInput(PluginParamId id) {
  if (!instance_) throw std::invalid_argument("plugin: " + trouble_);
  const auto* param = findParam(id);
  if (!param)
    throw std::invalid_argument("plugin: " + reference_.name + " has no param " +
                                std::to_string(id));
  if (paramInput(id) != kNoPort)
    throw std::invalid_argument("plugin: " + param->name + " already has an input");
  return declareParamInput(id, param->name);
}

PortId PluginNode::paramInput(PluginParamId id) const {
  for (const auto port : paramIns_)
    if (paramPorts_.at(port) == id) return port;
  return kNoPort;
}

std::optional<PluginParamId> PluginNode::paramOf(PortId port) const {
  if (std::find(paramIns_.begin(), paramIns_.end(), port) == paramIns_.end())
    return std::nullopt;
  return paramPorts_.at(port);
}

std::vector<PluginParamId> PluginNode::paramInputs() const {
  std::vector<PluginParamId> ids;
  for (const auto port : paramIns_) ids.push_back(paramPorts_.at(port));
  return ids;
}

void PluginNode::listParamInputs() {
  paramIns_.clear();
  for (const auto& port : inputs())
    if (paramPorts_.contains(port.id)) paramIns_.push_back(port.id);
}

void PluginNode::portRemoved(PortId) { listParamInputs(); }
void PluginNode::portRestored(PortId) { listParamInputs(); }

std::vector<std::uint8_t> PluginNode::state() const {
  return instance_ ? instance_->state() : kept_;
}

void PluginNode::setState(std::span<const std::uint8_t> state) {
  if (!instance_) throw std::invalid_argument("plugin: " + trouble_);
  try {
    instance_->setState(state, reference_.classId);
  } catch (const std::invalid_argument& error) {
    throw std::invalid_argument("plugin: cannot set the state of " +
                                describe(reference_) + ": " + error.what());
  }
}

void PluginNode::onEdit(std::function<void(const PluginEdit&)> handler) {
  editHandler_ = std::move(handler);
}

std::unique_ptr<PluginEditor> PluginNode::openEditor(void* parent) {
  return instance_ ? instance_->openEditor(parent) : nullptr;
}

std::uint64_t PluginNode::droppedEvents() const {
  return instance_ ? instance_->dropped() : 0;
}

void PluginNode::refuse(std::string reason) {
  std::lock_guard lock(refusalMutex_);
  refusal_ = std::move(reason);
}

void PluginNode::restart() {
  restart_ = false;
  if (!instance_) return;
  const bool running = active_;
  active_ = false;
  instance_->stop();
  try {
    widths_ = instance_->arrange(kind_, channels_);
    readParams();
  } catch (const std::invalid_argument& error) {
    refuse(error.what());
    return;
  }
  if (running) start(info_);
  latency_ = instance_->latency();
}

void PluginNode::prepare(const PrepareInfo& info) {
  active_ = false;
  failed_ = false;
  info_ = info;
  refuse({});
  if (!instance_) return;
  if (std::this_thread::get_id() != thread_) {
    refuse("was prepared on another thread than the one that made it");
    return;
  }
  const auto before = latency_.load();
  start(info);
  // A plugin may know its latency only once set up for the rate: a client that
  // compiled with the old one is asked to restart and compile again.
  if (latency_.load() != before) restart_ = true;
}

void PluginNode::start(const PrepareInfo& info) {
  sizeBuffers(info.maxBlockFrames);
  forgetValues();
  if (const auto refused = instance_->start(info)) {
    refuse(*refused);
    return;
  }
  latency_ = instance_->latency();
  active_ = true;
}

void PluginNode::release() noexcept {
  if (!active_) return;
  instance_->stop();
  active_ = false;
}

void PluginNode::portsChanged(const PrepareInfo&) { forgetValues(); }

void PluginNode::sizeBuffers(std::uint32_t frames) {
  inBuffer_.assign(static_cast<std::size_t>(widths_.in) * frames, 0.0f);
  inChannels_.resize(widths_.in);
  for (std::uint32_t c = 0; c < widths_.in; ++c)
    inChannels_[c] = inBuffer_.data() + static_cast<std::size_t>(c) * frames;
  const auto outs = widths_.out == channels_ ? 0 : widths_.out;
  outBuffer_.assign(static_cast<std::size_t>(outs) * frames, 0.0f);
  outChannels_.resize(outs);
  for (std::uint32_t c = 0; c < outs; ++c)
    outChannels_[c] = outBuffer_.data() + static_cast<std::size_t>(c) * frames;
}

// Every wired input sends its value again at the next block's first frame.
void PluginNode::forgetValues() {
  sent_.assign(kInstrumentControlCount + paramIns_.size(), kNone);
  valuePorts_.reserve(sent_.size());
}

void PluginNode::steps(const ProcessContext& ctx) {
  // The node acts on an input that carries a value: one with nothing wired to it
  // carries none, and leaves its param as it is.
  const auto wired = [&](PortId port) {
    return port != kNoPort && !ctx.valueIn(port).bytesAt(0).empty();
  };
  valuePorts_.clear();
  for (std::size_t c = 0; c < kInstrumentControlCount; ++c)
    if (wired(controls_[c])) valuePorts_.push_back(controls_[c]);
    else sent_[c] = kNone;
  for (std::size_t k = 0; k < paramIns_.size(); ++k)
    if (wired(paramIns_[k])) valuePorts_.push_back(paramIns_[k]);
    else sent_[kInstrumentControlCount + k] = kNone;
  if (valuePorts_.empty()) return;
  forEachRun(ctx, std::span<const PortId>(valuePorts_), [&](std::uint32_t from,
                                                             std::uint32_t) {
    for (std::size_t c = 0; c < kInstrumentControlCount; ++c) {
      if (!wired(controls_[c])) continue;
      const auto control = static_cast<InstrumentControl>(c);
      const double value =
          normalized(control, ctx.valueIn(controls_[c]).valueAt<float>(from));
      if (value == sent_[c]) continue;
      const double before = std::isnan(sent_[c]) ? value : sent_[c];
      instance_->controlStep(control, from, before, value);
      sent_[c] = value;
    }
    for (std::size_t k = 0; k < paramIns_.size(); ++k) {
      if (!wired(paramIns_[k])) continue;
      const float given = ctx.valueIn(paramIns_[k]).valueAt<float>(from);
      const double value = std::isnan(given) ? 0.0 : std::clamp<double>(given, 0.0, 1.0);
      double& sent = sent_[kInstrumentControlCount + k];
      if (value == sent) continue;
      instance_->paramStep(paramPorts_.at(paramIns_[k]), from,
                           std::isnan(sent) ? value : sent, value);
      sent = value;
    }
  });
}

void PluginNode::process(ProcessContext& ctx) {
  if (!active_ || failed_.load(std::memory_order_relaxed)) {
    inert(ctx);
    return;
  }
  const std::uint32_t frames = ctx.numFrames();
  instance_->beginBlock();
  pending_->take([&](PluginParamId id, double value) {
    instance_->paramStep(id, 0, value, value);
  });
  steps(ctx);
  if (midi_ != kNoPort)
    for (const Event& event : ctx.eventsIn(midi_)) {
      const auto message = event.as<MidiMsg>();
      const auto kind = message.status & 0xf0;
      // Controllers, pressure, the bend and program changes reach it no other way
      // than through the control inputs.
      const bool note = kind == 0x80 || kind == 0x90 || kind == 0xa0;
      if (message.isValidChannelMessage() && note)
        instance_->note(event.offset, message);
    }

  if (in_ != kNoPort && widths_.in > 0) {
    const ConstAudioView in = ctx.audioIn(in_);
    for (std::uint32_t c = 0; c < widths_.in; ++c) {
      float* to = inChannels_[c];
      if (widths_.in == 1 && channels_ > 1) { // a mono plugin hears the average
        for (std::uint32_t i = 0; i < frames; ++i) {
          double sum = 0;
          for (std::uint32_t k = 0; k < channels_; ++k) sum += in.channels[k][i];
          to[i] = static_cast<float>(sum / channels_);
        }
      } else {
        std::copy_n(in.channels[std::min(c, channels_ - 1)], frames, to);
      }
    }
  }
  const AudioView out = ctx.audioOut(out_);
  const bool direct = widths_.out == channels_;
  const std::span<float* const> outs =
      direct ? std::span<float* const>(out.channels, channels_)
             : std::span<float* const>(outChannels_.data(), outChannels_.size());
  if (!instance_->process(frames, ctx.blockStartFrame(),
                          std::span<float* const>(inChannels_.data(), inChannels_.size()),
                          outs)) {
    failed_ = true; // for the rest of the run, which goes on
    inert(ctx);
    return;
  }
  if (direct) return;
  for (std::uint32_t c = 0; c < channels_; ++c) {
    if (widths_.out == 1) { // a mono plugin is heard on every channel
      std::copy_n(outChannels_[0], frames, out.channels[c]);
    } else if (channels_ == 1) {
      for (std::uint32_t i = 0; i < frames; ++i) {
        double sum = 0;
        for (std::uint32_t k = 0; k < widths_.out; ++k) sum += outChannels_[k][i];
        out.channels[c][i] = static_cast<float>(sum / widths_.out);
      }
    } else if (c < widths_.out) {
      std::copy_n(outChannels_[c], frames, out.channels[c]);
    } else {
      std::fill_n(out.channels[c], frames, 0.0f);
    }
  }
}

// What a node does with no plugin to run: an instrument plays silence and an effect
// passes its input through.
void PluginNode::inert(ProcessContext& ctx) const {
  const AudioView out = ctx.audioOut(out_);
  const std::uint32_t frames = ctx.numFrames();
  for (std::uint32_t c = 0; c < out.numChannels; ++c)
    if (in_ != kNoPort)
      std::copy_n(ctx.audioIn(in_).channels[c], frames, out.channels[c]);
    else
      std::fill_n(out.channels[c], frames, 0.0f);
}

std::vector<std::string> PluginNode::warnings() const {
  std::vector<std::string> said;
  if (!trouble_.empty()) said.push_back(trouble_);
  const std::string inert =
      kind_ == PluginKind::kInstrument ? "it is silent" : "its input passes through";
  {
    std::lock_guard lock(refusalMutex_);
    if (!refusal_.empty())
      said.push_back(reference_.name + " " + refusal_ + "; " + inert);
  }
  if (failed_.load())
    said.push_back(reference_.name + " failed while processing; " + inert);
  return said;
}

} // namespace modular::nodes
