#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "Arrangement.h"
#include "Console.h"
#include "FileMenu.h"
#include "Gestures.h"
#include "Layout.h"
#include "Pacer.h"
#include "Session.h"

// The window's plain C++ layer, with no toolkit: the console onto the session,
// the frame's layout, the arrangement's geometry, the File menu's lines and when
// the window draws. It builds on every platform.
namespace {

// The bars of a song in 4/4 alone, as a new project counts them.
const daw_gui::Bars kFourFour;

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// A sound device that takes every block and plays nothing, for a session whose
// play loop the test steps by hand.
class SilentDevice : public modular::daw::SoundDevice {
public:
  std::string write(std::span<const float>, std::span<const float>) override {
    return {};
  }
};

modular::daw::Session::Options steppedSession() {
  modular::daw::Session::Options options;
  options.device = [](double,
                      std::uint32_t) -> std::unique_ptr<modular::daw::SoundDevice> {
    return std::make_unique<SilentDevice>();
  };
  options.stepByHand = true;
  return options;
}

// A folder of the test's own, removed afterwards.
struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  std::string file(const std::string& name) const { return (path / name).string(); }
};

std::vector<std::string> linesOf(const daw_gui::Console& console) {
  std::vector<std::string> lines;
  for (const auto& entry : console.entries()) lines.push_back(entry.line);
  return lines;
}

using Lines = std::vector<std::string>;

// File choosers that answer from the test: each returns its path, or nothing
// for a chooser the user cancelled, and counts how often one was shown.
struct Choosers {
  std::optional<std::string> open, save, bounce;
  int shown = 0;
  daw_gui::FileChoosers make() {
    return {[this] { ++shown; return open; }, [this] { ++shown; return save; },
            [this] { ++shown; return bounce; }};
  }
};

std::string quoted(const std::string& path) { return '"' + path + '"'; }

} // namespace

TEST_CASE("the console lists each line sent with the session's reply") {
  modular::daw::Session session(quietSession());
  modular::daw::Session reference(quietSession());
  daw_gui::Console console(session);
  CHECK(console.entries().empty());

  console.send("tempo 90");
  console.send("arrangement");
  REQUIRE(console.entries().size() == 2);
  CHECK(console.entries()[0].line == "tempo 90");
  CHECK(console.entries()[0].reply == reference.run("tempo 90"));
  CHECK_FALSE(console.entries()[0].failed);
  CHECK(console.entries()[1].line == "arrangement");
  CHECK(console.entries()[1].reply == reference.run("arrangement"));
  CHECK(console.entries()[1].reply.find("90") != std::string::npos);
}

TEST_CASE("a failed command is listed as failed and changes nothing") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  const auto before = session.run("arrangement");
  console.send("tempo -4");
  REQUIRE(console.entries().size() == 1);
  CHECK(console.entries()[0].failed);
  CHECK(console.entries()[0].reply.rfind("error: ", 0) == 0);
  CHECK(session.run("arrangement") == before);
}

TEST_CASE("the console's lines copy as a script: every line that did not fail, in "
          "order, without replies") {
  Folder folder;
  const std::string project = quoted(folder.file("song.modular"));
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  CHECK(console.script().empty());

  console.send("tempo 90");
  console.send("arrangement");
  console.send("tempo -4");  // fails: not copied
  console.send("save " + project);
  console.send("tempo 100");
  // Unsaved changes: the first `new` gets the notice, the second acts. Neither
  // failed, so both are copied, and the lines before stay.
  console.send(Lines{"new", "new"});
  REQUIRE(console.entries()[5].reply.rfind("notice: ", 0) == 0);
  CHECK_FALSE(console.entries()[5].failed);
  // A batch stops at its first failure: the line after it is never sent.
  console.send(Lines{"tempo 0", "tempo 120"});
  console.send("open " + project);
  console.send("tempo 80");

  CHECK(console.script() == "tempo 90\narrangement\nsave " + project +
                                "\ntempo 100\nnew\nnew\nopen " + project +
                                "\ntempo 80\n");
}

TEST_CASE("a blank line is not sent") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  console.send("");
  console.send("   \t ");
  CHECK(console.entries().empty());
}

TEST_CASE("opening a project first is a line in the console") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  console.open("missing folder/no project.modular");
  REQUIRE(console.entries().size() == 1);
  CHECK(console.entries()[0].line == "open \"missing folder/no project.modular\"");
  CHECK(console.entries()[0].failed);
}

TEST_CASE("quit through the console ends the program") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  CHECK_FALSE(console.quitting());
  console.send("quit");
  CHECK(console.quitting());
}

TEST_CASE("the frame has a transport bar, a middle, a bottom pane and a status line") {
  const daw_gui::Layout layout = daw_gui::layoutFrame(1280, 800, 20);
  // Stacked top to bottom, each starting where the one above ends, filling the window.
  CHECK(layout.transport.y == 0);
  CHECK(layout.middle.y == layout.transport.y + layout.transport.height);
  CHECK(layout.bottom.y == layout.middle.y + layout.middle.height);
  CHECK(layout.status.y == layout.bottom.y + layout.bottom.height);
  CHECK(layout.status.y + layout.status.height == 800);
  for (const auto& area :
       {layout.transport, layout.middle, layout.bottom, layout.status}) {
    CHECK(area.x == 0);
    CHECK(area.width == 1280);
    CHECK(area.height > 0);
  }
  // The bars fit a line of text; the middle is larger than the bottom pane.
  CHECK(layout.transport.height >= 20);
  CHECK(layout.status.height >= 20);
  CHECK(layout.middle.height > layout.bottom.height);
}

TEST_CASE("a window too small for the frame gives no area a negative size") {
  for (const float height : {0.0f, 10.0f, 50.0f, 90.0f}) {
    const daw_gui::Layout layout = daw_gui::layoutFrame(300, height, 20);
    for (const auto& area : {layout.transport, layout.middle, layout.bottom,
                             layout.status}) {
      CHECK(area.height >= 0);
      CHECK(area.y + area.height <= height);
    }
  }
}

