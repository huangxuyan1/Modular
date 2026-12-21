#include "ModulatorEdits.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>

#include "ControllerLane.h"
#include "Faders.h"
#include "Numbers.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ControlView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using modular::daw::idText;

// The widths of a modulator's row's controls, in controls' heights, and the
// gap between two, as a share of one.
constexpr float kSliderLines = 9.0f;
constexpr float kWaveLines = 6.0f;
constexpr float kUnitLines = 4.5f;
constexpr float kGapShare = 0.4f;

// The lengths an LFO takes in milliseconds, and its phase's whole turn in degrees,
// as the session takes them (docs/daw.md, Modulators).
constexpr double kShortestMilliseconds = 10.0;
constexpr double kLongestMilliseconds = 60000.0;


// The longest attack or release a follower takes, in milliseconds.
constexpr double kLongestTime = 10000.0;

// The furthest either side of 0 a slider of the toolkit runs: it refuses to draw
// one with an end past half of a float's range.
constexpr float kWidestReach = std::numeric_limits<float>::max() / 2;

// 1, 2 or 5 of a power of ten, the least at or above `value`, which is
// positive.
double roundUp(double value) {
  const double power = std::pow(10.0, std::floor(std::log10(value)));
  for (const double times : {1.0, 2.0, 5.0})
    if (times * power >= value) return times * power;
  return 10.0 * power;
}

// About a two-hundredth of the span, as a power of ten, no finer than a
// thousandth, as a lane's scale steps.
double stepOf(double span) {
  if (!(span > 0) || !std::isfinite(span)) return 0.001;
  return std::max(0.001, std::pow(10.0, std::floor(std::log10(span / 200.0))));
}

// The controller MIDI gives an instrument's control, which a soundfont track is
// built to hear on it; none for any other control. The window's own copy of the
// pairs, since the DAW's table is out of its reach (the build check), and the
// view data does not say which modulation came with the instrument.
std::string_view ownController(const std::string& control) {
  constexpr std::pair<std::string_view, std::string_view> kOwn[] = {
      {"instrument.sustain", "cc64"},       {"instrument.mod-wheel", "cc1"},
      {"instrument.volume", "cc7"},         {"instrument.pan", "cc10"},
      {"instrument.expression", "cc11"},    {"instrument.pitch-bend", "pitch-bend"},
      {"instrument.pressure", "pressure"}};
  for (const auto& [name, controller] : kOwn)
    if (name == control) return controller;
  return {};
}

// The modulators of a track with a row of their own: all but the first
// modulation of each instrument control by its own controller, which came with
// the instrument. A second one was added by a hand and is shown.
std::vector<ModulatorRow> rowsOf(const TrackView& track) {
  std::vector<ModulatorRow> rows;
  for (std::size_t i = 0; i < track.controls.size(); ++i) {
    const ControlView& control = track.controls[i];
    const auto builtIn = builtInModulator(control);
    for (std::size_t m = 0; m < control.modulators.size(); ++m)
      if (m != builtIn) rows.push_back({i, m});
  }
  return rows;
}

// A control change's resting value, as the controller node rests it: General
// MIDI's power-on value.
int restingValue(const std::string& controller) {
  if (controller == "cc7") return 100;
  if (controller == "cc10") return 64;
  if (controller == "cc11") return 127;
  return 0;
}

// The decimals a slider's value is sent with: on a straight scale its step's, on
// a logarithmic one three significant figures', no finer than a thousandth.
int decimalsOf(const SliderScale& scale, double value) {
  if (!scale.logarithmic)
    return static_cast<int>(std::max(0.0, -std::floor(std::log10(scale.step) + 1e-9)));
  return decimalsFor(value, 3, 3);
}

double roundTo(double value, int decimals) {
  const double scale = std::pow(10.0, decimals);
  return std::round(value * scale) / scale;
}

// Where a value lies along a fader from `low`, 0, to `high`, 1.
double shareOf(double value, double low, double high) {
  if (!(high > low)) return 0;
  if (std::isinf(value)) return value < 0 ? 0 : 1;
  return std::clamp((value - low) / (high - low), 0.0, 1.0);
}

// A plain decimal number with nothing else in the word, as the session reads a
// time in milliseconds or a phase in degrees: digits first, then perhaps a point
// and more digits. The window's own copy of the session's reading, which is out of
// its reach (the build check).
std::optional<double> plainDecimal(const std::string& word) {
  if (word.empty() || word[0] < '0' || word[0] > '9') return std::nullopt;
  if (word.find_first_not_of("0123456789.") != std::string::npos) return std::nullopt;
  return numberIn(word);
}

