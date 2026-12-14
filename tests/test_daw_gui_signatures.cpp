#include "doctest.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "Arrangement.h"
#include "Gestures.h"
#include "Session.h"
#include "SignatureLane.h"
#include "Signatures.h"

// The song's bars in the window, plain C++: the bars the view data's time
// signatures make, the positions and the counter read through them, and the
// grids gestures snap to. Part of daw_gui_core_tests, on every platform.
namespace {

using daw_gui::Bars;
using daw_gui::Grid;
using modular::daw::SignatureView;

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

SignatureView change(double beat, int numerator, int denominator) {
  SignatureView view;
  view.beat = beat;
  view.numerator = numerator;
  view.denominator = denominator;
  return view;
}

// 4/4 to bar 9, 3/4 from bar 9 (beat 32), 6/8 from bar 13 (beat 44) and 7/8
// from bar 15 (beat 50): bars of 4, 3, 3 and 3.5 beats.
Bars waltzToSevens() {
  return Bars({change(0, 4, 4), change(32, 3, 4), change(44, 6, 8), change(50, 7, 8)});
}

} // namespace

TEST_CASE("bars follow the signatures in the view data, a short bar before a change") {
  const Bars plain;
  CHECK(plain.changes().size() == 1);
  CHECK(plain.start(1) == 0);
  CHECK(plain.start(3) == 8);
  CHECK(plain.length(9) == 4);
  CHECK(plain.barAt(7.99) == 2);
  CHECK(plain.barAt(8) == 3);
  CHECK(plain.ownBeat(1) == 1);
  CHECK(daw_gui::barsOf(modular::daw::ViewData{}).changes().size() == 1);

  const Bars bars = waltzToSevens();
  // Each change's bar is counted, as the DAW counts it.
  REQUIRE(bars.changes().size() == 4);
  CHECK(bars.changes()[1].bar == 9);
  CHECK(bars.changes()[2].bar == 13);
  CHECK(bars.changes()[3].bar == 15);
  CHECK(bars.start(9) == 32);
  CHECK(bars.start(10) == 35);
  CHECK(bars.start(13) == 44);
  CHECK(bars.start(14) == 47);
  CHECK(bars.start(15) == 50);
  CHECK(bars.start(16) == 53.5);
  CHECK(bars.length(8) == 4);
  CHECK(bars.length(12) == 3);
  CHECK(bars.length(15) == 3.5);
  CHECK(bars.barAt(31.9) == 8);
  CHECK(bars.barAt(34.9) == 9);
  CHECK(bars.barAt(46.9) == 13);
  CHECK(bars.barAt(53.4) == 15);
  CHECK(bars.barAt(53.5) == 16);
  CHECK(bars.changeOf(8) == 0);
  CHECK(bars.changeOf(9) == 1);
  CHECK(bars.changeOf(20) == 3);
  // The own beat: a quarter in 3/4, an eighth in 6/8 and 7/8.
  CHECK(bars.ownBeat(9) == 1);
  CHECK(bars.ownBeat(13) == 0.5);
  CHECK(bars.ownBeat(15) == 0.5);
  CHECK(bars.beatStart(45.9) == 45.5);
  CHECK(bars.beatStart(33.9) == 33);
  // Before bar 1 the first change's bars count back.
  CHECK(bars.start(0) == -4);
  CHECK(bars.barAt(-0.5) == 0);

  // 6/8 at beat 45, inside a bar of 3/4: the bar from 44 to 45 is short, and
  // the change starts bar 14.
  const Bars shortBar({change(0, 4, 4), change(32, 3, 4), change(45, 6, 8)});
  CHECK(shortBar.changes()[2].bar == 14);
  CHECK(shortBar.start(13) == 44);
  CHECK(shortBar.length(13) == 1);
  CHECK(shortBar.start(14) == 45);
  CHECK(shortBar.barAt(44.99) == 13);

  // Taking a change out counts the later ones again: without the 3/4, the 6/8
  // at beat 44 starts bar 12.
  const Bars without = bars.without(1);
  REQUIRE(without.changes().size() == 3);
  CHECK(without.changes()[1].bar == 12);
  CHECK(without.changes()[1].beat == 44);
  CHECK(without.start(9) == 32);
}

