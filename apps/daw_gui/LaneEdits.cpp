#include "LaneEdits.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>

#include "Faders.h"
#include "Gestures.h"
#include "LfoCurve.h"
#include "PianoRoll.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;

constexpr double kSilence = -std::numeric_limits<double>::infinity();
// A range wider than this has no sensible ends to draw a lane between, such
// as a modulator's depth, which takes any number a float holds.
constexpr double kWidestRange = 1e6;

bool silent(double value) { return std::isinf(value) && value < 0; }

// A beat to a thousandth, as a position is typed, never before the song's start.
double thousandth(double beat) {
  return std::max(0.0, std::round(beat * 1000.0) / 1000.0);
}

// The number a word of a line holds, as the session reads it: the value a
// preview shows is the one the line sets.
double wordValue(const LaneScale& scale, const std::string& word) {
  if (scale.flag) return word == "on" ? 1.0 : 0.0;
  if (word == "-inf") return kSilence;
  double value = 0;
  std::from_chars(word.data(), word.data() + word.size(), value);
  return value;
}

// 1, 2 or 5 of a power of ten, the least at or above `value`, which is
// positive.
double roundUp(double value) {
  const double power = std::pow(10.0, std::floor(std::log10(value)));
  for (const double times : {1.0, 2.0, 5.0})
    if (times * power >= value) return times * power;
  return 10.0 * power;
}

// About a two-hundredth of the span, as a power of ten, no finer than a
// thousandth, which a line writes.
double stepOf(double span) {
  if (!(span > 0) || !std::isfinite(span)) return 0.001;
  return std::max(0.001, std::pow(10.0, std::floor(std::log10(span / 200.0))));
}

// The rows' heights a point may lie between.
float topOf(const Area& row) { return row.y + kLaneMarginPixels; }
float footOf(const Area& row) { return row.y + row.height - kLaneMarginPixels; }

// The index of the spot nearest (x, y) within kGrabPixels across and up, the
// later on a tie, of `count` spots, each given by `spotAt` or absent.
template <class SpotAt>
std::optional<std::size_t> nearest(std::size_t count, SpotAt spotAt, float x, float y) {
  std::optional<std::size_t> found;
  float closest = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const std::optional<Spot> spot = spotAt(i);
    if (!spot || std::abs(spot->x - x) > kGrabPixels ||
        std::abs(spot->y - y) > kGrabPixels)
      continue;
    const float distance = std::hypot(spot->x - x, spot->y - y);
    if (!found || distance <= closest) {
      found = i;
      closest = distance;
    }
  }
  return found;
}

// The lane's points in beat order, numbered from 1; points `last` lists go
// after the others on a beat they share, as `point move` puts them.
void order(LaneView& lane, const std::vector<bool>& last) {
  std::vector<std::size_t> indexes(lane.points.size());
  std::iota(indexes.begin(), indexes.end(), std::size_t{0});
  std::stable_sort(indexes.begin(), indexes.end(), [&](std::size_t a, std::size_t b) {
    const auto& first = lane.points[a];
    const auto& second = lane.points[b];
    if (first.beat != second.beat) return first.beat < second.beat;
    return !last[a] && last[b];
  });
  std::vector<LanePointView> sorted;
  for (const std::size_t i : indexes) sorted.push_back(lane.points[i]);
  for (std::size_t i = 0; i < sorted.size(); ++i) sorted[i].number = i + 1;
  lane.points = std::move(sorted);
}

} // namespace

std::string laneWords(const LaneKey& lane) {
  if (lane.track == modular::kNoNode) return lane.control;
  return modular::daw::idText(lane.track) + ' ' + lane.control;
}

const LaneView* laneOf(const ViewData& view, const LaneKey& lane) {
  const auto& tempo = view.transport.tempoLane;
  if (lane.track == modular::kNoNode)
    return lane.control == "tempo" && tempo ? &*tempo : nullptr;
  for (const TrackView& track : view.tracks) {
    if (track.id != lane.track) continue;
    for (const ControlView& control : track.controls)
      if (control.name == lane.control && control.lane) return &*control.lane;
  }
  return nullptr;
}

const char* shapeName(Shape shape) {
  switch (shape) {
  case Shape::Straight: return "straight";
  case Shape::Hold: return "hold";
  case Shape::Curve: return "curve";
  }
  return "";
}

std::string laneAddLine(const LaneKey& lane) { return "lane add " + laneWords(lane); }
std::string laneRemoveLine(const LaneKey& lane) {
  return "lane remove " + laneWords(lane);
}

