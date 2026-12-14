#include "SignatureLane.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

namespace {

using modular::daw::SignatureView;
using modular::daw::ViewData;

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

// Whether a change of the bars starts at the beat.
bool taken(const Bars& bars, double beat) {
  const auto& changes = bars.changes();
  return std::any_of(changes.begin(), changes.end(),
                     [beat](const SignatureView& change) { return change.beat == beat; });
}

} // namespace

std::string signatureSetLine(long long bar, const std::string& signature) {
  return "signature " + std::to_string(bar) + ' ' + signature;
}

std::string signatureMoveLine(long long from, long long to) {
  return "signature move " + std::to_string(from) + ' ' + std::to_string(to);
}

std::string signatureRemoveLine(long long bar) {
  return "signature remove " + std::to_string(bar);
}

std::string signatureText(const SignatureView& change) {
  return std::to_string(change.numerator) + '/' + std::to_string(change.denominator);
}

const std::vector<std::string>& signatureChoices() {
  static const std::vector<std::string> choices{"2/4", "3/4", "4/4", "5/4",
                                                "6/8", "7/8", "9/8", "12/8"};
  return choices;
}

Area markerArea(const ArrangementView& view, const Bars& bars, std::size_t index) {
  const Area& lane = view.frame.signatureLane;
  const auto& changes = bars.changes();
  const float at = view.timeline.x(changes[index].beat);
  const float left = at - kMarkerGrip;
  float right = at + lane.height * kMarkerReach;
  if (index + 1 < changes.size())
    right = std::min(right, view.timeline.x(changes[index + 1].beat) - kMarkerGrip);
  return {left, lane.y, std::max(right - left, 0.0f), lane.height};
}

std::optional<std::size_t> markerAt(const ArrangementView& view, const Bars& bars,
                                    float x, float y) {
  if (!inside(view.frame.signatureLane, x, y)) return std::nullopt;
  for (std::size_t i = bars.changes().size(); i-- > 0;)
    if (inside(markerArea(view, bars, i), x, y)) return i;
  return std::nullopt;
}

std::optional<LaneTarget> laneTarget(const ArrangementView& view, const ViewData& data,
                                     float x, float y) {
  // Without a single transport there are no signatures to set.
  if (data.transport.signatures.empty() || !inside(view.frame.signatureLane, x, y))
    return std::nullopt;
  const Bars bars = barsOf(data);
  LaneTarget target;
  if (const auto marker = markerAt(view, bars, x, y))
    target.bar = static_cast<long long>(bars.changes()[*marker].bar);
  else
    target.bar = std::max(1LL, bars.barAt(view.timeline.beat(x)));
  const auto& changes = bars.changes();
  const std::size_t holding = bars.changeOf(target.bar);
  if (static_cast<long long>(changes[holding].bar) == target.bar) target.change = holding;
  target.signature = signatureText(changes[holding]);
  return target;
}

double landing(const Bars& bars, std::size_t index, double beat) {
  const double original = bars.changes()[index].beat;
  const Bars without = bars.without(index);
  const Grid lines = Grid::barLines(without);
  const auto free = [&](double line) { return line > 0 && !taken(without, line); };
  // Outward from the pointer, the nearer bar line first, to the first that no
  // change starts; the change's own beat, where it stays, counts as one. Only
  // the changes' lines and beat 0 are taken, so a free line turns up within
  // twice as many tries as there are changes, and a few more.
  double down = lines.down(beat);
  double up = lines.after(down);
  bool linesBelow = true;
  double best = original;
  const std::size_t tries = 2 * without.changes().size() + 4;
  for (std::size_t tried = 0; tried < tries; ++tried) {
    const bool takeUp = !linesBelow || up - beat <= beat - down;
    const double line = takeUp ? up : down;
    if (free(line)) {
      best = line;
      break;
    }
    if (takeUp) {
      up = lines.after(up);
    } else if (down <= 0) {
      linesBelow = false;
    } else {
      down = lines.before(down);
    }
  }
  return std::abs(original - beat) < std::abs(best - beat) ? original : best;
}

bool SignatureDrag::press(const ArrangementView& view, const ViewData& data, float x,
                          float y) {
  *this = SignatureDrag{};
  if (data.transport.signatures.empty()) return false;
  const Bars bars = barsOf(data);
  const auto marker = markerAt(view, bars, x, y);
  // The first change can be changed but not moved.
  if (!marker || *marker == 0) return false;
  taken_ = true;
  change_ = *marker;
  bars_ = bars;
  pressX_ = x;
  pressY_ = y;
  from_ = to_ = bars.changes()[*marker].beat;
  grab_ = from_ - view.timeline.beat(x);
  return true;
}

void SignatureDrag::move(const ArrangementView& view, float x, float y) {
  if (!pressed()) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  to_ = landing(bars_, change_, view.timeline.beat(x) + grab_);
}

std::optional<std::string> SignatureDrag::release() {
  if (!pressed()) return std::nullopt;
  std::optional<std::string> line;
  if (dragging_ && to_ != from_)
    line = signatureMoveLine(static_cast<long long>(bars_.changes()[change_].bar),
                             bars_.without(change_).barAt(to_));
  if (line) pending_ = true;
  else *this = SignatureDrag{};
  return line;
}

void SignatureDrag::cancel() {
  if (!pending_) *this = SignatureDrag{};
}

void SignatureDrag::settle() {
  if (pending_) *this = SignatureDrag{};
}

} // namespace daw_gui