TEST_CASE("the bottom pane's splitter makes it taller or shorter, within limits") {
  const float line = 20;
  daw_gui::BottomPane pane;
  const auto start = daw_gui::layoutFrame(1280, 800, line, pane);
  // The splitter is the top edge of the bottom pane, a thin strip across it.
  CHECK(start.splitter.x == 0);
  CHECK(start.splitter.width == 1280);
  CHECK(start.splitter.y == start.bottom.y);
  CHECK(start.splitter.height > 0);
  CHECK(start.splitter.height < line);
  // Untouched, the pane takes a third, as before.
  CHECK(start.bottom.y == daw_gui::layoutFrame(1280, 800, line).bottom.y);

  // Dragged up to y 300 and down to 650: the pane's top follows.
  daw_gui::dragSplitter(pane, start, 300);
  auto layout = daw_gui::layoutFrame(1280, 800, line, pane);
  CHECK(layout.bottom.y == doctest::Approx(300));
  CHECK(layout.middle.y + layout.middle.height == doctest::Approx(300));
  CHECK(layout.status.y + layout.status.height == 800);
  daw_gui::dragSplitter(pane, layout, 650);
  layout = daw_gui::layoutFrame(1280, 800, line, pane);
  CHECK(layout.bottom.y == doctest::Approx(650));

  // Past either end, the arrangement and the pane each keep a few lines.
  daw_gui::dragSplitter(pane, layout, -500);
  layout = daw_gui::layoutFrame(1280, 800, line, pane);
  CHECK(layout.middle.height >= 4 * line);
  daw_gui::dragSplitter(pane, layout, 5000);
  layout = daw_gui::layoutFrame(1280, 800, line, pane);
  CHECK(layout.bottom.height >= 4 * line);
  CHECK(layout.status.y + layout.status.height == 800);
  // The pane keeps its height when the window is resized.
  daw_gui::dragSplitter(pane, layout, 500);
  const float height = daw_gui::layoutFrame(1280, 800, line, pane).bottom.height;
  CHECK(daw_gui::layoutFrame(1280, 1000, line, pane).bottom.height ==
        doctest::Approx(height));
}

TEST_CASE("the bottom pane folds to its tab row and opens again") {
  const float line = 20;
  daw_gui::BottomPane pane;
  daw_gui::dragSplitter(pane, daw_gui::layoutFrame(1280, 800, line, pane), 400);
  pane.folded = true;
  const auto folded = daw_gui::layoutFrame(1280, 800, line, pane);
  // A row of tabs under the splitter, no more; the arrangement takes the rest.
  CHECK(folded.bottom.height >= line);
  CHECK(folded.bottom.height <= 2 * line);
  CHECK(folded.bottom.y == folded.middle.y + folded.middle.height);
  CHECK(folded.status.y == folded.bottom.y + folded.bottom.height);
  // Opened, it has the height it had.
  pane.folded = false;
  CHECK(daw_gui::layoutFrame(1280, 800, line, pane).bottom.y == doctest::Approx(400));
  // Dragging the splitter of a folded pane opens it where it is let go.
  pane.folded = true;
  daw_gui::dragSplitter(pane, folded, 450);
  CHECK_FALSE(pane.folded);
  CHECK(daw_gui::layoutFrame(1280, 800, line, pane).bottom.y == doctest::Approx(450));

  // Small windows: no area below zero, folded or not.
  for (const bool fold : {false, true})
    for (const float height : {0.0f, 10.0f, 50.0f, 90.0f, 200.0f}) {
      pane.folded = fold;
      const auto layout = daw_gui::layoutFrame(300, height, line, pane);
      for (const auto& area : {layout.transport, layout.middle, layout.splitter,
                               layout.bottom, layout.status}) {
        CHECK(area.height >= 0);
        CHECK(area.y + area.height <= height + 0.01f);
      }
    }
}

TEST_CASE("the window draws after input and rests otherwise") {
  daw_gui::Pacer pacer;
  // The first frame is drawn without input.
  CHECK(pacer.shouldDraw());
  pacer.drew();
  // A few more frames settle what the first one laid out, then it rests.
  int settling = 0;
  while (pacer.shouldDraw()) {
    pacer.drew();
    ++settling;
    REQUIRE(settling < 10);
  }
  CHECK_FALSE(pacer.shouldDraw());
  // Input wakes it for the same few frames, and only those.
  pacer.input();
  int woken = 0;
  while (pacer.shouldDraw()) {
    pacer.drew();
    ++woken;
    REQUIRE(woken < 10);
  }
  CHECK(woken == settling + 1);
  CHECK_FALSE(pacer.shouldDraw());
}

TEST_CASE("the window keeps drawing while live and rests once it is not") {
  daw_gui::Pacer pacer;
  pacer.setLive(true);
  for (int frame = 0; frame < 20; ++frame) {
    REQUIRE(pacer.shouldDraw());
    pacer.drew();
  }
  pacer.setLive(false);
  int settling = 0;
  while (pacer.shouldDraw()) {
    pacer.drew();
    REQUIRE(++settling < 10);
  }
  CHECK_FALSE(pacer.shouldDraw());
}

// --- the arrangement's geometry -------------------------------------------------

TEST_CASE("beats and pixels map both ways at several zooms and scrolls") {
  for (const float pixelsPerBeat : {2.0f, 24.0f, 100.5f})
    for (const double scroll : {0.0, 7.25, 1000.0})
      for (const float left : {0.0f, 133.0f}) {
        daw_gui::Timeline timeline;
        timeline.left = left;
        timeline.scroll = scroll;
        timeline.pixelsPerBeat = pixelsPerBeat;
        CHECK(timeline.x(scroll) == doctest::Approx(left));
        CHECK(timeline.x(scroll + 1) == doctest::Approx(left + pixelsPerBeat));
        CHECK(timeline.x(scroll - 2) == doctest::Approx(left - 2 * pixelsPerBeat));
        for (const double beat : {0.0, 3.5, 17.0, 1000.25})
          CHECK(timeline.beat(timeline.x(beat)) == doctest::Approx(beat).epsilon(1e-6));
      }
}