std::string laneEnableLine(const LaneKey& lane) {
  return "lane enable " + laneWords(lane);
}

std::string pointAddLine(const LaneKey& lane, double beat, const std::string& value,
                         const Bars& bars) {
  return "point add " + laneWords(lane) + ' ' + positionText(beat, bars) + ' ' + value;
}

std::string pointMoveLine(const LaneKey& lane, const std::vector<std::size_t>& numbers,
                          double beat, const std::optional<std::string>& value,
                          const Bars& bars) {
  std::string line = "point move " + laneWords(lane) + ' ' + noteNumbersText(numbers) +
                     ' ' + positionText(beat, bars);
  if (value) line += ' ' + *value;
  return line;
}

std::string pointShapeLine(const LaneKey& lane, const std::vector<std::size_t>& numbers,
                           Shape shape, std::optional<double> tension) {
  std::string line = "point shape " + laneWords(lane) + ' ' + noteNumbersText(numbers) +
                     ' ' + shapeName(shape);
  if (tension) line += ' ' + numberText(*tension);
  return line;
}

std::string pointRemoveLine(const LaneKey& lane,
                            const std::vector<std::size_t>& numbers) {
  return "point remove " + laneWords(lane) + ' ' + noteNumbersText(numbers);
}

std::vector<ControlItem> controlItems(NodeId track, const ControlView& control) {
  return laneItems({track, control.name}, control.lane ? &*control.lane : nullptr,
                   control.value.has_value());
}

std::vector<ControlItem> laneItems(const LaneKey& key, const LaneView* lane,
                                   bool canAdd) {
  if (!lane) return {{"Add lane", laneAddLine(key), canAdd}};
  return {{"Re-enable lane", laneEnableLine(key), lane->overridden},
          {"Remove lane", laneRemoveLine(key), true}};
}

bool anyOverridden(const ViewData& view) {
  if (view.transport.tempoLane && view.transport.tempoLane->overridden) return true;
  for (const TrackView& track : view.tracks)
    for (const ControlView& control : track.controls)
      if (control.lane && control.lane->overridden) return true;
  return false;
}

std::vector<std::vector<std::size_t>> shownLanes(const ViewData& view,
                                                 const std::set<NodeId>& folded) {
  std::vector<std::vector<std::size_t>> shown;
  for (const TrackView& track : view.tracks) {
    std::vector<std::size_t> lanes;
    if (!folded.contains(track.id))
      for (std::size_t i = 0; i < track.controls.size(); ++i)
        if (track.controls[i].lane || hasLfo(track.controls[i])) lanes.push_back(i);
    shown.push_back(std::move(lanes));
  }
  return shown;
}

LaneScale laneScale(const ControlView& control) {
  LaneScale scale;
  scale.low = control.low;
  scale.high = control.high;
  const bool decibels = control.units == "dB";
  if (control.flag) {
    scale.flag = true;
    scale.bottom = scale.low = 0;
    scale.top = scale.high = 1;
    scale.step = 1;
    return scale;
  }
  if (decibels && silent(control.low)) {
    scale.silence = true;
    scale.bottom = kFaderFloorDecibels;
    scale.top = control.high;
    scale.step = 0.1;
    return scale;
  }
  if (std::isfinite(control.low) && std::isfinite(control.high) &&
      control.high > control.low && control.high - control.low <= kWidestRange) {
    scale.bottom = control.low;
    scale.top = control.high;
  } else {
    // As far either side of 0 as the lane's points and the hand-set value go.
    double most = 1;
    if (control.value && std::isfinite(*control.value))
      most = std::max(most, std::abs(*control.value));
    if (control.lane)
      for (const LanePointView& point : control.lane->points)
        if (std::isfinite(point.value)) most = std::max(most, std::abs(point.value));
    const double reach = roundUp(most);
    scale.bottom = std::max(control.low, -reach);
    scale.top = std::min(control.high, reach);
  }
  scale.step = decibels ? 0.1 : stepOf(scale.top - scale.bottom);
  return scale;
}

float valueY(const LaneScale& scale, const Area& row, double value) {
  const float top = topOf(row);
  const float foot = footOf(row);
  double share = 0;
  if (scale.flag) share = value >= 0.5 ? 1 : 0;
  else if (silent(value) || (scale.silence && value <= scale.bottom)) share = 0;
  else if (scale.top > scale.bottom)
    share = std::clamp((value - scale.bottom) / (scale.top - scale.bottom), 0.0, 1.0);
  return foot - static_cast<float>(share) * (foot - top);
}

