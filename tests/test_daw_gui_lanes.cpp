#include "doctest.h"

#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "Arrangement.h"
#include "Gestures.h"
#include "LaneEdits.h"
#include "Session.h"

#include "SoundFontTestFiles.h"

// A control's lane as plain C++, with no toolkit: the lines a control's menu
// and a lane's gestures send, the lanes' rows under their tracks, a lane's
// scale and geometry, the points selected and the point drag with its preview.
// Part of daw_gui_core_tests.
namespace {

using Lines = std::vector<std::string>;
using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;
using Kind = daw_gui::PointDrag::Kind;

constexpr double kSilence = -std::numeric_limits<double>::infinity();
const daw_gui::Bars kFourFour;

LanePointView point(std::size_t number, double beat, double value,
                    Shape shape = Shape::Straight, double tension = 0) {
  return {number, beat, value, shape, tension};
}

ControlView control(const char* name, const char* units, double low, double high,
                    bool flag = false) {
  ControlView view;
  view.name = name;
  view.units = units;
  view.flag = flag;
  view.value = 0.0;
  view.low = low;
  view.high = high;
  return view;
}

ControlView volume() { return control("volume", "dB", kSilence, 6); }
ControlView pan() { return control("pan", "", -1, 1); }
ControlView mute() { return control("mute", "flag", 0, 1, true); }

daw_gui::ArrangementView arrangement() {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  return view;
}

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// A soundfont of one looping tone on preset 0:0.
std::vector<std::uint8_t> toneFont() {
  sf2test::File file;
  std::vector<std::int16_t> points(400);
  for (std::size_t i = 0; i < points.size(); ++i) points[i] = (i / 20) % 2 ? 9000 : -9000;
  sf2test::Sample tone{"tone", points};
  tone.loop = sf2test::Loop{100, 300};
  file.samples = {tone};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{sf2test::set(sf2test::gen::kSampleModes, 1),
                               sf2test::set(sf2test::gen::kSampleId, 0)}}}});
  file.presets.push_back(
      {"piano", 0, 0, {{{sf2test::set(sf2test::gen::kInstrument, 0)}}}});
  return sf2test::build(file);
}

// A session with one track, Keys, whose lanes the test draws in an
// arrangement of its own, as the window would show them.
struct Song {
  modular::daw::Session session{quietSession()};
  daw_gui::ArrangementView view = arrangement();

  Song() {
    const auto font = std::filesystem::temp_directory_path() /
        ("modular-daw-gui-lanes-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
         ".sf2");
    {
      std::ofstream out(font, std::ios::binary);
      const auto bytes = toneFont();
      out.write(reinterpret_cast<const char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    }
    run("track add Keys " + daw_gui::quotedWord(font.string()));
    std::error_code error;
    std::filesystem::remove(font, error);
  }

  std::string run(const std::string& line) {
    const std::string reply = session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line << " -> " << reply);
    return reply;
  }

  ViewData data() const { return session.view(); }
  modular::NodeId track() const { return data().tracks.at(0).id; }
  std::string id() const { return modular::daw::idText(track()); }

  ControlView controlNamed(const std::string& name) const {
    const ViewData now = data();
    for (const ControlView& each : now.tracks.at(0).controls)
      if (each.name == name) return each;
    FAIL("no control " << name);
    return {};
  }

  // The lane of the control as the window shows it, in its row under the track.
  daw_gui::ShownLane shown(const std::string& name) {
    const ViewData now = data();
    view.laneRows = daw_gui::shownLanes(now, {});
    const auto& controls = now.tracks.at(0).controls;
    std::size_t row = 0;
    for (const std::size_t index : view.laneRows.at(0)) {
      if (controls[index].name == name) {
        daw_gui::ShownLane lane;
        lane.key = {track(), name};
        lane.lane = *controls[index].lane;
        lane.scale = daw_gui::laneScale(controls[index]);
        lane.row = daw_gui::laneRowArea(view, 0, row);
        lane.timeline = view.timeline;
        lane.grid = daw_gui::gridOf(view.timeline, daw_gui::barsOf(now));
        return lane;
      }
      ++row;
    }
    FAIL("no lane on " << name);
    return {};
  }
};

daw_gui::Spot spotOf(const daw_gui::ShownLane& lane, std::size_t number) {
  return daw_gui::pointSpot(lane, lane.lane.points.at(number - 1));
}

// The points' beats and values, to compare a preview with the view data.
std::vector<std::pair<double, double>> pointsOf(const LaneView& lane) {
  std::vector<std::pair<double, double>> points;
  for (const LanePointView& each : lane.points) points.push_back({each.beat, each.value});
  return points;
}

bool samePoints(const LaneView& a, const LaneView& b) {
  if (a.points.size() != b.points.size()) return false;
  for (std::size_t i = 0; i < a.points.size(); ++i) {
    const auto& p = a.points[i];
    const auto& q = b.points[i];
    if (p.number != q.number || std::abs(p.beat - q.beat) > 1e-9 || p.shape != q.shape ||
        p.tension != q.tension)
      return false;
    if (!(p.value == q.value || std::abs(p.value - q.value) < 1e-9)) return false;
  }
  return true;
}

} // namespace

