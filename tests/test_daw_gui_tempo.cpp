#include "doctest.h"

#include <cmath>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Gestures.h"
#include "LaneEdits.h"
#include "Session.h"
#include "TempoEdits.h"

// The tempo lane under the ruler as plain C++, with no toolkit: where it lies,
// the tempo's menu, the lane's scale, the lane as shown, the tempo the Tempo
// field shows, and the lines its gestures send, which the session takes. Part
// of daw_gui_core_tests.
namespace {

using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;
using Kind = daw_gui::PointDrag::Kind;

const daw_gui::Bars kFourFour;

LanePointView point(std::size_t number, double beat, double value,
                    Shape shape = Shape::Straight, double tension = 0) {
  return {number, beat, value, shape, tension};
}

// A song with a tempo and, when given, a tempo lane of these points.
ViewData tempoData(double tempo, std::vector<LanePointView> points = {}) {
  ViewData data;
  data.tempo = tempo;
  data.transport.position = 0.0;
  data.transport.signatures = {{1, 0, 4, 4}};
  if (!points.empty()) data.transport.tempoLane = LaneView{false, 1, std::move(points)};
  return data;
}

daw_gui::ArrangementView arrangement(bool tempoLane) {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20, tempoLane);
  return view;
}

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// A new project's session, whose tempo lane the test draws in an arrangement
// of its own, as the window would show it.
struct Song {
  modular::daw::Session session{quietSession()};
  daw_gui::ArrangementView view = arrangement(true);

  std::string run(const std::string& line) {
    const std::string reply = session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line << " -> " << reply);
    return reply;
  }
  ViewData data() const { return session.view(); }
  daw_gui::ShownLane shown() const {
    const auto lane = daw_gui::shownTempoLane(view, data());
    REQUIRE(lane);
    return *lane;
  }
  LaneView lane() const {
    const ViewData now = data();
    REQUIRE(now.transport.tempoLane);
    return *now.transport.tempoLane;
  }
};

daw_gui::Spot spotOf(const daw_gui::ShownLane& lane, std::size_t number) {
  return daw_gui::pointSpot(lane, lane.lane.points.at(number - 1));
}

float middleOf(const daw_gui::Area& area) { return area.y + area.height / 2; }

} // namespace

TEST_CASE("the tempo lane's lines name it tempo") {
  const daw_gui::LaneKey tempo = daw_gui::tempoLaneKey();
  CHECK(tempo.track == modular::kNoNode);
  CHECK(tempo.control == "tempo");
  CHECK(daw_gui::laneAddLine(tempo) == "lane add tempo");
  CHECK(daw_gui::laneRemoveLine(tempo) == "lane remove tempo");
  CHECK(daw_gui::laneEnableLine(tempo) == "lane enable tempo");
  CHECK(daw_gui::pointAddLine(tempo, 28, "96", kFourFour) == "point add tempo 8:1 96");
  CHECK(daw_gui::pointMoveLine(tempo, {2, 3}, 30, "90.5", kFourFour) ==
        "point move tempo 2-3 8:3 90.5");
  CHECK(daw_gui::pointMoveLine(tempo, {2}, 29.5, std::nullopt, kFourFour) ==
        "point move tempo 2 8:2.5");
  CHECK(daw_gui::pointShapeLine(tempo, {1}, Shape::Curve) == "point shape tempo 1 curve");
  CHECK(daw_gui::pointShapeLine(tempo, {1}, Shape::Curve, -0.4) ==
        "point shape tempo 1 curve -0.4");
  CHECK(daw_gui::pointShapeLine(tempo, {2}, Shape::Hold) == "point shape tempo 2 hold");
  CHECK(daw_gui::pointRemoveLine(tempo, {2, 4}) == "point remove tempo 2,4");
  // In 6/8 a tempo point's position counts the bar's eighths.
  const daw_gui::Bars sixEight({{1, 0, 6, 8}});
  CHECK(daw_gui::pointAddLine(tempo, 8, "100", sixEight) == "point add tempo 3:5 100");
}

