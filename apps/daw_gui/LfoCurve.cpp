#include "LfoCurve.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace daw_gui {

namespace {

using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// LFOs on LFOs reach at most this deep: a depth's depth's depth... The names in
// the view data never loop, so this only guards a broken view.
constexpr int kDeepest = 16;
// Where a rate moves along the song other than by straight and held segments,
// whose points the sum steps on exactly, it is summed in steps this many beats
// long at most.
constexpr double kStepBeats = 1.0 / 64.0;
// A wave moving more than this share of its cycle across a column is faster than a
// line through the columns' edges can show.
constexpr double kFastShare = 1.0 / 8.0;
// The places in a cycle where a wave turns or jumps: a sine's and a triangle's tops
// and feet, a square's edges and the saws' jumps.
constexpr double kTurns[] = {0.0, 0.25, 0.5, 0.75};

// The product of two spans: every value one times every value of the other.
ValueRange times(const ValueRange& a, const ValueRange& b) {
  const double corners[] = {a.low * b.low, a.low * b.high, a.high * b.low,
                            a.high * b.high};
  return {*std::min_element(std::begin(corners), std::end(corners)),
          *std::max_element(std::begin(corners), std::end(corners))};
}

ValueRange held(ValueRange range, const ControlView& control) {
  range.low = std::clamp(range.low, control.low, control.high);
  range.high = std::clamp(range.high, control.low, control.high);
  return range;
}

// Whether the control's lane plays, so it moves the control along the song.
bool lanePlays(const ControlView& control) {
  return control.lane && !control.lane->overridden && !control.lane->points.empty();
}

// The control's LFOs and, through their depths and rates, theirs: the curve's sum
// of everything that moves it. Each LFO comes after the LFOs on its depth and its
// rate, so its rate's own LFOs are summed before it on each step.
class Sum {
public:
  Sum(const TrackView& track, const ControlView& control) : track_(track) {
    top_ = add(control, 0);
  }

  // The places of every LFO, at each beat given in ascending order from 0.
  void run(const ViewData& view, const std::vector<double>& edges) {
    std::vector<double> stops = stopsFor(edges);
    std::optional<std::vector<double>> seconds;
    if (std::any_of(waves_.begin(), waves_.end(),
                    [](const Wave& wave) { return wave.seconds; }))
      seconds = modular::daw::secondsAt(view, stops);
    for (Wave& wave : waves_) {
      wave.place = wave.next = 0;
      wave.at.clear();
    }
    std::size_t edge = 0;
    for (std::size_t k = 0; k < stops.size(); ++k) {
      while (edge < edges.size() && edges[edge] == stops[k]) {
        for (Wave& wave : waves_) wave.at.push_back(wave.place);
        ++edge;
      }
      if (k + 1 == stops.size()) break;
      const double from = stops[k], to = stops[k + 1];
      const double middle = (from + to) / 2;
      for (Wave& wave : waves_) {
        // Its rate in the middle of the step, its own LFOs halfway there.
        const double rate = valueOf(wave.rate, middle, Place::Middle);
        const double speed = wave.seconds ? rate * 1000.0 / wave.length
                                          : rate / wave.length;
        const double passed =
            wave.seconds ? (*seconds)[k + 1] - (*seconds)[k] : to - from;
        wave.next = wave.place + speed * passed;
      }
      for (Wave& wave : waves_) wave.place = wave.next;
    }
  }

  // The control's value at the edge numbered so, at its beat.
  double valueAt(std::size_t edge, double beat) {
    for (Wave& wave : waves_) wave.place = wave.at[edge];
    return valueOf(top_, beat, Place::Now);
  }
  // The least and most the control reaches between two edges, numbered so, at
  // their beats.
  ValueRange reachIn(std::size_t edge, double from, double to) {
    return reachOf(top_, edge, from, to);
  }
  // Whether a wave moves more than kFastShare of its cycle between two edges.
  bool fastIn(std::size_t edge) const {
    return std::any_of(waves_.begin(), waves_.end(), [&](const Wave& wave) {
      return wave.at[edge + 1] - wave.at[edge] > kFastShare;
    });
  }

private:
  enum class Place { Now, Middle };

  // A control and the LFOs on it, by their indexes.
  struct Moved {
    const ControlView* control = nullptr;
    std::vector<std::size_t> waves;
  };
  struct Wave {
    const ModulatorView* lfo = nullptr;
    bool seconds = false;
    double length = 1;
    std::size_t depth = 0, rate = 0;
    double place = 0, next = 0;
    // Its place at each edge.
    std::vector<double> at;
  };

  std::size_t add(const ControlView& control, int level) {
    Moved moved{&control, {}};
    for (const ModulatorView& modulator : control.modulators) {
      if (level >= kDeepest || modulator.kind != "lfo" || !(modulator.length > 0))
        continue;
      const ControlView* depth = controlNamed(track_, modulator.depth);
      const ControlView* rate = controlNamed(track_, modulator.rate);
      if (!depth || !rate || !depth->value || !rate->value) continue;
      Wave wave{&modulator, modulator.lengthUnit == "ms", modulator.length};
      wave.depth = add(*depth, level + 1);
      wave.rate = add(*rate, level + 1);
      waves_.push_back(wave);
      moved.waves.push_back(waves_.size() - 1);
    }
    moved_.push_back(moved);
    return moved_.size() - 1;
  }