TEST_CASE("zooming keeps the beat under the pointer, within limits, from beat 0 on") {
  daw_gui::Timeline timeline;
  timeline.left = 100;
  timeline.scroll = 40;
  timeline.pixelsPerBeat = 24;
  const double under = timeline.beat(400);
  daw_gui::zoomAt(timeline, 400, 2);
  CHECK(timeline.pixelsPerBeat == doctest::Approx(48));
  CHECK(timeline.beat(400) == doctest::Approx(under));
  daw_gui::zoomAt(timeline, 400, 0.25f);
  CHECK(timeline.pixelsPerBeat == doctest::Approx(12));
  CHECK(timeline.beat(400) == doctest::Approx(under));

  daw_gui::zoomAt(timeline, 400, 1e6f);
  CHECK(timeline.pixelsPerBeat == doctest::Approx(daw_gui::kMostPixelsPerBeat));
  daw_gui::zoomAt(timeline, 400, 1e-6f);
  CHECK(timeline.pixelsPerBeat == doctest::Approx(daw_gui::kFewestPixelsPerBeat));
  CHECK(timeline.scroll >= 0);

  // Zooming out at the start would put beat 0 right of the edge; it stays there.
  daw_gui::Timeline start;
  start.left = 50;
  start.pixelsPerBeat = 24;
  daw_gui::zoomAt(start, 300, 0.5f);
  CHECK(start.scroll == 0);
  CHECK(start.pixelsPerBeat == doctest::Approx(12));
}

TEST_CASE("scrolling moves through time by pixels and stops at beat 0") {
  daw_gui::Timeline timeline;
  timeline.pixelsPerBeat = 24;
  daw_gui::scrollBy(timeline, 48);
  CHECK(timeline.scroll == doctest::Approx(2));
  daw_gui::scrollBy(timeline, -12);
  CHECK(timeline.scroll == doctest::Approx(1.5));
  daw_gui::scrollBy(timeline, -1000);
  CHECK(timeline.scroll == 0);
}

namespace {

modular::daw::ClipView clip(modular::NodeId id, double start, double length) {
  modular::daw::ClipView view;
  view.id = id;
  view.start = start;
  view.length = length;
  return view;
}

// Two tracks: Bass with clips at beats 0 to 16, 32 to 36 and 34 to 38, the
// last two overlapping; Keys with one clip at beats 18 to 24.
modular::daw::ViewData twoTracks() {
  modular::daw::ViewData view;
  modular::daw::TrackView bass;
  bass.id = 8;
  bass.name = "Bass";
  bass.clips = {clip(9, 0, 16), clip(10, 32, 4), clip(11, 34, 4)};
  modular::daw::TrackView keys;
  keys.id = 12;
  keys.name = "Keys";
  keys.clips = {clip(9, 18, 6)};
  view.tracks = {bass, keys};
  return view;
}

float middleOf(const daw_gui::Area& area) { return area.y + area.height / 2; }

} // namespace

TEST_CASE("the arrangement lays out a ruler above the lanes and headers on their left") {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {10, 30, 800, 400}, 20);
  const auto& frame = view.frame;
  CHECK(frame.headers.x == 10);
  CHECK(frame.ruler.x == frame.headers.x + frame.headers.width);
  CHECK(frame.lanes.x == frame.ruler.x);
  CHECK(frame.ruler.y == 30);
  // The signature lane, a line of text tall, between the ruler and the lanes.
  CHECK(frame.signatureLane.y == frame.ruler.y + frame.ruler.height);
  CHECK(frame.signatureLane.height == 20);
  CHECK(frame.lanes.y == frame.signatureLane.y + frame.signatureLane.height);
  CHECK(frame.headers.y == frame.lanes.y);
  CHECK(frame.lanes.x + frame.lanes.width == doctest::Approx(810));
  CHECK(frame.lanes.y + frame.lanes.height == doctest::Approx(430));
  CHECK(frame.rowHeight >= 40);
  CHECK(view.timeline.left == frame.lanes.x);
  // Placed again in a smaller area, time keeps its scroll and zoom.
  view.timeline.scroll = 6;
  view.timeline.pixelsPerBeat = 50;
  daw_gui::place(view, {0, 0, 300, 100}, 20);
  CHECK(view.timeline.scroll == 6);
  CHECK(view.timeline.pixelsPerBeat == 50);
  CHECK(view.timeline.left == view.frame.lanes.x);
  daw_gui::place(view, {0, 0, 5, 5}, 20);
  for (const auto& area : {view.frame.ruler, view.frame.headers, view.frame.lanes}) {
    CHECK(area.width >= 0);
    CHECK(area.height >= 0);
  }
}

