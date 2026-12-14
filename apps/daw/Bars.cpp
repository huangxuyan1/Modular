#include "Bars.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#include "Project.h"
#include "Transport.h"

#include "modular/FromChars.h"

namespace modular::daw {
namespace {

using nodes::TimeSignature;

// Beats as 32nd notes, a whole number for every change's beat and every bar
// of a signature the timer takes: the bars are counted exactly.
std::int64_t thirtySeconds(double beats) { return std::llround(beats * 8.0); }

std::int64_t barThirtySeconds(const TimeSignature& signature) {
  return static_cast<std::int64_t>(signature.numerator) * 32 / signature.denominator;
}

} // namespace

Bars::Bars() : Bars(std::vector<TimeSignature>{TimeSignature{}}) {}

Bars::Bars(std::vector<TimeSignature> signatures) : signatures_(std::move(signatures)) {
  nodes::checkTimeSignatures(signatures_);
  firstBars_.push_back(1);
  for (std::size_t i = 1; i < signatures_.size(); ++i) {
    const auto gap =
        thirtySeconds(signatures_[i].beat) - thirtySeconds(signatures_[i - 1].beat);
    const auto bar = barThirtySeconds(signatures_[i - 1]);
    firstBars_.push_back(firstBars_.back() + (gap + bar - 1) / bar); // a short bar counts
  }
}

std::size_t Bars::changeOfBar(std::int64_t bar) const {
  const auto after = std::upper_bound(firstBars_.begin(), firstBars_.end(), bar);
  if (after == firstBars_.begin()) return 0;
  return static_cast<std::size_t>(after - firstBars_.begin() - 1);
}

double Bars::start(std::int64_t bar) const {
  const auto change = changeOfBar(bar);
  const auto& signature = signatures_[change];
  return signature.beat +
         static_cast<double>(bar - firstBars_[change]) * signature.barBeats();
}

double Bars::length(std::int64_t bar) const {
  const auto change = changeOfBar(bar);
  const double beats = signatures_[change].barBeats();
  if (change + 1 == signatures_.size()) return beats;
  return std::min(beats, signatures_[change + 1].beat - start(bar));
}

Bars::Place Bars::place(double beat) const {
  const auto after = std::upper_bound(
      signatures_.begin(), signatures_.end(), beat,
      [](double at, const TimeSignature& signature) { return at < signature.beat; });
  const auto change = after == signatures_.begin()
                           ? std::size_t{0}
                           : static_cast<std::size_t>(after - signatures_.begin() - 1);
  const auto& signature = signatures_[change];
  auto into = static_cast<std::int64_t>(
      std::floor((beat - signature.beat) / signature.barBeats()));
  // Never past the change's last bar, whatever the rounding.
  if (change + 1 < signatures_.size())
    into = std::min(into, firstBars_[change + 1] - firstBars_[change] - 1);
  const auto bar = firstBars_[change] + into;
  return {change, bar, start(bar), length(bar)};
}

std::int64_t Bars::barAt(double beat) const { return place(beat).bar; }

double Bars::inBars(double beat) const {
  const auto at = place(beat);
  return static_cast<double>(at.bar) + (beat - at.start) / at.length;
}

double Bars::wholeBarsEnd(std::size_t index) const {
  if (index + 1 == signatures_.size()) return std::numeric_limits<double>::infinity();
  const auto last = firstBars_[index + 1] - 1;
  return length(last) == signatures_[index].barBeats() ? signatures_[index + 1].beat
                                                        : start(last);
}

double Bars::beatAtBars(double bars) const {
  const auto bar = static_cast<std::int64_t>(std::floor(bars));
  return start(bar) + (bars - static_cast<double>(bar)) * length(bar);
}

double Bars::beatsIn(double beat, double bars) const {
  const auto at = place(beat);
  const double beats = bars * signatures_[at.change].barBeats();
  if (beat + beats <= wholeBarsEnd(at.change)) return beats;
  return beatAtBars(inBars(beat) + bars) - beat;
}

double Bars::barsIn(double beat, double beats) const {
  const auto at = place(beat);
  if (beat + beats <= wholeBarsEnd(at.change))
    return beats / signatures_[at.change].barBeats();
  return inBars(beat + beats) - inBars(beat);
}

Bars barsOf(const Workspace& project) {
  const auto place = transportOf(project);
  if (!place) return Bars();
  return Bars(timerAt(project, *place).signatures());
}

Bars barsOf(const ViewData& view) {
  if (view.transport.signatures.empty()) return Bars();
  std::vector<TimeSignature> signatures;
  for (const auto& shown : view.transport.signatures)
    signatures.push_back({shown.beat, static_cast<std::uint32_t>(shown.numerator),
                          static_cast<std::uint32_t>(shown.denominator)});
  return Bars(std::move(signatures));
}

double parsePosition(const std::string& text, const Bars& bars) {
  const auto refuse = [&]() -> double {
    throw std::invalid_argument(
        "position: must be a bar, or bar:beat, counted from 1: " + text);
  };
  const auto colon = text.find(':');
  const auto barText = text.substr(0, colon);
  const auto bar = wholeNumber<std::uint32_t>(barText);
  if (!bar || *bar < 1 || *bar > 1000000) return refuse();
  double beat = 1.0;
  if (colon != std::string::npos) {
    const auto beatText = text.substr(colon + 1);
    // Digits first: no sign, no "nan", no "inf".
    if (beatText.empty() || beatText[0] < '0' || beatText[0] > '9') return refuse();
    const auto end = beatText.data() + beatText.size();
    const auto result = modular::fromChars(beatText.data(), end, beat);
    if (result.ec != std::errc{} || result.ptr != end || !(beat >= 1.0)) return refuse();
  }
  const double length = bars.length(*bar);
  if (!(beat < 1.0 + length))
    throw std::invalid_argument("position: bar " + barText +
                                " holds beats from 1 to below " +
                                formatNumber(1.0 + length) + ": " + text);
  return bars.start(*bar) + (beat - 1.0);
}

std::string formatPosition(double beat, const Bars& bars) {
  // To a thousandth of a beat before splitting, so 3.9999 reads 2:1, not 1:5.
  // Every bar line is a whole number of thousandths, so the split is exact.
  const auto thousandths = std::llround(beat * 1000.0);
  const auto bar = bars.barAt(static_cast<double>(thousandths) / 1000.0);
  const auto start = std::llround(bars.start(bar) * 1000.0);
  return std::to_string(bar) + ':' +
         formatNumber(static_cast<double>(thousandths - start + 1000) / 1000.0);
}

} // namespace modular::daw
