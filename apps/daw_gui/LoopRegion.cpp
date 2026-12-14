#include "LoopRegion.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

namespace {

// The range `loop` gives a project whose transport is a bare timer, in beats:
// bar 1 to bar 5 in 4/4.
constexpr double kNewLoopStart = 0;
constexpr double kNewLoopEnd = 16;

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

} // namespace

std::string loopRangeLine(double start, double end, const Bars& bars) {
  return "loop " + positionText(start, bars) + ' ' + positionText(end, bars);
}

std::string loopSwitchLine(bool on) { return on ? "loop on" : "loop off"; }

std::optional<LoopRange> shownLoop(const modular::daw::ViewData& data) {
  const auto& transport = data.transport;
  if (!transport.position) return std::nullopt;
  if (!transport.loop) return LoopRange{kNewLoopStart, kNewLoopEnd, false};
  return LoopRange{transport.loop->start, transport.loop->end, transport.loop->on};
}

Area loopArea(const ArrangementView& view, double start, double end) {
  const Area& strip = view.frame.loopStrip;
  const float left = view.timeline.x(start);
  return {left, strip.y, view.timeline.x(end) - left, strip.height};
}

Area handleArea(const ArrangementView& view, double beat) {
  const Area& strip = view.frame.loopStrip;
  return {view.timeline.x(beat) - kHandlePixels, strip.y, 2 * kHandlePixels,
          strip.height};
}

bool handleAt(const ArrangementView& view, const modular::daw::ViewData& data, float x,
              float y) {
  RulerPress press;
  press.press(view, data, x, y);
  return press.holdsHandle();
}

void RulerPress::press(const ArrangementView& view, const modular::daw::ViewData& data,
                       float x, float y) {
  *this = RulerPress{};
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Ruler) return;
  pressX_ = x;
  pressY_ = y;
  bars_ = barsOf(data);
  // A handle, the nearer one, when the press is on its grip in the loop strip.
  if (const auto loop = shownLoop(data); loop && inside(view.frame.loopStrip, x, y)) {
    const float fromStart = std::abs(x - view.timeline.x(loop->start));
    const float fromEnd = std::abs(x - view.timeline.x(loop->end));
    const bool start = fromStart <= kHandlePixels && fromStart < fromEnd;
    const bool end = fromEnd <= kHandlePixels && !start;
    if (start || end) {
      kind_ = start ? Kind::LoopStart : Kind::LoopEnd;
      fromStart_ = start_ = loop->start;
      fromEnd_ = end_ = loop->end;
      grab_ = (start ? loop->start : loop->end) - hit.beat;
      return;
    }
  }
  kind_ = Kind::Playhead;
  playhead_ = bars_.beatStart(std::max(hit.beat, 0.0));
}

void RulerPress::move(const ArrangementView& view, float x, float y) {
  if (pending_) return;
  if (kind_ == Kind::Playhead) {
    playhead_ = bars_.beatStart(std::max(view.timeline.beat(x), 0.0));
    return;
  }
  if (kind_ == Kind::None) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  const Grid grid = gridOf(view.timeline, bars_);
  const double beat = grid.nearest(view.timeline.beat(x) + grab_);
  // Each end stays clear of the other, on the grid where it can.
  if (kind_ == Kind::LoopStart) {
    start_ = std::min(beat, grid.down(fromEnd_ - kShortestLoop));
  } else {
    end_ = std::max(beat, grid.atOrAfter(fromStart_ + kShortestLoop));
  }
}

std::optional<std::string> RulerPress::release() {
  if (!pressed()) return std::nullopt;
  std::optional<std::string> line;
  if (kind_ == Kind::Playhead)
    line = seekLine(playhead_, bars_);
  else if (dragging_ && (start_ != fromStart_ || end_ != fromEnd_))
    line = loopRangeLine(start_, end_, bars_);
  if (line) pending_ = true;
  else *this = RulerPress{};
  return line;
}

void RulerPress::cancel() {
  if (!pending_) *this = RulerPress{};
}

void RulerPress::settle() {
  if (pending_) *this = RulerPress{};
}

} // namespace daw_gui