TEST_CASE("what is under the pointer: the ruler, a header, a clip or a lane") {
  using Kind = daw_gui::Hit::Kind;
  const auto data = twoTracks();
  for (const double scroll : {0.0, 5.5})
    for (const float pixelsPerBeat : {6.0f, 24.0f, 61.0f}) {
      daw_gui::ArrangementView view;
      daw_gui::place(view, {0, 0, 4000, 400}, 20);
      view.timeline.scroll = scroll;
      view.timeline.pixelsPerBeat = pixelsPerBeat;
      const auto& frame = view.frame;
      const float bass = middleOf(daw_gui::rowArea(view, 0));
      const float keys = middleOf(daw_gui::rowArea(view, 1));
      const auto& timeline = view.timeline;

      auto hit = daw_gui::hitTest(view, data, timeline.x(9.5), frame.ruler.y + 1);
      CHECK(hit.kind == Kind::Ruler);
      CHECK(hit.beat == doctest::Approx(9.5));

      // A clip's left edge is on it, its right edge is not.
      const auto first = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
      CHECK(first.x == doctest::Approx(timeline.x(0)));
      CHECK(first.width == doctest::Approx(16 * pixelsPerBeat));
      if (first.x >= frame.lanes.x) {
        hit = daw_gui::hitTest(view, data, first.x, bass);
        CHECK(hit.kind == Kind::Clip);
        CHECK(hit.track == 0);
        CHECK(hit.clip == 0);
      }
      hit = daw_gui::hitTest(view, data, timeline.x(16) - 0.5f, bass);
      CHECK(hit.kind == Kind::Clip);
      CHECK(hit.clip == 0);
      hit = daw_gui::hitTest(view, data, timeline.x(16), bass);
      CHECK(hit.kind == Kind::Lane);
      CHECK(hit.track == 0);
      CHECK(hit.beat == doctest::Approx(16));

      // Overlapping clips: the one drawn last, on top, is under the pointer.
      hit = daw_gui::hitTest(view, data, timeline.x(35), bass);
      CHECK(hit.kind == Kind::Clip);
      CHECK(hit.clip == 2);
      hit = daw_gui::hitTest(view, data, timeline.x(33), bass);
      CHECK(hit.clip == 1);

      hit = daw_gui::hitTest(view, data, timeline.x(20), keys);
      CHECK(hit.kind == Kind::Clip);
      CHECK(hit.track == 1);
      CHECK(hit.clip == 0);
      hit = daw_gui::hitTest(view, data, timeline.x(20), bass);
      CHECK(hit.kind == Kind::Lane);
      CHECK(hit.track == 0);

      hit = daw_gui::hitTest(view, data, frame.headers.x + 1, keys);
      CHECK(hit.kind == Kind::Header);
      CHECK(hit.track == 1);

      // Below the last track, and outside the arrangement.
      const auto below = daw_gui::rowArea(view, 2);
      CHECK(daw_gui::hitTest(view, data, timeline.x(20), middleOf(below)).kind ==
            Kind::Nothing);
      CHECK(daw_gui::hitTest(view, data, -5, bass).kind == Kind::Nothing);
      CHECK(daw_gui::hitTest(view, data, timeline.x(20), 401).kind == Kind::Nothing);
    }
}

TEST_CASE("rows scroll within what the tracks need, and the pointer follows them") {
  const auto data = twoTracks();
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 800, 400}, 20);
  // Two rows fit in 400 pixels: nothing to scroll.
  daw_gui::scrollRows(view, 1000, data.tracks.size());
  CHECK(view.rowScroll == 0);

  // Room for one row and a half: the rows scroll by what does not fit.
  const float rowHeight = view.frame.rowHeight;
  daw_gui::place(view,
                 {0, 0, 800,
                  view.frame.ruler.height + view.frame.signatureLane.height +
                      rowHeight * 1.5f},
                 20);
  daw_gui::scrollRows(view, 1000, data.tracks.size());
  CHECK(view.rowScroll == doctest::Approx(rowHeight / 2));
  CHECK(daw_gui::rowArea(view, 0).y ==
        doctest::Approx(view.frame.lanes.y - rowHeight / 2));
  const float bottom = view.frame.lanes.y + view.frame.lanes.height - 1;
  auto hit = daw_gui::hitTest(view, data, view.timeline.x(20), bottom);
  CHECK(hit.kind == daw_gui::Hit::Kind::Clip);
  CHECK(hit.track == 1);
  // A row scrolled up behind the ruler is not under the pointer there.
  hit = daw_gui::hitTest(view, data, view.timeline.x(2), view.frame.ruler.y + 1);
  CHECK(hit.kind == daw_gui::Hit::Kind::Ruler);
  daw_gui::scrollRows(view, -1000, data.tracks.size());
  CHECK(view.rowScroll == 0);
}

TEST_CASE("positions are written as bar and beat, and a ruler click seeks to a beat") {
  CHECK(daw_gui::positionText(0, kFourFour) == "1:1");
  CHECK(daw_gui::positionText(9.5, kFourFour) == "3:2.5");
  CHECK(daw_gui::positionText(4, kFourFour) == "2:1");
  CHECK(daw_gui::positionText(3.9999, kFourFour) == "2:1");
  CHECK(daw_gui::positionText(10.125, kFourFour) == "3:3.125");
  CHECK(daw_gui::seekLine(0, kFourFour) == "seek 1:1");
  CHECK(daw_gui::seekLine(9.7, kFourFour) == "seek 3:2");
  CHECK(daw_gui::seekLine(4, kFourFour) == "seek 2:1");
  CHECK(daw_gui::seekLine(3.9999, kFourFour) == "seek 1:4");
  CHECK(daw_gui::seekLine(-3, kFourFour) == "seek 1:1");
  CHECK(daw_gui::numberText(128) == "128");
  CHECK(daw_gui::numberText(92.5) == "92.5");

  // The session reads the seek as the beat the click was on.
  modular::daw::Session session(quietSession());
  session.run(daw_gui::seekLine(9.7, kFourFour));
  REQUIRE(session.view().transport.position);
  CHECK(*session.view().transport.position == 9);
}

