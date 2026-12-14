#include "TempoEdits.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"
#include "Signatures.h"

namespace daw_gui {

namespace {

using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::ViewData;

// The tempos the DAW takes, in beats per minute, and the one a song without a
// tempo is drawn around.
constexpr double kSlowestTempo = 1;
constexpr double kFastestTempo = 1000;
constexpr double kPlainTempo = 120;
// The lane spans at least this much either side of its tempos, out to whole
// tens.
constexpr double kLeastRoom = 40;
constexpr double kScaleUnit = 10;

} // namespace

LaneKey tempoLaneKey() { return {modular::kNoNode, "tempo"}; }

std::vector<ControlItem> tempoItems(const ViewData& view) {
  const LaneKey key = tempoLaneKey();
  const auto& lane = view.transport.tempoLane;
  if (!lane) return {{"Add lane", laneAddLine(key), view.tempo.has_value()}};
  return {{"Re-enable lane", laneEnableLine(key), lane->overridden},
          {"Remove lane", laneRemoveLine(key), true}};
}

LaneScale tempoScale(const ViewData& view) {
  std::vector<double> tempos;
  if (view.tempo) tempos.push_back(*view.tempo);
  if (view.transport.tempoLane)
    for (const LanePointView& point : view.transport.tempoLane->points)
      tempos.push_back(point.value);
  std::erase_if(tempos, [](double tempo) { return !std::isfinite(tempo); });
  if (tempos.empty()) tempos.push_back(kPlainTempo);
  const auto [slowest, fastest] = std::minmax_element(tempos.begin(), tempos.end());
  const double room = std::max(kLeastRoom, (*fastest - *slowest) / 2);
  LaneScale scale;
  scale.low = kSlowestTempo;
  scale.high = kFastestTempo;
  scale.bottom =
      std::max(kSlowestTempo, std::floor((*slowest - room) / kScaleUnit) * kScaleUnit);
  scale.top =
      std::min(kFastestTempo, std::ceil((*fastest + room) / kScaleUnit) * kScaleUnit);
  scale.step = 1;
  return scale;
}

std::optional<ShownLane> shownTempoLane(const ArrangementView& arrangement,
                                        const ViewData& view) {
  const LaneView* lane = laneOf(view, tempoLaneKey());
  const Area& row = arrangement.frame.tempoLane;
  if (!lane || row.height <= 0) return std::nullopt;
  ShownLane shown;
  shown.key = tempoLaneKey();
  shown.lane = *lane;
  shown.scale = tempoScale(view);
  shown.row = row;
  shown.timeline = arrangement.timeline;
  shown.grid = gridOf(arrangement.timeline, barsOf(view));
  return shown;
}

std::optional<double> shownTempo(const ViewData& view, std::optional<double> playhead) {
  const auto& lane = view.transport.tempoLane;
  if (lane && !lane->overridden && !lane->points.empty())
    return modular::daw::laneValueAt(*lane, playhead.value_or(0.0));
  return view.tempo;
}

} // namespace daw_gui