double valueAtY(const LaneScale& scale, const Area& row, float y) {
  const float top = topOf(row);
  const float foot = footOf(row);
  const double share =
      foot > top ? std::clamp(static_cast<double>((foot - y) / (foot - top)), 0.0, 1.0)
                 : 0.0;
  if (scale.flag) return share >= 0.5 ? 1 : 0;
  // The ends are the scale's own, so a lane reaches them however they round.
  const double between = scale.bottom + share * (scale.top - scale.bottom);
  double value = share >= 1   ? scale.top
                 : share <= 0 ? scale.bottom
                              : std::round(between / scale.step) * scale.step;
  if (scale.silence && value <= scale.bottom) return kSilence;
  return std::clamp(value, scale.low, scale.high);
}

std::string valueWord(const LaneScale& scale, double value) {
  if (scale.flag) return value >= 0.5 ? "on" : "off";
  if (silent(value)) return "-inf";
  return numberText(value);
}

Spot pointSpot(const ShownLane& lane, const LanePointView& point) {
  return {lane.timeline.x(point.beat), valueY(lane.scale, lane.row, point.value)};
}

std::optional<std::size_t> pointAt(const ShownLane& lane, float x, float y) {
  const auto spotAt = [&](std::size_t i) -> std::optional<Spot> {
    return pointSpot(lane, lane.lane.points[i]);
  };
  return nearest(lane.lane.points.size(), spotAt, x, y);
}

std::optional<std::size_t> segmentAt(const LaneView& lane, double beat) {
  const auto& points = lane.points;
  const auto after = std::upper_bound(
      points.begin(), points.end(), beat,
      [](double at, const LanePointView& point) { return at < point.beat; });
  if (after == points.begin() || after == points.end()) return std::nullopt;
  return static_cast<std::size_t>(after - points.begin()) - 1;
}

std::optional<Spot> curveHandle(const ShownLane& lane, std::size_t point) {
  const auto& points = lane.lane.points;
  if (point + 1 >= points.size() || points[point].shape != Shape::Curve)
    return std::nullopt;
  const double from = points[point].beat;
  const double to = points[point + 1].beat;
  if (!(to > from)) return std::nullopt;
  const double middle = (from + to) / 2;
  return Spot{lane.timeline.x(middle),
              valueY(lane.scale, lane.row, modular::daw::laneValueAt(lane.lane, middle))};
}

std::optional<std::size_t> handleAt(const ShownLane& lane, float x, float y) {
  const auto spotAt = [&](std::size_t i) { return curveHandle(lane, i); };
  return nearest(lane.lane.points.size(), spotAt, x, y);
}

std::vector<Spot> lanePath(const ShownLane& lane) {
  std::vector<Spot> path;
  if (lane.lane.points.empty() || lane.row.width <= 0) return path;
  const float left = std::floor(lane.row.x);
  const float right = lane.row.x + lane.row.width;
  for (float x = left; x <= right; x += 1.0f) {
    const double value = modular::daw::laneValueAt(lane.lane, lane.timeline.beat(x));
    path.push_back({x, valueY(lane.scale, lane.row, value)});
  }
  return path;
}

// --- the selection ----------------------------------------------------------

bool PointSelection::same(const Mark& mark, const LanePointView& point) {
  if (std::abs(mark.beat - point.beat) > 1e-6) return false;
  if (mark.value == point.value) return true;
  return std::abs(mark.value - point.value) <=
         1e-9 * std::max(1.0, std::abs(point.value));
}

void PointSelection::clear() {
  lane_ = {};
  marks_.clear();
}

bool PointSelection::marked(const LanePointView& point) const {
  return std::any_of(marks_.begin(), marks_.end(),
                     [&](const Mark& mark) { return same(mark, point); });
}

bool PointSelection::holds(const LaneKey& lane, const LanePointView& point) const {
  return lane == lane_ && marked(point);
}

void PointSelection::only(const LaneKey& lane, const LanePointView& point) {
  lane_ = lane;
  marks_ = {{point.beat, point.value}};
}

void PointSelection::toggle(const LaneKey& lane, const LanePointView& point) {
  if (lane != lane_) {
    only(lane, point);
    return;
  }
  const auto found = std::find_if(marks_.begin(), marks_.end(),
                                  [&](const Mark& mark) { return same(mark, point); });
  if (found != marks_.end()) {
    marks_.erase(found);
    if (marks_.empty()) lane_ = {};
    return;
  }
  marks_.push_back({point.beat, point.value});
}