TEST_CASE("the counter reads bar.beat.sixteenth, each counted from 1") {
  const daw_gui::Bars bars;
  const auto counterText = [&](double beat) { return daw_gui::counterText(beat, bars); };
  // The places the ticket names: 2:2.75, 2:2.333 and 1:1.
  CHECK(counterText(5.75) == "2.2.4");
  CHECK(counterText(5.333) == "2.2.2");
  CHECK(counterText(0) == "1.1.1");

  // On each sixteenth of a beat, a thousandth before it and a thousandth after:
  // the sixteenth the place is in, rounded down.
  struct Place {
    double beat;
    const char* text;
  };
  const Place places[] = {
      {4.999, "2.1.4"}, {5, "2.2.1"},    {5.001, "2.2.1"},
      {5.249, "2.2.1"}, {5.25, "2.2.2"}, {5.251, "2.2.2"},
      {5.499, "2.2.2"}, {5.5, "2.2.3"},  {5.501, "2.2.3"},
      {5.749, "2.2.3"}, {5.75, "2.2.4"}, {5.751, "2.2.4"},
      {5.999, "2.2.4"}, {6, "2.3.1"},    {6.001, "2.3.1"},
  };
  for (const auto& place : places)
    CHECK_MESSAGE(counterText(place.beat) == place.text, place.beat);

  // The first and the last sixteenth of a bar, and the next bar's first.
  CHECK(counterText(4) == "2.1.1");
  CHECK(counterText(4.249) == "2.1.1");
  CHECK(counterText(7.75) == "2.4.4");
  CHECK(counterText(7.999) == "2.4.4");
  CHECK(counterText(8) == "3.1.1");
  // Just under a bar line: the last sixteenth, or the bar line itself where the
  // console's place already names it (it reads 3.9999 as 2:1); never "1.5.1".
  CHECK(counterText(3.9994) == "1.4.4");
  CHECK(counterText(3.9999) == "2.1.1");
  CHECK(counterText(-1) == "1.1.1");

  // Bars of one to seven digits.
  CHECK(counterText(2.5) == "1.3.3");
  CHECK(counterText(39.8) == "10.4.4");
  CHECK(counterText(3995.3) == "999.4.2");
  CHECK(counterText(3996) == "1000.1.1");
  CHECK(counterText(39999.75) == "10000.4.4");
  CHECK(counterText(399997) == "100000.2.1");
  CHECK(counterText(3999996.5) == "1000000.1.3");

  // The text up to bar 999 is at its longest there, which the window's slot fits.
  CHECK(counterText(3995.999) == daw_gui::longestCounter(bars));
  const std::string longest = daw_gui::longestCounter(bars);
  for (const double beat : {0.0, 5.75, 39.8, 3995.3})
    CHECK(counterText(beat).size() <= longest.size());
}

// --- the arrangement's gestures ---------------------------------------------------

TEST_CASE("the grid is a beat while beat lines are drawn, a bar otherwise") {
  daw_gui::Timeline timeline;
  const daw_gui::Bars bars;
  timeline.pixelsPerBeat = daw_gui::kBeatLinePixels;
  CHECK(daw_gui::gridOf(timeline, bars).step(9.4) == 1);
  timeline.pixelsPerBeat = 61;
  CHECK(daw_gui::gridOf(timeline, bars).step(9.4) == 1);
  timeline.pixelsPerBeat = daw_gui::kBeatLinePixels - 1;
  CHECK(daw_gui::gridOf(timeline, bars).step(9.4) == 4);
  timeline.pixelsPerBeat = daw_gui::kFewestPixelsPerBeat;
  CHECK(daw_gui::gridOf(timeline, bars).step(9.4) == 4);

  const auto beats = daw_gui::Grid::beats(bars);
  const auto barLines = daw_gui::Grid::barLines(bars);
  CHECK(beats.nearest(9.4) == 9);
  CHECK(beats.nearest(9.6) == 10);
  CHECK(barLines.nearest(9.6) == 8);
  CHECK(barLines.nearest(10.1) == 12);
  CHECK(barLines.nearest(-3) == 0);
  CHECK(beats.down(9.9) == 9);
  CHECK(barLines.down(15.9) == 12);
  CHECK(barLines.down(16) == 16);
  CHECK(beats.down(-0.5) == 0);
}

TEST_CASE("the gestures' lines name tracks and clips by id and quote their words") {
  CHECK(daw_gui::quotedWord("Lead synth") == "\"Lead synth\"");
  CHECK(daw_gui::quotedWord("say \"hi\"") == "\"say hi\"");
  CHECK(daw_gui::trackAddLine("Bass", "C:\\fonts\\my font.sf2", "0:33") ==
        "track add \"Bass\" \"C:\\fonts\\my font.sf2\" 0:33");
  for (const char* none : {"", "  "})
    CHECK(daw_gui::trackAddLine("Bass", "bass.sf2", none) ==
          "track add \"Bass\" \"bass.sf2\"");
  CHECK(daw_gui::trackSoundLine(8, "a b.sf2", "5") == "track sound #8 \"a b.sf2\" 5");
  CHECK(daw_gui::trackSoundLine(8, "a.sf2", "") == "track sound #8 \"a.sf2\"");
  CHECK(daw_gui::trackRenameLine(8, "Low end") == "track rename #8 \"Low end\"");
  CHECK(daw_gui::trackMoveLine(12, 1) == "track move #12 1");
  CHECK(daw_gui::trackRemoveLine(12) == "track remove #12");
  CHECK(daw_gui::clipImportLine(8, "riff.mid", 9, kFourFour) ==
        "clip import #8 \"riff.mid\" 3:2");
  CHECK(daw_gui::clipMoveLine(8, 10, 33, kFourFour) == "clip move #8 #10 9:2");
  CHECK(daw_gui::clipRenameLine(8, 10, "verse 1") == "clip rename #8 #10 \"verse 1\"");
  CHECK(daw_gui::renameLine(8, modular::kNoNode, "A") == "track rename #8 \"A\"");
  CHECK(daw_gui::renameLine(8, 10, "A") == "clip rename #8 #10 \"A\"");
  CHECK(daw_gui::nameFromFile("C:\\fonts\\Grand Piano.sf2") == "Grand Piano");
  CHECK(daw_gui::nameFromFile("bass.sf2") == "bass");
}

TEST_CASE("the gestures' lines are commands the session takes") {
  Folder folder;
  modular::daw::Session session(quietSession());
  // A file that is no soundfont: the session reads the line, then refuses the file.
  const auto line =
      daw_gui::trackAddLine("Lead synth", folder.file("no font.sf2"), "0:33");
  const auto reply = session.run(line);
  CHECK(session.failed());
  CHECK(reply.find("usage") == std::string::npos);
  CHECK(reply.find("no font.sf2") != std::string::npos);
  session.run(daw_gui::trackRemoveLine(99));
  CHECK(session.failed());
  CHECK(session.run(daw_gui::trackRemoveLine(99)) == "error: track: no track #99\n");
}