TEST_CASE("the tempo's menu adds its lane, or re-enables and removes the one it has") {
  ViewData data;
  // Without a tempo, a project without a single transport, there is no lane
  // to add.
  auto items = daw_gui::tempoItems(data);
  REQUIRE(items.size() == 1);
  CHECK(items[0].label == "Add lane");
  CHECK(items[0].line == "lane add tempo");
  CHECK_FALSE(items[0].enabled);
  data = tempoData(128);
  items = daw_gui::tempoItems(data);
  REQUIRE(items.size() == 1);
  CHECK(items[0].enabled);

  data = tempoData(128, {point(1, 0, 128)});
  items = daw_gui::tempoItems(data);
  REQUIRE(items.size() == 2);
  CHECK(items[0].label == "Re-enable lane");
  CHECK(items[0].line == "lane enable tempo");
  CHECK_FALSE(items[0].enabled);
  CHECK(items[1].label == "Remove lane");
  CHECK(items[1].line == "lane remove tempo");
  CHECK(items[1].enabled);
  // A typed tempo overrides the lane: Re-enable lane can be chosen.
  data.transport.tempoLane->overridden = true;
  CHECK(daw_gui::tempoItems(data).at(0).enabled);
}

TEST_CASE("the tempo lane lies under the signature lane exactly when the song has one, "
          "and the tracks start below it") {
  daw_gui::ArrangementView without;
  daw_gui::place(without, {10, 30, 800, 400}, 20);
  CHECK(without.frame.tempoLane.height == 0);
  CHECK(without.frame.tempoName.height == 0);
  CHECK(without.frame.lanes.y ==
        without.frame.signatureLane.y + without.frame.signatureLane.height);

  daw_gui::ArrangementView with;
  daw_gui::place(with, {10, 30, 800, 400}, 20, true);
  const auto& frame = with.frame;
  // A lane's row tall, right under the signature lane, across the timeline;
  // its name in the headers' column beside it.
  CHECK(frame.tempoLane.y == frame.signatureLane.y + frame.signatureLane.height);
  CHECK(frame.tempoLane.height == frame.rowHeight);
  CHECK(frame.tempoLane.x == frame.lanes.x);
  CHECK(frame.tempoLane.width == frame.lanes.width);
  CHECK(frame.tempoName.x == frame.headers.x);
  CHECK(frame.tempoName.width == frame.headers.width);
  CHECK(frame.tempoName.y == frame.tempoLane.y);
  CHECK(frame.tempoName.height == frame.tempoLane.height);
  // The tracks start below it, and the arrangement ends where it did.
  CHECK(frame.lanes.y == frame.tempoLane.y + frame.tempoLane.height);
  CHECK(frame.headers.y == frame.lanes.y);
  CHECK(frame.lanes.y + frame.lanes.height == doctest::Approx(430));
  CHECK(daw_gui::rowArea(with, 0).y == frame.lanes.y);
  CHECK(with.frame.ruler.y == without.frame.ruler.y);
  CHECK(with.frame.signatureLane.y == without.frame.signatureLane.y);

  // What lies under the pointer there: the lane, at its beat, or its name.
  const ViewData data = tempoData(120, {point(1, 0, 120)});
  auto hit = daw_gui::hitTest(with, data, with.timeline.x(9), middleOf(frame.tempoLane));
  CHECK(hit.kind == daw_gui::Hit::Kind::TempoLane);
  CHECK(hit.beat == 9);
  hit = daw_gui::hitTest(with, data, frame.headers.x + 5, middleOf(frame.tempoName));
  CHECK(hit.kind == daw_gui::Hit::Kind::TempoHeader);
  // Without the lane, the same place is the first track's row.
  hit = daw_gui::hitTest(without, data, without.timeline.x(9),
                         without.frame.lanes.y + 5);
  CHECK(hit.kind != daw_gui::Hit::Kind::TempoLane);

  // In a short arrangement the lane takes what is left under the ruler.
  daw_gui::ArrangementView cramped;
  daw_gui::place(cramped, {0, 0, 800, 70}, 20, true);
  CHECK(cramped.frame.tempoLane.height == doctest::Approx(10));
  CHECK(cramped.frame.lanes.height == 0);
}