  double placeOf(const Wave& wave, Place place) const {
    return place == Place::Now ? wave.place : (wave.place + wave.next) / 2;
  }

  double valueOf(std::size_t index, double beat, Place place) const {
    const Moved& moved = moved_[index];
    double value = *shownValue(*moved.control, beat);
    for (const std::size_t w : moved.waves) {
      const Wave& wave = waves_[w];
      value += valueOf(wave.depth, beat, place) *
               modular::daw::lfoSignalAt(*wave.lfo, placeOf(wave, place));
    }
    return std::clamp(value, moved.control->low, moved.control->high);
  }

  // The least and most a wave's signal reaches from one place to another.
  static ValueRange signalReach(const Wave& wave, double from, double to) {
    if (to - from >= 1) return {-1, 1};
    const auto signal = [&](double place) {
      return modular::daw::lfoSignalAt(*wave.lfo, place);
    };
    ValueRange range{std::min(signal(from), signal(to)),
                     std::max(signal(from), signal(to))};
    // Each place between where the wave turns or jumps, and just either side of it.
    const double turned = wave.lfo->phase / 360.0;
    for (double cycle = std::floor(from + turned); cycle <= to + turned; ++cycle) {
      for (const double turn : kTurns) {
        const double place = cycle + turn - turned;
        if (place <= from || place >= to) continue;
        for (const double at :
             {std::nextafter(place, from), place, std::nextafter(place, to)}) {
          range.low = std::min(range.low, signal(at));
          range.high = std::max(range.high, signal(at));
        }
      }
    }
    return range;
  }

  ValueRange reachOf(std::size_t index, std::size_t edge, double from, double to) const {
    const Moved& moved = moved_[index];
    const double start = *shownValue(*moved.control, from);
    const double end = *shownValue(*moved.control, to);
    ValueRange range{std::min(start, end), std::max(start, end)};
    for (const std::size_t w : moved.waves) {
      const Wave& wave = waves_[w];
      const ValueRange swing =
          times(reachOf(wave.depth, edge, from, to),
                signalReach(wave, wave.at[edge], wave.at[edge + 1]));
      range.low += swing.low;
      range.high += swing.high;
    }
    return held(range, *moved.control);
  }

  // Whether the rate of a wave moves other than by straight and held segments of
  // its lane: by a curved segment, or by an LFO of its own.
  bool smoothRate(const Wave& wave) const {
    const Moved& rate = moved_[wave.rate];
    if (!rate.waves.empty()) return true;
    if (!lanePlays(*rate.control)) return false;
    return std::any_of(rate.control->lane->points.begin(),
                       rate.control->lane->points.end(), [](const LanePointView& point) {
                         return point.shape == LanePointView::Shape::Curve;
                       });
  }

  // Where the sum steps from beat 0: at each edge, at each point of a rate's lane
  // that plays, and, where a rate moves smoothly, at least every kStepBeats.
  std::vector<double> stopsFor(const std::vector<double>& edges) const {
    std::vector<double> stops{0.0};
    stops.insert(stops.end(), edges.begin(), edges.end());
    const double last = edges.empty() ? 0.0 : edges.back();
    bool smooth = false;
    for (const Wave& wave : waves_) {
      const ControlView& rate = *moved_[wave.rate].control;
      if (lanePlays(rate))
        for (const LanePointView& point : rate.lane->points)
          if (point.beat > 0 && point.beat < last) stops.push_back(point.beat);
      smooth = smooth || smoothRate(wave);
    }
    if (smooth)
      for (double beat = kStepBeats; beat < last; beat += kStepBeats)
        stops.push_back(beat);
    std::sort(stops.begin(), stops.end());
    stops.erase(std::unique(stops.begin(), stops.end()), stops.end());
    return stops;
  }

  const TrackView& track_;
  std::vector<Moved> moved_;
  std::vector<Wave> waves_;
  std::size_t top_ = 0;
};

} // namespace

bool hasLfo(const ControlView& control) {
  return std::any_of(control.modulators.begin(), control.modulators.end(),
                     [](const ModulatorView& lfo) { return lfo.kind == "lfo"; });
}

std::vector<CurveColumn> lfoCurve(const ViewData& view, const TrackView& track,
                                  const ControlView& control,
                                  const CurveColumns& columns) {
  if (!control.value) return {};
  std::vector<double> edges;
  for (std::size_t i = 0; i <= columns.count; ++i)
    edges.push_back(
        std::max(0.0, columns.first + static_cast<double>(i) * columns.width));
  Sum sum(track, control);
  sum.run(view, edges);
  std::vector<CurveColumn> curve(edges.size());
  for (std::size_t i = 0; i < edges.size(); ++i)
    curve[i].value = sum.valueAt(i, edges[i]);
  for (std::size_t i = 0; i + 1 < edges.size(); ++i) {
    curve[i].reach = sum.reachIn(i, edges[i], edges[i + 1]);
    curve[i].fast = sum.fastIn(i);
  }
  curve.back().reach = {curve.back().value, curve.back().value};
  return curve;
}

} // namespace daw_gui
