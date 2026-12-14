#include "doctest.h"

#include <string>
#include <utility>

#include "Arrangement.h"
#include "Gestures.h"
#include "LoopRegion.h"
#include "Session.h"

// The ruler, plain C++: a press and drag that move the playhead, the loop's two
// handles, the lines they and the loop button send, and where the range lies.
// Part of daw_gui_core_tests, on every platform.
namespace {

// The bars of a song in 4/4 alone, as a new project counts them.
const daw_gui::Bars kFourFour;

using Kind = daw_gui::RulerPress::Kind;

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

// The ruler below the loop strip, where the bar numbers are, and the strip.
float seekY(const daw_gui::ArrangementView& view) {
  const auto& ruler = view.frame.ruler;
  const auto& strip = view.frame.loopStrip;
  return (strip.y + strip.height + ruler.y + ruler.height) / 2;
}
float stripY(const daw_gui::ArrangementView& view) {
  return view.frame.loopStrip.y + view.frame.loopStrip.height / 2;
}

// View data with a transport and a loop over beats 4 to 12, on or off.
modular::daw::ViewData looped(bool on) {
  modular::daw::ViewData data;
  data.transport.position = 0.0;
  data.transport.loop = modular::daw::LoopView{4, 12, on};
  return data;
}

} // namespace

TEST_CASE("the loop's lines are commands the session takes; a range keeps the switch") {
  CHECK(daw_gui::loopRangeLine(16, 32, kFourFour) == "loop 5:1 9:1");
  CHECK(daw_gui::loopRangeLine(6.5, 9, kFourFour) == "loop 2:3.5 3:2");
  CHECK(daw_gui::loopSwitchLine(true) == "loop on");
  CHECK(daw_gui::loopSwitchLine(false) == "loop off");

  modular::daw::Session session(quietSession());
  CHECK(session.run(daw_gui::loopRangeLine(16, 32, kFourFour)) ==
        "loop bar 5:1 to bar 9:1, off\n");
  CHECK_FALSE(session.view().transport.loop->on);
  CHECK(session.run(daw_gui::loopSwitchLine(true)) == "loop bar 5:1 to bar 9:1, on\n");
  CHECK(session.run(daw_gui::loopRangeLine(4, 8, kFourFour)) ==
        "loop bar 2:1 to bar 3:1, on\n");
  CHECK(session.view().transport.loop->on);
  CHECK(session.run(daw_gui::loopSwitchLine(false)) == "loop bar 2:1 to bar 3:1, off\n");
}

TEST_CASE("the ruler shows the view data's loop, or the range a new loop gets") {
  const auto on = daw_gui::shownLoop(looped(true));
  REQUIRE(on);
  CHECK(on->start == 4);
  CHECK(on->end == 12);
  CHECK(on->on);
  CHECK_FALSE(daw_gui::shownLoop(looped(false))->on);

  // A bare timer: bar 1 to bar 5, off, what `loop` would give it.
  modular::daw::ViewData timer;
  timer.transport.position = 0.0;
  const auto fresh = daw_gui::shownLoop(timer);
  REQUIRE(fresh);
  CHECK(fresh->start == 0);
  CHECK(fresh->end == 16);
  CHECK_FALSE(fresh->on);
  modular::daw::Session session(quietSession());
  CHECK(session.run("loop off") == "loop bar 1:1 to bar 5:1, off\n");

  // No single transport: no loop to show.
  CHECK_FALSE(daw_gui::shownLoop(modular::daw::ViewData{}));
}

TEST_CASE("the loop's range and handles lie in the strip along the ruler's top") {
  auto view = wideArrangement();
  const auto& ruler = view.frame.ruler;
  const auto& strip = view.frame.loopStrip;
  CHECK(strip.x == ruler.x);
  CHECK(strip.y == ruler.y);
  CHECK(strip.width == ruler.width);
  CHECK(strip.height > 0);
  CHECK(strip.height < ruler.height / 2);
  // Below the strip there is room for the bar numbers and the playhead's grip.
  CHECK(ruler.height - strip.height >= 20);

  const auto area = daw_gui::loopArea(view, 4, 12);
  CHECK(area.x == doctest::Approx(view.timeline.x(4)));
  CHECK(area.width == doctest::Approx(8 * view.timeline.pixelsPerBeat));
  CHECK(area.y == strip.y);
  CHECK(area.height == strip.height);
  const auto handle = daw_gui::handleArea(view, 12);
  CHECK(handle.x == doctest::Approx(view.timeline.x(12) - daw_gui::kHandlePixels));
  CHECK(handle.width == doctest::Approx(2 * daw_gui::kHandlePixels));
  CHECK(handle.y == strip.y);
  CHECK(handle.height == strip.height);

  // It follows scroll and zoom.
  daw_gui::scrollBy(view.timeline, 48);
  daw_gui::zoomAt(view.timeline, 500, 2);
  const auto moved = daw_gui::loopArea(view, 4, 12);
  CHECK(moved.x == doctest::Approx(view.timeline.x(4)));
  CHECK(moved.width == doctest::Approx(view.timeline.x(12) - view.timeline.x(4)));
}