TEST_CASE("a lane's lines name it by its track's id and its control, or tempo") {
  const daw_gui::LaneKey keys{4, "volume"};
  const daw_gui::LaneKey depth{4, "pan.mod1.depth"};
  const daw_gui::LaneKey tempo{modular::kNoNode, "tempo"};
  CHECK(daw_gui::laneWords(keys) == "#4 volume");
  CHECK(daw_gui::laneWords(tempo) == "tempo");
  CHECK(daw_gui::laneAddLine(keys) == "lane add #4 volume");
  CHECK(daw_gui::laneAddLine(depth) == "lane add #4 pan.mod1.depth");
  CHECK(daw_gui::laneAddLine(tempo) == "lane add tempo");
  CHECK(daw_gui::laneRemoveLine(keys) == "lane remove #4 volume");
  CHECK(daw_gui::laneEnableLine(keys) == "lane enable #4 volume");
  CHECK(std::string(daw_gui::kLaneEnableAllLine) == "lane enable all");
  CHECK(daw_gui::pointAddLine(keys, 8, "-6", kFourFour) == "point add #4 volume 3:1 -6");
  CHECK(daw_gui::pointAddLine(keys, 9.5, "-inf", kFourFour) ==
        "point add #4 volume 3:2.5 -inf");
  CHECK(daw_gui::pointMoveLine(keys, {1, 3, 4}, 12, "-3.5", kFourFour) ==
        "point move #4 volume 1,3-4 4:1 -3.5");
  CHECK(daw_gui::pointMoveLine(keys, {2}, 0.25, std::nullopt, kFourFour) ==
        "point move #4 volume 2 1:1.25");
  // In 6/8 a position counts the bar's eighths: beat 8 is bar 3's fifth.
  const daw_gui::Bars sixEight({{1, 0, 6, 8}});
  CHECK(daw_gui::pointAddLine(keys, 8, "-6", sixEight) == "point add #4 volume 3:5 -6");
  CHECK(daw_gui::pointMoveLine(keys, {2}, 13.25, std::nullopt, sixEight) ==
        "point move #4 volume 2 5:3.5");
  CHECK(daw_gui::pointShapeLine(keys, {2}, Shape::Curve, 0.35) ==
        "point shape #4 volume 2 curve 0.35");
  CHECK(daw_gui::pointShapeLine(keys, {2}, Shape::Curve, -1) ==
        "point shape #4 volume 2 curve -1");
  CHECK(daw_gui::pointShapeLine(keys, {1, 2}, Shape::Curve) ==
        "point shape #4 volume 1-2 curve");
  CHECK(daw_gui::pointShapeLine(keys, {3}, Shape::Hold) ==
        "point shape #4 volume 3 hold");
  CHECK(daw_gui::pointShapeLine(keys, {3}, Shape::Straight) ==
        "point shape #4 volume 3 straight");
  CHECK(daw_gui::pointRemoveLine(keys, {2, 5}) == "point remove #4 volume 2,5");
}

TEST_CASE("a lane's lines are commands the session takes") {
  Song song;
  const daw_gui::LaneKey loud{song.track(), "volume"};
  const daw_gui::LaneKey quiet{song.track(), "mute"};
  for (const std::string& line :
       Lines{daw_gui::laneAddLine(loud), daw_gui::pointAddLine(loud, 8, "-12", kFourFour),
             daw_gui::pointAddLine(loud, 16, "-inf", kFourFour),
             daw_gui::pointMoveLine(loud, {2}, 9.5, "-10.5", kFourFour),
             daw_gui::pointShapeLine(loud, {1}, Shape::Curve, -0.25),
             daw_gui::pointShapeLine(loud, {2}, Shape::Hold),
             daw_gui::pointRemoveLine(loud, {3}), "track volume " + song.id() + " -3",
             daw_gui::laneEnableLine(loud), "track volume " + song.id() + " -2",
             daw_gui::kLaneEnableAllLine, daw_gui::laneAddLine(quiet),
             daw_gui::pointAddLine(quiet, 4, "on", kFourFour),
             daw_gui::laneRemoveLine(quiet)})
    song.run(line);
  const LaneView lane = *song.controlNamed("volume").lane;
  CHECK_FALSE(lane.overridden);
  REQUIRE(lane.points.size() == 2);
  CHECK(lane.points[0].shape == Shape::Curve);
  CHECK(lane.points[0].tension == -0.25);
  CHECK(lane.points[1].beat == 9.5);
  CHECK(lane.points[1].value == -10.5);
  CHECK(lane.points[1].shape == Shape::Hold);
  CHECK_FALSE(song.controlNamed("mute").lane);
}

TEST_CASE("a control's menu adds a lane, or re-enables and removes the one it has") {
  ControlView plain = volume();
  plain.value = -6;
  auto items = daw_gui::controlItems(4, plain);
  REQUIRE(items.size() == 1);
  CHECK(items[0].label == "Add lane");
  CHECK(items[0].line == "lane add #4 volume");
  CHECK(items[0].enabled);

  // A control the DAW cannot read can take no lane.
  ControlView unknown = volume();
  unknown.value.reset();
  CHECK_FALSE(daw_gui::controlItems(4, unknown).at(0).enabled);

  ControlView laned = pan();
  laned.lane = LaneView{false, -1, {point(1, 0, 0)}};
  items = daw_gui::controlItems(4, laned);
  REQUIRE(items.size() == 2);
  CHECK(items[0].label == "Re-enable lane");
  CHECK(items[0].line == "lane enable #4 pan");
  CHECK_FALSE(items[0].enabled);
  CHECK(items[1].label == "Remove lane");
  CHECK(items[1].line == "lane remove #4 pan");
  CHECK(items[1].enabled);
  laned.lane->overridden = true;
  CHECK(daw_gui::controlItems(4, laned).at(0).enabled);
}