TEST_CASE("the tempo lane's scale spans its points with room either side, in whole "
          "beats per minute") {
  // A lane at 120: from 80 to 160.
  auto scale = daw_gui::tempoScale(tempoData(120, {point(1, 0, 120)}));
  CHECK(scale.bottom == 80);
  CHECK(scale.top == 160);
  CHECK(scale.step == 1);
  CHECK(scale.low == 1);
  CHECK(scale.high == 1000);
  CHECK_FALSE(scale.silence);
  CHECK_FALSE(scale.flag);
  // A slowing from 128 to 90 in the last bars: from 50 to 170.
  scale = daw_gui::tempoScale(
      tempoData(128, {point(1, 0, 128), point(2, 28, 128), point(3, 32, 90)}));
  CHECK(scale.bottom == 50);
  CHECK(scale.top == 170);
  // Far apart, the room is half their distance, and never below 1 bpm.
  scale = daw_gui::tempoScale(tempoData(60, {point(1, 0, 60), point(2, 8, 200)}));
  CHECK(scale.bottom == 1);
  CHECK(scale.top == 270);
  // Never above 1000 bpm.
  scale = daw_gui::tempoScale(tempoData(990, {point(1, 0, 990)}));
  CHECK(scale.top == 1000);
  // The hand-set tempo, which the lane does not draw, leaves its height alone.
  scale = daw_gui::tempoScale(tempoData(200, {point(1, 0, 120)}));
  CHECK(scale.bottom == 80);
  CHECK(scale.top == 160);
  // With no lane, the hand-set tempo alone; with no tempo, 120.
  scale = daw_gui::tempoScale(tempoData(100));
  CHECK(scale.bottom == 60);
  CHECK(scale.top == 140);
  scale = daw_gui::tempoScale(ViewData{});
  CHECK(scale.bottom == 80);
  CHECK(scale.top == 160);

  // The pointer gives whole tempos, the ends exactly.
  const daw_gui::Area row{0, 0, 100, 68};
  scale = daw_gui::tempoScale(tempoData(120, {point(1, 0, 120)}));
  CHECK(daw_gui::valueAtY(scale, row, 0) == 160);
  CHECK(daw_gui::valueAtY(scale, row, 68) == 80);
  const double between = daw_gui::valueAtY(scale, row, 30.3f);
  CHECK(between == std::round(between));
  CHECK(daw_gui::valueWord(scale, 96) == "96");
  CHECK(daw_gui::valueWord(scale, 92.5) == "92.5");
}

TEST_CASE("the tempo lane as shown: none without one, else its points under the "
          "signature lane, snapped to the song's bars") {
  ViewData data = tempoData(120);
  CHECK_FALSE(daw_gui::shownTempoLane(arrangement(true), data));
  data.transport.tempoLane = LaneView{false, 1, {point(1, 0, 120), point(2, 16, 90)}};
  // Not laid out under the ruler: not shown.
  CHECK_FALSE(daw_gui::shownTempoLane(arrangement(false), data));
  data.transport.signatures = {{1, 0, 6, 8}};
  const auto view = arrangement(true);
  const auto shown = daw_gui::shownTempoLane(view, data);
  REQUIRE(shown);
  CHECK(shown->key == daw_gui::tempoLaneKey());
  CHECK(shown->lane.points.size() == 2);
  CHECK(shown->lane.points[1].value == 90);
  CHECK(shown->row.y == view.frame.tempoLane.y);
  CHECK(shown->row.height == view.frame.tempoLane.height);
  CHECK(shown->row.x == view.frame.tempoLane.x);
  CHECK(shown->row.width == view.frame.tempoLane.width);
  CHECK(shown->scale.bottom == 50);
  CHECK(shown->scale.top == 160);
  CHECK(shown->timeline.pixelsPerBeat == view.timeline.pixelsPerBeat);
  // Its lines' positions read through the song's signatures.
  CHECK(daw_gui::pointAddLine(shown->key, 8, "96", shown->grid.bars()) ==
        "point add tempo 3:5 96");
}