TEST_CASE("a file dropped on a track imports a clip at the grid cell under the pointer") {
  const auto data = twoTracks();
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  const auto& timeline = view.timeline;
  const float bass = middleOf(daw_gui::rowArea(view, 0));
  const float keys = middleOf(daw_gui::rowArea(view, 1));

  // On a lane and on a clip; a beat to the grid at the start zoom.
  CHECK(daw_gui::dropLine(view, data, timeline.x(20.7), bass, "a.mid") ==
        "clip import #8 \"a.mid\" 6:1");
  CHECK(daw_gui::dropLine(view, data, timeline.x(21.7), keys, "a.mid") ==
        "clip import #12 \"a.mid\" 6:2");
  // Zoomed out the grid is a bar.
  view.timeline.pixelsPerBeat = 6;
  CHECK(daw_gui::dropLine(view, data, timeline.x(23.9), bass, "a.mid") ==
        "clip import #8 \"a.mid\" 6:1");
  // Anywhere else nothing.
  CHECK_FALSE(
      daw_gui::dropLine(view, data, timeline.x(3), view.frame.ruler.y + 1, "a.mid"));
  CHECK_FALSE(daw_gui::dropLine(view, data, view.frame.headers.x + 1, bass, "a.mid"));
  CHECK_FALSE(daw_gui::dropLine(view, data, timeline.x(3),
                                middleOf(daw_gui::rowArea(view, 2)), "a.mid"));
}

TEST_CASE("a clip dragged and let go sends one clip move to the snapped start") {
  const auto data = twoTracks();
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  const auto& timeline = view.timeline;
  const float keys = middleOf(daw_gui::rowArea(view, 1));

  // Keys' clip starts at beat 18; grabbed at beat 20.3 and dropped at 25.1,
  // 4.8 beats later: 22.8 snaps to 23.
  daw_gui::Drag drag;
  drag.press(view, data, timeline.x(20.3), keys);
  CHECK(drag.kind() == daw_gui::Drag::Kind::Clip);
  CHECK(drag.track() == 12);
  CHECK(drag.clip() == 9);
  CHECK_FALSE(drag.dragging());
  CHECK(drag.start() == 18);
  drag.move(view, timeline.x(22.0), keys + 3);
  CHECK(drag.dragging());
  CHECK(drag.start() == 20);
  drag.move(view, timeline.x(25.1), keys + 30);
  CHECK(drag.start() == 23);
  CHECK(drag.release() == "clip move #12 #9 6:4");
  CHECK_FALSE(drag.pressed());
  CHECK_FALSE(drag.release());

  // Never before the song's start.
  drag.press(view, data, timeline.x(20), keys);
  drag.move(view, timeline.x(-30), keys);
  CHECK(drag.start() == 0);
  CHECK(drag.release() == "clip move #12 #9 1:1");

  // Zoomed out, a bar's grid: the start snaps to the nearest bar.
  view.timeline.pixelsPerBeat = 6;
  drag.press(view, data, timeline.x(19), keys);
  drag.move(view, timeline.x(19 + 7.5), keys);
  CHECK(drag.start() == 24);
  CHECK(drag.release() == "clip move #12 #9 7:1");
}

TEST_CASE("a press without a drag, a drag back to the start or Escape sends nothing") {
  const auto data = twoTracks();
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  const auto& timeline = view.timeline;
  const float bass = middleOf(daw_gui::rowArea(view, 0));

  // Clip 11 starts at 34, off the bar grid: a click does not snap it.
  view.timeline.pixelsPerBeat = 6;
  daw_gui::Drag drag;
  drag.press(view, data, timeline.x(35), bass);
  REQUIRE(drag.clip() == 11);
  drag.move(view, timeline.x(35) + daw_gui::kDragPixels - 1, bass);
  CHECK_FALSE(drag.dragging());
  CHECK(drag.start() == 34);
  CHECK_FALSE(drag.release());

  view.timeline.pixelsPerBeat = 24;
  drag.press(view, data, timeline.x(35), bass);
  drag.move(view, timeline.x(39), bass);
  CHECK(drag.start() == 38);
  drag.move(view, timeline.x(35.2), bass);
  CHECK(drag.start() == 34);
  CHECK_FALSE(drag.release());

  drag.press(view, data, timeline.x(35), bass);
  drag.move(view, timeline.x(45), bass);
  CHECK(drag.start() == 44);
  drag.cancel();
  CHECK(drag.kind() == daw_gui::Drag::Kind::None);
  CHECK_FALSE(drag.release());

  // A press on a lane, the ruler or nowhere takes nothing.
  for (const auto& [x, y] : {std::pair{timeline.x(20), bass},
                             std::pair{timeline.x(20), view.frame.ruler.y + 1},
                             std::pair{-5.0f, bass}}) {
    drag.press(view, data, x, y);
    CHECK(drag.kind() == daw_gui::Drag::Kind::None);
    drag.move(view, x + 100, y + 40);
    CHECK_FALSE(drag.release());
  }
}