// The stop nearest a value, on the scale's own spacing.
const SliderStop& nearestStop(const SliderScale& scale, double value) {
  const auto distance = [&](const SliderStop& stop) {
    return scale.logarithmic ? std::abs(std::log(stop.value / value))
                             : std::abs(stop.value - value);
  };
  return *std::min_element(scale.stops.begin(), scale.stops.end(),
                           [&](const SliderStop& a, const SliderStop& b) {
                             return distance(a) < distance(b);
                           });
}

std::optional<ValueRange> rangeOf(const TrackView& track, const ControlView& control,
                                  std::optional<double> playhead, int depth) {
  const auto value = shownValue(control, playhead);
  if (!value || control.modulators.empty()) return std::nullopt;
  ValueRange range{*value, *value};
  for (const ModulatorView& modulator : control.modulators) {
    const ControlView* depthControl = controlNamed(track, modulator.depth);
    if (!depthControl) continue;
    // The depth's own reach: where it shows, widened by its modulators.
    std::optional<ValueRange> reach;
    if (depth < kDeepestModulation)
      reach = rangeOf(track, *depthControl, playhead, depth + 1);
    if (!reach) {
      const auto at = shownValue(*depthControl, playhead);
      if (!at) continue;
      reach = ValueRange{*at, *at};
    }
    const ValueRange moved = times(*reach, signalRange(modulator));
    range.low += moved.low;
    range.high += moved.high;
  }
  range.low = std::clamp(range.low, control.low, control.high);
  range.high = std::clamp(range.high, control.low, control.high);
  return range;
}

} // namespace

ValueRange times(const ValueRange& a, const ValueRange& b) {
  const double corners[] = {a.low * b.low, a.low * b.high, a.high * b.low,
                            a.high * b.high};
  return {*std::min_element(std::begin(corners), std::end(corners)),
          *std::max_element(std::begin(corners), std::end(corners))};
}

std::string modulatorName(const std::string& control, std::size_t number) {
  return control + ".mod" + std::to_string(number);
}

std::string modAddLine(NodeId track, const std::string& control,
                       const std::string& kind) {
  return "mod add " + idText(track) + ' ' + control + ' ' + kind;
}

std::string modControllerLine(NodeId track, const std::string& control,
                              const std::string& controller) {
  return modAddLine(track, control, "controller") + ' ' + controller;
}

// The modulator's words in a line: "#4 pan 2".
std::string modulatorWords(const ModulatorKey& modulator) {
  return idText(modulator.track) + ' ' + modulator.control + ' ' +
         std::to_string(modulator.number);
}

std::string modRemoveLine(const ModulatorKey& modulator) {
  return "mod remove " + modulatorWords(modulator);
}

std::string modWaveLine(const ModulatorKey& modulator, const std::string& wave) {
  return "mod wave " + modulatorWords(modulator) + ' ' + wave;
}

std::string setLine(NodeId track, const std::string& control, const std::string& value) {
  return "set " + idText(track) + ' ' + control + ' ' + value;
}

std::string modTimeLine(const ModulatorKey& modulator, FollowerTime time,
                        const std::string& milliseconds) {
  return std::string(time == FollowerTime::Attack ? "mod attack " : "mod release ") +
         modulatorWords(modulator) + ' ' + milliseconds;
}

std::string modLengthLine(const ModulatorKey& modulator, const std::string& length) {
  return "mod length " + modulatorWords(modulator) + ' ' + length;
}

std::string modPhaseLine(const ModulatorKey& modulator, const std::string& degrees) {
  return "mod phase " + modulatorWords(modulator) + ' ' + degrees;
}

const std::vector<SliderStop>& lfoLengths() {
  // Worked out as the DAW works them out, so each is the same double.
  static const std::vector<SliderStop> lengths = [] {
    std::vector<SliderStop> made;
    constexpr std::pair<double, const char*> kStraight[] = {
        {0.125, "1/8"}, {0.25, "1/4"}, {0.5, "1/2"}, {1.0, "1"},
        {2.0, "2"},     {4.0, "4"},    {8.0, "8"},   {16.0, "16"}};
    constexpr const char* kDotted[] = {"1/8.", "1/4.", "1/2.", "1.",
                                       "2.",   "4.",   "8.",   "16."};
    constexpr const char* kTriplet[] = {"1/8t", "1/4t", "1/2t", "1t",
                                        "2t",   "4t",   "8t",   "16t"};
    for (std::size_t i = 0; i < std::size(kStraight); ++i) {
      const auto [beats, word] = kStraight[i];
      made.push_back({word, beats});
      made.push_back({kDotted[i], beats * 1.5});
      made.push_back({kTriplet[i], beats * 2.0 / 3.0});
    }
    std::sort(made.begin(), made.end(),
              [](const SliderStop& a, const SliderStop& b) { return a.value < b.value; });
    return made;
  }();
  return lengths;
}