TEST_CASE("every control the view data lists has a control menu, a modulator's "
          "included") {
  Song song;
  song.run("mod add " + song.id() + " pan lfo");
  const ViewData before = song.data();
  const auto& controls = before.tracks.at(0).controls;
  Lines names;
  for (const ControlView& each : controls) {
    names.push_back(each.name);
    const auto items = daw_gui::controlItems(song.track(), each);
    REQUIRE(items.size() == 1);
    CHECK(items[0].line == "lane add " + song.id() + ' ' + each.name);
  }
  Lines expected{"volume", "pan", "pan.mod1.depth", "pan.mod1.rate", "mute"};
  for (const char* each : {"sustain", "mod-wheel", "volume", "pan", "expression",
                           "pitch-bend", "pressure"}) {
    expected.push_back(std::string("instrument.") + each);
    expected.push_back(std::string("instrument.") + each + ".mod1.depth");
  }
  CHECK(names == expected);
  // Each line is one the session takes.
  for (const ControlView& each : controls)
    song.run(daw_gui::controlItems(song.track(), each).at(0).line);
  const ViewData after = song.data();
  for (const ControlView& each : after.tracks.at(0).controls)
    CHECK_MESSAGE(each.lane.has_value(), each.name);
}

TEST_CASE("Re-enable all has a lane to enable while any lane is overridden") {
  ViewData view;
  modular::daw::TrackView track;
  track.controls = {volume(), pan()};
  view.tracks = {track};
  CHECK_FALSE(daw_gui::anyOverridden(view));
  view.tracks[0].controls[1].lane = LaneView{false, -1, {point(1, 0, 0)}};
  CHECK_FALSE(daw_gui::anyOverridden(view));
  view.tracks[0].controls[1].lane->overridden = true;
  CHECK(daw_gui::anyOverridden(view));
  // The tempo lane too, which lane enable all re-enables with the rest.
  view.tracks[0].controls[1].lane->overridden = false;
  view.transport.tempoLane = LaneView{false, 1, {point(1, 0, 120)}};
  CHECK_FALSE(daw_gui::anyOverridden(view));
  view.transport.tempoLane->overridden = true;
  CHECK(daw_gui::anyOverridden(view));
}

TEST_CASE("the tempo lane is found by its key, as a track's control's lane is") {
  Song song;
  const daw_gui::LaneKey tempo{modular::kNoNode, "tempo"};
  const daw_gui::LaneKey loud{song.track(), "volume"};
  CHECK(daw_gui::laneOf(song.data(), tempo) == nullptr);
  CHECK(daw_gui::laneOf(song.data(), loud) == nullptr);
  song.run(daw_gui::laneAddLine(tempo));
  song.run(daw_gui::laneAddLine(loud));
  const ViewData now = song.data();
  CHECK(daw_gui::laneOf(now, tempo) == &*now.transport.tempoLane);
  CHECK(daw_gui::laneOf(now, loud) == &*now.tracks.at(0).controls.at(0).lane);
  CHECK(daw_gui::laneOf(now, {modular::kNoNode, "volume"}) == nullptr);
  song.run("tempo 90");
  CHECK(daw_gui::anyOverridden(song.data()));
  song.run(daw_gui::kLaneEnableAllLine);
  CHECK_FALSE(daw_gui::anyOverridden(song.data()));
}

TEST_CASE("every lane a track has is shown under it, and the row of every control with "
          "an LFO, unless its lanes are folded") {
  ViewData view;
  modular::daw::TrackView bass;
  bass.id = 4;
  bass.controls = {volume(), pan(), mute()};
  bass.controls[0].lane = LaneView{false, -96, {point(1, 0, 0)}};
  bass.controls[2].lane = LaneView{true, 0, {point(1, 0, 0, Shape::Hold)}};
  modular::daw::TrackView keys;
  keys.id = 8;
  keys.controls = {volume(), pan(), mute()};
  keys.controls[1].lane = LaneView{false, -1, {point(1, 0, 0)}};
  view.tracks = {bass, keys};
  using Shown = std::vector<std::vector<std::size_t>>;
  CHECK(daw_gui::shownLanes(view, {}) == Shown{{0, 2}, {1}});
  CHECK(daw_gui::shownLanes(view, {4}) == Shown{{}, {1}});
  CHECK(daw_gui::shownLanes(view, {4, 8}) == Shown{{}, {}});
  CHECK(daw_gui::shownLanes(ViewData{}, {}).empty());

  // A control with an LFO has its row too, with a lane or without, where its curve
  // is drawn; a follower or a controller alone gives none.
  modular::daw::ModulatorView lfo;
  lfo.kind = "lfo";
  modular::daw::ModulatorView follower;
  follower.kind = "follower";
  view.tracks[0].controls[1].modulators = {lfo};
  view.tracks[1].controls[0].modulators = {follower};
  view.tracks[1].controls[1].modulators = {follower, lfo};
  CHECK(daw_gui::shownLanes(view, {}) == Shown{{0, 1, 2}, {1}});
  CHECK(daw_gui::shownLanes(view, {4}) == Shown{{}, {1}});
}