void PointSelection::onlyNew(const LaneKey& lane,
                             const std::vector<LanePointView>& points) {
  lane_ = lane;
  marks_.clear();
  for (const LanePointView& point : points) marks_.push_back({point.beat, point.value});
}

std::vector<std::size_t> PointSelection::numbers(const LaneView& lane) const {
  std::vector<std::size_t> numbers;
  for (const LanePointView& point : lane.points)
    if (marked(point)) numbers.push_back(point.number);
  return numbers;
}

void PointSelection::keepOnly(const LaneView* lane) {
  if (!lane) {
    clear();
    return;
  }
  std::erase_if(marks_, [&](const Mark& mark) {
    return std::none_of(lane->points.begin(), lane->points.end(),
                        [&](const LanePointView& point) { return same(mark, point); });
  });
  if (marks_.empty()) lane_ = {};
}

// --- the drag ---------------------------------------------------------------

void PointDrag::press(const ShownLane& lane, PointSelection& selection, float x, float y,
                      bool modifier, bool free, bool twice) {
  *this = PointDrag{};
  shown_ = lane;
  preview_ = lane.lane;
  pressX_ = x;
  pressY_ = y;
  const auto& points = lane.lane.points;
  if (const auto point = pointAt(lane, x, y)) {
    const LanePointView& pressed = points[*point];
    if (modifier) {
      selection.toggle(lane.key, pressed);
      return;
    }
    if (!selection.holds(lane.key, pressed)) selection.only(lane.key, pressed);
    kind_ = Kind::Move;
    grabbed_ = *point;
    for (std::size_t i = 0; i < points.size(); ++i)
      if (selection.holds(lane.key, points[i])) moved_.push_back(i);
    if (moved_.empty()) moved_ = {*point};
    return;
  }
  if (const auto curve = handleAt(lane, x, y)) {
    kind_ = Kind::Tension;
    grabbed_ = *curve;
    tension_ = points[*curve].tension;
    return;
  }
  if (modifier) return;
  // On an empty part of the lane a double click adds a point; one click only
  // leaves no point selected.
  if (!twice) {
    selection.clear();
    return;
  }
  kind_ = Kind::Add;
  update(x, y, free);
}

void PointDrag::move(float x, float y, bool free) {
  if (!pressed()) return;
  if (!dragging_ && kind_ != Kind::Add &&
      std::hypot(x - pressX_, y - pressY_) < kDragPixels)
    return;
  dragging_ = true;
  update(x, y, free);
}

