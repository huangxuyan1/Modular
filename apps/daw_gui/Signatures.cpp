#include "Signatures.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace daw_gui {

namespace {

using modular::daw::SignatureView;

// A beat within this of a grid line counts as on it.
constexpr double kOnLine = 1e-9;

// Beats as 32nd notes: a whole number for every change's beat and every bar of
// a signature, so bars are counted exactly, as the DAW counts them.
long long thirtySeconds(double beats) { return std::llround(beats * 8.0); }

long long barThirtySeconds(const SignatureView& change) {
  return static_cast<long long>(change.numerator) * 32 / change.denominator;
}

double barBeats(const SignatureView& change) {
  return change.numerator * 4.0 / change.denominator;
}

// A place in the song as the DAW writes a position: its bar, and how far into
// it in steps of a thousandth of the bar's own beat, or of a beat where its own
// beat is longer, `per` to an own beat. Every bar line, every 32nd note and
// every thousandth of a beat is a whole number of steps. Nearer the bar's end
// than half a step, it is the next bar's first.
struct Place {
  long long bar = 1;
  long long steps = 0;
  long long per = 1000;
};
Place placeOf(double beat, const Bars& bars) {
  const double at = std::max(beat, 0.0);
  Place place;
  place.bar = bars.barAt(at);
  const double own = bars.ownBeat(place.bar);
  place.per = std::llround(std::max(own, 1.0) * 1000.0);
  const double per = static_cast<double>(place.per);
  const double steps = (at - bars.start(place.bar)) / own * per;
  if (steps >= bars.length(place.bar) / own * per - 0.5) {
    ++place.bar;
    place.per = std::llround(std::max(bars.ownBeat(place.bar), 1.0) * 1000.0);
    return place;
  }
  place.steps = std::llround(steps);
  return place;
}

// Steps as a decimal of own beats, with the digits the steps need and none
// trailing: 2125 steps of 2000 to an own beat are "1.0625".
std::string ownBeatsText(long long steps, long long per) {
  long long scale = 1000;
  while (scale % per != 0) scale *= 10;
  auto fraction = std::to_string(scale + steps % per * (scale / per)).substr(1);
  while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
  return std::to_string(steps / per) + (fraction.empty() ? "" : '.' + fraction);
}

// How many sixteenth notes one of the bar's own beats holds, at least one.
long long sixteenthsPerBeat(int denominator) { return std::max(1, 16 / denominator); }

} // namespace

Bars::Bars() : Bars(std::vector<SignatureView>{}) {}

Bars::Bars(std::vector<SignatureView> changes) : changes_(std::move(changes)) {
  if (changes_.empty()) changes_.push_back(SignatureView{});
  changes_[0].bar = 1;
  for (std::size_t i = 1; i < changes_.size(); ++i) {
    const auto gap =
        thirtySeconds(changes_[i].beat) - thirtySeconds(changes_[i - 1].beat);
    const auto bar = barThirtySeconds(changes_[i - 1]);
    // A short bar before the change counts as one.
    changes_[i].bar =
        changes_[i - 1].bar + static_cast<std::size_t>((gap + bar - 1) / bar);
  }
}

Bars Bars::without(std::size_t index) const {
  auto changes = changes_;
  if (index > 0 && index < changes.size())
    changes.erase(changes.begin() + static_cast<std::ptrdiff_t>(index));
  return Bars(std::move(changes));
}

std::size_t Bars::changeOf(long long bar) const {
  const auto after = std::upper_bound(changes_.begin(), changes_.end(), bar,
                                      [](long long at, const SignatureView& change) {
                                        return at < static_cast<long long>(change.bar);
                                      });
  if (after == changes_.begin()) return 0;
  return static_cast<std::size_t>(after - changes_.begin() - 1);
}

double Bars::start(long long bar) const {
  const auto& change = changes_[changeOf(bar)];
  return change.beat +
         static_cast<double>(bar - static_cast<long long>(change.bar)) * barBeats(change);
}

double Bars::length(long long bar) const {
  const auto index = changeOf(bar);
  const double beats = barBeats(changes_[index]);
  if (index + 1 == changes_.size()) return beats;
  return std::min(beats, changes_[index + 1].beat - start(bar));
}

long long Bars::barAt(double beat) const {
  const auto after = std::upper_bound(
      changes_.begin(), changes_.end(), beat,
      [](double at, const SignatureView& change) { return at < change.beat; });
  const auto index = after == changes_.begin()
                         ? std::size_t{0}
                         : static_cast<std::size_t>(after - changes_.begin() - 1);
  const auto& change = changes_[index];
  auto into = static_cast<long long>(std::floor((beat - change.beat) / barBeats(change)));
  // Never past the change's last bar, whatever the rounding.
  if (index + 1 < changes_.size())
    into = std::min(into,
                    static_cast<long long>(changes_[index + 1].bar - change.bar) - 1);
  return static_cast<long long>(change.bar) + into;
}

double Bars::ownBeat(long long bar) const { return 4.0 / signatureOf(bar).denominator; }

double Bars::beatStart(double beat) const {
  const auto bar = barAt(beat);
  const double from = start(bar);
  const double unit = ownBeat(bar);
  return from + std::floor((beat - from) / unit) * unit;
}

Bars barsOf(const modular::daw::ViewData& data) {
  return Bars(data.transport.signatures);
}

std::string positionText(double beat, const Bars& bars) {
  const Place place = placeOf(beat, bars);
  return std::to_string(place.bar) + ':' +
         ownBeatsText(place.steps + place.per, place.per);
}