TEST_CASE("a header dragged to another row sends one track move to that place") {
  auto data = twoTracks();
  modular::daw::TrackView drums;
  drums.id = 14;
  drums.name = "Drums";
  data.tracks.push_back(drums);
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  const float x = view.frame.headers.x + 5;
  const auto row = [&](std::size_t at) { return middleOf(daw_gui::rowArea(view, at)); };

  daw_gui::Drag drag;
  drag.press(view, data, x, row(0));
  CHECK(drag.kind() == daw_gui::Drag::Kind::Header);
  CHECK(drag.track() == 8);
  CHECK(drag.place() == 1);
  drag.move(view, x, row(1));
  CHECK(drag.dragging());
  CHECK(drag.place() == 2);
  // Past the last row, and into the lanes, it is still the last place.
  drag.move(view, x + 300, row(5));
  CHECK(drag.place() == 3);
  CHECK(drag.release() == "track move #8 3");

  drag.press(view, data, x, row(2));
  drag.move(view, x, view.frame.ruler.y);
  CHECK(drag.place() == 1);
  CHECK(drag.release() == "track move #14 1");

  // Back to its own row, or cancelled: nothing.
  drag.press(view, data, x, row(1));
  drag.move(view, x, row(0));
  drag.move(view, x, row(1));
  CHECK_FALSE(drag.release());
  drag.press(view, data, x, row(1));
  drag.move(view, x, row(2));
  drag.cancel();
  CHECK_FALSE(drag.release());
}

// --- the console's reading of the session ----------------------------------------

TEST_CASE("the console reads the file, unsaved changes and view data after each line") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  CHECK(console.file().empty());
  CHECK_FALSE(console.unsaved());
  REQUIRE(console.view().tempo);

  console.send("tempo 90");
  CHECK(console.unsaved());
  CHECK(*console.view().tempo == 90);
  const auto song = folder.file("song.modular");
  console.send("save " + quoted(song));
  CHECK(console.file() == song);
  CHECK_FALSE(console.unsaved());
  CHECK(std::filesystem::exists(song));
}

TEST_CASE("a batch of lines stops at the first that fails") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  console.send(Lines{"tempo 90", "tempo 0", "tempo 95"});
  CHECK(linesOf(console) == Lines{"tempo 90", "tempo 0"});
  CHECK(*console.view().tempo == 90);
}

TEST_CASE("the window's title names the project's file and marks unsaved changes") {
  CHECK(daw_gui::windowTitle("", false) == "Untitled - daw_gui");
  CHECK(daw_gui::windowTitle("", true) == "Untitled* - daw_gui");
  CHECK(daw_gui::windowTitle("C:\\songs\\a.modular", true) == "a.modular* - daw_gui");
  CHECK(daw_gui::windowTitle("songs/b.modular", false) == "b.modular - daw_gui");
}

// --- the File menu ---------------------------------------------------------------

TEST_CASE("New, Open and closing without unsaved changes send their line at once") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  const auto song = folder.file("song.modular");
  console.send("save " + quoted(song));

  files.request(daw_gui::FileAction::New);
  CHECK_FALSE(files.asking());
  choosers.open = song;
  files.request(daw_gui::FileAction::Open);
  CHECK_FALSE(files.asking());
  files.request(daw_gui::FileAction::Close);
  CHECK(linesOf(console) ==
        Lines{"save " + quoted(song), "new", "open " + quoted(song), "quit"});
  CHECK(console.quitting());
}

TEST_CASE("New with unsaved changes asks Save, Discard or Cancel") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  console.send("tempo 90");
  files.request(daw_gui::FileAction::New);
  REQUIRE(files.asking());
  CHECK(linesOf(console) == Lines{"tempo 90"});

  SUBCASE("Cancel sends nothing") {
    files.answer(daw_gui::Answer::Cancel);
    CHECK_FALSE(files.asking());
    CHECK(linesOf(console) == Lines{"tempo 90"});
    CHECK(console.unsaved());
  }
  SUBCASE("Discard repeats new, as the session's notice asks") {
    files.answer(daw_gui::Answer::Discard);
    CHECK(linesOf(console) == Lines{"tempo 90", "new", "new"});
    CHECK_FALSE(console.unsaved());
    CHECK(*console.view().tempo != 90);
  }
  SUBCASE("Save without a file asks where, saves, then makes the new project") {
    const auto song = folder.file("song.modular");
    choosers.save = song;
    files.answer(daw_gui::Answer::Save);
    CHECK(linesOf(console) == Lines{"tempo 90", "save " + quoted(song), "new"});
    CHECK(std::filesystem::exists(song));
    CHECK_FALSE(console.unsaved());
    CHECK(console.file().empty());
  }
  SUBCASE("Save with a cancelled file chooser sends nothing") {
    files.answer(daw_gui::Answer::Save);
    CHECK(choosers.shown == 1);
    CHECK(linesOf(console) == Lines{"tempo 90"});
    CHECK(console.unsaved());
    CHECK_FALSE(files.asking());
  }
  SUBCASE("a Save that fails keeps the project") {
    choosers.save = folder.file("no such folder/song.modular");
    files.answer(daw_gui::Answer::Save);
    REQUIRE(linesOf(console).size() == 2);
    CHECK(console.entries().back().failed);
    CHECK(console.unsaved());
    CHECK(*console.view().tempo == 90);
  }
}

TEST_CASE("Save on a project with a file saves to it before New") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  const auto song = folder.file("song.modular");
  console.send("save " + quoted(song));
  console.send("tempo 91");
  files.request(daw_gui::FileAction::New);
  REQUIRE(files.asking());
  files.answer(daw_gui::Answer::Save);
  CHECK(choosers.shown == 0);
  CHECK(linesOf(console) ==
        Lines{"save " + quoted(song), "tempo 91", "save", "new"});
}

TEST_CASE("Open with unsaved changes asks first, then chooses the file") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  const auto song = folder.file("song.modular");
  console.send("tempo 77");
  console.send("save " + quoted(song));
  console.send("new");
  console.send("tempo 90");

  files.request(daw_gui::FileAction::Open);
  REQUIRE(files.asking());
  CHECK(choosers.shown == 0);
  SUBCASE("Discard repeats open") {
    choosers.open = song;
    files.answer(daw_gui::Answer::Discard);
    CHECK(linesOf(console).back() == "open " + quoted(song));
    CHECK(linesOf(console).size() == 6);
    CHECK(*console.view().tempo == 77);
    CHECK(console.file() == song);
  }
  SUBCASE("a cancelled file chooser sends nothing") {
    files.answer(daw_gui::Answer::Discard);
    CHECK(linesOf(console).size() == 4);
    CHECK(*console.view().tempo == 90);
  }
}

