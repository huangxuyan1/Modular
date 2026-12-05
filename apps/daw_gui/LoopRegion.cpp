#include "LoopRegion.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

std::string loopRangeLine(double start, double end) {
  return "loop " + positionText(start) + ' ' + positionText(end) + " on";
}

std::string loopSwitchLine(bool on) { return on ? "loop on" : "loop off"; }

Area loopArea(const ArrangementView& view, double start, double end) {
  const Area& ruler = view.frame.ruler;
  const float left = view.timeline.x(start);
  return {left, ruler.y, view.timeline.x(end) - left, ruler.height};
}

void RulerDrag::press(const ArrangementView& view, const modular::daw::ViewData& data,
                      float x, float y) {
  *this = RulerDrag{};
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Ruler) return;
  pressed_ = true;
  pressX_ = x;
  pressY_ = y;
  pressBeat_ = hit.beat;
}

void RulerDrag::move(const ArrangementView& view, float x, float y) {
  if (!pressed_) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  const double grid = gridOf(view.timeline);
  const double from = snapNearest(pressBeat_, grid);
  const double to = snapNearest(view.timeline.beat(x), grid);
  start_ = std::min(from, to);
  end_ = std::max(from, to);
}

std::optional<std::string> RulerDrag::release() {
  std::optional<std::string> line;
  if (pressed_ && !dragging_)
    line = seekLine(pressBeat_);
  else if (dragging_ && start_ < end_)
    line = loopRangeLine(start_, end_);
  *this = RulerDrag{};
  return line;
}

void RulerDrag::cancel() { *this = RulerDrag{}; }

} // namespace daw_gui
