#include "LaneCommands.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>

#include "Bars.h"
#include "Controls.h"
#include "Lanes.h"
#include "Mixer.h"
#include "Project.h"
#include "TempoLane.h"
#include "Views.h"

namespace modular::daw {
namespace {

using Words = std::vector<std::string>;
using nodes::LinePoint;
using nodes::LineShape;

void expect(const Words& words, std::size_t least, std::size_t most,
            const std::string& usage) {
  if (words.size() < least || words.size() > most)
    throw std::invalid_argument("usage: " + usage);
}

// Whether the lane named from words[at] is the tempo lane: the word `tempo`.
bool namesTempo(const Words& words, std::size_t at) {
  return words.size() > at && words[at] == "tempo";
}

// How many words the lane named from words[at] takes: 1 for `tempo`, 2 for
// `<track> <control>`.
std::size_t laneWords(const Words& words, std::size_t at) {
  return namesTempo(words, at) ? 1 : 2;
}

// A command's usage for the lane named from words[at]: the tempo lane's has
// `tempo` for `<track> <control>`.
std::string usageFor(const char* usage, const Words& words, std::size_t at) {
  std::string text = usage;
  constexpr std::string_view control = "<track> <control>";
  if (namesTempo(words, at)) text.replace(text.find(control), control.size(), "tempo");
  return text;
}

// The lane a command names from words[at]: `tempo`, or a track and any control
// it lists, a modulator's depth or rate included (controlNamed).
struct LaneTarget {
  NodeId track = kNoNode; // kNoNode for the tempo lane
  const ControlKind* kind = nullptr;
  std::string control; // "volume", "pan.mod1.depth", "tempo"
  std::string name;    // "Keys volume", "the tempo"
  bool tempo() const { return track == kNoNode; }
};

LaneTarget laneTarget(const Workspace& project, const Words& words, std::size_t at,
                      const TrackFinder& findTrack) {
  if (namesTempo(words, at)) return {kNoNode, &tempoKind(), "tempo", "the tempo"};
  const auto track = findTrack(words[at]);
  const auto trackName = nameOf(project, {}, track);
  const auto& control = words[at + 1];
  const auto found = controlNamed(project, track, control);
  if (!found)
    throw std::invalid_argument("control: " + trackName + " has no control named " +
                                control);
  return {track, found->kind, control, trackName + ' ' + control};
}

// The tempo lane, refused without one.
TempoLane heldTempoLane(const Workspace& project) {
  auto lane = tempoLaneOf(project);
  if (!lane) throw std::invalid_argument("lane: the tempo has no lane");
  return std::move(*lane);
}

// The lane's points as the graph holds them, and what a point at minus
// infinity counts as inside a ramp, refused as laneControl refuses or without
// a tempo lane.
struct Drawn {
  std::vector<LinePoint> points;
  double floor = 0.0;
};
Drawn drawnOf(const Workspace& project, const LaneTarget& target) {
  if (target.tempo()) return {heldTempoLane(project).points, target.kind->low};
  const auto lane = *laneOf(project, laneControl(project, target.track, target.control));
  return {lane.points, lane.floor};
}

std::vector<LinePoint> pointsOf(const Workspace& project, const LaneTarget& target) {
  return drawnOf(project, target).points;
}

// Replaces the lane's points, as setLanePoints and setTempoPoints do.
void setPoints(Workspace& project, const LaneTarget& target,
               std::vector<LinePoint> points) {
  if (target.tempo()) setTempoPoints(project, std::move(points));
  else setLanePoints(project, target.track, target.control, std::move(points));
}

// "-6 dB", "on", "-0.5".
std::string valueText(const ControlKind& kind, double value) {
  return controlValueText(ControlView{kind.name, kind.units, kind.flag, value});
}

// "curve 0.5", "hold".
std::string shapeText(const LinePoint& point) {
  std::string text = shapeWord(point.shape);
  if (point.shape == LineShape::Curve) text += ' ' + formatNumber(point.tension);
  return text;
}

// "point 3" or "2 points".
std::string pointsText(const std::vector<std::size_t>& numbers) {
  return numbers.size() == 1 ? "point " + std::to_string(numbers[0])
                             : std::to_string(numbers.size()) + " points";
}

// Point numbers as `points` prints them: "3", "1,4" or "2-5", and any mix of
// them, "1,3-5". Each must name one of the lane's `count` points, each once.
std::vector<std::size_t> parsePointNumbers(const std::string& text, std::size_t count,
                                           const std::string& lane) {
  const auto malformed = [&] {
    return std::invalid_argument("point: points are numbers such as 3, 1,4 or 2-5: " +
                                 text);
  };
  std::vector<std::size_t> numbers;
  std::vector<bool> named(count + 1);
  std::size_t from = 0;
  while (from <= text.size()) {
    const auto comma = std::min(text.find(',', from), text.size());
    const auto part = text.substr(from, comma - from);
    const auto dash = part.find('-');
    const auto first = wholeNumber<std::size_t>(part.substr(0, dash));
    const auto last = dash == std::string::npos
                          ? first
                          : wholeNumber<std::size_t>(part.substr(dash + 1));
    if (!first || !last || *last < *first) throw malformed();
    for (const auto number : {*first, *last})
      if (number < 1 || number > count)
        throw std::invalid_argument("point: " + lane + " has no point " +
                                    std::to_string(number));
    for (auto number = *first; number <= *last; ++number) {
      if (named[number])
        throw std::invalid_argument("point: point " + std::to_string(number) +
                                    " is named twice");
      named[number] = true;
      numbers.push_back(number);
    }
    from = comma + 1;
  }
  return numbers;
}

// A curve's tension: a number from -1 to 1, digits first or a minus and
// digits, so no "nan" or "inf".
double parseTension(const std::string& text) {
  const auto first = text.size() > 1 && text[0] == '-' ? 1u : 0u;
  double tension = 0;
  const auto end = text.data() + text.size();
  const auto read = std::from_chars(text.data(), end, tension);
  const bool number = text.size() > first && text[first] >= '0' && text[first] <= '9' &&
                      read.ec == std::errc{} && read.ptr == end;
  if (!number || !(tension >= -1.0 && tension <= 1.0))
    throw std::invalid_argument("tension: must be from -1 to 1: " + text);
  return tension;
}

// A segment's shape from words[at], and a curve's tension after it: the
// default for the control when there is none.
LinePoint parseShape(const ControlKind& kind, const Words& words, std::size_t at) {
  LinePoint shaped;
  if (words.size() <= at) {
    shaped.shape = kind.flag ? LineShape::Hold : LineShape::Straight;
    return shaped;
  }
  const auto shape = shapeNamed(words[at]);
  if (!shape)
    throw std::invalid_argument("point: a shape is straight, hold or curve: " +
                                words[at]);
  shaped.shape = *shape;
  if (words.size() > at + 1) {
    if (*shape != LineShape::Curve)
      throw std::invalid_argument("point: only a curve takes a tension");
    shaped.tension = parseTension(words[at + 1]);
  } else if (*shape == LineShape::Curve) {
    shaped.tension = kDefaultTension;
  }
  return shaped;
}

std::string laneAdd(Workspace& project, const Words& words,
                    const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 2 + width, 2 + width, usageFor(kLaneAddUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  if (target.tempo()) {
    addTempoLane(project);
  } else {
    ensureStrips(project);
    addLane(project, target.track, target.control);
  }
  return "added a lane to " + target.name + '\n';
}

std::string laneRemove(Workspace& project, const Words& words,
                       const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 2 + width, 2 + width, usageFor(kLaneRemoveUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  if (target.tempo()) removeTempoLane(project);
  else removeLane(project, target.track, target.control);
  return "removed the lane from " + target.name + '\n';
}

std::string laneEnable(Workspace& project, const Words& words,
                       const TrackFinder& findTrack) {
  if (words.size() == 3 && words[2] == "all") {
    auto enabled = enableAllLanes(project);
    if (const auto tempo = tempoLaneOf(project); tempo && tempo->overridden)
      enabled += enableTempoLane(project) ? 1 : 0;
    if (enabled == 0) return "no lane is overridden\n";
    return "enabled " + std::to_string(enabled) + (enabled == 1 ? " lane\n" : " lanes\n");
  }
  const auto width = laneWords(words, 2);
  expect(words, 2 + width, 2 + width, usageFor(kLaneEnableUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  if (target.tempo()) enableTempoLane(project);
  else enableLane(project, target.track, target.control);
  return target.name + " lane on\n";
}

std::string pointAdd(Workspace& project, const Words& words,
                     const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 4 + width, 6 + width, usageFor(kPointAddUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  auto points = pointsOf(project, target);
  const auto bars = barsOf(project);
  LinePoint point = parseShape(*target.kind, words, 4 + width);
  point.beat = parsePosition(words[2 + width], bars);
  point.value = parseControlValue(*target.kind, target.control, words[3 + width]);
  // After any point on its beat, so it holds there.
  const auto at = std::upper_bound(points.begin(), points.end(), point.beat,
                                   [](double beat, const LinePoint& each) {
                                     return beat < each.beat;
                                   });
  const auto number = static_cast<std::size_t>(at - points.begin()) + 1;
  points.insert(at, point);
  setPoints(project, target, std::move(points));
  return "added point " + std::to_string(number) + " to " + target.name + " at bar " +
         formatPosition(point.beat, bars) + ", " + valueText(*target.kind, point.value) +
         '\n';
}

std::string pointMove(Workspace& project, const Words& words,
                      const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 4 + width, 5 + width, usageFor(kPointMoveUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  const auto& kind = *target.kind;
  const auto lane = drawnOf(project, target);
  auto points = lane.points;
  const auto numbers = parsePointNumbers(words[2 + width], points.size(), target.name);
  const auto bars = barsOf(project);
  const double beat = parsePosition(words[3 + width], bars);
  std::optional<double> value;
  if (words.size() == 5 + width)
    value = parseControlValue(kind, target.control, words[4 + width]);

  // The first by number leads; the others keep their distance from it.
  const auto lead = *std::min_element(numbers.begin(), numbers.end()) - 1;
  const auto leader = points[lead];
  const auto finite = [&](double v) { return std::isinf(v) ? lane.floor : v; };
  std::vector<bool> moved(points.size());
  for (const auto number : numbers) {
    auto& point = points[number - 1];
    moved[number - 1] = true;
    point.beat = beat + (point.beat - leader.beat);
    if (!value) continue;
    if (number - 1 == lead) point.value = *value;
    else if (kind.flag) point.value = point.value == leader.value ? *value : 1.0 - *value;
    else if (!std::isinf(point.value))
      point.value += finite(*value) - finite(leader.value);
    if (!(point.value >= kind.low && point.value <= kind.high))
      throw std::invalid_argument("point: the move would put a value outside " +
                                  target.name + "'s range");
  }
  // In beat order, the moved points after the others on a beat they share.
  std::vector<std::size_t> order(points.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    if (points[a].beat != points[b].beat) return points[a].beat < points[b].beat;
    return !moved[a] && moved[b];
  });
  std::vector<LinePoint> sorted;
  for (const auto i : order) sorted.push_back(points[i]);
  setPoints(project, target, std::move(sorted));
  return "moved " + pointsText(numbers) + " of " + target.name + " to bar " +
         formatPosition(beat, bars) +
         (value ? ", " + valueText(kind, *value) : std::string()) +
         '\n';
}

std::string pointShape(Workspace& project, const Words& words,
                       const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 4 + width, 5 + width, usageFor(kPointShapeUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  auto points = pointsOf(project, target);
  const auto numbers = parsePointNumbers(words[2 + width], points.size(), target.name);
  const auto shaped = parseShape(*target.kind, words, 3 + width);
  for (const auto number : numbers) {
    points[number - 1].shape = shaped.shape;
    points[number - 1].tension = shaped.tension;
  }
  setPoints(project, target, std::move(points));
  return "set " + pointsText(numbers) + " of " + target.name + " to " +
         shapeText(shaped) + '\n';
}

std::string pointRemove(Workspace& project, const Words& words,
                        const TrackFinder& findTrack) {
  const auto width = laneWords(words, 2);
  expect(words, 3 + width, 3 + width, usageFor(kPointRemoveUsage, words, 2));
  const auto target = laneTarget(project, words, 2, findTrack);
  auto points = pointsOf(project, target);
  auto numbers = parsePointNumbers(words[2 + width], points.size(), target.name);
  if (numbers.size() == points.size())
    throw std::invalid_argument("point: a lane keeps at least one point: " + target.name);
  auto descending = numbers;
  std::sort(descending.rbegin(), descending.rend());
  for (const auto number : descending)
    points.erase(points.begin() + static_cast<std::ptrdiff_t>(number - 1));
  setPoints(project, target, std::move(points));
  return "removed " + pointsText(numbers) + " from " + target.name + '\n';
}

} // namespace

std::string laneCommand(Workspace& project, const std::vector<std::string>& words,
                        const TrackFinder& findTrack) {
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "add") return laneAdd(project, words, findTrack);
  if (sub == "remove") return laneRemove(project, words, findTrack);
  if (sub == "enable") return laneEnable(project, words, findTrack);
  throw std::invalid_argument(std::string("usage: ") + kLaneUsage);
}

std::string listPoints(const Workspace& project, const ViewData& view,
                       const std::vector<std::string>& words,
                       const TrackFinder& findTrack) {
  const auto width = laneWords(words, 1);
  expect(words, 1 + width, 1 + width, usageFor(kPointsUsage, words, 1));
  const auto target = laneTarget(project, words, 1, findTrack);
  if (target.tempo()) {
    heldTempoLane(project);
    const ControlView tempo{"tempo", target.kind->units, false, view.tempo,
                            view.transport.tempoLane};
    return pointsView(tempo, barsOf(view));
  }
  laneControl(project, target.track, target.control);
  for (const auto& track : view.tracks)
    if (track.id == target.track)
      for (const auto& control : track.controls)
        if (control.name == target.control) return pointsView(control, barsOf(view));
  throw std::logic_error("points: the lane is not in the view data");
}

std::string pointCommand(Workspace& project, const std::vector<std::string>& words,
                         const TrackFinder& findTrack) {
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "add") return pointAdd(project, words, findTrack);
  if (sub == "move") return pointMove(project, words, findTrack);
  if (sub == "shape") return pointShape(project, words, findTrack);
  if (sub == "remove") return pointRemove(project, words, findTrack);
  throw std::invalid_argument(std::string("usage: ") + kPointUsage);
}

} // namespace modular::daw