std::optional<LfoLength> lengthNamed(const std::string& word) {
  for (const SliderStop& listed : lfoLengths())
    if (word == listed.word) return LfoLength{false, listed.value};
  if (!word.ends_with("ms")) return std::nullopt;
  const auto milliseconds = plainDecimal(word.substr(0, word.size() - 2));
  if (!milliseconds || *milliseconds < kShortestMilliseconds ||
      *milliseconds > kLongestMilliseconds)
    return std::nullopt;
  return LfoLength{true, *milliseconds};
}

std::string lengthWord(const LfoLength& length) {
  if (length.milliseconds) return projectWord(length.amount) + "ms";
  for (const SliderStop& listed : lfoLengths())
    if (listed.value == length.amount) return listed.word;
  return projectWord(length.amount);
}

LfoLength lengthOf(const ModulatorView& lfo) {
  return {lfo.lengthUnit == "ms", lfo.length};
}

LfoLength otherUnit(const LfoLength& length, double tempo) {
  if (!(tempo > 0)) return length;
  if (!length.milliseconds) {
    const SliderScale time = lengthScale(true);
    return {true, sliderValue(time, length.amount * 60000.0 / tempo)};
  }
  const SliderScale beats = lengthScale(false);
  return {false, sliderValue(beats, length.amount * tempo / 60000.0)};
}

std::string waveLabel(const std::string& wave) {
  for (const WaveChoice& choice : kWaves)
    if (wave == choice.name) return choice.label;
  return wave;
}

ValueRange signalRange(const ModulatorView& modulator) {
  if (modulator.kind == "follower") return {0, 1};
  if (modulator.kind != "controller") return {-1, 1};
  if (isPedal(modulator.controller)) return {0, 1};
  // Its least and most values, less its resting value, as a share of its span.
  const double rest = restingValue(modulator.controller);
  const double least = leastControllerValue(modulator.controller);
  const double most = mostControllerValue(modulator.controller);
  const double span = least < 0 ? -least : most;
  return {(least - rest) / span, (most - rest) / span};
}

std::string modulatorKindLabel(const ModulatorView& modulator) {
  if (modulator.kind == "lfo") return "LFO";
  if (modulator.kind == "controller") return controllerLabel(modulator.controller);
  return modulator.kind;
}

std::vector<ControlItem> modulatorItems(const TrackView& track,
                                        const ControlView& control) {
  const bool readable = control.value.has_value();
  std::vector<ControlItem> items{
      {"Add LFO", modAddLine(track.id, control.name, "lfo"), readable},
      {"Add envelope follower", modAddLine(track.id, control.name, "follower"),
       readable}};
  // The seven the soundfont hears, and every controller any clip of the track
  // holds, once each, in the controllers' order: the controller lane's list
  // of a clip holding all of them.
  modular::daw::ClipView all;
  for (const auto& clip : track.clips)
    all.controllers.insert(all.controllers.end(), clip.controllers.begin(),
                           clip.controllers.end());
  for (const ControllerChoice& choice : controllerChoices(all)) {
    const std::string line = modControllerLine(track.id, control.name, choice.controller);
    items.push_back({choice.label, line, readable, "Add controller"});
  }
  return items;
}

std::vector<std::vector<ModulatorRow>> shownModulators(const ViewData& view,
                                                       const std::set<NodeId>& folded) {
  std::vector<std::vector<ModulatorRow>> shown;
  for (const TrackView& track : view.tracks) {
    shown.push_back(folded.contains(track.id) ? std::vector<ModulatorRow>{}
                                              : rowsOf(track));
  }
  return shown;
}

bool hasModulatorRows(const TrackView& track) { return !rowsOf(track).empty(); }

std::optional<std::size_t> builtInModulator(const ControlView& control) {
  const std::string_view own = ownController(control.name);
  if (own.empty()) return std::nullopt;
  for (std::size_t m = 0; m < control.modulators.size(); ++m)
    if (control.modulators[m].controller == own) return m;
  return std::nullopt;
}

const ControlView* controlNamed(const TrackView& track, const std::string& name) {
  for (const ControlView& control : track.controls)
    if (control.name == name) return &control;
  return nullptr;
}