TEST_CASE("a position counts the bar's own beats, in as many digits as it takes") {
  const Bars plain;
  CHECK(daw_gui::positionText(0, plain) == "1:1");
  CHECK(daw_gui::positionText(9.5, plain) == "3:2.5");
  CHECK(daw_gui::positionText(3.9999, plain) == "2:1");
  CHECK(daw_gui::positionText(-2, plain) == "1:1");
  // A thousandth of a beat is written as one, never with a binary fraction's
  // tail.
  CHECK(daw_gui::positionText(5.118, plain) == "2:2.118");
  for (int thousandths = 0; thousandths < 20000; thousandths += 7) {
    const auto text = daw_gui::positionText(thousandths / 1000.0, plain);
    CHECK_MESSAGE(text.size() <= std::string("5:4.999").size(), text);
  }

  const Bars bars = waltzToSevens();
  CHECK(daw_gui::positionText(32, bars) == "9:1");
  CHECK(daw_gui::positionText(36.5, bars) == "10:2.5");
  // 6/8 counts eighths: beat 45.25 is the third eighth and a half.
  CHECK(daw_gui::positionText(44, bars) == "13:1");
  CHECK(daw_gui::positionText(44.5, bars) == "13:2");
  CHECK(daw_gui::positionText(45.25, bars) == "13:3.5");
  CHECK(daw_gui::positionText(46.999, bars) == "13:6.998");
  // A thousandth of the eighth: 46.9996 is 5999.2 thousandths into the bar, so
  // 13:6.999 as the console writes it; 46.9998 is nearer the bar's end.
  CHECK(daw_gui::positionText(46.9996, bars) == "13:6.999");
  CHECK(daw_gui::counterText(46.9996, bars) == "13.6.2");
  CHECK(daw_gui::positionText(46.9998, bars) == "14:1");
  // 7/8: the seventh eighth of bar 15, and bar 16's first.
  CHECK(daw_gui::positionText(53, bars) == "15:7");
  CHECK(daw_gui::positionText(53.5, bars) == "16:1");

  // A 32nd note into a bar of 2/2 is a 16th of its half-note beat, and a
  // thousandth of a beat into a bar of 1/1 a 4000th of its whole note.
  const Bars halves({change(0, 2, 2)});
  CHECK(daw_gui::positionText(4.125, halves) == "2:1.0625");
  CHECK(daw_gui::positionText(6, halves) == "2:2");
  const Bars wholes({change(0, 1, 1)});
  CHECK(daw_gui::positionText(4.001, wholes) == "2:1.00025");
}

TEST_CASE("the counter reads the bar, its own beat and the sixteenth through changes") {
  const Bars plain;
  CHECK(daw_gui::counterText(5.75, plain) == "2.2.4");
  CHECK(daw_gui::counterText(3.9994, plain) == "1.4.4");
  CHECK(daw_gui::counterText(3.9999, plain) == "2.1.1");
  CHECK(daw_gui::counterText(-1, plain) == "1.1.1");
  CHECK(daw_gui::longestCounter(plain) == "999.4.4");
  CHECK(daw_gui::counterText(3995.999, plain) == daw_gui::longestCounter(plain));

  const Bars bars = waltzToSevens();
  // 3/4: three quarters, four sixteenths each.
  CHECK(daw_gui::counterText(32, bars) == "9.1.1");
  CHECK(daw_gui::counterText(34.75, bars) == "9.3.4");
  CHECK(daw_gui::counterText(34.9999, bars) == "10.1.1");
  // 6/8: six eighths, two sixteenths each.
  CHECK(daw_gui::counterText(44, bars) == "13.1.1");
  CHECK(daw_gui::counterText(44.25, bars) == "13.1.2");
  CHECK(daw_gui::counterText(45.5, bars) == "13.4.1");
  CHECK(daw_gui::counterText(46.75, bars) == "13.6.2");
  CHECK(daw_gui::counterText(47, bars) == "14.1.1");
  // 7/8: seven eighths, the last bar line at 53.5.
  CHECK(daw_gui::counterText(53.25, bars) == "15.7.2");
  CHECK(daw_gui::counterText(53.4999, bars) == "16.1.1");
  CHECK(daw_gui::longestCounter(bars) == "999.7.4");

  // 2/2 holds eight sixteenths in a beat; 3/32's beats hold one.
  const Bars halves({change(0, 2, 2)});
  CHECK(daw_gui::counterText(3.75, halves) == "1.2.8");
  // Rounded as the console writes a position in 2/2: to a thousandth of a beat,
  // so a beat 0.0008 before the bar's end is still in bar 1.
  CHECK(daw_gui::counterText(3.9992, halves) == "1.2.8");
  CHECK(daw_gui::counterText(3.9997, halves) == "2.1.1");
  CHECK(daw_gui::longestCounter(halves) == "999.2.8");
  const Bars short32({change(0, 3, 32)});
  CHECK(daw_gui::counterText(0.25, short32) == "1.3.1");
  const Bars long12({change(0, 12, 8), change(48, 4, 1)});
  CHECK(daw_gui::longestCounter(long12) == "999.12.16");
}

