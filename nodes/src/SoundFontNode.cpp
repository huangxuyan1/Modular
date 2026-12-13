#include "modular/nodes/SoundFontNode.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <stdexcept>

#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/ValueRamp.h"
#include "SoundFontMaths.h"

namespace modular::nodes {
namespace {

namespace maths = soundfont_maths;

constexpr double kPi = std::numbers::pi;
// A voice has ended once its envelope has fallen this far below its peak.
constexpr double kFloorDb = 96;
// A voice taken for a new note, or ended by its exclusive class, ramps
// linearly to zero over this long, SFZ's off_mode=fast, so ending it does not
// click (map ticket 06, D5; map ticket 09, D8).
constexpr double kFadeSeconds = 0.006;

using Modulator = SoundFont::Modulator;
using Control = SoundFontNode::Control;

// Each control's input name, in Control's order.
constexpr const char* kControlNames[SoundFontNode::kControlCount] = {
    "sustain", "mod-wheel", "volume", "pan", "expression", "pitch-bend", "pressure"};

// The controllers: the controls a modulator's source can read, which is every
// one but the pedal, a flag read as the mixer's are. The node keeps each by
// its value in this order, and a set of them as a bit each in this order.
constexpr Control kControllers[] = {Control::kModWheel,  Control::kVolume,
                                    Control::kPan,       Control::kExpression,
                                    Control::kPitchBend, Control::kPressure};
using Controllers = std::array<double, std::size(kControllers)>;
static_assert(std::size(kControllers) + 1 == SoundFontNode::kControlCount);

// A controller's place in that order: the pedal comes before them all.
constexpr std::size_t controllerOf(Control control) {
  return static_cast<std::size_t>(control) - 1;
}

// The range each controller's input is held within and the value it rests
// at, General MIDI's power-on value, in the controllers' order.
struct ControllerRange {
  double low, high, rest;
};
constexpr ControllerRange kControllerRanges[std::size(kControllers)] = {
    {0, 127, 0}, {0, 127, 100}, {0, 127, 64}, {0, 127, 127}, {-8192, 8191, 0},
    {0, 127, 0}};

// The pitch wheel is kept as a modulator's source reads it, counted from 0 to
// 16383: its input's 0 is the centre, 8192.
constexpr double kWheelCentre = 8192;

// General MIDI's power-on values, which a node without control inputs holds
// for good.
constexpr Controllers kPowerOn = [] {
  Controllers values{};
  for (std::size_t i = 0; i < values.size(); ++i) values[i] = kControllerRanges[i].rest;
  values[controllerOf(Control::kPitchBend)] += kWheelCentre;
  return values;
}();

// The specification's default modulators (section 8.4) that move what the
// node plays, as map ticket 09's D2 reads them. Velocity to cutoff has no
// velocity switch, so a softer note is never brighter. Each reads its
// controller as mapped() finds it: on a node without control inputs at
// General MIDI's power-on value, where only CC7's adds anything, a constant
// 4.2 dB. The defaults to the effects sends are left out, since the node has
// none. CC7 comes before velocity, so a note's attenuation sums in ticket
// 02's order, to the same bits.
//
// CC10's amount is 500, FluidSynth's reading of section 8.4.6. The
// specification's 1000 tenths of a percent, on a source that runs from -1 to
// 1, would reach each side at a quarter of the controller's travel; 500 puts
// 0 on the left, 64 in the centre and 127 just short of the right, as General
// MIDI pans.
constexpr Modulator kDefaultModulators[] = {
    {0x0587, SoundFont::kInitialAttenuation, 960, 0, 0}, // CC7, channel volume
    {0x0502, SoundFont::kInitialAttenuation, 960, 0, 0}, // note-on velocity
    {0x0102, SoundFont::kInitialFilterFc, -2400, 0, 0},  // note-on velocity
    {0x000d, SoundFont::kVibLfoToPitch, 50, 0, 0},       // channel pressure
    {0x0081, SoundFont::kVibLfoToPitch, 50, 0, 0},       // CC1, the modulation wheel
    {0x028a, SoundFont::kPan, 500, 0, 0},                // CC10, pan
    {0x058b, SoundFont::kInitialAttenuation, 960, 0, 0}, // CC11, expression
};

// The pitch wheel's default modulator (section 8.4.10): 12700 cents, bipolar,
// scaled by the wheel's sensitivity, to the pitch itself. That is no
// generator, so its destination here is a number past every generator's,
// which the reader keeps for no file's modulator. A node with control inputs
// plays it; with the wheel centred it adds nothing, so a node without them
// leaves it out.
constexpr std::uint16_t kPitchItself = SoundFont::kGeneratorCount;
constexpr Modulator kPitchWheelModulator{0x020e, kPitchItself, 12700, 0x0010, 0};

// A file's instrument modulator replaces a default one with its source,
// destination and transform, whatever their amount sources. The leniency is
// map ticket 09's D2: it lets FluidR3's amount-0 modulators, whose amount
// source is a velocity switch, switch the default velocity-to-cutoff off.
bool replaces(const Modulator& modulator, const Modulator& fallback) {
  return modulator.source == fallback.source &&
         modulator.destination == fallback.destination &&
         modulator.transform == fallback.transform;
}

// A source's value on its curve, as a fraction. A modulator divides its amount
// by the denominators before it multiplies by the numerators, so the default
// modulators come out exactly as ticket 02 computed them: -400 log10(v / 127)
// centibels and -2400 (128 - v) / 128 cents.
struct Fraction {
  double numerator = 1, denominator = 1;
};

// How far a level of `fraction` lies below full, as centibels of the curves'
// 960: the specification's concave curve at 1 - fraction, and its convex
// curve's complement at fraction. Each curve ends at 1, so it is capped there.
double belowFull(double fraction) {
  return fraction > 0 ? std::min(960.0, -400 * maths::log10(fraction)) : 960;
}

// Which of `controllers` a source reads, if any: the mod wheel, CC1, the
// channel volume, CC7, pan, CC10, and expression, CC11, among the MIDI
// controllers, and channel pressure and the pitch wheel among the general
// ones. Every other controller is held at 0, the sustain pedal included.
const double* followed(std::uint16_t source, const Controllers& controllers) {
  const int index = source & 0x7f;
  const auto at = [&](Control control) { return &controllers[controllerOf(control)]; };
  if ((source & 0x80) != 0) {
    if (index == 1) return at(Control::kModWheel);
    if (index == 7) return at(Control::kVolume);
    if (index == 10) return at(Control::kPan);
    if (index == 11) return at(Control::kExpression);
    return nullptr;
  }
  if (index == 13) return at(Control::kPressure);
  if (index == 14) return at(Control::kPitchBend);
  return nullptr;
}

// The controllers a modulator reads through either source, a bit each.
std::uint8_t readBy(const Modulator& modulator) {
  constexpr Controllers none{};
  std::uint8_t bits = 0;
  for (const auto source : {modulator.source, modulator.amountSource})
    if (const double* value = followed(source, none))
      bits = static_cast<std::uint8_t>(bits | (1u << (value - none.data())));
  return bits;
}

// A source's value for a note (section 8.2.1). No controller is the constant
// 1. The note's velocity and key are the zone's. The six controllers a node
// can follow are as `controllers` has them, on a node without control inputs
// General MIDI's power-on values: CC7 at 100, CC10 at 64, CC11 at 127 and the
// pitch wheel centred. The wheel's sensitivity is 2 semitones and every other
// controller is 0.
//
// A linear or switch source is normalized by its range, 128 values or the
// pitch wheel's 16384, as FluidSynth and ticket 02's velocity to cutoff do, so
// a centred controller is exactly half. A unipolar concave or convex curve
// runs over the controller's values from 0 to its top, 127, so the top gives
// 1, as ticket 02's velocity to attenuation does. A bipolar one runs from the
// centre out each way, its distance from the centre over half the range.
//
// A controller's value need not be whole. Every step below is exact for a
// whole one, so a controller at a whole value gives the bits it gave when
// these were integers.
Fraction mapped(std::uint16_t source, int key, int velocity,
                const Controllers& controllers) {
  const int index = source & 0x7f;
  const bool controller = (source & 0x80) != 0;
  if (!controller && index == 0) return {};
  double value = 0, range = 128;
  if (const double* moved = followed(source, controllers)) value = *moved;
  else if (controller) value = 0;
  else if (index == 2) value = velocity;
  else if (index == 3) value = key;
  else if (index == 16) value = 2; // the pitch wheel's sensitivity
  if (!controller && index == 14) range = 16384; // the pitch wheel
  const bool down = (source & 0x100) != 0, bipolar = (source & 0x200) != 0;
  const int type = source >> 10;
  if (type == 0) { // linear
    if (bipolar) return {down ? range - 2 * value : 2 * value - range, range};
    return {down ? range - value : value, range};
  }
  if (type == 3) { // switch, on from half the range
    const bool on = (2 * value >= range) != down;
    return {on ? 1.0 : bipolar ? -1.0 : 0.0, 1};
  }
  const bool convex = type == 2; // else concave
  if (!bipolar) {
    const double top = range - 1;
    const double position = down ? top - value : value;
    return {convex ? 960 - belowFull(position / top)
                   : belowFull((top - position) / top),
            960};
  }
  // Twice the distance from the centre, so over the range it is the distance
  // over half the range.
  const double distance = std::abs(2 * value - range);
  const double centibels = convex ? 960 - belowFull(distance / range)
                                  : belowFull((range - distance) / range);
  const bool upper = (2 * value > range) != down;
  return {upper ? centibels : -centibels, 960};
}

// A modulator's output for a note: its amount times its source and its
// amount source, each on its curve, through its transform (0 linear, 2 the
// absolute value).
double output(const Modulator& modulator, int key, int velocity,
              const Controllers& controllers) {
  const auto source = mapped(modulator.source, key, velocity, controllers);
  const auto amount = mapped(modulator.amountSource, key, velocity, controllers);
  const double result = modulator.amount / (source.denominator * amount.denominator) *
                        source.numerator * amount.numerator;
  return modulator.transform == 2 ? std::abs(result) : result;
}

double seconds(double timecents) { return maths::exp2(timecents / 1200.0); }

std::uint64_t frames(double timecents, double rate) {
  return static_cast<std::uint64_t>(std::llround(seconds(timecents) * rate));
}

// Absolute cents, in which 6900 is 440 Hz, as hertz.
double hertz(double cents) { return 440 * maths::exp2((cents - 6900) / 1200); }

bool matches(const SoundFont::Zone& zone, std::uint8_t key, std::uint8_t velocity) {
  return key >= zone.keyLow && key <= zone.keyHigh && velocity >= zone.velocityLow &&
         velocity <= zone.velocityHigh;
}

// The keys whose notes the node counts: 16 channels of 128 keys.
constexpr std::size_t kKeysPerChannel = 128;
constexpr std::size_t kKeys = 16 * kKeysPerChannel;

// A key's place among the counts of its notes. The key is a MIDI data byte,
// below 128.
std::size_t keyIndex(std::uint8_t channel, std::uint8_t key) {
  return channel * kKeysPerChannel + key;
}

} // namespace

SoundFontNode::SoundFontNode(Graph& graph, Controls controls)
    : Node(graph), controls_(controls) {
  midi_ = addInput(PortType::event(subtype::Midi), "midi");
  if (hasControlInputs())
    for (std::size_t i = 0; i < kControlCount; ++i)
      control_ins_[i] = addInput(PortType::value(subtype::Float), kControlNames[i]);
  out_ = addOutput(PortType::audio(2), "out");
}

SoundFontNode::SoundFontNode(Graph& graph, SoundFont soundFont, Controls controls)
    : SoundFontNode(graph, controls) {
  adopt(std::move(soundFont));
}

void SoundFontNode::load(std::span<const std::uint8_t> bytes) {
  adopt(SoundFont::parse(bytes));
  link_.reset();
}

void SoundFontNode::load(const std::filesystem::path& path) {
  adopt(SoundFont::read(path));
  link_.reset();
}

void SoundFontNode::loadLinked(std::filesystem::path file,
                               std::span<const std::uint8_t> bytes) {
  loadLinked(std::move(file), SoundFont::parse(bytes));
}

void SoundFontNode::loadLinked(std::filesystem::path file, SoundFont soundFont) {
  adopt(std::move(soundFont));
  link_ = Link{std::move(file), {}};
}

void SoundFontNode::restoreLink(std::filesystem::path file,
                                std::optional<std::span<const std::uint8_t>> bytes,
                                std::uint16_t bank, std::uint16_t program) {
  const SoundFont::PresetNumber preset{bank, program};
  // The file's name as a warning spells it: UTF-8, with forward slashes.
  const auto spelled = file.generic_u8string();
  const std::string name(spelled.begin(), spelled.end());
  std::string trouble;
  if (!bytes) {
    trouble = "soundfont: cannot find " + name;
  } else {
    try {
      auto soundFont = SoundFont::parse(*bytes);
      auto selection = prepareSelection(soundFont.zones(preset));
      sound_font_ = std::move(soundFont);
      select(preset, std::move(selection));
      link_ = Link{std::move(file), {}};
      return;
    } catch (const std::invalid_argument& error) {
      // The reader's own message, "soundfont: truncated chunk", without its
      // context, which the warning already gives.
      std::string why = error.what();
      const std::string context = "soundfont: ";
      if (why.rfind(context, 0) == 0) why.erase(0, context.size());
      trouble = "soundfont: cannot use " + name + ": " + why;
    }
  }
  // Nothing to play: no file and no zones, so prepare() sizes an idle pool and
  // every note-on matches nothing.
  sound_font_.reset();
  select(preset, Selection{{}, 0});
  link_ = Link{std::move(file), std::move(trouble)};
}

std::vector<std::string> SoundFontNode::warnings() const {
  if (!link_ || link_->trouble.empty()) return {};
  return {link_->trouble};
}

void SoundFontNode::adopt(SoundFont soundFont) {
  const auto preset = soundFont.lowestPreset();
  auto selection = prepareSelection(soundFont.zones(preset));
  // Finish all selection work before replacing the bank its zones address.
  // Moving into an existing bank and committing the selection cannot throw.
  static_assert(noexcept(*sound_font_ = std::move(soundFont)));
  if (sound_font_) *sound_font_ = std::move(soundFont);
  else sound_font_.emplace(std::move(soundFont));
  select(preset, std::move(selection));
}

void SoundFontNode::setPreset(std::uint16_t bank, std::uint16_t program) {
  if (!ready()) throw std::invalid_argument("soundfont: load a soundfont first");
  const SoundFont::PresetNumber preset{bank, program};
  select(preset, prepareSelection(sound_font_->zones(preset)));
}

void SoundFontNode::setVoiceLimit(std::uint32_t limit) {
  if (limit < 1 || limit > 65535)
    throw std::invalid_argument("soundfont: voice limit must be 1 to 65535");
  voice_limit_ = limit;
}

SoundFontNode::Selection SoundFontNode::prepareSelection(
    std::vector<SoundFont::Zone> zones) const {
  // The most zones any one key and velocity match: the voices one note starts.
  // Zones match boxes of keys and velocities, and where most boxes meet they
  // all hold the highest low key and the highest low velocity among them. So
  // only those corners are counted, not all 128 keys by 127 velocities: a big
  // preset would take milliseconds every time it is chosen.
  std::vector<std::uint8_t> keys, velocities{1};
  for (const auto& zone : zones) {
    if (zone.keyLow < 128) keys.push_back(zone.keyLow);
    if (zone.velocityLow > 1 && zone.velocityLow < 128)
      velocities.push_back(zone.velocityLow);
  }
  for (auto* corners : {&keys, &velocities}) {
    std::sort(corners->begin(), corners->end());
    corners->erase(std::unique(corners->begin(), corners->end()), corners->end());
  }
  std::uint32_t most = 0;
  for (const auto key : keys)
    for (const auto velocity : velocities) {
      std::uint32_t count = 0;
      for (const auto& zone : zones) count += matches(zone, key, velocity) ? 1 : 0;
      most = std::max(most, count);
    }
  std::vector<PlayedZone> played;
  played.reserve(zones.size());
  for (auto& zone : zones) {
    // Keep the surviving defaults first, in ticket 02's order, then the
    // instrument modulators. Preset modulators add to these, not replace them.
    std::vector<Modulator> modulators;
    for (const auto& fallback : kDefaultModulators)
      if (std::none_of(zone.instrumentModulators.begin(), zone.instrumentModulators.end(),
                       [&](const Modulator& m) { return replaces(m, fallback); }))
        modulators.push_back(fallback);
    modulators.insert(modulators.end(), zone.instrumentModulators.begin(),
                      zone.instrumentModulators.end());
    for (const auto& presetModulator : zone.presetModulators) {
      const auto same = std::find_if(modulators.begin(), modulators.end(),
                                     [&](const Modulator& m) {
        return m.identicalTo(presetModulator);
      });
      // Combine identical amounts before evaluating the transform, so a
      // positive and a negative amount can cancel even with absolute value.
      if (same != modulators.end()) same->amount += presetModulator.amount;
      else modulators.push_back(presetModulator);
    }
    if (hasControlInputs()) modulators.push_back(kPitchWheelModulator);
    std::uint8_t reads = 0;
    for (const auto& modulator : modulators)
      reads = static_cast<std::uint8_t>(reads | readBy(modulator));
    played.push_back({std::move(zone), std::move(modulators), reads});
  }
  return {std::move(played), most};
}

void SoundFontNode::select(SoundFont::PresetNumber preset, Selection&& selection) noexcept {
  preset_ = preset;
  zones_ = std::move(selection.zones);
  voices_per_note_ = selection.voicesPerNote;
  ++selections_;
}

void SoundFontNode::prepare(const PrepareInfo& info) {
  // A node never given a file is an authoring mistake. A linked node whose
  // file cannot be played prepares and renders silence (ADR-0007).
  if (!ready() && !linked())
    throw std::invalid_argument("soundfont: load a soundfont first");
  const double rate = info.sampleRate;
  if (!std::isfinite(rate) || rate <= 0)
    throw std::invalid_argument("soundfont: invalid sample rate");
  if (voice_limit_ < voices_per_note_)
    throw std::invalid_argument(
        "soundfont: voice limit is below the voices one note starts");
  rate_ = rate;
  fade_frames_ = static_cast<std::uint32_t>(
      std::max<long long>(1, std::llround(kFadeSeconds * rate)));
  glide_frames_ = ValueRamp::framesAt(rate); // the mixer's ramp, to the frame
  controllers_ = kPowerOn;
  pedal_ = false;
  slots_.assign(voice_limit_, Slot{});
  starting_.assign(voices_per_note_, Voice{});
  keys_.assign(kKeys, KeyNotes{});
  events_ = 0;
}

void SoundFontNode::process(ProcessContext& ctx) {
  const auto out = ctx.audioOut(out_);
  float* left = out.channels[0];
  float* right = out.channels[1];
  std::fill(left, left + ctx.numFrames(), 0.0f);
  std::fill(right, right + ctx.numFrames(), 0.0f);
  // Voices render between events in slot order, each slot's voice before its
  // tail, so every frame sums the same voices in the same order at any block
  // size.
  std::uint32_t done = 0;
  const auto renderTo = [&](std::uint32_t end) {
    for (auto& slot : slots_) {
      if (slot.voice.active) render(slot.voice, left, right, done, end);
      if (slot.tail.active) render(slot.tail, left, right, done, end);
    }
    done = end;
  };
  // The controls are taken on the block's first frame and on each frame an
  // input steps, ahead of the MIDI there. A node without control inputs has
  // no such frame.
  const std::uint32_t frames = ctx.numFrames();
  std::uint32_t control = hasControlInputs() ? 0 : frames;
  const auto followTo = [&](std::uint32_t last) {
    while (control < frames && control <= last) {
      renderTo(control);
      follow(ctx, control);
      std::uint32_t next = frames;
      for (const PortId port : control_ins_)
        next = std::min(next, ctx.valueIn(port).nextStep(control));
      control = next;
    }
  };
  for (const Event& event : ctx.eventsIn(midi_)) {
    followTo(event.offset);
    renderTo(event.offset);
    const auto message = event.as<MidiMsg>();
    // A data byte of 128 or more is not MIDI, and a key byte that large would
    // fall outside the counts of the keys' notes.
    if (!message.isValidChannelMessage()) continue;
    const auto channel = static_cast<std::uint8_t>(message.status & 0x0f);
    if (message.isNoteOn()) noteOn(channel, message.data1, message.data2);
    else if (message.isNoteOff()) noteOff(channel, message.data1);
  }
  followTo(frames);
  renderTo(frames);
}

// Takes the controls' values in force on `frame`. The controllers come first:
// each sounding voice whose modulators read one that changed works out its
// generators again. The pedal comes after them, so the releases it lets go
// see the new values, as the frame's MIDI does. It acts on the values, not on
// the steps, since a block's first frame carries no step (Buffers.h).
void SoundFontNode::follow(const ProcessContext& ctx, std::uint32_t frame) {
  const auto in = [&](Control control) {
    return ctx.valueIn(controlIn(control)).valueAt<float>(frame);
  };
  std::uint8_t changed = 0;
  for (const Control control : kControllers) {
    const std::size_t at = controllerOf(control);
    const auto& range = kControllerRanges[at];
    const float read = in(control);
    double value = std::isnan(read) ? range.rest
                                    : std::clamp<double>(read, range.low, range.high);
    if (control == Control::kPitchBend) value += kWheelCentre;
    if (value == controllers_[at]) continue;
    controllers_[at] = value;
    changed = static_cast<std::uint8_t>(changed | (1u << at));
  }
  if (changed != 0) {
    const auto again = [&](Voice& voice) {
      // A voice begun under an earlier choice of preset has no zone among
      // these: it plays on as the controllers last left it.
      if (!voice.active || voice.selection != selections_) return;
      const auto& played = zones_[voice.zone];
      if ((played.reads & changed) == 0) return;
      shape(voice, played, generate(played, voice.zoneKey, voice.zoneVelocity), true);
    };
    for (auto& slot : slots_) {
      again(slot.voice);
      again(slot.tail);
    }
  }
  const bool pedal = flagIsSet(in(Control::kSustain));
  if (pedal == pedal_) return;
  pedal_ = pedal;
  if (pedal) return;
  // The pedal has gone off: every note-off it held runs now. Each kept its
  // number, so the notes are released in the order their note-offs came.
  for (auto& slot : slots_) {
    auto& voice = slot.voice;
    if (!voice.active || !voice.sustained) continue;
    voice.sustained = false;
    startRelease(voice);
  }
}

void SoundFontNode::noteOn(std::uint8_t channel, std::uint8_t key, std::uint8_t velocity) {
  // Every note-on is a held note of its key, even one that starts no voice.
  const auto number = ++events_;
  const auto ordinal = keys_[keyIndex(channel, key)].noteOns++;
  // The note's voices, one for each zone it matches, made before any takes a
  // slot. prepare() made room for the most one note starts.
  std::bitset<128> classes;
  std::size_t needed = 0;
  for (std::size_t zone = 0; zone < zones_.size(); ++zone) {
    if (!matches(zones_[zone].zone, key, velocity)) continue;
    auto& voice = starting_[needed];
    start(voice, zone, key, velocity);
    if (voice.exclusiveClass != 0) classes[voice.exclusiveClass] = true;
    // A voice that ends before its first frame neither takes nor needs a slot.
    if (!voice.active) continue;
    ++needed;
    voice.note = number;
    voice.ordinal = ordinal;
    voice.channel = channel;
    voice.key = key;
  }
  if (needed == 0 && classes.none()) return;
  // End all of the note's exclusive classes in one pass before the pool takes
  // any notes. New voices aren't in the pool yet, so they cannot choke one another.
  std::size_t idle = 0;
  for (auto& slot : slots_) {
    if (slot.voice.active && classes[slot.voice.exclusiveClass]) fadeOut(slot);
    if (!slot.voice.active) ++idle;
  }
  // A full pool takes whole notes until this one has its voices. prepare()
  // made the pool at least as large as any one note.
  while (idle < needed) idle += takeNote();
  std::size_t slot = 0;
  for (std::size_t i = 0; i < needed; ++i) {
    while (slots_[slot].voice.active) ++slot;
    slots_[slot].voice = starting_[i];
  }
}

// A zone's generators for a note, under the controllers in force: the zone's
// plus each modulator's output, in the modulators' order, so a voice worked
// out again under the values it began with gets the bits it began with.
SoundFontNode::Generated SoundFontNode::generate(const PlayedZone& played, int key,
                                                 int velocity) const {
  Generated generated;
  auto& g = generated.generators;
  const auto& zone = played.zone;
  std::copy(zone.generators.begin(), zone.generators.end(), g.begin());
  for (const auto& modulator : played.modulators) {
    const double moved = output(modulator, key, velocity, controllers_);
    if (modulator.destination == kPitchItself) generated.pitch += moved;
    else g[modulator.destination] += moved;
  }
  // For file destinations, the zone's generator sum is still unclamped;
  // apply the bounds after adding the note's modulation. Cutoff is the
  // exception: its terms sum unclamped, as ticket 02 sums the velocity term,
  // and the filter keeps the sum below 0.45 of the graph's rate.
  for (std::size_t i = 0; i < g.size(); ++i)
    if (i != SoundFont::kInitialFilterFc) g[i] = SoundFont::bounded(i, g[i]);
  return generated;
}

// Makes a voice of a zone for a note. Its generators are the zone's plus each
// modulator's output for the note; from them it derives what it plays at the
// graph's rate. On a node without control inputs every modulator is a fixed
// offset for the voice's life.
void SoundFontNode::start(Voice& voice, std::size_t index, std::uint8_t key,
                          std::uint8_t velocity) const {
  const auto& played = zones_[index];
  const auto& zone = played.zone;
  // Within the zone, keynum and velocity, when set, replace the note's own,
  // which is what the modulators read.
  const int zoneKey = zone.generators[SoundFont::kKeynum] >= 0
                          ? zone.generators[SoundFont::kKeynum] : key;
  const int zoneVelocity = zone.generators[SoundFont::kVelocity] >= 0
                               ? zone.generators[SoundFont::kVelocity] : velocity;
  const auto generated = generate(played, zoneKey, zoneVelocity);
  const auto& g = generated.generators;

  voice = Voice{};
  voice.active = voice.held = true;
  voice.zone = index;
  voice.selection = selections_;
  voice.zoneKey = static_cast<std::uint8_t>(zoneKey);
  voice.zoneVelocity = static_cast<std::uint8_t>(zoneVelocity);
  voice.exclusiveClass = static_cast<std::uint8_t>(g[SoundFont::kExclusiveClass]);

  // sampleModes 1 loops for the voice's whole life, 3 while it is held; 0, 2
  // and any other value play to the sample's end, as does a zone whose loop
  // is empty or lies outside its points.
  const auto points = SoundFont::place(zone.header, g);
  voice.start = points.start;
  voice.points = points.end - points.start;
  const auto mode = g[SoundFont::kSampleModes];
  voice.looping = points.loopEnd > points.loopStart && (mode == 1 || mode == 3);
  voice.loopsInRelease = voice.looping && mode == 1;
  if (voice.looping) {
    voice.loopStart = points.loopStart - points.start;
    voice.loopEnd = points.loopEnd - points.start;
  }
  voice.rateRatio = zone.sampleRate / rate_;

  shape(voice, played, generated, false);
  voice.modulation.settle();
  voice.active = sounds(voice);
}

// Derives what a voice plays from its generators. At its note-on, with
// `sounding` false, that is all of it. On a sounding voice, whose generators
// a controller has moved, it is what the voice can take up as it plays:
//
//   - its pitch, its filter, its LFOs' rates and what its envelopes and LFOs
//     move, from this frame;
//   - its gain and its place, in a straight line over the glide's 5 ms from
//     this frame, so a step in the volume does not click;
//   - the time and level of each stage of an envelope not yet begun.
//
// It leaves alone what the note-on settled: the points played, the exclusive
// class, a stage already begun and the LFOs' delays. Each value is worked out
// as the note-on works it out, so a voice moved to a controller's value ends
// up playing what a voice struck under that value plays.
void SoundFontNode::shape(Voice& voice, const PlayedZone& played,
                          const Generated& generated, bool sounding) const {
  const auto& zone = played.zone;
  const auto& g = generated.generators;
  const int key = voice.zoneKey;

  const double root = g[SoundFont::kOverridingRootKey] >= 0
                          ? g[SoundFont::kOverridingRootKey]
                          : zone.originalPitch <= 127 ? zone.originalPitch : 60;
  const double tuning = 100 * g[SoundFont::kCoarseTune] + g[SoundFont::kFineTune] +
                        zone.pitchCorrection;
  voice.pitch = g[SoundFont::kScaleTuning] * (key - root) + tuning;
  // The pitch wheel's cents. A centred wheel adds none, and nothing is added
  // then, so the pitch keeps its bits.
  if (generated.pitch != 0) voice.pitch += generated.pitch;
  voice.increment = maths::exp2(voice.pitch / 1200) * voice.rateRatio;
  voice.modEnvToPitch = g[SoundFont::kModEnvToPitch];
  voice.modLfoToPitch = g[SoundFont::kModLfoToPitch];
  voice.vibLfoToPitch = g[SoundFont::kVibLfoToPitch];
  voice.pitchMoves =
      voice.modEnvToPitch != 0 || voice.modLfoToPitch != 0 || voice.vibLfoToPitch != 0;

  // Equal-power pan: sin on both sides keeps +-500 exactly one-sided.
  const double pan = g[SoundFont::kPan];
  const double panLeft = maths::sin((500 - pan) / 1000 * kPi / 2);
  const double panRight = maths::sin((500 + pan) / 1000 * kPi / 2);
  // initialFilterQ, in centibels, raises the gain at the cutoff above a
  // Butterworth response's -3 dB there, which Q 0 cB gives, as FluidSynth
  // reads "not resonant": Q is 10^(dB / 20) / sqrt(2). The gain at DC falls by
  // half as many decibels, as the specification says.
  const double resonanceDb = g[SoundFont::kInitialFilterQ] / 10.0;
  const double damping = std::numbers::sqrt2 * maths::exp10(-resonanceDb / 20);
  const double gain = maths::exp10(-g[SoundFont::kInitialAttenuation] / 200) *
                      maths::exp10(-resonanceDb / 40);
  if (sounding) voice.mix.move(gain, panLeft, panRight, glide_frames_);
  else voice.mix.jump(gain, panLeft, panRight);
  if (damping != voice.damping) {
    voice.damping = damping;
    voice.filter.cents.reset(); // its coefficients are for the old resonance
  }
  voice.baseCutoff = g[SoundFont::kInitialFilterFc];
  voice.modEnvToFilterFc = g[SoundFont::kModEnvToFilterFc];
  voice.modLfoToFilterFc = g[SoundFont::kModLfoToFilterFc];
  voice.modLfoToVolume = g[SoundFont::kModLfoToVolume];

  // Both envelopes, stage by stage: a stage takes its time and its level when
  // it begins, so on a sounding voice only the stages ahead of it are set.
  const auto ahead = [sounding](const Envelope& envelope, Stage stage) {
    return !sounding || envelope.stage < stage;
  };
  // Each envelope's hold and decay at the key: keynumTo...Hold and
  // keynumTo...Decay take their timecents off the stage for every key above
  // 60 and add them for every key below, so 100 halves the stage an octave
  // up. The result stays within the stage's own range.
  const auto atKey = [&](SoundFont::Generator stage, SoundFont::Generator perKey,
                         double longest) {
    return std::clamp(g[stage] + g[perKey] * (60 - key), -12000.0, longest);
  };

  // The volume's decay and release fall at a constant rate in dB, 100 dB over
  // their time.
  auto& volume = voice.volume.timeline;
  if (!sounding) volume.delay = frames(g[SoundFont::kDelayVolEnv], rate_);
  if (ahead(voice.volume, Stage::kAttack))
    volume.attack = frames(g[SoundFont::kAttackVolEnv], rate_);
  if (ahead(voice.volume, Stage::kHold))
    volume.hold = frames(
        atKey(SoundFont::kHoldVolEnv, SoundFont::kKeynumToVolEnvHold, 5000), rate_);
  if (ahead(voice.volume, Stage::kDecay)) {
    const double sustainDb = g[SoundFont::kSustainVolEnv] / 10.0;
    volume.sustain = maths::exp10(-sustainDb / 20);
    volume.decayEnds = sustainDb >= kFloorDb;
    const double decayFramesPerDb =
        seconds(atKey(SoundFont::kDecayVolEnv, SoundFont::kKeynumToVolEnvDecay, 8000)) *
        rate_ / 100;
    voice.decayFactor = maths::exp10(-1 / (20 * decayFramesPerDb));
    volume.decay = static_cast<std::uint64_t>(
        std::ceil(std::min(sustainDb, kFloorDb) * decayFramesPerDb));
  }
  if (ahead(voice.volume, Stage::kRelease)) {
    voice.releaseFramesPerDb = seconds(g[SoundFont::kReleaseVolEnv]) * rate_ / 100;
    voice.releaseFactor = maths::exp10(-1 / (20 * voice.releaseFramesPerDb));
  }

  // The modulation's decay and release move linearly, a full change between 1
  // and 0 over their time. Its sustain is a decrease in 0.1 % steps.
  auto& modulation = voice.modulation.timeline;
  if (!sounding) modulation.delay = frames(g[SoundFont::kDelayModEnv], rate_);
  if (ahead(voice.modulation, Stage::kAttack))
    modulation.attack = frames(g[SoundFont::kAttackModEnv], rate_);
  if (ahead(voice.modulation, Stage::kHold))
    modulation.hold = frames(
        atKey(SoundFont::kHoldModEnv, SoundFont::kKeynumToModEnvHold, 5000), rate_);
  if (ahead(voice.modulation, Stage::kDecay)) {
    const double sustainFall = g[SoundFont::kSustainModEnv] / 1000.0;
    modulation.sustain = 1 - sustainFall;
    voice.modDecayFrames =
        seconds(atKey(SoundFont::kDecayModEnv, SoundFont::kKeynumToModEnvDecay, 8000)) *
        rate_;
    modulation.decay =
        static_cast<std::uint64_t>(std::ceil(sustainFall * voice.modDecayFrames));
  }
  if (ahead(voice.modulation, Stage::kRelease))
    voice.modReleaseFrames = seconds(g[SoundFont::kReleaseModEnv]) * rate_;

  voice.modLfo.step = hertz(g[SoundFont::kFreqModLfo]) / rate_;
  voice.vibLfo.step = hertz(g[SoundFont::kFreqVibLfo]) / rate_;
  if (!sounding) {
    voice.modLfo.delay = frames(g[SoundFont::kDelayModLfo], rate_);
    voice.vibLfo.delay = frames(g[SoundFont::kDelayVibLfo], rate_);
  }
}

void SoundFontNode::Glide::jump(double to) {
  value = target = to;
  left = 0;
}

// From wherever it is, over the whole time again. A level already on its way
// there goes on as it was.
void SoundFontNode::Glide::move(double to, std::uint32_t frames) {
  if (to == target) return;
  target = to;
  step = (to - value) / frames;
  left = frames;
}

void SoundFontNode::Glide::advance() {
  if (left == 0) return;
  value = --left == 0 ? target : value + step;
}

void SoundFontNode::Mix::jump(double toGain, double toLeft, double toRight) {
  gain.jump(toGain);
  left.jump(toLeft);
  right.jump(toRight);
  moving = false;
}

void SoundFontNode::Mix::move(double toGain, double toLeft, double toRight,
                              std::uint32_t frames) {
  gain.move(toGain, frames);
  left.move(toLeft, frames);
  right.move(toRight, frames);
  moving = true; // advance() finds out whether anything is
}

void SoundFontNode::Mix::advance() {
  if (!moving) return;
  gain.advance();
  left.advance();
  right.advance();
  moving = gain.left > 0 || left.left > 0 || right.left > 0;
}

// Ends the key's oldest held note: it releases every voice of that note still
// sounding. If they have all ended, the note-off is spent on that note and
// releases no other. With no held note on the key it does nothing, and the
// node keeps no credit for a later note-on.
//
// While the pedal is on the note-off is held: it is spent on its note all the
// same and its voices keep its number, but they sound on as held until the
// pedal goes off (follow()).
void SoundFontNode::noteOff(std::uint8_t channel, std::uint8_t key) {
  const auto number = ++events_;
  auto& notes = keys_[keyIndex(channel, key)];
  if (notes.noteOffs == notes.noteOns) return;
  const auto ordinal = notes.noteOffs++;
  for (auto& slot : slots_) {
    auto& voice = slot.voice;
    if (voice.active && voice.channel == channel && voice.key == key &&
        voice.ordinal == ordinal) {
      voice.noteOff = number;
      if (pedal_) voice.sustained = true;
      else startRelease(voice);
    }
  }
}

// Takes the note a full pool gives up first: the released note whose note-off
// came first or, with none released, the held note whose note-on came first.
// A note the pedal holds is a held one.
// Every voice of that note moves to its slot's tail to fade out, and an older
// tail there stops at once. Returns how many voices it frees.
std::size_t SoundFontNode::takeNote() {
  const auto before = [](const Voice& a, const Voice& b) {
    if (a.held != b.held) return !a.held;
    return a.held ? a.note < b.note : a.noteOff < b.noteOff;
  };
  const Voice* first = nullptr;
  for (const auto& slot : slots_)
    if (slot.voice.active && (first == nullptr || before(slot.voice, *first)))
      first = &slot.voice;
  const auto note = first->note;
  std::size_t taken = 0;
  for (auto& slot : slots_)
    if (slot.voice.active && slot.voice.note == note) {
      fadeOut(slot);
      ++taken;
    }
  return taken;
}

// Ends a slot's voice early: it moves to the slot's tail, which stops an older
// tail there at once, to fade out over 6 ms from this frame, and its slot is
// free.
void SoundFontNode::fadeOut(Slot& slot) const {
  slot.tail = slot.voice;
  slot.tail.fadeLeft = fade_frames_;
  slot.voice.active = false;
}

// The release falls from the envelope's current level at its own rate, so it
// ends sooner the lower it starts. A loop that lasts only while the note is
// held lets the voice play on through its end.
void SoundFontNode::startRelease(Voice& voice) {
  voice.held = false;
  voice.looping = voice.looping && voice.loopsInRelease;
  if (voice.modulation.settle()) {
    const double from = modulation(voice);
    voice.modulation.release(
        from, static_cast<std::uint64_t>(std::ceil(from * voice.modReleaseFrames)));
  }
  if (!voice.volume.settle()) {
    voice.active = false;
    return;
  }
  const double start = volume(voice);
  const double startDb = start > 0 ? -20 * maths::log10(start) : kFloorDb;
  voice.volume.release(start, startDb < kFloorDb
                                  ? static_cast<std::uint64_t>(std::ceil(
                                        (kFloorDb - startDb) * voice.releaseFramesPerDb))
                                  : 0);
  if (voice.volume.stage == Stage::kOff) voice.active = false;
}

bool SoundFontNode::Envelope::settle() {
  for (;;) {
    switch (stage) {
    case Stage::kDelay:
      if (frame < timeline.delay) return true;
      stage = Stage::kAttack;
      break;
    case Stage::kAttack:
      if (frame < timeline.attack) return true;
      stage = Stage::kHold;
      break;
    case Stage::kHold:
      if (frame < timeline.hold) return true;
      stage = Stage::kDecay;
      level = 1;
      break;
    case Stage::kDecay:
      if (frame < timeline.decay) return true;
      stage = timeline.decayEnds ? Stage::kOff : Stage::kSustain;
      level = timeline.sustain;
      break;
    case Stage::kSustain:
      return true;
    case Stage::kRelease:
      if (frame < releaseFrames) return true;
      stage = Stage::kOff;
      break;
    case Stage::kOff:
      return false;
    }
    frame = 0;
  }
}

void SoundFontNode::Envelope::release(double from, std::uint64_t frames) {
  stage = frames > 0 ? Stage::kRelease : Stage::kOff;
  frame = 0;
  level = from;
  releaseFrames = frames;
}

// The volume envelope's level for the voice's next frame, once settled.
double SoundFontNode::volume(const Voice& voice) {
  const auto& envelope = voice.volume;
  switch (envelope.stage) {
  case Stage::kDelay:
  case Stage::kOff:
    return 0;
  case Stage::kAttack: // a linear rise in amplitude, reaching the peak on its last frame
    return static_cast<double>(envelope.frame + 1) /
           static_cast<double>(envelope.timeline.attack);
  case Stage::kHold:
    return 1;
  default:
    return envelope.level;
  }
}

// The modulation envelope's level for the voice's next frame, once settled:
// 0 in its delay and once its release is over.
double SoundFontNode::modulation(const Voice& voice) {
  const auto& envelope = voice.modulation;
  const auto frame = static_cast<double>(envelope.frame);
  switch (envelope.stage) {
  case Stage::kAttack: // a linear rise, reaching 1 on its last frame
    return (frame + 1) / static_cast<double>(envelope.timeline.attack);
  case Stage::kHold:
    return 1;
  case Stage::kDecay:
    return 1 - frame / voice.modDecayFrames;
  case Stage::kSustain:
    return envelope.timeline.sustain;
  case Stage::kRelease:
    return envelope.level - frame / voice.modReleaseFrames;
  default:
    return 0;
  }
}

// The specification's triangle, rising from 0 when its delay is over.
double SoundFontNode::Lfo::value() const {
  if (delay > 0) return 0;
  if (phase < 0.25) return 4 * phase;
  if (phase < 0.75) return 2 - 4 * phase;
  return 4 * phase - 4;
}

void SoundFontNode::Lfo::advance() {
  if (delay > 0) {
    --delay;
    return;
  }
  phase += step;
  if (phase >= 1) phase -= 1;
}

// The specification's two-pole low-pass, as a state-variable filter whose
// response is the bilinear transform's: its cutoff is exact, it passes a
// steady signal unchanged, and its coefficients change smoothly with the
// cutoff. `damping` is 1 / Q. The cutoff is kept below 0.45 of the graph's
// rate, as FluidSynth keeps it, so a high one cannot reach Nyquist.
void SoundFontNode::Filter::tune(std::int64_t cutoff, double rate, double damping) {
  cents = cutoff;
  const double angle =
      kPi * std::min(hertz(static_cast<double>(cutoff)), 0.45 * rate) / rate;
  const double g = maths::sin(angle) / maths::cos(angle);
  a1 = 1 / (1 + g * (g + damping));
  a2 = g * a1;
  a3 = g * a2;
}

double SoundFontNode::Filter::step(double in) {
  const double v3 = in - state2;
  const double v1 = a1 * state1 + a2 * v3;
  const double v2 = state2 + a2 * state1 + a3 * v3;
  state1 = 2 * v1 - state1;
  state2 = 2 * v2 - state2;
  return v2;
}

// Settles a voice for its next frame. False once it has ended: a voice ends
// on the frame after its last sound, so a note-on there finds its slot free.
bool SoundFontNode::sounds(Voice& voice) {
  if (!voice.volume.settle()) return false;
  return static_cast<std::uint64_t>(voice.position) < voice.points;
}

void SoundFontNode::render(Voice& voice, float* left, float* right, std::uint32_t from,
                           std::uint32_t to) const {
  const auto start = voice.start;
  const auto loopLength = static_cast<double>(voice.loopEnd - voice.loopStart);
  for (std::uint32_t i = from; i < to; ++i) {
    auto& envelope = voice.volume;
    voice.mix.advance(); // a gain or a place a controller has moved comes nearer
    if (envelope.stage != Stage::kDelay) { // in the delay, silent, and the sample waits
      const double modEnv = modulation(voice);
      const double modLfo = voice.modLfo.value();
      // The cutoff in whole cents: the voice's base, plus the modulation
      // envelope's and the modulation LFO's terms.
      const auto cents = std::llround(voice.baseCutoff + voice.modEnvToFilterFc * modEnv +
                                      voice.modLfoToFilterFc * modLfo);
      if (cents != voice.filter.cents) voice.filter.tune(cents, rate_, voice.damping);
      // Linear interpolation. While looping, the loop's last point is followed
      // by its first, so no point past the loop is read; past the sample's
      // last point the sample is silent.
      const auto index = static_cast<std::uint64_t>(voice.position);
      auto next = index + 1;
      if (voice.looping && next == voice.loopEnd) next = voice.loopStart;
      const double a = sound_font_->point(start + index);
      const double b = next < voice.points ? sound_font_->point(start + next) : 0.0;
      // The filter comes before the amplifier, as in the specification's
      // synthesis model.
      double sample =
          voice.filter.step((a + (b - a) * (voice.position - index)) / 32768.0) *
          volume(voice) * voice.mix.gain.value;
      // The modulation LFO's volume term, in centibels: a positive depth
      // makes the LFO's rise louder.
      if (voice.modLfoToVolume != 0)
        sample *= maths::exp10(voice.modLfoToVolume * modLfo / 200);
      // A voice ended early, taken or by its class, falls in equal steps to
      // zero, from full on the new note's frame.
      if (voice.fadeLeft > 0)
        sample *= voice.fadeLeft / static_cast<double>(fade_frames_);
      left[i] += static_cast<float>(sample * voice.mix.left.value);
      right[i] += static_cast<float>(sample * voice.mix.right.value);
      // The pitch's modulation, in cents: the modulation envelope's and both
      // LFOs' terms.
      if (voice.pitchMoves)
        voice.increment = maths::exp2((voice.pitch + voice.modEnvToPitch * modEnv +
                                       voice.modLfoToPitch * modLfo +
                                       voice.vibLfoToPitch * voice.vibLfo.value()) /
                                      1200) *
                          voice.rateRatio;
      voice.position += voice.increment;
      if (voice.looping && voice.position >= voice.loopEnd)
        voice.position =
            voice.loopStart + std::fmod(voice.position - voice.loopStart, loopLength);
      if (envelope.stage == Stage::kDecay) envelope.level *= voice.decayFactor;
      else if (envelope.stage == Stage::kRelease) envelope.level *= voice.releaseFactor;
    }
    ++envelope.frame;
    ++voice.modulation.frame;
    voice.modulation.settle();
    voice.modLfo.advance();
    voice.vibLfo.advance();
    // An ended voice's tail ends with its fade, unless it ends by itself first.
    if ((voice.fadeLeft > 0 && --voice.fadeLeft == 0) || !sounds(voice)) {
      voice.active = false;
      return;
    }
  }
}

} // namespace modular::nodes