TEST_CASE("a press on the ruler takes the playhead, and dragging moves it beat by beat") {
  auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = seekY(view);
  const auto data = looped(false);

  // Pressed at beat 9.5: the playhead is drawn at once at the beat's start.
  daw_gui::RulerPress press;
  press.press(view, data, timeline.x(9.5), y);
  CHECK(press.kind() == Kind::Playhead);
  CHECK(press.pressed());
  CHECK(press.playhead() == 9);
  // Dragged, it follows the pointer, a beat at a time, never before bar 1.
  press.move(view, timeline.x(14.7), y + 40);
  CHECK(press.playhead() == 14);
  press.move(view, timeline.x(-3), y);
  CHECK(press.playhead() == 0);
  press.move(view, timeline.x(21.2), y);
  CHECK(press.playhead() == 21);
  // One seek on release, wherever it went; nothing ever about the loop.
  CHECK(press.release() == "seek 6:2");
  CHECK_FALSE(press.pressed());
  CHECK_FALSE(press.release());

  // A click is a seek to the beat clicked.
  press.press(view, data, timeline.x(9.5), y);
  CHECK(press.release() == "seek 3:2");

  // A press in the loop strip away from the handles takes the playhead too.
  press.press(view, data, timeline.x(8), stripY(view));
  CHECK(press.kind() == Kind::Playhead);
  press.move(view, timeline.x(20.5), stripY(view));
  CHECK(press.release() == "seek 6:1");

  // Escape sends nothing.
  press.press(view, data, timeline.x(30), y);
  press.move(view, timeline.x(31), y);
  press.cancel();
  CHECK_FALSE(press.pressed());
  CHECK_FALSE(press.release());

  // A press on a lane, a header or nowhere takes nothing.
  const auto row = daw_gui::rowArea(view, 0);
  const float lane = row.y + row.height / 2;
  for (const auto& [x, at] : {std::pair{timeline.x(4), lane},
                              std::pair{view.frame.headers.x + 1, lane},
                              std::pair{-5.0f, y}}) {
    press.press(view, data, x, at);
    CHECK_FALSE(press.pressed());
    press.move(view, x + 100, at);
    CHECK_FALSE(press.release());
  }
}

TEST_CASE("a handle is taken only in the loop strip, near it; below, the playhead") {
  const auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const auto data = looped(true);
  daw_gui::RulerPress press;

  // Within the handle's grip in the strip: the handle.
  press.press(view, data, timeline.x(4) + daw_gui::kHandlePixels - 1, stripY(view));
  CHECK(press.kind() == Kind::LoopStart);
  press.cancel();
  press.press(view, data, timeline.x(12) - daw_gui::kHandlePixels + 1, stripY(view));
  CHECK(press.kind() == Kind::LoopEnd);
  press.cancel();
  // Just outside the grip, or below the strip on the very handle: the playhead.
  press.press(view, data, timeline.x(4) + daw_gui::kHandlePixels + 1, stripY(view));
  CHECK(press.kind() == Kind::Playhead);
  press.cancel();
  press.press(view, data, timeline.x(12), seekY(view));
  CHECK(press.kind() == Kind::Playhead);
  press.cancel();

  // Two handles within reach: the nearer one.
  auto close = data;
  close.transport.loop = modular::daw::LoopView{4, 4.25, true};
  press.press(view, close, timeline.x(4) + 1, stripY(view));
  CHECK(press.kind() == Kind::LoopStart);
  press.cancel();
  press.press(view, close, timeline.x(4.25) - 1, stripY(view));
  CHECK(press.kind() == Kind::LoopEnd);
  press.cancel();

  // No transport, no handles: the strip seeks like the rest of the ruler.
  press.press(view, modular::daw::ViewData{}, timeline.x(4), stripY(view));
  CHECK(press.kind() == Kind::Playhead);
  press.cancel();
}