TEST_CASE("a ruler click seeks to the start of the bar's own beat under it") {
  const Bars plain;
  CHECK(daw_gui::seekLine(9.7, plain) == "seek 3:2");
  CHECK(daw_gui::seekLine(3.9999, plain) == "seek 1:4");
  CHECK(daw_gui::seekLine(-3, plain) == "seek 1:1");
  const Bars bars = waltzToSevens();
  CHECK(daw_gui::seekLine(45.9, bars) == "seek 13:4");
  CHECK(daw_gui::seekLine(34.2, bars) == "seek 9:3");
}

TEST_CASE("the window's bars and positions are the DAW's") {
  modular::daw::Session session(quietSession());
  for (const char* line : {"signature 9 3/4", "signature 13 6/8", "signature 15 7/8"})
    REQUIRE_MESSAGE(!session.run(line).empty(), line);
  REQUIRE_FALSE(session.failed());
  const auto& shown = session.view().transport.signatures;
  const Bars bars = daw_gui::barsOf(session.view());
  REQUIRE(bars.changes().size() == shown.size());
  for (std::size_t i = 0; i < shown.size(); ++i) {
    CHECK(bars.changes()[i].bar == shown[i].bar);
    CHECK(bars.changes()[i].beat == shown[i].beat);
  }
  // Each position the window writes is read back as its beat, and the console
  // names the bar and the beat the counter reads.
  for (const double beat : {0.0, 31.5, 32.0, 34.75, 43.0, 44.0, 44.25, 45.5, 46.75, 47.0,
                            50.0, 52.125, 53.25, 53.5, 60.0}) {
    const auto text = daw_gui::positionText(beat, bars);
    const auto reply = session.run("seek " + text);
    REQUIRE_MESSAGE(!session.failed(), text << " -> " << reply);
    CHECK_MESSAGE(*session.view().transport.position == beat, text);
    CHECK_MESSAGE(reply == "at bar " + text + "\n", beat);
    const auto counter = daw_gui::counterText(beat, bars);
    const auto colon = text.find(':');
    const auto dot = counter.find('.');
    CHECK_MESSAGE(counter.substr(0, dot) == text.substr(0, colon), beat);
    const auto ownBeat = std::stod(text.substr(colon + 1));
    CHECK_MESSAGE(counter.substr(dot + 1, counter.find('.', dot + 1) - dot - 1) ==
                      std::to_string(static_cast<int>(ownBeat)),
                  beat);
  }
}

TEST_CASE("a grid of beats, bars or notes follows the bars") {
  const Bars bars = waltzToSevens();
  const Grid beats = Grid::beats(bars);
  CHECK(beats.nearest(33.4) == 33);
  CHECK(beats.nearest(33.5) == 34);
  CHECK(beats.nearest(45.3) == 45.5);
  CHECK(beats.nearest(-3) == 0);
  CHECK(beats.down(45.9) == 45.5);
  CHECK(beats.down(53.4) == 53);
  CHECK(beats.step(53.2) == 0.5);
  CHECK(beats.step(33.2) == 1);
  CHECK(beats.atOrAfter(44.1) == 44.5);
  CHECK(beats.atOrAfter(44.0000000001) == 44);
  CHECK(beats.after(44) == 44.5);
  CHECK(beats.before(44) == 43);
  CHECK(beats.before(44.3) == 44);

  // Beats only where they are at least a beat long: bars in 6/8 and 7/8.
  const Grid coarse = Grid::beats(bars, 1);
  CHECK(coarse.nearest(33.4) == 33);
  CHECK(coarse.nearest(45.3) == 44);
  CHECK(coarse.nearest(45.6) == 47);
  CHECK(coarse.step(45) == 3);

  const Grid barLines = Grid::barLines(bars);
  CHECK(barLines.nearest(30) == 32);
  CHECK(barLines.nearest(33.4) == 32);
  CHECK(barLines.nearest(52) == 53.5);
  CHECK(barLines.down(52) == 50);
  CHECK(barLines.step(52) == 3.5);
  CHECK(barLines.after(50) == 53.5);
  CHECK(barLines.before(50) == 47);

  // A short bar's last cell ends at the change.
  const Bars shortBar({change(0, 4, 4), change(32, 3, 4), change(44.75, 6, 8)});
  const Grid sixteenths = Grid::notes(shortBar, 0.25);
  CHECK(sixteenths.down(44.6) == 44.5);
  CHECK(sixteenths.after(44.5) == 44.75);
  const Grid shortBeats = Grid::beats(shortBar);
  CHECK(shortBeats.after(44) == 44.75);
  CHECK(shortBeats.step(44.1) == 0.75);

  // Notes count from each bar's start: a 3/16 bar then a 1/8 grid.
  const Bars odd({change(0, 3, 16), change(3, 4, 4)});
  const Grid eighths = Grid::notes(odd, 0.5);
  CHECK(eighths.down(0.6) == 0.5);
  CHECK(eighths.down(0.8) == 0.75);
  CHECK(eighths.after(0.5) == 0.75);
  CHECK(eighths.after(0.75) == 1.25);

  const Grid off = Grid::off(bars);
  CHECK(off.nearest(9.12345) == doctest::Approx(9.123));
  CHECK(off.down(-1) == 0);
  CHECK(off.step(3) == 0.125);
}