std::optional<double> shownValue(const ControlView& control,
                                 std::optional<double> playhead) {
  if (!control.value) return std::nullopt;
  if (control.lane && !control.lane->overridden && !control.lane->points.empty() &&
      playhead)
    return modular::daw::laneValueAt(*control.lane, *playhead);
  return control.value;
}

std::optional<ValueRange> modulationRange(const TrackView& track,
                                          const ControlView& control,
                                          std::optional<double> playhead) {
  return rangeOf(track, control, playhead, 0);
}

Area rangeBand(const Area& fader, float inset, double low, double high,
               const ValueRange& range, bool standing) {
  const double from = shareOf(range.low, low, high);
  const double to = shareOf(range.high, low, high);
  if (standing) {
    const float foot = fader.y + fader.height - inset;
    const float run = std::max(0.0f, fader.height - 2 * inset);
    const float top = foot - static_cast<float>(to) * run;
    return {fader.x, top, fader.width, static_cast<float>(to - from) * run};
  }
  const float left = fader.x + inset;
  const float run = std::max(0.0f, fader.width - 2 * inset);
  return {left + static_cast<float>(from) * run, fader.y,
          static_cast<float>(to - from) * run, fader.height};
}

ModulatorControls modulatorControls(const Area& row, float line) {
  const float gap = line * kGapShare;
  const float y = row.y + (row.height - line) / 2;
  ModulatorControls controls;
  controls.depth = {row.x + gap, y, line * kSliderLines, line};
  controls.rate = {controls.depth.x + controls.depth.width + gap, y,
                   line * kSliderLines, line};
  controls.wave = {controls.rate.x + controls.rate.width + gap, y, line * kWaveLines,
                   line};
  controls.unit = {controls.wave.x + controls.wave.width + gap, y, line * kUnitLines,
                   line};
  controls.length = {controls.unit.x + controls.unit.width + gap, y,
                     line * kSliderLines, line};
  controls.phase = {controls.length.x + controls.length.width + gap, y,
                    line * kSliderLines, line};
  controls.attack = controls.rate;
  controls.release = {controls.wave.x, y, line * kSliderLines, line};
  return controls;
}

SliderScale depthScale(const ControlView& modulated, const ControlView& depth) {
  const LaneScale lane = laneScale(modulated);
  double reach = lane.top - lane.bottom;
  if (!(reach > 0) || !std::isfinite(reach)) reach = 1;
  // A depth typed beyond it widens the slider, so the slider shows it, as far as
  // the toolkit lets one run.
  if (depth.value && std::isfinite(*depth.value) && std::abs(*depth.value) > reach)
    reach = std::min<double>(roundUp(std::abs(*depth.value)), kWidestReach);
  SliderScale scale;
  scale.low = -reach;
  scale.high = reach;
  scale.step = modulated.units == "dB" ? 0.1 : stepOf(2 * reach);
  return scale;
}

SliderScale rateScale(const ControlView& rate) {
  SliderScale scale;
  scale.low = rate.low;
  scale.high = rate.high;
  scale.logarithmic = true;
  return scale;
}

SliderScale timeScale() {
  SliderScale scale;
  scale.low = 0;
  scale.high = kLongestTime;
  scale.logarithmic = true;
  return scale;
}

SliderScale lengthScale(bool milliseconds) {
  SliderScale scale;
  scale.logarithmic = true;
  if (milliseconds) {
    scale.low = kShortestMilliseconds;
    scale.high = kLongestMilliseconds;
    scale.unit = "ms";
    return scale;
  }
  scale.stops = lfoLengths();
  scale.low = scale.stops.front().value;
  scale.high = scale.stops.back().value;
  return scale;
}

SliderScale phaseScale() {
  SliderScale scale;
  scale.low = 0;
  scale.high = kWholeTurn;
  scale.step = 1;
  return scale;
}

double sliderValue(const SliderScale& scale, double value) {
  if (std::isnan(value) || value <= scale.low) return scale.low;
  if (value >= scale.high) return scale.high;
  if (!scale.stops.empty()) return nearestStop(scale, value).value;
  const double rounded = scale.logarithmic
                             ? roundTo(value, decimalsOf(scale, value))
                             : std::round(value / scale.step) * scale.step;
  return std::clamp(rounded, scale.low, scale.high) + 0.0;
}

std::string sliderReading(const SliderScale& scale, double value) {
  // The ends exactly, however they round.
  if (value == scale.low || value == scale.high) return exactText(value);
  return decimalText(value, decimalsOf(scale, value));
}