TEST_CASE("a track's lanes take rows under it, and the rows after move down") {
  ViewData data;
  modular::daw::TrackView bass;
  bass.id = 4;
  bass.controls = {volume(), pan(), mute()};
  bass.clips.push_back({});
  bass.clips[0].id = 5;
  bass.clips[0].length = 8;
  modular::daw::TrackView keys;
  keys.id = 8;
  keys.controls = {volume(), pan(), mute()};
  data.tracks = {bass, keys};
  data.others.push_back({9, "", ""});

  auto view = arrangement();
  const float top = view.frame.lanes.y;
  const float row = view.frame.rowHeight;
  // No lanes: every row as before.
  CHECK(daw_gui::rowArea(view, 1).y == top + row);
  view.laneRows = {{0, 2}, {}};
  CHECK(daw_gui::rowArea(view, 0).y == top);
  CHECK(daw_gui::laneRowArea(view, 0, 0).y == top + row);
  CHECK(daw_gui::laneRowArea(view, 0, 1).y == top + 2 * row);
  CHECK(daw_gui::rowArea(view, 1).y == top + 3 * row);
  // The other node's row and the Add track row come after every lane.
  CHECK(daw_gui::rowArea(view, 2).y == top + 4 * row);
  CHECK(daw_gui::clipArea(view, 1, bass.clips[0]).y == top + 3 * row);

  // What lies under the pointer in a lane's row: its lane beside the headers
  // and its header in them, with its control and its place under the track.
  const float x = view.timeline.x(6);
  const float y = top + 2 * row + row / 2;
  auto hit = daw_gui::hitTest(view, data, x, y);
  CHECK(hit.kind == daw_gui::Hit::Kind::Automation);
  CHECK(hit.track == 0);
  CHECK(hit.control == 2);
  CHECK(hit.laneRow == 1);
  CHECK(hit.beat == doctest::Approx(6));
  hit = daw_gui::hitTest(view, data, view.frame.headers.x + 5, top + row + 3);
  CHECK(hit.kind == daw_gui::Hit::Kind::AutomationHeader);
  CHECK(hit.control == 0);
  CHECK(hit.laneRow == 0);
  // The track's own row and the next track's are found as before; the clip in
  // a track's row is not found in its lanes' rows.
  CHECK(daw_gui::hitTest(view, data, x, top + row / 2).kind == daw_gui::Hit::Kind::Clip);
  hit = daw_gui::hitTest(view, data, x, top + 3 * row + 2);
  CHECK(hit.kind == daw_gui::Hit::Kind::Lane);
  CHECK(hit.track == 1);
  CHECK(daw_gui::hitTest(view, data, x, top + 4 * row + 2).kind ==
        daw_gui::Hit::Kind::Nothing);
  // A lane's row counts as its track's.
  CHECK(daw_gui::rowAt(view, top + 2 * row + 1) == 0);
  CHECK(daw_gui::rowAt(view, top + 3 * row + 1) == 1);
  CHECK(daw_gui::rowAt(view, top + 4 * row + 1) == 2);
  // A lane whose control the view no longer has is nothing.
  view.laneRows = {{0, 7}, {}};
  CHECK(daw_gui::hitTest(view, data, x, y).kind == daw_gui::Hit::Kind::Nothing);

  // The rows scroll as far as the lanes' rows need too.
  view.laneRows = {{0, 1, 2}, {}};
  const auto rows = data.tracks.size() + data.others.size() + 1;
  daw_gui::scrollRows(view, 10000, rows);
  CHECK(view.rowScroll == doctest::Approx(7 * row - view.frame.lanes.height));
  view.laneRows = {};
  daw_gui::scrollRows(view, 0, rows);
  CHECK(view.rowScroll == 0);
}

TEST_CASE("a lane's scale: volume in decibels down to silence, a flag off and on, and "
          "any other control across its range") {
  const daw_gui::Area row{100, 50, 400, 68};
  const float top = row.y + daw_gui::kLaneMarginPixels;
  const float foot = row.y + row.height - daw_gui::kLaneMarginPixels;

  const auto loud = daw_gui::laneScale(volume());
  CHECK(loud.silence);
  CHECK(loud.bottom == -60);
  CHECK(loud.top == 6);
  CHECK(loud.step == 0.1);
  CHECK(daw_gui::valueY(loud, row, 6) == doctest::Approx(top));
  CHECK(daw_gui::valueY(loud, row, -60) == doctest::Approx(foot));
  CHECK(daw_gui::valueY(loud, row, kSilence) == doctest::Approx(foot));
  CHECK(daw_gui::valueY(loud, row, -80) == doctest::Approx(foot));
  CHECK(daw_gui::valueY(loud, row, -27) == doctest::Approx((top + foot) / 2));
  CHECK(daw_gui::valueAtY(loud, row, top) == 6);
  CHECK(daw_gui::valueAtY(loud, row, top - 10) == 6);
  CHECK(daw_gui::valueAtY(loud, row, foot) == kSilence);
  CHECK(daw_gui::valueAtY(loud, row, foot + 10) == kSilence);
  CHECK(daw_gui::valueAtY(loud, row, (top + foot) / 2) == doctest::Approx(-27));
  CHECK(daw_gui::valueAtY(loud, row, daw_gui::valueY(loud, row, -12.3)) ==
        doctest::Approx(-12.3));
  CHECK(daw_gui::valueWord(loud, kSilence) == "-inf");
  CHECK(daw_gui::valueWord(loud, -6.5) == "-6.5");

  const auto onOff = daw_gui::laneScale(mute());
  CHECK(onOff.flag);
  CHECK(daw_gui::valueY(onOff, row, 1) == doctest::Approx(top));
  CHECK(daw_gui::valueY(onOff, row, 0) == doctest::Approx(foot));
  CHECK(daw_gui::valueAtY(onOff, row, top + 20) == 1);
  CHECK(daw_gui::valueAtY(onOff, row, foot - 20) == 0);
  CHECK(daw_gui::valueWord(onOff, 1) == "on");
  CHECK(daw_gui::valueWord(onOff, 0) == "off");

  const auto sides = daw_gui::laneScale(pan());
  CHECK(sides.bottom == -1);
  CHECK(sides.top == 1);
  CHECK(sides.step == 0.01);
  CHECK(daw_gui::valueAtY(sides, row, (top + foot) / 2) == 0);
  CHECK(daw_gui::valueAtY(sides, row, daw_gui::valueY(sides, row, -0.37)) ==
        doctest::Approx(-0.37));
  CHECK(daw_gui::valueWord(sides, -0.37) == "-0.37");

  // A controller's range, a pitch bend's and an LFO's rate: rounded to about a
  // two-hundredth of each.
  CHECK(daw_gui::laneScale(control("instrument.volume", "", 0, 127)).step == 0.1);
  CHECK(daw_gui::laneScale(control("instrument.pitch-bend", "", -8192, 8191)).step == 10);
  const auto rate =
      daw_gui::laneScale(control("pan.mod1.rate", "per beat", 0.015625, 16));
  CHECK(rate.bottom == 0.015625);
  CHECK(rate.top == 16);
  CHECK(rate.step == 0.01);
  CHECK(daw_gui::valueAtY(rate, row, foot) == 0.015625);

  // A depth takes any number a float holds: its lane reaches as far either
  // side of 0 as its value and points go, at least 1.
  auto depth = control("pan.mod1.depth", "", -FLT_MAX, FLT_MAX);
  depth.value = 0.25;
  auto fitted = daw_gui::laneScale(depth);
  CHECK(fitted.bottom == -1);
  CHECK(fitted.top == 1);
  depth.lane = LaneView{false, -FLT_MAX, {point(1, 0, 0.25), point(2, 4, -3.2)}};
  fitted = daw_gui::laneScale(depth);
  CHECK(fitted.bottom == -5);
  CHECK(fitted.top == 5);
  CHECK(fitted.step == 0.01);
  auto louder = control("volume.mod1.depth", "dB", -FLT_MAX, FLT_MAX);
  louder.value = -14;
  fitted = daw_gui::laneScale(louder);
  CHECK_FALSE(fitted.silence);
  CHECK(fitted.bottom == -20);
  CHECK(fitted.top == 20);
  CHECK(fitted.step == 0.1);
}