TEST_CASE("a ruler's lines and numbers follow the bars") {
  const Bars bars = waltzToSevens();
  using Kind = daw_gui::GridLine::Kind;
  // From the 3/4 bar before the 6/8 into the 7/8: bar lines, quarter and
  // eighth beat lines, and sixteenth steps where finer than the beat.
  const auto lines = daw_gui::gridLines(bars, 41, 50.5, 0.25, 0.25);
  std::vector<double> barBeats, beatBeats, stepBeats;
  for (const auto& line : lines) {
    if (line.kind == Kind::Bar) barBeats.push_back(line.beat);
    if (line.kind == Kind::Beat) beatBeats.push_back(line.beat);
    if (line.kind == Kind::Step) stepBeats.push_back(line.beat);
  }
  CHECK(barBeats == std::vector<double>{41, 44, 47, 50});
  CHECK(beatBeats == std::vector<double>{42, 43, 44.5, 45, 45.5, 46, 46.5, 47.5, 48,
                                         48.5, 49, 49.5});
  CHECK(stepBeats == std::vector<double>{41.25, 41.5, 41.75, 42.25, 42.5, 42.75, 43.25,
                                         43.5, 43.75, 44.25, 44.75, 45.25, 45.75, 46.25,
                                         46.75, 47.25, 47.75, 48.25, 48.75, 49.25,
                                         49.75, 50.25});
  // Eighths shorter than the shortest beat drawn: quarters alone.
  const auto quarters = daw_gui::gridLines(bars, 44, 47, 1);
  REQUIRE(quarters.size() == 1);
  CHECK(quarters[0].beat == 44);

  // Numbers from a change's first bar, every second bar where a bar is under
  // the spacing.
  const auto numbered = daw_gui::numberedBars(bars, 20, 58, 5);
  std::vector<long long> numbers;
  for (const auto& bar : numbered) numbers.push_back(bar.bar);
  CHECK(numbers == std::vector<long long>{7, 9, 11, 13, 15, 17});
  CHECK(numbered[2].start == 38);
  CHECK(numbered[2].end == 44);
  // Every bar where each is wide enough.
  numbers.clear();
  for (const auto& bar : daw_gui::numberedBars(bars, 32, 45, 2))
    numbers.push_back(bar.bar);
  CHECK(numbers == std::vector<long long>{9, 10, 11, 12, 13});
}

// --- the signature lane under the ruler ---------------------------------------

namespace {

// The arrangement at the start zoom, 24 pixels a beat, its lane a line of 20
// pixels under a ruler of two.
daw_gui::ArrangementView wideArrangement() {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  return view;
}

float laneY(const daw_gui::ArrangementView& view) {
  return view.frame.signatureLane.y + view.frame.signatureLane.height / 2;
}

// View data with a transport and the signatures of waltzToSevens().
modular::daw::ViewData waltzData() {
  modular::daw::ViewData data;
  data.transport.position = 0.0;
  data.transport.signatures = waltzToSevens().changes();
  return data;
}

} // namespace

