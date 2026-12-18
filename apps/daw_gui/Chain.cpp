#include "Chain.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

#include "LaneEdits.h"

namespace daw_gui {

namespace {

using modular::daw::ControlView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;

// How the view data describes a soundfont instrument, before its file and preset.
constexpr std::string_view kSoundFont = "soundfont ";
// The word before the dot in an instrument's controls' names.
constexpr std::string_view kInstrument = "instrument.";

// A soundfont set before instruments had controls, as its link says it.
constexpr char kOlderNote[] =
    "Set before instruments had controls, so it does not hear its clips' pedal or "
    "controllers. Sound... sets it again, with them.";

// The layout, in lines of the controls' height: the gap between rows and the
// padding inside a link, as shares of a line; a value's slider, a depth's, a
// strip's column, the space between columns, an arrow, the Sound... button, a
// note, and the narrowest a link is.
constexpr float kGapShare = 0.2f;
constexpr float kPaddingShare = 0.3f;
constexpr float kValueLines = 8.0f;
constexpr float kDepthLines = 8.5f;
constexpr float kStripLines = 8.0f;
constexpr float kColumnGapLines = 0.5f;
constexpr float kArrowLines = 1.5f;
constexpr float kButtonLines = 4.0f;
constexpr float kNoteLines = 16.0f;
constexpr float kNarrowestLines = 8.0f;
// A span this wide or wider is slid in whole numbers at the finest.
constexpr double kWholeSpan = 100;

// Every control of the track that is some modulator's own: a depth or a rate.
std::set<std::string> modulatorsControls(const TrackView& track) {
  std::set<std::string> names;
  for (const ControlView& control : track.controls)
    for (const ModulatorView& modulator : control.modulators) {
      if (!modulator.depth.empty()) names.insert(modulator.depth);
      if (!modulator.rate.empty()) names.insert(modulator.rate);
    }
  return names;
}

ChainLink instrumentOf(const TrackView& track) {
  ChainLink link;
  link.kind = ChainLink::Kind::Instrument;
  const std::string& described = track.instrument;
  if (described.rfind(kSoundFont, 0) == 0) {
    link.title = "Soundfont";
    link.detail = described.substr(kSoundFont.size());
    link.soundfont = true;
  } else if (described == "no instrument") {
    link.title = "No instrument";
  } else {
    link.title = "Instrument";
    if (described != "instrument") link.detail = described;
  }
  const std::set<std::string> owned = modulatorsControls(track);
  for (std::size_t i = 0; i < track.controls.size(); ++i) {
    const ControlView& control = track.controls[i];
    if (control.name.rfind(kInstrument, 0) != 0 || owned.contains(control.name)) continue;
    link.controls.push_back({i, chainLabel(control.name), builtInModulator(control)});
  }
  if (link.soundfont && link.controls.empty()) link.note = kOlderNote;
  return link;
}

// How many of `rows` rows go down a column of a link whose rows start at `top`
// and end by `bottom`: as many as fit, at least one.
std::size_t rowsPerColumn(float top, float bottom, float line, float gap) {
  const float fit = std::floor((bottom - top + gap) / (line + gap));
  return static_cast<std::size_t>(std::max(1.0f, fit));
}

std::size_t columnsFor(std::size_t rows, std::size_t perColumn) {
  return rows == 0 ? 0 : (rows + perColumn - 1) / perColumn;
}

} // namespace

std::vector<ChainLink> chainOf(const TrackView& track) {
  ChainLink strip;
  strip.kind = ChainLink::Kind::Strip;
  strip.title = "Mixer strip";
  return {instrumentOf(track), strip};
}

std::string chainLabel(const std::string& control) {
  const std::size_t dot = control.find('.');
  std::string label = dot == std::string::npos ? control : control.substr(dot + 1);
  std::replace(label.begin(), label.end(), '-', ' ');
  return label;
}

std::string builtInLabel(const ModulatorView& modulator) {
  return modulator.controller + " depth";
}

SliderScale chainScale(const ControlView& control) {
  const LaneScale lane = laneScale(control);
  SliderScale scale;
  scale.low = lane.bottom;
  scale.high = lane.top;
  const bool whole = lane.top - lane.bottom >= kWholeSpan;
  scale.step = whole ? std::max(lane.step, 1.0) : lane.step;
  return scale;
}

std::optional<ValueRange> addedRange(const TrackView& track, const ControlView& control,
                                     std::optional<double> playhead) {
  const auto builtIn = builtInModulator(control);
  if (!builtIn) return modulationRange(track, control, playhead);
  ControlView added = control;
  const auto at = static_cast<std::ptrdiff_t>(*builtIn);
  added.modulators.erase(added.modulators.begin() + at);
  return modulationRange(track, added, playhead);
}

ChainAreas placeChain(const std::vector<ChainLink>& chain, float x, float y, float height,
                      float line) {
  const float gap = line * kGapShare;
  const float padding = line * kPaddingShare;
  const float columnGap = line * kColumnGapLines;
  ChainAreas areas;
  areas.name = {x, y, std::max(line * kNarrowestLines, 0.0f), line};
  const float top = y + line + gap;
  // Room for the title and one row, however short the pane.
  const float tallest = 2 * padding + line + gap + line;
  const float boxHeight = std::max(y + height - top, tallest);
  const float titleY = top + padding;
  const float rowsTop = titleY + line + gap;
  const float rowsBottom = top + boxHeight - padding;
  const std::size_t perColumn = rowsPerColumn(rowsTop, rowsBottom, line, gap);

  float left = x;
  for (std::size_t i = 0; i < chain.size(); ++i) {
    const ChainLink& link = chain[i];
    if (i > 0) {
      areas.arrows.push_back({left, top, line * kArrowLines, boxHeight});
      left += line * kArrowLines;
    }
    LinkAreas at;
    const float inner = left + padding;
    float content = 0;
    if (link.kind == ChainLink::Kind::Strip) {
      // Its rows: mute and solo, volume, pan.
      const float width = line * kStripLines;
      const std::size_t columns = columnsFor(3, perColumn);
      const auto place = [&](std::size_t row) {
        const std::size_t column = row / perColumn;
        return Area{inner + static_cast<float>(column) * (width + columnGap),
                    rowsTop + static_cast<float>(row % perColumn) * (line + gap), width,
                    line};
      };
      const Area buttons = place(0);
      at.strip.mute = {buttons.x, buttons.y, line, line};
      at.strip.solo = {buttons.x + line + gap, buttons.y, line, line};
      at.strip.volume = place(1);
      at.strip.volumeField = at.strip.volume;
      at.strip.pan = place(2);
      content = static_cast<float>(columns) * width +
                static_cast<float>(columns - 1) * columnGap;
    } else if (!link.controls.empty()) {
      const bool depths = std::any_of(link.controls.begin(), link.controls.end(),
                                      [](const ChainControl& c) { return c.builtIn; });
      const float value = line * kValueLines;
      const float depth = depths ? line * kDepthLines : 0;
      const float width = depths ? value + gap + depth : value;
      const std::size_t columns = columnsFor(link.controls.size(), perColumn);
      for (std::size_t row = 0; row < link.controls.size(); ++row) {
        const float rowX =
            inner + static_cast<float>(row / perColumn) * (width + columnGap);
        const float rowY = rowsTop + static_cast<float>(row % perColumn) * (line + gap);
        at.rows.push_back({{rowX, rowY, value, line},
                           {rowX + value + gap, rowY, depth, line}});
      }
      content = static_cast<float>(columns) * width +
                static_cast<float>(columns - 1) * columnGap;
    } else if (!link.note.empty()) {
      content = line * kNoteLines;
    }
    const float width = std::max(content + 2 * padding, line * kNarrowestLines);
    at.box = {left, top, width, boxHeight};
    const float button = link.soundfont ? line * kButtonLines : 0;
    const float beside = button > 0 ? button + gap : 0;
    at.title = {inner, titleY, width - 2 * padding - beside, line};
    if (button > 0) at.button = {left + width - padding - button, titleY, button, line};
    if (!link.note.empty())
      at.note = {inner, rowsTop, width - 2 * padding,
                 std::max(rowsBottom - rowsTop, line)};
    areas.links.push_back(at);
    left += width;
  }
  areas.width = left - x;
  areas.height = top + boxHeight - y;
  areas.name.width = std::max(areas.width, areas.name.width);
  return areas;
}

} // namespace daw_gui
