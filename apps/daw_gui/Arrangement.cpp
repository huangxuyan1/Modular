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

// A sixteenth note is a quarter of a beat.
constexpr long long kSixteenthsPerBeat = 4;
constexpr long long kThousandthsPerSixteenth = 1000 / kSixteenthsPerBeat;

// A beat in whole thousandths, never before the song's start. Positions round
// here before they are split into bar and beat, so 3.9999 reads 2:1, not 1:5,
// and the counter reads 2.1.1 there, not 1.4.4.
long long thousandthsOf(double beat) {
  return std::llround(std::max(beat, 0.0) * 1000.0);
}

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

// The lanes' rows shown under the track in `row`.
std::size_t lanesUnder(const ArrangementView& view, std::size_t row) {
  return row < view.laneRows.size() ? view.laneRows[row].size() : 0;
}

// How many rows lie above the row's own: the rows before it and the lanes'
// rows under them.
std::size_t rowsAbove(const ArrangementView& view, std::size_t row) {
  std::size_t above = row;
  for (std::size_t before = 0; before < row && before < view.laneRows.size(); ++before)
    above += view.laneRows[before].size();
  return above;
}

Area stripAt(const ArrangementView& view, std::size_t shown) {
  const ArrangementFrame& frame = view.frame;
  return {frame.lanes.x,
          frame.lanes.y - view.rowScroll + static_cast<float>(shown) * frame.rowHeight,
          frame.lanes.width, frame.rowHeight};
}

// What the row on screen `shown` rows below the first holds: the row of a
// track or another node, and one of the track's lanes or none.
struct Place {
  std::size_t row = 0;
  std::optional<std::size_t> lane;
};
Place placeOf(const ArrangementView& view, std::size_t shown) {
  std::size_t row = 0;
  for (;;) {
    if (shown == 0) return {row, std::nullopt};
    const std::size_t lanes = lanesUnder(view, row);
    if (shown <= lanes) return {row, shown - 1};
    shown -= lanes + 1;
    ++row;
  }
}

long long shownAt(const ArrangementView& view, float y) {
  return static_cast<long long>(
      std::floor((y - view.frame.lanes.y + view.rowScroll) / view.frame.rowHeight));
}

} // namespace

long long rowAt(const ArrangementView& view, float y) {
  const long long shown = shownAt(view, y);
  if (shown < 0) return shown;
  return static_cast<long long>(placeOf(view, static_cast<std::size_t>(shown)).row);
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

void place(ArrangementView& view, const Area& area, float line) {
  const float width = std::max(area.width, 0.0f);
  const float height = std::max(area.height, 0.0f);
  const float headers = std::min(line * kHeaderLines, width / 3);
  const float ruler = std::min(line * kRulerLines, height);
  ArrangementFrame& frame = view.frame;
  frame.ruler = {area.x + headers, area.y, width - headers, ruler};
  frame.loopStrip = {frame.ruler.x, frame.ruler.y, frame.ruler.width,
                     ruler * kLoopStripShare};
  frame.headers = {area.x, area.y + ruler, headers, height - ruler};
  frame.lanes = {area.x + headers, area.y + ruler, width - headers, height - ruler};
  frame.rowHeight = line * kRowLines;
  view.timeline.left = frame.lanes.x;
}

void scrollRows(ArrangementView& view, float pixels, std::size_t rows) {
  const float most =
      std::max(0.0f, static_cast<float>(rowsAbove(view, rows)) * view.frame.rowHeight -
                         view.frame.lanes.height);
  view.rowScroll = std::clamp(view.rowScroll + pixels, 0.0f, most);
}

Area rowArea(const ArrangementView& view, std::size_t row) {
  return stripAt(view, rowsAbove(view, row));
}

Area laneRowArea(const ArrangementView& view, std::size_t row, std::size_t lane) {
  return stripAt(view, rowsAbove(view, row) + 1 + lane);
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
  const bool lane = inside(frame.lanes, x, y);
  if (!lane && !inside(frame.headers, x, y)) return hit;
  const long long shown = shownAt(view, y);
  if (shown < 0) return hit;
  const Place place = placeOf(view, static_cast<std::size_t>(shown));
  if (place.row >= data.tracks.size()) return hit;
  const auto row = place.row;
  hit.track = row;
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

std::string positionText(double beat) {
  const long long thousandths = thousandthsOf(beat);
  const long long perBar = static_cast<long long>(kBeatsPerBar) * 1000;
  const long long bar = thousandths / perBar + 1;
  return std::to_string(bar) + ':' +
         numberText(static_cast<double>(thousandths % perBar + 1000) / 1000.0);
}

std::string counterText(double beat) {
  // The place's thousandths, as positionText() rounds them, then down to the
  // sixteenth.
  const long long sixteenths = thousandthsOf(beat) / kThousandthsPerSixteenth;
  const long long perBar = static_cast<long long>(kBeatsPerBar) * kSixteenthsPerBeat;
  const long long inBar = sixteenths % perBar;
  return std::to_string(sixteenths / perBar + 1) + '.' +
         std::to_string(inBar / kSixteenthsPerBeat + 1) + '.' +
         std::to_string(inBar % kSixteenthsPerBeat + 1);
}

std::string seekLine(double beat) {
  return "seek " + positionText(std::floor(std::max(beat, 0.0)));
}

} // namespace daw_gui