TEST_CASE("the signature lane lies under the ruler, above the tracks") {
  const auto view = wideArrangement();
  const auto& frame = view.frame;
  CHECK(frame.signatureLane.y == frame.ruler.y + frame.ruler.height);
  CHECK(frame.signatureLane.height == 20);
  CHECK(frame.lanes.y == frame.signatureLane.y + frame.signatureLane.height);
  CHECK(frame.headers.y == frame.lanes.y);
  CHECK(frame.signatureLane.x == frame.lanes.x);
  CHECK(frame.signatureName.x == frame.headers.x);
  const auto hit = daw_gui::hitTest(view, waltzData(), view.timeline.x(9), laneY(view));
  CHECK(hit.kind == daw_gui::Hit::Kind::SignatureLane);
  CHECK(hit.beat == 9);
}

TEST_CASE("the lane's lines set, move and remove a signature in the session") {
  CHECK(daw_gui::signatureSetLine(9, "3/4") == "signature 9 3/4");
  CHECK(daw_gui::signatureMoveLine(13, 11) == "signature move 13 11");
  CHECK(daw_gui::signatureRemoveLine(13) == "signature remove 13");
  CHECK(daw_gui::signatureText(change(32, 7, 8)) == "7/8");
  const auto& choices = daw_gui::signatureChoices();
  CHECK(std::find(choices.begin(), choices.end(), "3/4") != choices.end());
  CHECK(std::find(choices.begin(), choices.end(), "6/8") != choices.end());
  CHECK(std::find(choices.begin(), choices.end(), "7/8") != choices.end());

  modular::daw::Session session(quietSession());
  const auto signatures = [&] {
    std::vector<std::pair<double, int>> list;
    for (const auto& each : session.view().transport.signatures)
      list.push_back({each.beat, each.numerator * 100 + each.denominator});
    return list;
  };
  for (const auto& line :
       {daw_gui::signatureSetLine(9, "3/4"), daw_gui::signatureSetLine(13, "6/8"),
        daw_gui::signatureSetLine(15, "7/8")}) {
    session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line);
  }
  using List = std::vector<std::pair<double, int>>;
  CHECK(signatures() == List{{0, 404}, {32, 304}, {44, 608}, {50, 708}});
  session.run(daw_gui::signatureMoveLine(13, 11));
  REQUIRE_FALSE(session.failed());
  CHECK(signatures() == List{{0, 404}, {32, 304}, {38, 608}, {50, 708}});
  session.run(daw_gui::signatureRemoveLine(11));
  REQUIRE_FALSE(session.failed());
  CHECK(signatures() == List{{0, 404}, {32, 304}, {50, 708}});
  // Each is one step of undo.
  session.run("undo");
  CHECK(signatures() == List{{0, 404}, {32, 304}, {38, 608}, {50, 708}});
  session.run("undo");
  CHECK(signatures() == List{{0, 404}, {32, 304}, {44, 608}, {50, 708}});
}

TEST_CASE("each change's marker lies at its bar line, up to the next one's") {
  const auto view = wideArrangement();
  const Bars bars = waltzToSevens();
  const auto& timeline = view.timeline;
  const float y = laneY(view);
  CHECK(daw_gui::markerAt(view, bars, timeline.x(32) + 3, y) == std::size_t{1});
  CHECK(daw_gui::markerAt(view, bars, timeline.x(32) - 3, y) == std::size_t{1});
  CHECK(daw_gui::markerAt(view, bars, timeline.x(32) + 49, y) == std::size_t{1});
  CHECK_FALSE(daw_gui::markerAt(view, bars, timeline.x(32) + 51, y));
  CHECK(daw_gui::markerAt(view, bars, timeline.x(0) + 1, y) == std::size_t{0});
  // Not above or below the lane.
  CHECK_FALSE(daw_gui::markerAt(view, bars, timeline.x(32) + 3, view.frame.ruler.y + 1));
  CHECK_FALSE(daw_gui::markerAt(view, bars, timeline.x(32) + 3, view.frame.lanes.y + 1));
  // Changes a bar apart: a marker stops short of the next one's grip.
  daw_gui::ArrangementView narrow = view;
  narrow.timeline.pixelsPerBeat = 8;
  const auto area = daw_gui::markerArea(narrow, bars, 2);
  CHECK(area.x + area.width == narrow.timeline.x(50) - daw_gui::kMarkerGrip);
}