TEST_CASE("a lane's points, segments, curves' handles and line, as drawn") {
  daw_gui::ShownLane lane;
  lane.key = {4, "volume"};
  lane.lane = LaneView{false, -96,
                       {point(1, 0, -6), point(2, 8, -12, Shape::Curve, 0.5),
                        point(3, 16, kSilence), point(4, 16, -6, Shape::Hold),
                        point(5, 20, 0)}};
  lane.scale = daw_gui::laneScale(volume());
  lane.row = {240, 108, 3760, 68};
  lane.timeline.left = 240;
  const auto& scale = lane.scale;

  const auto spot = spotOf(lane, 2);
  CHECK(spot.x == doctest::Approx(240 + 8 * 24));
  CHECK(spot.y == doctest::Approx(daw_gui::valueY(scale, lane.row, -12)));
  // The point within kGrabPixels, the nearest; the later of two on one spot.
  CHECK(daw_gui::pointAt(lane, spot.x + 5, spot.y - 5) == 1u);
  CHECK_FALSE(daw_gui::pointAt(lane, spot.x + 7, spot.y));
  CHECK_FALSE(daw_gui::pointAt(lane, spot.x + 30, spot.y));
  const auto silence = spotOf(lane, 3);
  CHECK(daw_gui::pointAt(lane, silence.x, silence.y) == 2u);
  const auto after = spotOf(lane, 4);
  CHECK(daw_gui::pointAt(lane, after.x, after.y) == 3u);

  // The segment a beat lies in, by the point it leaves.
  CHECK(daw_gui::segmentAt(lane.lane, 0) == 0u);
  CHECK(daw_gui::segmentAt(lane.lane, 7.9) == 0u);
  CHECK(daw_gui::segmentAt(lane.lane, 8) == 1u);
  CHECK(daw_gui::segmentAt(lane.lane, 16) == 3u);
  CHECK(daw_gui::segmentAt(lane.lane, 19) == 3u);
  CHECK_FALSE(daw_gui::segmentAt(lane.lane, 20));
  CHECK_FALSE(daw_gui::segmentAt(lane.lane, 30));
  CHECK_FALSE(daw_gui::segmentAt(LaneView{false, 0, {point(1, 4, 0)}}, 2));

  // A curve's handle: in the middle of its segment, on the curve.
  CHECK_FALSE(daw_gui::curveHandle(lane, 0));
  CHECK_FALSE(daw_gui::curveHandle(lane, 4));
  const auto handle = daw_gui::curveHandle(lane, 1);
  REQUIRE(handle);
  CHECK(handle->x == doctest::Approx(240 + 12 * 24));
  const double middle = modular::daw::laneValueAt(lane.lane, 12);
  CHECK(handle->y == doctest::Approx(daw_gui::valueY(scale, lane.row, middle)));
  // A curve of tension 0.5 falls fast first: its middle is lower than a ramp's.
  CHECK(handle->y > daw_gui::valueY(scale, lane.row, (-12 + -96) / 2.0));
  CHECK(daw_gui::handleAt(lane, handle->x + 3, handle->y + 3) == 1u);
  CHECK_FALSE(daw_gui::handleAt(lane, handle->x + 20, handle->y));

  // The line: a spot each pixel, on the straight ramp between the first two
  // points, held after the last.
  const auto path = daw_gui::lanePath(lane);
  REQUIRE(path.size() == 3761);
  const auto at = [&](double beat) {
    return path.at(static_cast<std::size_t>(240 + beat * 24 - 240));
  };
  CHECK(at(0).y == doctest::Approx(daw_gui::valueY(scale, lane.row, -6)));
  CHECK(at(4).y == doctest::Approx(daw_gui::valueY(scale, lane.row, -9)));
  CHECK(at(30).y == doctest::Approx(daw_gui::valueY(scale, lane.row, 0)));
  // The values it is drawn from: the first point's before it, a ramp, a curve
  // toward silence counting it as the floor, two points on one beat with the
  // later holding there, and the last point's after it.
  using modular::daw::laneValueAt;
  CHECK(laneValueAt(lane.lane, -1) == -6);
  CHECK(laneValueAt(lane.lane, 4) == doctest::Approx(-9));
  CHECK(laneValueAt(lane.lane, 15.999) < -90);
  CHECK(laneValueAt(lane.lane, 16) == -6);
  CHECK(laneValueAt(lane.lane, 19.5) == -6);
  CHECK(laneValueAt(lane.lane, 20) == 0);
  CHECK(laneValueAt(lane.lane, 25) == 0);
  CHECK(laneValueAt(LaneView{false, -96, {point(1, 3, kSilence)}}, 1) == kSilence);
}