TEST_CASE("the Tempo field shows the lane's tempo at the playhead while the lane plays, "
          "and the hand-set tempo otherwise") {
  ViewData data = tempoData(128);
  CHECK(*daw_gui::shownTempo(data, 4.0) == 128);
  data.transport.tempoLane = LaneView{false, 1, {point(1, 0, 120), point(2, 8, 80)}};
  CHECK(*daw_gui::shownTempo(data, 4.0) == doctest::Approx(100));
  CHECK(*daw_gui::shownTempo(data, 12.0) == 80);
  CHECK(*daw_gui::shownTempo(data, std::nullopt) == 120);
  data.transport.tempoLane->overridden = true;
  CHECK(*daw_gui::shownTempo(data, 4.0) == 128);
  CHECK_FALSE(daw_gui::shownTempo(ViewData{}, 4.0));
}

TEST_CASE("each gesture on the tempo lane sends one line on tempo, which the session "
          "takes") {
  Song song;
  song.run(daw_gui::laneAddLine(daw_gui::tempoLaneKey()));
  REQUIRE(song.lane().points.size() == 1);
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;

  // A double click at beat 28.2 and 96 bpm's height: a point at bar 8, at the tempo
  // of its height.
  auto lane = song.shown();
  float x = lane.timeline.x(28.2);
  float y = daw_gui::valueY(lane.scale, lane.row, 96);
  drag.press(lane, selection, x, y, false, false, true);
  CHECK(drag.kind() == Kind::Add);
  auto line = drag.release(selection);
  REQUIRE(line);
  const std::string added = daw_gui::valueWord(
      lane.scale, daw_gui::valueAtY(lane.scale, lane.row, y));
  CHECK(*line == "point add tempo 8:1 " + added);
  CHECK(std::stod(added) == doctest::Approx(96).epsilon(0.02));
  song.run(*line);
  drag.settle();
  REQUIRE(song.lane().points.size() == 2);
  CHECK(song.lane().points[1].beat == 28);

  // The new point dragged half a bar later and lower: one point move.
  lane = song.shown();
  const auto from = spotOf(lane, 2);
  drag.press(lane, selection, from.x, from.y, false, false);
  CHECK(drag.kind() == Kind::Move);
  drag.move(lane.timeline.x(30), from.y + 10, false);
  line = drag.release(selection);
  REQUIRE(line);
  const std::string moved = daw_gui::valueWord(
      lane.scale, daw_gui::valueAtY(lane.scale, lane.row, from.y + 10));
  CHECK(*line == "point move tempo 2 8:3 " + moved);
  song.run(*line);
  drag.settle();
  CHECK(song.lane().points[1].beat == 30);
  CHECK(song.lane().points[1].value == std::stod(moved));

  // The segment leaving point 1 made a curve, its tension then dragged.
  song.run(daw_gui::pointShapeLine(lane.key, {1}, Shape::Curve));
  lane = song.shown();
  const auto handle = daw_gui::curveHandle(lane, 0);
  REQUIRE(handle);
  drag.press(lane, selection, handle->x, handle->y, false, false);
  CHECK(drag.kind() == Kind::Tension);
  drag.move(handle->x, handle->y + 12, false);
  line = drag.release(selection);
  REQUIRE(line);
  CHECK(line->rfind("point shape tempo 1 curve ", 0) == 0);
  song.run(*line);
  drag.settle();
  CHECK(song.lane().points[0].shape == Shape::Curve);
  CHECK(song.lane().points[0].tension != 0);

  // The point selected, then removed: one point remove of its number.
  lane = song.shown();
  const auto at = spotOf(lane, 2);
  drag.press(lane, selection, at.x, at.y, false, false);
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.lane() == daw_gui::tempoLaneKey());
  const auto numbers = selection.numbers(lane.lane);
  CHECK(numbers == std::vector<std::size_t>{2});
  line = daw_gui::pointRemoveLine(selection.lane(), numbers);
  CHECK(*line == "point remove tempo 2");
  song.run(*line);
  CHECK(song.lane().points.size() == 1);

  // A typed tempo overrides the lane; the lane's re-enable plays it again.
  song.run("tempo 90");
  CHECK(song.lane().overridden);
  song.run(daw_gui::laneEnableLine(daw_gui::tempoLaneKey()));
  CHECK_FALSE(song.lane().overridden);
  song.run(daw_gui::laneRemoveLine(daw_gui::tempoLaneKey()));
  CHECK_FALSE(song.data().transport.tempoLane);
}