std::string sliderWord(const SliderScale& scale, double value) {
  const double held = sliderValue(scale, value);
  if (!scale.stops.empty()) return nearestStop(scale, held).word;
  return sliderReading(scale, held);
}

std::string sentWord(const SliderScale& scale, double value) {
  return sliderWord(scale, value) + scale.unit;
}

std::string sliderText(const std::string& what, const std::string& word,
                       const std::string& units) {
  std::string text = what + ' ' + word;
  if (!units.empty()) text += ' ' + units;
  return text;
}

std::string sliderLine(const SliderTarget& target, const std::string& word) {
  switch (target.kind) {
  case SliderTarget::Kind::Control: return setLine(target.track, target.control, word);
  case SliderTarget::Kind::Attack:
    return modTimeLine({target.track, target.control, target.number},
                       FollowerTime::Attack, word);
  case SliderTarget::Kind::Release:
    return modTimeLine({target.track, target.control, target.number},
                       FollowerTime::Release, word);
  case SliderTarget::Kind::Length:
    return modLengthLine({target.track, target.control, target.number}, word);
  case SliderTarget::Kind::Phase:
    return modPhaseLine({target.track, target.control, target.number}, word);
  }
  return {};
}

std::optional<double> wordValue(const SliderTarget& target, const std::string& word) {
  switch (target.kind) {
  case SliderTarget::Kind::Control: return numberIn(word);
  case SliderTarget::Kind::Length:
    if (const auto length = lengthNamed(word)) return length->amount;
    return std::nullopt;
  case SliderTarget::Kind::Phase:
  case SliderTarget::Kind::Attack:
  case SliderTarget::Kind::Release: {
    const double most =
        target.kind == SliderTarget::Kind::Phase ? kWholeTurn : kLongestTime;
    const auto value = plainDecimal(word);
    if (value && *value <= most) return value;
    return std::nullopt;
  }
  }
  return std::nullopt;
}

ModulatorView* modulatorOf(TrackView& track, const ModulatorKey& modulator) {
  if (track.id != modulator.track) return nullptr;
  for (ControlView& control : track.controls)
    if (control.name == modulator.control && modulator.number >= 1 &&
        modulator.number <= control.modulators.size())
      return &control.modulators[modulator.number - 1];
  return nullptr;
}

void applyWord(TrackView& track, const SliderTarget& target, const std::string& word) {
  const auto value = wordValue(target, word);
  if (!value) return;
  if (target.kind == SliderTarget::Kind::Control) {
    if (track.id != target.track) return;
    for (ControlView& control : track.controls) {
      if (control.name != target.control || !control.value || *value < control.low ||
          *value > control.high)
        continue;
      control.value = *value;
      // A hand overrides the control's lane.
      if (control.lane) control.lane->overridden = true;
    }
    return;
  }
  ModulatorView* modulator =
      modulatorOf(track, {target.track, target.control, target.number});
  if (!modulator) return;
  switch (target.kind) {
  case SliderTarget::Kind::Attack: modulator->attack = *value; break;
  case SliderTarget::Kind::Release: modulator->release = *value; break;
  case SliderTarget::Kind::Phase: modulator->phase = *value; break;
  case SliderTarget::Kind::Length: {
    const LfoLength length = *lengthNamed(word);
    modulator->lengthUnit = length.milliseconds ? "ms" : "beats";
    modulator->length = length.amount;
    modulator->lengthWord = lengthWord(length);
    break;
  }
  case SliderTarget::Kind::Control: break;
  }
}

bool SliderDrag::press(const SliderTarget& target, const SliderScale& scale,
                       double value) {
  if (busy_) return false;
  ++gestures_;
  busy_ = true;
  released_ = false;
  sentAny_ = false;
  target_ = target;
  scale_ = scale;
  value_ = sent_ = sliderValue(scale, value);
  key_ = kind_ + '-' + std::to_string(target.track) + '-' + std::to_string(gestures_);
  return true;
}

void SliderDrag::move(double value) {
  if (!busy_ || released_) return;
  value_ = sliderValue(scale_, value);
}

void SliderDrag::release() {
  if (!busy_) return;
  released_ = true;
  if (!sentAny_ && value_ == sent_) busy_ = false;
}

std::optional<std::string> SliderDrag::take() {
  if (!busy_ || value_ == sent_) return std::nullopt;
  sent_ = value_;
  sentAny_ = true;
  return gestureLine(key_, sliderLine(target_, sentWord(scale_, value_)));
}

void SliderDrag::settle() {
  if (released_ && value_ == sent_) busy_ = false;
}

} // namespace daw_gui