void PointDrag::update(float x, float y, bool free) {
  const LaneScale& scale = shown_.scale;
  const Area& row = shown_.row;
  const Timeline& timeline = shown_.timeline;
  const auto& points = shown_.lane.points;
  if (kind_ == Kind::Add) {
    const double beat = timeline.beat(x);
    beat_ = free ? thousandth(beat) : shown_.grid.nearest(beat);
    const std::string word = valueWord(scale, valueAtY(scale, row, y));
    valueWord_ = word;
    value_ = wordValue(scale, word);
    LanePointView added;
    added.beat = beat_;
    added.value = value_;
    added.shape = scale.flag ? Shape::Hold : Shape::Straight;
    preview_ = shown_.lane;
    // After any point on its beat, as `point add` puts it.
    const auto at = std::upper_bound(
        preview_.points.begin(), preview_.points.end(), beat_,
        [](double beat, const LanePointView& point) { return beat < point.beat; });
    preview_.points.insert(at, added);
    for (std::size_t i = 0; i < preview_.points.size(); ++i)
      preview_.points[i].number = i + 1;
    marks_ = {added};
    return;
  }
  if (kind_ == Kind::Tension) {
    const LanePointView& from = points[grabbed_];
    const LanePointView& to = points[grabbed_ + 1];
    // Dragged up, the handle rises: a curve rising toward its end bends
    // toward its end's value first, one falling toward its start's.
    const float fromY = valueY(scale, row, from.value);
    const float toY = valueY(scale, row, to.value);
    const double sign = toY < fromY ? 1.0 : toY > fromY ? -1.0 : 0.0;
    const double half = std::max(1.0f, (row.height - 2 * kLaneMarginPixels) / 2);
    const double bent = from.tension + sign * (pressY_ - y) / half;
    tension_ = std::clamp(std::round(bent * 100.0) / 100.0, -1.0, 1.0);
    preview_ = shown_.lane;
    preview_.points[grabbed_].tension = tension_;
    return;
  }
  // A move. The beats: the point pressed follows the pointer, snapped, and the
  // others keep their distance; none goes before the song's start.
  const LanePointView& grabbed = points[grabbed_];
  const double target = grabbed.beat + (timeline.beat(x) - timeline.beat(pressX_));
  const double placed = free ? thousandth(target) : shown_.grid.nearest(target);
  double shift = placed - grabbed.beat;
  double earliest = grabbed.beat;
  for (const std::size_t i : moved_) earliest = std::min(earliest, points[i].beat);
  shift = std::max(shift, -earliest);
  const std::size_t lead = moved_.front();
  beat_ = points[lead].beat + shift;

  // The values, once the pointer has gone kDragPixels up or down: the point
  // pressed takes the value at its height moved as far as the pointer, and
  // the others move by as much, as `point move` moves them by its first.
  if (std::abs(y - pressY_) >= kDragPixels) vertical_ = true;
  const double pointed =
      vertical_ ? valueAtY(scale, row, valueY(scale, row, grabbed.value) + (y - pressY_))
                : grabbed.value;
  LaneView next = shown_.lane;
  valueWord_.reset();
  if (scale.flag) {
    // A switch flips them all, each from what it was.
    if ((pointed >= 0.5) != (grabbed.value >= 0.5)) {
      valueWord_ = valueWord(scale, points[lead].value >= 0.5 ? 0.0 : 1.0);
      for (const std::size_t i : moved_)
        next.points[i].value = points[i].value >= 0.5 ? 0.0 : 1.0;
    }
  } else if (moved_.size() == 1) {
    if (pointed != grabbed.value) {
      valueWord_ = valueWord(scale, pointed);
      next.points[grabbed_].value = wordValue(scale, *valueWord_);
    }
  } else if (!silent(points[lead].value)) {
    // By the same distance, which keeps every value in the control's range; a
    // point at silence stays there.
    const auto finite = [&](double value) {
      return silent(value) ? scale.bottom : value;
    };
    double low = -std::numeric_limits<double>::infinity();
    double high = std::numeric_limits<double>::infinity();
    for (const std::size_t i : moved_) {
      if (silent(points[i].value)) continue;
      low = std::max(low, scale.low - points[i].value);
      high = std::min(high, scale.high - points[i].value);
    }
    const double distance =
        std::clamp(finite(pointed) - finite(grabbed.value), low, high);
    const double from = points[lead].value;
    double to = std::round((from + distance) / scale.step) * scale.step;
    if (to - from > high) to -= scale.step;
    if (to - from < low) to += scale.step;
    const std::string word = valueWord(scale, to);
    const double moved = wordValue(scale, word) - from;
    if (moved != 0) {
      valueWord_ = word;
      for (const std::size_t i : moved_)
        if (!silent(points[i].value)) next.points[i].value = points[i].value + moved;
      next.points[lead].value = wordValue(scale, word);
    }
  }
  std::vector<bool> last(points.size());
  for (const std::size_t i : moved_) {
    next.points[i].beat = points[i].beat + shift;
    last[i] = true;
  }
  marks_.clear();
  for (const std::size_t i : moved_) marks_.push_back(next.points[i]);
  changed_ = shift != 0 || valueWord_.has_value();
  order(next, last);
  preview_ = std::move(next);
}

bool PointDrag::marks(const LanePointView& point) const {
  if (!shows()) return false;
  return std::any_of(marks_.begin(), marks_.end(), [&](const LanePointView& mark) {
    return mark.beat == point.beat && mark.value == point.value;
  });
}

std::optional<std::string> PointDrag::release(PointSelection& selection) {
  if (!pressed()) return std::nullopt;
  const auto& points = shown_.lane.points;
  std::optional<std::string> line;
  if (kind_ == Kind::Add) {
    line = pointAddLine(shown_.key, beat_, *valueWord_, shown_.grid.bars());
    selection.onlyNew(shown_.key, marks_);
  } else if (kind_ == Kind::Move && !dragging_) {
    selection.only(shown_.key, points[grabbed_]);
  } else if (kind_ == Kind::Move && changed_) {
    std::vector<std::size_t> numbers;
    for (const std::size_t i : moved_) numbers.push_back(points[i].number);
    line = pointMoveLine(shown_.key, numbers, beat_, valueWord_, shown_.grid.bars());
    selection.onlyNew(shown_.key, marks_);
  } else if (kind_ == Kind::Tension && dragging_ &&
             tension_ != points[grabbed_].tension) {
    line = pointShapeLine(shown_.key, {points[grabbed_].number}, Shape::Curve, tension_);
  }
  if (!line) {
    *this = PointDrag{};
    return std::nullopt;
  }
  pending_ = true;
  return line;
}

} // namespace daw_gui
