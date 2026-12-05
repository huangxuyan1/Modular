#include "doctest.h"

#include <string>
#include <utility>

#include "Arrangement.h"
#include "Gestures.h"
#include "LoopRegion.h"
#include "Session.h"

// The loop on the ruler, plain C++: the lines a drag across the ruler, a click
// on it and the loop button send, and where the range lies. Part of
// daw_gui_core_tests, on every platform.
namespace {

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// The arrangement at the start zoom, 24 pixels a beat, so the grid is a beat.
daw_gui::ArrangementView wideArrangement() {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  return view;
}

float rulerMiddle(const daw_gui::ArrangementView& view) {
  return view.frame.ruler.y + view.frame.ruler.height / 2;
}

} // namespace

TEST_CASE("the loop's lines are commands the session takes") {
  CHECK(daw_gui::loopRangeLine(16, 32) == "loop 5:1 9:1 on");
  CHECK(daw_gui::loopRangeLine(6.5, 9) == "loop 2:3.5 3:2 on");
  CHECK(daw_gui::loopSwitchLine(true) == "loop on");
  CHECK(daw_gui::loopSwitchLine(false) == "loop off");

  modular::daw::Session session(quietSession());
  CHECK(session.run(daw_gui::loopRangeLine(16, 32)) == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(session.view().transport.loop->start == 16);
  CHECK(session.view().transport.loop->end == 32);
  CHECK(session.view().transport.loop->on);
  CHECK(session.run(daw_gui::loopSwitchLine(false)) == "loop bar 5:1 to bar 9:1, off\n");
  CHECK_FALSE(session.view().transport.loop->on);
}

TEST_CASE("the loop's range lies on the ruler from its start to its end") {
  auto view = wideArrangement();
  const auto& ruler = view.frame.ruler;
  const auto area = daw_gui::loopArea(view, 4, 12);
  CHECK(area.x == doctest::Approx(view.timeline.x(4)));
  CHECK(area.width == doctest::Approx(8 * view.timeline.pixelsPerBeat));
  CHECK(area.y == ruler.y);
  CHECK(area.height == ruler.height);

  // It follows scroll and zoom.
  daw_gui::scrollBy(view.timeline, 48);
  daw_gui::zoomAt(view.timeline, 500, 2);
  const auto moved = daw_gui::loopArea(view, 4, 12);
  CHECK(moved.x == doctest::Approx(view.timeline.x(4)));
  CHECK(moved.width == doctest::Approx(view.timeline.x(12) - view.timeline.x(4)));
}

TEST_CASE("a drag across the ruler sends one loop range with snapped ends on release") {
  auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = rulerMiddle(view);
  modular::daw::ViewData data;

  // Pressed at beat 4.3 and dragged to 11.6: from 4 to 12, a beat to the grid.
  daw_gui::RulerDrag drag;
  drag.press(view, data, timeline.x(4.3), y);
  CHECK(drag.pressed());
  CHECK_FALSE(drag.dragging());
  drag.move(view, timeline.x(7.2), y + 30);
  CHECK(drag.dragging());
  CHECK(drag.start() == 4);
  CHECK(drag.end() == 7);
  drag.move(view, timeline.x(11.6), y);
  CHECK(drag.start() == 4);
  CHECK(drag.end() == 12);
  CHECK(drag.release() == "loop 2:1 4:1 on");
  CHECK_FALSE(drag.pressed());
  CHECK_FALSE(drag.release());

  // Dragged backwards, the pointer's end is the start.
  drag.press(view, data, timeline.x(20.2), y);
  drag.move(view, timeline.x(13.4), y);
  CHECK(drag.start() == 13);
  CHECK(drag.end() == 20);
  CHECK(drag.release() == "loop 4:2 6:1 on");

  // Never before the song's start.
  drag.press(view, data, timeline.x(2.6), y);
  drag.move(view, timeline.x(-3), y);
  CHECK(drag.start() == 0);
  CHECK(drag.end() == 3);
  CHECK(drag.release() == "loop 1:1 1:4 on");

  // Zoomed out, a bar's grid: both ends snap to the nearest bar.
  view.timeline.pixelsPerBeat = 6;
  drag.press(view, data, timeline.x(5), y);
  drag.move(view, timeline.x(18.5), y);
  CHECK(drag.start() == 4);
  CHECK(drag.end() == 20);
  CHECK(drag.release() == "loop 2:1 6:1 on");
}

TEST_CASE("a click on the ruler seeks; a drag snapped to nothing or Escape sends nothing") {
  auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = rulerMiddle(view);
  modular::daw::ViewData data;

  // Pressed and let go closer together than a drag: a seek to the beat's start.
  daw_gui::RulerDrag drag;
  drag.press(view, data, timeline.x(9.5), y);
  drag.move(view, timeline.x(9.5) + daw_gui::kDragPixels - 1, y);
  CHECK_FALSE(drag.dragging());
  CHECK(drag.release() == "seek 3:2");
  drag.press(view, data, timeline.x(0.2), y);
  CHECK(drag.release() == daw_gui::seekLine(0.2));

  // Dragged and back, so both ends snap to one line: no range, no seek.
  drag.press(view, data, timeline.x(8.1), y);
  drag.move(view, timeline.x(11), y);
  drag.move(view, timeline.x(8.3), y);
  CHECK(drag.dragging());
  CHECK(drag.start() == drag.end());
  CHECK_FALSE(drag.release());

  // Escape ends a drag, and a press not yet a drag, sending nothing.
  drag.press(view, data, timeline.x(4), y);
  drag.move(view, timeline.x(12), y);
  drag.cancel();
  CHECK_FALSE(drag.pressed());
  CHECK_FALSE(drag.release());
  drag.press(view, data, timeline.x(4), y);
  drag.cancel();
  CHECK_FALSE(drag.release());

  // A press on a lane, a header or nowhere takes nothing.
  const auto row = daw_gui::rowArea(view, 0);
  const float lane = row.y + row.height / 2;
  for (const auto& [x, at] : {std::pair{timeline.x(4), lane},
                              std::pair{view.frame.headers.x + 1, lane},
                              std::pair{-5.0f, y}}) {
    drag.press(view, data, x, at);
    CHECK_FALSE(drag.pressed());
    drag.move(view, x + 100, at);
    CHECK_FALSE(drag.dragging());
    CHECK_FALSE(drag.release());
  }
}
