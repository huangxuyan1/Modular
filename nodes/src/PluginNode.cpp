#include "modular/nodes/PluginNode.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/ValueRuns.h"

namespace modular::nodes {

namespace {

// A plugin instrument takes a soundfont instrument's controls, in the same order.
static_assert(kInstrumentControlCount == SoundFontNode::kControlCount);
static_assert(static_cast<int>(InstrumentControl::kSustain) ==
              static_cast<int>(SoundFontNode::Control::kSustain));
static_assert(static_cast<int>(InstrumentControl::kPitchBend) ==
              static_cast<int>(SoundFontNode::Control::kPitchBend));
static_assert(static_cast<int>(InstrumentControl::kPressure) ==
              static_cast<int>(SoundFontNode::Control::kPressure));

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

// The average of `count` channels at a frame, in double.
float average(const float* const* channels, std::uint32_t count, std::uint32_t frame) {
  double sum = 0;
  for (std::uint32_t c = 0; c < count; ++c) sum += channels[c][frame];
  return static_cast<float>(sum / count);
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
  void edited(const PluginEdit& edit) override { node_.edited(edit, true); }
  void restartWanted() override { node_.restart_.store(true); }

private:
  PluginNode& node_;
};

void PluginNode::edited(const PluginEdit& edit, bool byPlugin) {
  if (edit.kind == PluginEdit::Kind::kBegin || edit.kind == PluginEdit::Kind::kValue)
    touched_.store(edit.param);
  if (edit.kind == PluginEdit::Kind::kValue && pending_)
    pending_->put(edit.param, edit.value);
  {
    std::lock_guard lock(underWayMutex_);
    const auto at = std::find(underWay_.begin(), underWay_.end(), edit.param);
    if (edit.kind == PluginEdit::Kind::kBegin && byPlugin && at == underWay_.end())
      underWay_.push_back(edit.param);
    else if (edit.kind == PluginEdit::Kind::kEnd && at != underWay_.end())
      underWay_.erase(at);
  }
  if (editHandler_) editHandler_(edit);
}

std::vector<PluginParamId> PluginNode::editsUnderWay() const {
  std::lock_guard lock(underWayMutex_);
  return underWay_;
}

double PluginNode::checkedValue(double value) {
  if (std::isnan(value))
    throw std::invalid_argument("plugin: a param's value is a number");
  return std::clamp(value, 0.0, 1.0);
}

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
    keptState_ = std::move(setup.state);
    keptSheet_ = std::move(setup.sheet);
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
  // A node not loaded takes the given kind; one whose plugin loaded but then failed
  // also knows the plugin's own.
  std::optional<PluginKind> kind = setup.kind;
  const auto failed = [&](const std::string& trouble) {
    instance_.reset();
    params_.clear();
    pending_.reset();
    trouble_ = trouble;
    if (!kind)
      throw std::invalid_argument("plugin: " + trouble_ + ", so its kind must be given");
    kind_ = *kind;
  };
  const auto installed = resolver.find(reference_);
  if (!installed || !installed->format)
    return failed("cannot find " + describe(reference_));
  const std::string cannot = "cannot load " + describe(reference_) + ": ";
  try {
    instance_ = installed->format->load(installed->bundle, installed->classId, *host_);
    kind = kind_ = setup.kind.value_or(instance_->loaded().kind);
    widths_ = instance_->arrange(kind_, channels_);
    if (!setup.state.empty()) instance_->setState(setup.state, reference_.classId);
    readParams();
  } catch (const std::invalid_argument& error) {
    return failed(cannot + error.what());
  } catch (const std::exception&) {
    return failed(cannot + "it failed while loading");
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

// Between blocks only. A value not yet handed over is kept for the next block.
void PluginNode::readParams() {
  params_ = instance_->params();
  auto pending = std::make_unique<Pending>(params_);
  if (pending_)
    pending_->take([&](PluginParamId id, double value) { pending->put(id, value); });
  pending_ = std::move(pending);
}

const PluginParam* PluginNode::findParam(PluginParamId id) const {
  const auto at = std::find_if(params_.begin(), params_.end(),
                               [id](const PluginParam& param) { return param.id == id; });
  return at == params_.end() ? nullptr : &*at;
}

const PluginParam& PluginNode::requireParam(PluginParamId id) const {
  if (const auto* param = findParam(id)) return *param;
  throw std::invalid_argument("plugin: " + reference_.name + " has no param " +
                              std::to_string(id));
}

void PluginNode::requireLoaded() const {
  if (!instance_) throw std::invalid_argument("plugin: " + trouble_);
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
  const auto at = setValues_.find(id);
  return at == setValues_.end() ? std::nullopt : std::optional<double>(at->second);
}

std::string PluginNode::paramText(PluginParamId id, double value) const {
  if (!instance_ || !findParam(id)) return {};
  return instance_->paramText(id, value);
}

void PluginNode::setParam(PluginParamId id, double value) {
  value = checkedValue(value);
  if (instance_) {
    requireParam(id);
    instance_->setParamValue(id, value);
    pending_->put(id, value);
  }
  setValues_[id] = value;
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
  requireLoaded();
  const PluginParam& param = requireParam(id);
  if (paramInput(id) != kNoPort)
    throw std::invalid_argument("plugin: " + param.name + " already has an input");
  return declareParamInput(id, param.name);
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
  if (!instance_) return keptState_;
  try {
    return instance_->state();
  } catch (const std::invalid_argument& error) {
    throw std::invalid_argument("plugin: cannot read the state of " +
                                describe(reference_) + ": " + error.what());
  }
}

void PluginNode::setState(std::span<const std::uint8_t> state) {
  requireLoaded();
  try {
    instance_->setState(state, reference_.classId);
  } catch (const std::invalid_argument& error) {
    throw std::invalid_argument("plugin: cannot set the state of " +
                                describe(reference_) + ": " + error.what());
  }
}

SoundSheet PluginNode::sheet() const {
  if (!instance_) return keptSheet_;
  SoundSheet sheet{instance_->presetName(), {}};
  for (const auto& param : params()) {
    const double value = instance_->paramValue(param.id);
    if (value != param.defaultValue)
      sheet.moved.push_back(
          {param.id, param.name, value, instance_->paramText(param.id, value)});
  }
  return sheet;
}

void PluginNode::onEdit(std::function<void(const PluginEdit&)> handler) {
  editHandler_ = std::move(handler);
}

std::unique_ptr<PluginOwnWindow> PluginNode::openOwnWindow(void* parent) {
  return instance_ ? instance_->openOwnWindow(parent) : nullptr;
}

// What a plugin does when a param in its own window moves: its window's side takes the
// value, then the host hears the edit, which hands the value to the processor. An end
// is never refused, so a gesture whose param a restart took away still ends.
void PluginNode::edit(PluginEdit edit) {
  requireLoaded();
  if (edit.kind == PluginEdit::Kind::kBegin || edit.kind == PluginEdit::Kind::kValue)
    requireParam(edit.param);
  if (edit.kind == PluginEdit::Kind::kValue) {
    edit.value = checkedValue(edit.value);
    instance_->setParamValue(edit.param, edit.value);
  }
  edited(edit, false);
}

std::uint64_t PluginNode::droppedEvents() const {
  return instance_ ? instance_->dropped() : 0;
}

void PluginNode::setRefusal(std::string reason) {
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
    setRefusal(std::string("could not be set up again: ") + error.what());
    return;
  }
  if (running) start(info_);
  latency_ = instance_->latency();
}

void PluginNode::prepare(const PrepareInfo& info) {
  active_ = false;
  failed_ = false;
  info_ = info;
  setRefusal({});
  if (!instance_) return;
  if (std::this_thread::get_id() != thread_) {
    setRefusal("was prepared on another thread than the one that made it");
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
    setRefusal(*refused);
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
        for (std::uint32_t i = 0; i < frames; ++i)
          to[i] = average(in.channels, channels_, i);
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
      for (std::uint32_t i = 0; i < frames; ++i)
        out.channels[c][i] = average(outChannels_.data(), widths_.out, i);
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