std::string counterText(double beat, const Bars& bars) {
  const Place place = placeOf(beat, bars);
  const int denominator = bars.signatureOf(place.bar).denominator;
  const long long sixteenth =
      place.steps % place.per * sixteenthsPerBeat(denominator) / place.per;
  return std::to_string(place.bar) + '.' + std::to_string(place.steps / place.per + 1) +
         '.' + std::to_string(sixteenth + 1);
}

std::string longestCounter(const Bars& bars) {
  int beats = 1;
  long long sixteenths = 1;
  for (const auto& change : bars.changes()) {
    beats = std::max(beats, change.numerator);
    sixteenths = std::max(sixteenths, sixteenthsPerBeat(change.denominator));
  }
  return "999." + std::to_string(beats) + '.' + std::to_string(sixteenths);
}

std::string seekLine(double beat, const Bars& bars) {
  return "seek " + positionText(bars.beatStart(std::max(beat, 0.0)), bars);
}

Grid::Grid(Bars bars, Kind kind, double value)
    : bars_(std::move(bars)), kind_(kind), value_(value) {}

Grid Grid::off(Bars bars) { return Grid(std::move(bars), Kind::Off, 0); }
Grid Grid::notes(Bars bars, double length) {
  return Grid(std::move(bars), Kind::Notes, length);
}
Grid Grid::beats(Bars bars, double shortest) {
  return Grid(std::move(bars), Kind::Beats, shortest);
}
Grid Grid::barLines(Bars bars) { return Grid(std::move(bars), Kind::Bars, 0); }

double Grid::spacing(long long bar) const {
  switch (kind_) {
  case Kind::Notes:
    return value_;
  case Kind::Beats: {
    const double unit = bars_.ownBeat(bar);
    return unit >= value_ ? unit : 0.0;
  }
  default:
    return 0.0;
  }
}

double Grid::down(double beat) const {
  const double at = std::max(beat, 0.0);
  if (kind_ == Kind::Off)
    return std::max(0.0, static_cast<double>(std::llround(at * 1000.0)) / 1000.0);
  const auto bar = bars_.barAt(at);
  const double from = bars_.start(bar);
  const double apart = spacing(bar);
  if (apart <= 0) return from;
  return from + std::floor((at - from) / apart) * apart;
}

double Grid::next(double line) const {
  const auto bar = bars_.barAt(line);
  const double end = bars_.start(bar) + bars_.length(bar);
  const double apart = spacing(bar);
  if (apart <= 0) return end;
  return std::min(down(line) + apart, end);
}

double Grid::nearest(double beat) const {
  if (kind_ == Kind::Off) return down(beat);
  const double at = std::max(beat, 0.0);
  const double before = down(at);
  const double after = next(before);
  return at - before < after - at ? before : after;
}

double Grid::atOrAfter(double beat) const {
  if (kind_ == Kind::Off) return down(beat);
  const double line = down(beat);
  return beat - line <= kOnLine ? line : next(line);
}

double Grid::after(double beat) const {
  if (kind_ == Kind::Off) return down(beat);
  return next(down(beat + kOnLine));
}

double Grid::before(double beat) const {
  if (kind_ == Kind::Off) return down(beat);
  return down(beat - kOnLine);
}

double Grid::step(double beat) const {
  if (kind_ == Kind::Off) return 0.125;
  const double line = down(beat);
  return next(line) - line;
}

std::vector<GridLine> gridLines(const Bars& bars, double from, double to,
                                double shortestBeat, double step) {
  std::vector<GridLine> lines;
  for (long long bar = std::max(1LL, bars.barAt(from));; ++bar) {
    const double start = bars.start(bar);
    if (start >= to) break;
    const double end = start + bars.length(bar);
    const double unit = bars.ownBeat(bar);
    const bool beats = unit >= shortestBeat;
    const bool steps = step > 0 && step < unit && step >= shortestBeat;
    const double apart = steps ? step : unit;
    if (start >= from) lines.push_back({GridLine::Kind::Bar, start});
    if (!beats) continue;
    for (long long i = 1;; ++i) {
      const double beat = start + static_cast<double>(i) * apart;
      if (beat >= end || beat >= to) break;
      if (beat < from) continue;
      const double inBeats = (beat - start) / unit;
      const bool onBeat = inBeats == std::floor(inBeats);
      lines.push_back({onBeat ? GridLine::Kind::Beat : GridLine::Kind::Step, beat});
    }
  }
  return lines;
}

std::vector<NumberedBar> numberedBars(const Bars& bars, double from, double to,
                                      double spacing) {
  // How many bars apart a change's numbers stand: a power of two.
  const auto every = [&](const SignatureView& change) {
    long long count = 1;
    while (barBeats(change) * static_cast<double>(count) < spacing) count *= 2;
    return count;
  };
  std::vector<NumberedBar> numbered;
  const auto numberedAt = [&](long long bar) {
    const auto& change = bars.signatureOf(bar);
    return (bar - static_cast<long long>(change.bar)) % every(change) == 0;
  };
  for (long long bar = std::max(1LL, bars.barAt(from));; ++bar) {
    const double start = bars.start(bar);
    if (start >= to) break;
    if (start < from || !numberedAt(bar)) continue;
    if (!numbered.empty()) numbered.back().end = start;
    numbered.push_back({bar, start, start + bars.length(bar)});
  }
  // The last one's room runs to the next bar numbered after it.
  if (!numbered.empty()) {
    auto& last = numbered.back();
    long long bar = last.bar + 1;
    while (!numberedAt(bar)) ++bar;
    last.end = bars.start(bar);
  }
  return numbered;
}

} // namespace daw_gui
