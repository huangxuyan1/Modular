#include "Faders.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::TrackView;
using modular::daw::ViewData;
using modular::daw::idText;

constexpr double kSilence = -std::numeric_limits<double>::infinity();

// The parts of a control's height left between two controls, and around them.
constexpr float kGapShare = 0.2f;
// A strip's width, and the share of what is under the pan fader that the
// volume fader takes beside the meter, both in controls' heights.
constexpr float kStripLines = 4.5f;
constexpr float kStripGapLines = 0.5f;
constexpr float kFaderShare = 0.5f;
// The share of a header's controls row the volume fader takes beside the pan.
constexpr float kHeaderVolumeShare = 0.6f;

// A number with one decimal, never "-0.0".
std::string oneDecimal(double value) {
  if (std::abs(value) < 0.05) value = 0.0;
  char text[32];
  std::snprintf(text, sizeof text, "%.1f", value);
  return text;
}

// A value as a line writes it: "-inf", or its shortest form, never "-0".
std::string valueWord(double value) {
  if (std::isinf(value)) return value < 0 ? "-inf" : "inf";
  return numberText(value + 0.0);
}

std::string id(NodeId track) { return idText(track).substr(1); }

} // namespace

double volumeValue(double decibels) {
  const double rounded = std::round(decibels * 10.0) / 10.0;
  if (std::isnan(rounded) || rounded <= kFaderFloorDecibels) return kSilence;
  return std::min(rounded, kFaderTopDecibels) + 0.0;
}

double panValue(double pan) {
  return std::clamp(std::round(pan * 100.0) / 100.0, -1.0, 1.0) + 0.0;
}

std::string volumeLine(NodeId track, double decibels) {
  return "track volume " + idText(track) + ' ' + valueWord(volumeValue(decibels));
}

std::string panLine(NodeId track, double pan) {
  return "track pan " + idText(track) + ' ' + valueWord(panValue(pan));
}

std::string muteLine(NodeId track, bool on) {
  return "track mute " + idText(track) + (on ? " on" : " off");
}

std::string soloLine(NodeId track, bool on) {
  return "track solo " + idText(track) + (on ? " on" : " off");
}

std::string gestureLine(const std::string& key, const std::string& line) {
  return "gesture " + key + ' ' + line;
}

std::string decibelsText(double decibels) {
  const double value = volumeValue(decibels);
  return std::isinf(value) ? std::string("-inf") : oneDecimal(value);
}

std::string volumeText(double decibels) { return decibelsText(decibels) + " dB"; }

std::string panText(double pan) {
  const double value = panValue(pan);
  const long percent = std::lround(std::abs(value) * 100.0);
  if (percent == 0) return "C";
  return (value < 0 ? "L" : "R") + std::to_string(percent);
}

std::optional<double> trackLevel(const ViewData& view, NodeId track) {
  for (const auto& meter : view.transport.levels)
    if (meter.track == track) return meter.level;
  return std::nullopt;
}

float meterFill(std::optional<double> level) {
  if (!level || !(*level > 0)) return 0.0f;
  const double decibels = 20.0 * std::log10(*level);
  return static_cast<float>(
      std::clamp(1.0 - decibels / kFaderFloorDecibels, 0.0, 1.0));
}

std::string levelText(std::optional<double> level) {
  if (!level || !(*level > 0)) return "-inf";
  return oneDecimal(20.0 * std::log10(*level));
}

bool heard(const ViewData& view, const TrackView& track) {
  if (track.mute) return false;
  if (track.solo) return true;
  return std::none_of(view.tracks.begin(), view.tracks.end(),
                      [](const TrackView& other) { return other.solo; });
}

bool FaderDrag::press(NodeId track, Fader fader, double value) {
  if (busy()) return false;
  ++gestures_;
  track_ = track;
  fader_ = fader;
  released_ = false;
  value_ = sent_ = fader == Fader::Volume ? volumeValue(value) : panValue(value);
  key_ = (fader == Fader::Volume ? "volume-" : "pan-") + id(track) + '-' +
         std::to_string(gestures_);
  return true;
}

void FaderDrag::move(double value) {
  if (!busy() || released_) return;
  value_ = fader_ == Fader::Volume ? volumeValue(value) : panValue(value);
}

void FaderDrag::release() {
  if (!busy()) return;
  released_ = true;
  if (value_ == sent_) track_ = modular::kNoNode;
}

std::optional<std::string> FaderDrag::take() {
  if (!busy() || value_ == sent_) return std::nullopt;
  sent_ = value_;
  std::string line = gestureLine(
      key_,
      fader_ == Fader::Volume ? volumeLine(track_, value_) : panLine(track_, value_));
  if (released_) track_ = modular::kNoNode;
  return line;
}

bool FaderDrag::holds(NodeId track, Fader fader) const {
  return busy() && track_ == track && fader_ == fader;
}

MixerControls headerControls(const ArrangementView& view, std::size_t row, float line) {
  const Area strip = rowArea(view, row);
  const Area& headers = view.frame.headers;
  const float gap = line * kGapShare;
  const float y = strip.y + strip.height - line - gap;
  MixerControls controls;
  controls.mute = {headers.x + gap, y, line, line};
  controls.solo = {controls.mute.x + line + gap, y, line, line};
  const float left = controls.solo.x + line + gap;
  const float faders = std::max(0.0f, headers.x + headers.width - gap - left - gap);
  const float volume = faders * kHeaderVolumeShare;
  controls.volume = {left, y, volume, line};
  controls.pan = {left + volume + gap, y, faders - volume, line};
  return controls;
}

float stripStride(float line) { return line * (kStripLines + kStripGapLines); }

StripAreas stripAt(float originX, float originY, float height, std::size_t index,
                   float line) {
  const float gap = line * kGapShare;
  const float width = line * kStripLines;
  const float x = originX + static_cast<float>(index) * stripStride(line);
  float y = originY;
  StripAreas strip;
  strip.name = {x, y, width, line};
  y += line + gap;
  const float half = (width - gap) / 2;
  strip.controls.mute = {x, y, half, line};
  strip.controls.solo = {x + half + gap, y, half, line};
  y += line + gap;
  strip.controls.pan = {x, y, width, line};
  y += line + gap;
  strip.readout = {x, std::max(y, originY + height - line), width, line};
  const float tall = std::max(0.0f, strip.readout.y - gap - y);
  const float fader = (width - gap) * kFaderShare;
  strip.controls.volume = {x, y, fader, tall};
  strip.meter = {x + fader + gap, y, width - fader - gap, tall};
  return strip;
}

} // namespace daw_gui
