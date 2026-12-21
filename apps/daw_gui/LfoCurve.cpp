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

ValueRange held(ValueRange range, const ControlView& control) {
  range.low = std::clamp(range.low, control.low, control.high);
  range.high = std::clamp(range.high, control.low, control.high);
  return range;
}

// Whether the control's lane plays, so it moves the control along the song.
bool lanePlays(const ControlView& control) {
  return control.lane && !control.lane->overridden && !control.lane->points.empty();
}

// The control's LFOs and, through their depths and rates, theirs, to
// kDeepestModulation: the tree of what moves it, with each LFO's place in its wave
// summed from beat 0. Each LFO comes after the LFOs on its depth and its rate, so
// its rate's own LFOs are summed before it on each step.
class LfoTree {
public:
  LfoTree(const TrackView& track, const ControlView& control) : track_(track) {
    top_ = add(control, 0);
  }

  // The places of every LFO, at each beat given in ascending order from 0.
  void run(const ViewData& view, const std::vector<double>& edges) {
    std::vector<double> stops = stopsFor(edges);
    std::optional<std::vector<double>> seconds;
    if (std::any_of(lfos_.begin(), lfos_.end(),
                    [](const Lfo& lfo) { return lfo.seconds; }))
      seconds = modular::daw::secondsAt(view, stops);
    for (Lfo& lfo : lfos_) {
      lfo.place = lfo.next = 0;
      lfo.atEdges.clear();
    }
    std::size_t edge = 0;
    for (std::size_t k = 0; k < stops.size(); ++k) {
      while (edge < edges.size() && edges[edge] == stops[k]) {
        for (Lfo& lfo : lfos_) lfo.atEdges.push_back(lfo.place);
        ++edge;
      }
      if (k + 1 == stops.size()) break;
      const double from = stops[k], to = stops[k + 1];
      const double middle = (from + to) / 2;
      for (Lfo& lfo : lfos_) {
        // Its rate in the middle of the step, its own LFOs halfway there.
        const double rate = valueOf(lfo.rate, middle, At::Midway);
        const double speed =
            lfo.seconds ? rate * 1000.0 / lfo.length : rate / lfo.length;
        const double passed =
            lfo.seconds ? (*seconds)[k + 1] - (*seconds)[k] : to - from;
        lfo.next = lfo.place + speed * passed;
      }
      for (Lfo& lfo : lfos_) lfo.place = lfo.next;
    }
  }

  // The control's value at the edge numbered so, at its beat.
  double valueAt(std::size_t edge, double beat) {
    for (Lfo& lfo : lfos_) lfo.place = lfo.atEdges[edge];
    return valueOf(top_, beat, At::Start);
  }
  // The least and most the control reaches between two edges, numbered so, at
  // their beats.
  ValueRange reachIn(std::size_t edge, double from, double to) {
    return reachOf(top_, edge, from, to);
  }
  // Whether a wave moves more than kFastShare of its cycle between two edges.
  bool fastIn(std::size_t edge) const {
    return std::any_of(lfos_.begin(), lfos_.end(), [&](const Lfo& lfo) {
      return lfo.atEdges[edge + 1] - lfo.atEdges[edge] > kFastShare;
    });
  }

private:
  // Where on a step the LFOs' places are read: at its start, or halfway through.
  enum class At { Start, Midway };

  // A control and the LFOs on it, by their indexes.
  struct Modulated {
    const ControlView* control = nullptr;
    std::vector<std::size_t> lfos;
  };
  // An LFO: its modulator, its length in milliseconds or beats, its depth and its
  // rate by their indexes, and its place in its wave on the step being summed.
  struct Lfo {
    const ModulatorView* modulator = nullptr;
    bool seconds = false;
    double length = 1;
    std::size_t depth = 0, rate = 0;
    double place = 0, next = 0;
    // Its place at each edge.
    std::vector<double> atEdges;
  };

  std::size_t add(const ControlView& control, int level) {
    Modulated moved{&control, {}};
    for (const ModulatorView& modulator : control.modulators) {
      if (level >= kDeepestModulation || modulator.kind != "lfo" ||
          !(modulator.length > 0))
        continue;
      const ControlView* depth = controlNamed(track_, modulator.depth);
      const ControlView* rate = controlNamed(track_, modulator.rate);
      if (!depth || !rate || !depth->value || !rate->value) continue;
      const LfoLength length = lengthOf(modulator);
      Lfo lfo{&modulator, length.milliseconds, length.amount};
      lfo.depth = add(*depth, level + 1);
      lfo.rate = add(*rate, level + 1);
      lfos_.push_back(lfo);
      moved.lfos.push_back(lfos_.size() - 1);
    }
    moved_.push_back(moved);
    return moved_.size() - 1;
  }

  double placeOf(const Lfo& lfo, At at) const {
    return at == At::Start ? lfo.place : (lfo.place + lfo.next) / 2;
  }

  double valueOf(std::size_t index, double beat, At at) const {
    const Modulated& moved = moved_[index];
    double value = *shownValue(*moved.control, beat);
    for (const std::size_t w : moved.lfos) {
      const Lfo& lfo = lfos_[w];
      value += valueOf(lfo.depth, beat, at) *
               modular::daw::lfoSignalAt(*lfo.modulator, placeOf(lfo, at));
    }
    return std::clamp(value, moved.control->low, moved.control->high);
  }

  // The least and most a wave's signal reaches from one place to another.
  static ValueRange signalReach(const Lfo& lfo, double from, double to) {
    if (to - from >= 1) return {-1, 1};
    const auto signal = [&](double place) {
      return modular::daw::lfoSignalAt(*lfo.modulator, place);
    };
    ValueRange range{std::min(signal(from), signal(to)),
                     std::max(signal(from), signal(to))};
    // Each place between where the wave turns or jumps, and just either side of it.
    const double turned = lfo.modulator->phase / kWholeTurn;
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
    const Modulated& moved = moved_[index];
    const double start = *shownValue(*moved.control, from);
    const double end = *shownValue(*moved.control, to);
    ValueRange range{std::min(start, end), std::max(start, end)};
    for (const std::size_t w : moved.lfos) {
      const Lfo& lfo = lfos_[w];
      const ValueRange swing =
          times(reachOf(lfo.depth, edge, from, to),
                signalReach(lfo, lfo.atEdges[edge], lfo.atEdges[edge + 1]));
      range.low += swing.low;
      range.high += swing.high;
    }
    return held(range, *moved.control);
  }

  // Whether the rate of a wave moves other than by straight and held segments of
  // its lane: by a curved segment, or by an LFO of its own.
  bool smoothRate(const Lfo& lfo) const {
    const Modulated& rate = moved_[lfo.rate];
    if (!rate.lfos.empty()) return true;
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
    for (const Lfo& lfo : lfos_) {
      const ControlView& rate = *moved_[lfo.rate].control;
      if (lanePlays(rate))
        for (const LanePointView& point : rate.lane->points)
          if (point.beat > 0 && point.beat < last) stops.push_back(point.beat);
      smooth = smooth || smoothRate(lfo);
    }
    if (smooth)
      for (double beat = kStepBeats; beat < last; beat += kStepBeats)
        stops.push_back(beat);
    std::sort(stops.begin(), stops.end());
    stops.erase(std::unique(stops.begin(), stops.end()), stops.end());
    return stops;
  }

  const TrackView& track_;
  std::vector<Modulated> moved_;
  std::vector<Lfo> lfos_;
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
  LfoTree sum(track, control);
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