TEST_CASE("a loop handle dragged sends one range on release and keeps the switch") {
  auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = stripY(view);
  daw_gui::RulerPress press;

  for (const bool on : {true, false}) {
    const auto data = looped(on);
    // The end, from beat 12 to the grid line nearest 15.6; the start stays.
    press.press(view, data, timeline.x(12), y);
    REQUIRE(press.kind() == Kind::LoopEnd);
    CHECK(press.start() == 4);
    CHECK(press.end() == 12);
    press.move(view, timeline.x(14.2), y + 30);
    CHECK(press.dragging());
    CHECK(press.end() == 14);
    press.move(view, timeline.x(15.6), y);
    CHECK(press.start() == 4);
    CHECK(press.end() == 16);
    CHECK(press.release() == "loop 2:1 5:1");
    CHECK_FALSE(press.pressed());

    // The start, back to bar 1, never before it.
    press.press(view, data, timeline.x(4), y);
    REQUIRE(press.kind() == Kind::LoopStart);
    press.move(view, timeline.x(-6), y);
    CHECK(press.start() == 0);
    CHECK(press.end() == 12);
    CHECK(press.release() == "loop 1:1 4:1");
  }

  const auto data = looped(true);
  // Neither passes the other: the start stops a grid line before the end, the
  // end a grid line after the start.
  press.press(view, data, timeline.x(4), y);
  press.move(view, timeline.x(30), y);
  CHECK(press.start() == 11);
  CHECK(press.end() == 12);
  CHECK(press.release() == "loop 3:4 4:1");
  press.press(view, data, timeline.x(12), y);
  press.move(view, timeline.x(1), y);
  CHECK(press.start() == 4);
  CHECK(press.end() == 5);
  CHECK(press.release() == "loop 2:1 2:2");

  // An end off the grid, set at the prompt: the start stops before it, at least
  // 1/16 beat, as `loop` takes.
  auto odd = data;
  odd.transport.loop = modular::daw::LoopView{4, 12.5, true};
  press.press(view, odd, timeline.x(4), y);
  press.move(view, timeline.x(40), y);
  CHECK(press.start() == 12);
  CHECK(press.end() == 12.5);
  press.cancel();

  // Zoomed out, a bar's grid.
  view.timeline.pixelsPerBeat = 6;
  press.press(view, data, timeline.x(12), y);
  press.move(view, timeline.x(25), y);
  CHECK(press.end() == 24);
  CHECK(press.release() == "loop 2:1 7:1");
}

TEST_CASE("a handle clicked, dragged back or cancelled sends nothing") {
  const auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = stripY(view);
  const auto data = looped(true);
  daw_gui::RulerPress press;

  // Pressed and let go closer together than a drag: nothing, and no seek.
  press.press(view, data, timeline.x(12), y);
  press.move(view, timeline.x(12) + daw_gui::kDragPixels - 1, y);
  CHECK_FALSE(press.dragging());
  CHECK_FALSE(press.release());
  // Dragged away and back to where it was.
  press.press(view, data, timeline.x(4), y);
  press.move(view, timeline.x(8), y);
  press.move(view, timeline.x(4.2), y);
  CHECK(press.dragging());
  CHECK_FALSE(press.release());
  // Escape.
  press.press(view, data, timeline.x(4), y);
  press.move(view, timeline.x(8), y);
  press.cancel();
  CHECK_FALSE(press.pressed());
  CHECK_FALSE(press.release());

  // A bare timer's handles send the range, which gives it a loop, still off.
  modular::daw::ViewData timer;
  timer.transport.position = 0.0;
  press.press(view, timer, timeline.x(16), y);
  REQUIRE(press.kind() == Kind::LoopEnd);
  press.move(view, timeline.x(8), y);
  const auto line = press.release();
  CHECK(line == "loop 1:1 3:1");
  modular::daw::Session session(quietSession());
  CHECK(session.run(*line) == "loop bar 1:1 to bar 3:1, off\n");
}

TEST_CASE("a press let go with a line keeps its preview, pending, until it settles") {
  const auto view = wideArrangement();
  const auto& timeline = view.timeline;
  const float y = seekY(view);
  const auto data = looped(true);
  daw_gui::RulerPress press;

  // The playhead let go at beat 14: its seek is sent, and it stays there while
  // the seek is pending, pressed no more.
  press.press(view, data, timeline.x(9.5), y);
  press.move(view, timeline.x(14.7), y);
  CHECK(press.release() == "seek 4:3");
  CHECK(press.pending());
  CHECK_FALSE(press.pressed());
  CHECK(press.kind() == Kind::Playhead);
  CHECK(press.playhead() == 14);
  // Meanwhile nothing moves it, sends it again or cancels it.
  press.move(view, timeline.x(20.5), y);
  CHECK(press.playhead() == 14);
  CHECK_FALSE(press.release());
  press.cancel();
  CHECK(press.pending());
  // Once the line has run and the project been read, the view data shows.
  press.settle();
  CHECK_FALSE(press.pending());
  CHECK(press.kind() == Kind::None);

  // A handle let go keeps its range, pending, no longer held.
  press.press(view, data, timeline.x(12), stripY(view));
  press.move(view, timeline.x(15.6), stripY(view));
  CHECK(press.release() == "loop 2:1 5:1");
  CHECK(press.pending());
  CHECK(press.dragging());
  CHECK_FALSE(press.holdsHandle());
  CHECK(press.kind() == Kind::LoopEnd);
  CHECK(press.start() == 4);
  CHECK(press.end() == 16);
  press.settle();
  CHECK(press.kind() == Kind::None);

  // Let go with no line, a press ends at once; a press held does not settle.
  press.press(view, data, timeline.x(12), stripY(view));
  CHECK_FALSE(press.release());
  CHECK_FALSE(press.pending());
  CHECK(press.kind() == Kind::None);
  press.press(view, data, timeline.x(9.5), y);
  press.settle();
  CHECK(press.pressed());
  CHECK(press.playhead() == 9);
}