TEST_CASE("the points selected are kept by beat and value, one lane at a time") {
  const daw_gui::LaneKey volumeLane{4, "volume"};
  const daw_gui::LaneKey panLane{4, "pan"};
  LaneView lane{false, -96, {point(1, 0, -6), point(2, 8, -12), point(3, 16, kSilence)}};
  daw_gui::PointSelection selection;
  CHECK(selection.empty());
  selection.only(volumeLane, lane.points[1]);
  CHECK(selection.holds(volumeLane, lane.points[1]));
  CHECK_FALSE(selection.holds(panLane, lane.points[1]));
  selection.toggle(volumeLane, lane.points[2]);
  CHECK(selection.numbers(lane) == std::vector<std::size_t>{2, 3});
  selection.toggle(volumeLane, lane.points[1]);
  CHECK(selection.numbers(lane) == std::vector<std::size_t>{3});
  // Numbers change with an edit; the point is kept by what it is.
  lane.points.insert(lane.points.begin() + 1, point(2, 4, -3));
  lane.points[2].number = 3;
  lane.points[3].number = 4;
  CHECK(selection.numbers(lane) == std::vector<std::size_t>{4});
  // A point of another lane selects it alone.
  selection.toggle(panLane, point(1, 0, 0));
  CHECK(selection.lane() == panLane);
  CHECK(selection.numbers(lane).empty());
  // Forgotten once gone.
  selection.only(volumeLane, lane.points[0]);
  selection.keepOnly(nullptr);
  CHECK(selection.empty());
  selection.only(volumeLane, lane.points[0]);
  selection.keepOnly(&lane);
  CHECK_FALSE(selection.empty());
  lane.points.erase(lane.points.begin());
  selection.keepOnly(&lane);
  CHECK(selection.empty());
}

TEST_CASE("one click on an empty part of a lane adds nothing and selects nothing") {
  Song song;
  song.run("track volume " + song.id() + " -6");
  song.run("lane add " + song.id() + " volume");
  const auto lane = song.shown("volume");
  daw_gui::PointSelection selection;
  selection.only(lane.key, lane.lane.points[0]);
  daw_gui::PointDrag drag;
  const float y = daw_gui::valueY(lane.scale, lane.row, -12);

  // With Ctrl, the points selected stay so.
  drag.press(lane, selection, lane.timeline.x(8), y, true, false);
  CHECK_FALSE(drag.release(selection));
  CHECK_FALSE(selection.empty());

  // Pressed, dragged and let go: no point, no preview and no line.
  drag.press(lane, selection, lane.timeline.x(8), y, false, false);
  CHECK(drag.kind() == Kind::None);
  drag.move(lane.timeline.x(10), y - 5, false);
  CHECK_FALSE(drag.shows());
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.empty());
}

TEST_CASE("a double click on a lane adds a point there, as one point add") {
  Song song;
  song.run("track volume " + song.id() + " -6");
  song.run("lane add " + song.id() + " volume");
  auto lane = song.shown("volume");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;

  // Pressed between beats, it snaps to the nearest beat; the value is the
  // height's, to a tenth of a decibel.
  const float x = lane.timeline.x(8.3);
  const float y = daw_gui::valueY(lane.scale, lane.row, -12);
  drag.press(lane, selection, x, y, false, false, true);
  CHECK(drag.kind() == Kind::Add);
  CHECK(drag.shows());
  CHECK(pointsOf(drag.preview()) ==
        std::vector<std::pair<double, double>>{{0, -6}, {8, -12}});
  const auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point add " + song.id() + " volume 3:1 -12");
  CHECK(drag.pending());
  song.run(*line);
  const LaneView after = *song.controlNamed("volume").lane;
  CHECK(samePoints(after, drag.preview()));
  // The new point is selected.
  CHECK(selection.numbers(after) == std::vector<std::size_t>{2});
  drag.settle();
  CHECK(drag.kind() == Kind::None);

  // Pressed and dragged, the new point follows the pointer to where it is let
  // go: at silence at the lane's foot; free of the grid with the modifier for
  // it.
  lane = song.shown("volume");
  drag.press(lane, selection, lane.timeline.x(1), y, false, false, true);
  drag.move(lane.timeline.x(2.4567), lane.row.y + lane.row.height, true);
  const auto silent = drag.release(selection);
  REQUIRE(silent);
  CHECK(*silent == "point add " + song.id() + " volume 1:3.457 -inf");
  song.run(*silent);
  CHECK(samePoints(*song.controlNamed("volume").lane, drag.preview()));
  drag.settle();

  // A flag's lane: on above its middle, off below.
  song.run("lane add " + song.id() + " mute");
  lane = song.shown("mute");
  drag.press(lane, selection, lane.timeline.x(4), lane.row.y + 10, false, false, true);
  CHECK(*drag.release(selection) == "point add " + song.id() + " mute 2:1 on");
  drag.settle();
  const float low = lane.row.y + lane.row.height - 10;
  drag.press(lane, selection, lane.timeline.x(6), low, false, false, true);
  CHECK(*drag.release(selection) == "point add " + song.id() + " mute 2:3 off");
  drag.settle();

  // Escape before the release adds nothing.
  drag.press(lane, selection, lane.timeline.x(9), lane.row.y + 10, false, false, true);
  drag.cancel();
  CHECK_FALSE(drag.release(selection));
}