TEST_CASE("Save, Save As and Bounce send their lines with the chosen files") {
  Folder folder;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());

  // Save with no file is Save As; a cancelled chooser sends nothing.
  files.request(daw_gui::FileAction::Save);
  CHECK(choosers.shown == 1);
  CHECK(console.entries().empty());
  const auto first = folder.file("first.modular");
  choosers.save = first;
  files.request(daw_gui::FileAction::Save);
  files.request(daw_gui::FileAction::Save);
  const auto second = folder.file("second.modular");
  choosers.save = second;
  files.request(daw_gui::FileAction::SaveAs);
  files.request(daw_gui::FileAction::Bounce);
  const auto wav = folder.file("song.wav");
  choosers.bounce = wav;
  files.request(daw_gui::FileAction::Bounce);
  CHECK(linesOf(console) == Lines{"save " + quoted(first), "save",
                                  "save " + quoted(second), "bounce " + quoted(wav)});
  CHECK(std::filesystem::exists(wav));
  CHECK(console.file() == second);
}

TEST_CASE("closing with unsaved changes asks, and quits as the answer says") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  console.send("tempo 90");
  files.request(daw_gui::FileAction::Close);
  REQUIRE(files.asking());
  files.answer(daw_gui::Answer::Cancel);
  CHECK_FALSE(console.quitting());
  files.request(daw_gui::FileAction::Close);
  files.answer(daw_gui::Answer::Discard);
  CHECK(linesOf(console) == Lines{"tempo 90", "quit", "quit"});
  CHECK(console.quitting());
}

TEST_CASE("while playing, the window sends stop before new, open and bounce") {
  Folder folder;
  modular::daw::Session session(steppedSession());
  daw_gui::Console console(session);
  Choosers choosers;
  daw_gui::FileMenu files(console, choosers.make());
  const auto song = folder.file("song.modular");
  console.send("save " + quoted(song));

  console.send("play");
  REQUIRE(console.view().transport.playing);
  files.request(daw_gui::FileAction::New);
  console.send("play");
  choosers.open = song;
  files.request(daw_gui::FileAction::Open);
  console.send("play");
  const auto wav = folder.file("song.wav");
  choosers.bounce = wav;
  files.request(daw_gui::FileAction::Bounce);
  // Save does not stop: it runs while playing.
  console.send("play");
  files.request(daw_gui::FileAction::Save);
  CHECK(linesOf(console) ==
        Lines{"save " + quoted(song), "play", "stop", "new", "play", "stop",
              "open " + quoted(song), "play", "stop", "bounce " + quoted(wav), "play",
              "save"});
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.line);

  // With unsaved changes the question comes first, the song still playing:
  // Cancel, or a cancelled chooser, leaves it playing, and an answer stops it
  // in the same batch.
  console.send("tempo 99");
  const auto before = linesOf(console).size();
  files.request(daw_gui::FileAction::New);
  REQUIRE(files.asking());
  files.answer(daw_gui::Answer::Cancel);
  choosers.open.reset();
  files.request(daw_gui::FileAction::Open);
  files.answer(daw_gui::Answer::Discard);
  choosers.bounce.reset();
  files.request(daw_gui::FileAction::Bounce);
  CHECK(linesOf(console).size() == before);
  CHECK(console.view().transport.playing);
  files.request(daw_gui::FileAction::New);
  files.answer(daw_gui::Answer::Discard);
  const Lines after = linesOf(console);
  CHECK(Lines(after.begin() + static_cast<std::ptrdiff_t>(before), after.end()) ==
        Lines{"stop", "new", "new"});
  CHECK_FALSE(console.view().transport.playing);
  CHECK_FALSE(console.unsaved());
}

TEST_CASE("a clip or header drag let go with a line keeps its preview, pending") {
  const auto data = twoTracks();
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  const auto& timeline = view.timeline;
  const float keys = middleOf(daw_gui::rowArea(view, 1));
  daw_gui::Drag drag;

  // Keys' clip, from beat 18 to 23: let go, it stays at 23 while its move is
  // pending, and nothing moves it, sends it again or cancels it.
  drag.press(view, data, timeline.x(20.3), keys);
  CHECK(drag.pressed());
  drag.move(view, timeline.x(25.1), keys);
  CHECK(drag.release() == "clip move #12 #9 6:4");
  CHECK(drag.pending());
  CHECK_FALSE(drag.pressed());
  CHECK(drag.kind() == daw_gui::Drag::Kind::Clip);
  CHECK(drag.dragging());
  CHECK(drag.clip() == 9);
  CHECK(drag.start() == 23);
  drag.move(view, timeline.x(40), keys);
  CHECK(drag.start() == 23);
  CHECK_FALSE(drag.release());
  drag.cancel();
  CHECK(drag.pending());
  drag.settle();
  CHECK_FALSE(drag.pending());
  CHECK(drag.kind() == daw_gui::Drag::Kind::None);

  // A header's place, likewise.
  const float x = view.frame.headers.x + 5;
  drag.press(view, data, x, middleOf(daw_gui::rowArea(view, 0)));
  drag.move(view, x, keys);
  CHECK(drag.release() == "track move #8 2");
  CHECK(drag.pending());
  CHECK(drag.kind() == daw_gui::Drag::Kind::Header);
  CHECK(drag.place() == 2);
  drag.settle();
  CHECK(drag.kind() == daw_gui::Drag::Kind::None);

  // Let go with no line, it ends at once; held, it does not settle.
  drag.press(view, data, timeline.x(20.3), keys);
  drag.settle();
  CHECK(drag.pressed());
  CHECK_FALSE(drag.release());
  CHECK_FALSE(drag.pending());
  CHECK(drag.kind() == daw_gui::Drag::Kind::None);
}