TEST_CASE("a right-click or double click on the lane names a bar and its signature") {
  const auto view = wideArrangement();
  const auto data = waltzData();
  const auto& timeline = view.timeline;
  const float y = laneY(view);
  auto target = daw_gui::laneTarget(view, data, timeline.x(32) + 3, y);
  REQUIRE(target);
  CHECK(target->bar == 9);
  CHECK(target->change == std::size_t{1});
  CHECK(target->signature == "3/4");
  target = daw_gui::laneTarget(view, data, timeline.x(37), y);
  REQUIRE(target);
  CHECK(target->bar == 10);
  CHECK_FALSE(target->change);
  CHECK(target->signature == "3/4");
  target = daw_gui::laneTarget(view, data, timeline.x(20.5), y);
  REQUIRE(target);
  CHECK(target->bar == 6);
  CHECK(target->signature == "4/4");
  target = daw_gui::laneTarget(view, data, timeline.x(44) + 4, y);
  REQUIRE(target);
  CHECK(target->bar == 13);
  CHECK(target->change == std::size_t{2});
  CHECK(target->signature == "6/8");
  // Not off the lane, nor without a transport.
  CHECK_FALSE(daw_gui::laneTarget(view, data, timeline.x(20), view.frame.lanes.y + 5));
  CHECK_FALSE(daw_gui::laneTarget(view, modular::daw::ViewData{}, timeline.x(20), y));
}

TEST_CASE("a change dragged lands on the bar lines `signature move` takes") {
  const Bars bars = waltzToSevens();
  // The 6/8 at beat 44, among the 3/4's bar lines without it: 38, 41, 44, 47;
  // the 7/8 keeps 50.
  CHECK(daw_gui::landing(bars, 2, 39) == 38);
  CHECK(daw_gui::landing(bars, 2, 44.4) == 44);
  CHECK(daw_gui::landing(bars, 2, 49.4) == 47);
  CHECK(daw_gui::landing(bars, 2, 1) == 4);
  CHECK(daw_gui::landing(bars, 2, -6) == 4);
  CHECK(daw_gui::landing(bars, 2, 55) == 53.5);
  // The 3/4, among the 4/4's bar lines.
  CHECK(daw_gui::landing(bars, 1, 29.9) == 28);
  // A change after a short bar keeps its beat, off the bar lines, when the
  // pointer is nearer it than any.
  const Bars shortBar({change(0, 4, 4), change(32, 3, 4), change(45, 6, 8)});
  CHECK(daw_gui::landing(shortBar, 2, 45.3) == 45);
  CHECK(daw_gui::landing(shortBar, 2, 44.1) == 44);
}

TEST_CASE("a change dragged and let go sends one signature move") {
  const auto view = wideArrangement();
  const auto data = waltzData();
  const auto& timeline = view.timeline;
  const float y = laneY(view);
  daw_gui::SignatureDrag drag;
  // The first change cannot be moved.
  CHECK_FALSE(drag.press(view, data, timeline.x(0) + 2, y));
  CHECK_FALSE(drag.pressed());
  // Nor is anything taken off a marker.
  CHECK_FALSE(drag.press(view, data, timeline.x(40), y));

  REQUIRE(drag.press(view, data, timeline.x(44) + 5, y));
  CHECK(drag.change() == 2);
  CHECK(drag.from() == 44);
  drag.move(view, timeline.x(44) + 5 + daw_gui::kDragPixels - 1, y);
  CHECK_FALSE(drag.dragging());
  // Dragged six beats back, it lands on bar line 38, bar 11 of the bars
  // without it.
  drag.move(view, timeline.x(38) + 5, y + 30);
  CHECK(drag.dragging());
  CHECK(drag.to() == 38);
  CHECK(drag.release() == "signature move 13 11");
  CHECK(drag.pending());
  CHECK(drag.to() == 38);
  drag.move(view, timeline.x(20), y);
  CHECK(drag.to() == 38);
  drag.cancel();
  CHECK(drag.pending());
  drag.settle();
  CHECK_FALSE(drag.pending());

  // Back where it started, a click, or Escape: nothing.
  REQUIRE(drag.press(view, data, timeline.x(44) + 5, y));
  drag.move(view, timeline.x(47) + 5, y);
  CHECK(drag.to() == 47);
  drag.move(view, timeline.x(44) + 6, y);
  CHECK_FALSE(drag.release());
  REQUIRE(drag.press(view, data, timeline.x(44) + 5, y));
  CHECK_FALSE(drag.release());
  REQUIRE(drag.press(view, data, timeline.x(44) + 5, y));
  drag.move(view, timeline.x(38) + 5, y);
  drag.cancel();
  CHECK_FALSE(drag.pressed());
  CHECK_FALSE(drag.release());
}