TEST_CASE("a point added in 6/8 snaps to the eighth nearest and is written in the "
          "bar's eighths, as the session reads it") {
  Song song;
  song.run("track volume " + song.id() + " -6");
  song.run("lane add " + song.id() + " volume");
  // From bar 2, at beat 4, each bar is six eighths.
  song.run("signature 2 6/8");
  auto lane = song.shown("volume");
  lane.grid = daw_gui::Grid::beats(daw_gui::barsOf(song.data()));
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;

  // Beat 5.3 is nearest the eighth at 5.5, bar 2's fourth.
  const float y = daw_gui::valueY(lane.scale, lane.row, -12);
  drag.press(lane, selection, lane.timeline.x(5.3), y, false, false, true);
  const auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point add " + song.id() + " volume 2:4 -12");
  song.run(*line);
  CHECK(pointsOf(*song.controlNamed("volume").lane) ==
        std::vector<std::pair<double, double>>{{0, -6}, {5.5, -12}});
}

TEST_CASE("a point dragged and let go sends one point move, previewed until then") {
  Song song;
  const auto id = song.id();
  for (const std::string& line :
       Lines{"track volume " + id + " -6", "lane add " + id + " volume",
             "point add " + id + " volume 3:1 -12",
             "point add " + id + " volume 5:1 -inf"})
    song.run(line);
  auto lane = song.shown("volume");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;

  // A click selects the point alone and sends nothing.
  auto spot = spotOf(lane, 2);
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(spot.x + 2, spot.y + 1, false);
  CHECK_FALSE(drag.shows());
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.numbers(lane.lane) == std::vector<std::size_t>{2});

  // Dragged to beat 12 and -3 dB: previewed while held, one line on release.
  drag.press(lane, selection, spot.x, spot.y, false, false);
  CHECK(drag.kind() == Kind::Move);
  const float toY = daw_gui::valueY(lane.scale, lane.row, -3);
  drag.move(lane.timeline.x(10), toY, false);
  drag.move(lane.timeline.x(12.2), toY, false);
  CHECK(drag.shows());
  CHECK(pointsOf(drag.preview()) ==
        std::vector<std::pair<double, double>>{{0, -6}, {12, -3}, {16, kSilence}});
  const auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point move " + id + " volume 2 4:1 -3");
  song.run(*line);
  CHECK(samePoints(*song.controlNamed("volume").lane, drag.preview()));
  drag.settle();
  lane = song.shown("volume");
  CHECK(selection.numbers(lane.lane) == std::vector<std::size_t>{2});

  // Along in time only: the value stays as it is and is not sent.
  spot = spotOf(lane, 2);
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(lane.timeline.x(13), spot.y + 2, false);
  CHECK(*drag.release(selection) == "point move " + id + " volume 2 4:2");
  drag.settle();

  // Dragged back where it was, or cancelled: nothing.
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(spot.x + 30, spot.y, false);
  drag.move(spot.x, spot.y, false);
  CHECK_FALSE(drag.release(selection));
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(spot.x + 30, spot.y - 20, false);
  drag.cancel();
  CHECK_FALSE(drag.release(selection));

  // Never before the song's start.
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(lane.timeline.left - 200, spot.y, false);
  CHECK(*drag.release(selection) == "point move " + id + " volume 2 1:1");
}

TEST_CASE("several points move together, each keeping its distance, as point move "
          "moves them") {
  Song song;
  const auto id = song.id();
  for (const std::string& line :
       Lines{"track volume " + id + " -6", "lane add " + id + " volume",
             "point add " + id + " volume 3:1 -12",
             "point add " + id + " volume 5:1 -inf",
             "point add " + id + " volume 6:1 -20"})
    song.run(line);
  auto lane = song.shown("volume");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;

  // Points 2, 3 and 4 selected with the modifier; point 3, at silence, dragged
  // a beat on and up. The line names point 2, the first, and the others keep
  // their distance; the point at silence stays there.
  drag.press(lane, selection, spotOf(lane, 2).x, spotOf(lane, 2).y, false, false);
  CHECK_FALSE(drag.release(selection));
  for (const std::size_t number : {3u, 4u}) {
    const auto spot = spotOf(lane, number);
    drag.press(lane, selection, spot.x, spot.y, true, false);
    CHECK(drag.kind() == Kind::None);
    CHECK_FALSE(drag.release(selection));
  }
  CHECK(selection.numbers(lane.lane) == std::vector<std::size_t>{2, 3, 4});
  const auto grab = spotOf(lane, 3);
  drag.press(lane, selection, grab.x, grab.y, false, false);
  // From the foot up to -50 dB: 10 dB up.
  drag.move(lane.timeline.x(17), daw_gui::valueY(lane.scale, lane.row, -50), false);
  const auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point move " + id + " volume 2-4 3:2 -2");
  song.run(*line);
  const LaneView after = *song.controlNamed("volume").lane;
  CHECK(samePoints(after, drag.preview()));
  CHECK(pointsOf(after) == std::vector<std::pair<double, double>>{
                               {0, -6}, {9, -2}, {17, kSilence}, {21, -10}});
  CHECK(selection.numbers(after) == std::vector<std::size_t>{2, 3, 4});
  drag.settle();

  // No value leaves the range: a move up stops where the highest reaches 6 dB.
  lane = song.shown("volume");
  const auto spot = spotOf(lane, 4);
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(spot.x, lane.row.y, false);
  const auto top = drag.release(selection);
  REQUIRE(top);
  CHECK(*top == "point move " + id + " volume 2-4 3:2 6");
  song.run(*top);
  CHECK(samePoints(*song.controlNamed("volume").lane, drag.preview()));
}

