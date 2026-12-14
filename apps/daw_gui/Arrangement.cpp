#include "Arrangement.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>

namespace daw_gui {

namespace {

// The parts' sizes, in lines of text: the headers' width, the ruler's height
// and a row's height, and the share of the ruler the loop strip takes. The
// headers take at most a third of the arrangement. A header holds the track's
// name, its instrument and its mixer controls (Faders.h).
constexpr float kHeaderLines = 12.0f;
constexpr float kRulerLines = 2.0f;
constexpr float kLoopStripShare = 0.4f;
constexpr float kRowLines = 3.4f;
// A modulator's row holds one line of controls with a gap above and below.
constexpr float kModulatorRowLines = 1.4f;
// The signature lane's height, in lines of text.
constexpr float kSignatureLines = 1.0f;

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

// A row under a track, top to bottom: one of its lanes, by its index in
// laneRows, or one of its modulators, by its index in modulatorRows.
struct UnderRow {
  std::optional<std::size_t> lane;
  std::optional<std::size_t> modulator;
  float height = 0;
};

// The rows under the track in `row`: each control's lane, then its
// modulators', in the order of the track's controls.
std::vector<UnderRow> underRows(const ArrangementView& view, std::size_t row) {
  static const std::vector<std::size_t> noLanes;
  static const std::vector<ModulatorRow> noModulators;
  const auto& lanes = row < view.laneRows.size() ? view.laneRows[row] : noLanes;
  const auto& modulators =
      row < view.modulatorRows.size() ? view.modulatorRows[row] : noModulators;
  std::vector<UnderRow> under;
  std::size_t lane = 0, modulator = 0;
  while (lane < lanes.size() || modulator < modulators.size()) {
    if (lane < lanes.size() &&
        (modulator == modulators.size() || lanes[lane] <= modulators[modulator].control))
      under.push_back({lane++, std::nullopt, view.frame.rowHeight});
    else
      under.push_back({std::nullopt, modulator++, view.frame.modulatorHeight});
  }
  return under;
}

// How tall the rows under the track in `row` are together.
float heightUnder(const ArrangementView& view, std::size_t row) {
  float height = 0;
  if (row < view.laneRows.size())
    height += static_cast<float>(view.laneRows[row].size()) * view.frame.rowHeight;
  if (row < view.modulatorRows.size())
    height +=
        static_cast<float>(view.modulatorRows[row].size()) * view.frame.modulatorHeight;
  return height;
}

// How far below the first row's top the row's own starts: the rows before it
// and the rows under them.
float topOf(const ArrangementView& view, std::size_t row) {
  float top = 0;
  for (std::size_t before = 0; before < row; ++before)
    top += view.frame.rowHeight + heightUnder(view, before);
  return top;
}

Area stripAt(const ArrangementView& view, float top, float height) {
  const ArrangementFrame& frame = view.frame;
  return {frame.lanes.x, frame.lanes.y - view.rowScroll + top, frame.lanes.width, height};
}

// The strip of the row under the track in `row` that `found` picks.
template <class Found>
Area underArea(const ArrangementView& view, std::size_t row, Found found) {
  float top = topOf(view, row) + view.frame.rowHeight;
  for (const UnderRow& each : underRows(view, row)) {
    if (found(each)) return stripAt(view, top, each.height);
    top += each.height;
  }
  return stripAt(view, top, view.frame.rowHeight);
}

// What the row on screen `offset` pixels below the first row's top holds: the
// row of a track or another node, and one of the track's lanes or modulators,
// or neither.
struct Place {
  std::size_t row = 0;
  std::optional<std::size_t> lane;
  std::optional<std::size_t> modulator;
};
Place placeOf(const ArrangementView& view, float offset) {
  const float height = view.frame.rowHeight;
  const std::size_t withRows = std::max(view.laneRows.size(), view.modulatorRows.size());
  std::size_t row = 0;
  for (; row < withRows; ++row) {
    if (offset < height) return {row};
    offset -= height;
    for (const UnderRow& each : underRows(view, row)) {
      if (offset < each.height) return {row, each.lane, each.modulator};
      offset -= each.height;
    }
  }
  // Past them, every row is a row's height.
  return {row + static_cast<std::size_t>(std::floor(offset / height))};
}

// How far below the first row's top y lies; below zero above it.
float offsetOf(const ArrangementView& view, float y) {
  return y - view.frame.lanes.y + view.rowScroll;
}

} // namespace

long long rowAt(const ArrangementView& view, float y) {
  const float offset = offsetOf(view, y);
  if (offset < 0)
    return static_cast<long long>(std::floor(offset / view.frame.rowHeight));
  return static_cast<long long>(placeOf(view, offset).row);
}

float Timeline::x(double beat) const {
  return left + static_cast<float>((beat - scroll) * pixelsPerBeat);
}

double Timeline::beat(float x) const { return scroll + (x - left) / pixelsPerBeat; }

void zoomAt(Timeline& timeline, float x, float factor) {
  const double under = timeline.beat(x);
  timeline.pixelsPerBeat = std::clamp(timeline.pixelsPerBeat * factor,
                                      kFewestPixelsPerBeat, kMostPixelsPerBeat);
  timeline.scroll = std::max(0.0, under - (x - timeline.left) / timeline.pixelsPerBeat);
}

void scrollBy(Timeline& timeline, float pixels) {
  timeline.scroll = std::max(0.0, timeline.scroll + pixels / timeline.pixelsPerBeat);
}

void place(ArrangementView& view, const Area& area, float line, bool tempoLane) {
  const float width = std::max(area.width, 0.0f);
  const float height = std::max(area.height, 0.0f);
  const float headers = std::min(line * kHeaderLines, width / 3);
  const float ruler = std::min(line * kRulerLines, height);
  const float signatures = std::min(line * kSignatureLines, height - ruler);
  // The tempo lane, a row's height, when the song has one.
  const float tempo = tempoLane ? std::min(line * kRowLines, height - ruler - signatures)
                                : 0.0f;
  const float top = ruler + signatures + tempo;
  ArrangementFrame& frame = view.frame;
  frame.ruler = {area.x + headers, area.y, width - headers, ruler};
  frame.loopStrip = {frame.ruler.x, frame.ruler.y, frame.ruler.width,
                     ruler * kLoopStripShare};
  frame.signatureLane = {area.x + headers, area.y + ruler, width - headers, signatures};
  frame.signatureName = {area.x, area.y + ruler, headers, signatures};
  const float tempoTop = area.y + ruler + signatures;
  frame.tempoLane = {area.x + headers, tempoTop, width - headers, tempo};
  frame.tempoName = {area.x, tempoTop, headers, tempo};
  frame.headers = {area.x, area.y + top, headers, height - top};
  frame.lanes = {area.x + headers, area.y + top, width - headers, height - top};
  frame.rowHeight = line * kRowLines;
  frame.modulatorHeight = line * kModulatorRowLines;
  view.timeline.left = frame.lanes.x;
}

void scrollRows(ArrangementView& view, float pixels, std::size_t rows) {
  const float most = std::max(0.0f, topOf(view, rows) - view.frame.lanes.height);
  view.rowScroll = std::clamp(view.rowScroll + pixels, 0.0f, most);
}

Area rowArea(const ArrangementView& view, std::size_t row) {
  return stripAt(view, topOf(view, row), view.frame.rowHeight);
}

Area laneRowArea(const ArrangementView& view, std::size_t row, std::size_t lane) {
  return underArea(view, row,
                   [&](const UnderRow& each) { return each.lane == lane; });
}

Area modulatorRowArea(const ArrangementView& view, std::size_t row,
                      std::size_t modulator) {
  return underArea(view, row,
                   [&](const UnderRow& each) { return each.modulator == modulator; });
}

Area clipArea(const ArrangementView& view, std::size_t row,
              const modular::daw::ClipView& clip) {
  const Area strip = rowArea(view, row);
  const float left = view.timeline.x(clip.start);
  return {left, strip.y, view.timeline.x(clip.start + clip.length) - left, strip.height};
}

Hit hitTest(const ArrangementView& view, const modular::daw::ViewData& data, float x,
            float y) {
  const ArrangementFrame& frame = view.frame;
  Hit hit;
  if (frame.rowHeight <= 0) return hit;
  if (inside(frame.ruler, x, y)) {
    hit.kind = Hit::Kind::Ruler;
    hit.beat = view.timeline.beat(x);
    return hit;
  }
  if (inside(frame.signatureLane, x, y)) {
    hit.kind = Hit::Kind::SignatureLane;
    hit.beat = view.timeline.beat(x);
    return hit;
  }
  if (inside(frame.tempoLane, x, y)) {
    hit.kind = Hit::Kind::TempoLane;
    hit.beat = view.timeline.beat(x);
    return hit;
  }
  if (inside(frame.tempoName, x, y)) {
    hit.kind = Hit::Kind::TempoHeader;
    return hit;
  }
  const bool lane = inside(frame.lanes, x, y);
  if (!lane && !inside(frame.headers, x, y)) return hit;
  const float offset = offsetOf(view, y);
  if (offset < 0) return hit;
  const Place place = placeOf(view, offset);
  if (place.row >= data.tracks.size()) return hit;
  const auto row = place.row;
  hit.track = row;
  if (place.modulator) {
    // A modulator's row: its control's and its own index, if the view still
    // has them.
    const ModulatorRow shown = view.modulatorRows[row][*place.modulator];
    const auto& controls = data.tracks[row].controls;
    if (shown.control >= controls.size() ||
        shown.modulator >= controls[shown.control].modulators.size())
      return Hit{};
    hit.kind = Hit::Kind::Modulator;
    hit.control = shown.control;
    hit.modulatorRow = *place.modulator;
    hit.beat = view.timeline.beat(x);
    return hit;
  }
  if (place.lane) {
    // A control's lane: the index of its control, if the view still has it.
    const std::size_t control = view.laneRows[row][*place.lane];
    if (control >= data.tracks[row].controls.size()) return Hit{};
    hit.kind = lane ? Hit::Kind::Automation : Hit::Kind::AutomationHeader;
    hit.control = control;
    hit.laneRow = *place.lane;
    hit.beat = view.timeline.beat(x);
    return hit;
  }
  if (!lane) {
    hit.kind = Hit::Kind::Header;
    return hit;
  }
  hit.beat = view.timeline.beat(x);
  const auto& clips = data.tracks[row].clips;
  for (std::size_t i = clips.size(); i-- > 0;) {
    const Area area = clipArea(view, row, clips[i]);
    if (x >= area.x && x < area.x + area.width) {
      hit.kind = Hit::Kind::Clip;
      hit.clip = i;
      return hit;
    }
  }
  hit.kind = Hit::Kind::Lane;
  return hit;
}

std::string numberText(double value) {
  const double rounded = static_cast<double>(std::llround(value * 1000.0)) / 1000.0;
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, rounded);
  return std::string(text, result.ptr);
}

} // namespace daw_gui