TEST_CASE("a flag's points dragged across its middle switch, each from what it was") {
  Song song;
  const auto id = song.id();
  for (const std::string& line : Lines{"lane add " + id + " mute",
                                       "point add " + id + " mute 2:1 on",
                                       "point add " + id + " mute 3:1 off"})
    song.run(line);
  auto lane = song.shown("mute");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;
  for (const std::size_t number : {2u, 3u}) {
    const auto spot = spotOf(lane, number);
    drag.press(lane, selection, spot.x, spot.y, true, false);
    drag.release(selection);
  }
  const auto spot = spotOf(lane, 2);
  drag.press(lane, selection, spot.x, spot.y, false, false);
  drag.move(spot.x, lane.row.y + lane.row.height, false);
  const auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point move " + id + " mute 2-3 2:1 off");
  song.run(*line);
  const LaneView after = *song.controlNamed("mute").lane;
  CHECK(samePoints(after, drag.preview()));
  CHECK(pointsOf(after) ==
        std::vector<std::pair<double, double>>{{0, 0}, {4, 0}, {8, 1}});
}

TEST_CASE("a curve's tension dragged and let go sends one point shape") {
  Song song;
  const auto id = song.id();
  for (const std::string& line :
       Lines{"track volume " + id + " -6", "lane add " + id + " volume",
             "point add " + id + " volume 3:1 -30", "point add " + id + " volume 5:1 0",
             "point shape " + id + " volume 1-2 curve"})
    song.run(line);
  auto lane = song.shown("volume");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;
  const float half = (lane.row.height - 2 * daw_gui::kLaneMarginPixels) / 2;

  // A falling curve's handle dragged up: it stays higher longer, its tension
  // falling, here from 0.5 by 0.3.
  auto handle = daw_gui::curveHandle(lane, 0);
  REQUIRE(handle);
  drag.press(lane, selection, handle->x, handle->y, false, false);
  CHECK(drag.kind() == Kind::Tension);
  drag.move(handle->x, handle->y - 0.3f * half, false);
  CHECK(drag.preview().points[0].tension == doctest::Approx(0.2));
  auto line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point shape " + id + " volume 1 curve 0.2");
  song.run(*line);
  CHECK(samePoints(*song.controlNamed("volume").lane, drag.preview()));
  drag.settle();

  // A rising curve's handle dragged up rises faster, its tension growing, and
  // no further than 1.
  lane = song.shown("volume");
  handle = daw_gui::curveHandle(lane, 1);
  REQUIRE(handle);
  drag.press(lane, selection, handle->x, handle->y, false, false);
  drag.move(handle->x, handle->y - 0.25f * half, false);
  CHECK(drag.preview().points[1].tension == doctest::Approx(0.75));
  drag.move(handle->x, handle->y - 3 * half, false);
  line = drag.release(selection);
  REQUIRE(line);
  CHECK(*line == "point shape " + id + " volume 2 curve 1");
  song.run(*line);
  drag.settle();

  // Pressed and let go in place, or cancelled: nothing.
  lane = song.shown("volume");
  handle = daw_gui::curveHandle(lane, 1);
  drag.press(lane, selection, handle->x, handle->y, false, false);
  CHECK_FALSE(drag.release(selection));
  drag.press(lane, selection, handle->x, handle->y, false, false);
  drag.move(handle->x, handle->y + 20, false);
  drag.cancel();
  CHECK_FALSE(drag.release(selection));
}

TEST_CASE("the points selected are removed by one point remove") {
  Song song;
  const auto id = song.id();
  for (const std::string& line :
       Lines{"lane add " + id + " pan", "point add " + id + " pan 2:1 0.5",
             "point add " + id + " pan 3:1 -0.5", "point add " + id + " pan 4:1 1"})
    song.run(line);
  auto lane = song.shown("pan");
  daw_gui::PointSelection selection;
  daw_gui::PointDrag drag;
  for (const std::size_t number : {2u, 4u}) {
    const auto spot = spotOf(lane, number);
    drag.press(lane, selection, spot.x, spot.y, true, false);
    drag.release(selection);
  }
  const auto line = daw_gui::pointRemoveLine(lane.key, selection.numbers(lane.lane));
  CHECK(line == "point remove " + id + " pan 2,4");
  song.run(line);
  CHECK(pointsOf(*song.controlNamed("pan").lane) ==
        std::vector<std::pair<double, double>>{{0, 0}, {8, -0.5}});
}
