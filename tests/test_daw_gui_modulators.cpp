#include "doctest.h"

#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "Arrangement.h"
#include "Gestures.h"
#include "LaneEdits.h"
#include "ModulatorEdits.h"
#include "Numbers.h"
#include "Session.h"

#include "SoundFontTestFiles.h"

// A control's modulators as plain C++, with no toolkit: the lines a control's
// menu, a modulator's row and its menu send, the modulators' rows under their
// tracks, where a control shows while its lane plays and the range its
// modulators move it through, the sliders' scales and a slider's drag as one
// gesture. Part of daw_gui_core_tests.
namespace {

using Lines = std::vector<std::string>;
using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;
using Target = daw_gui::SliderTarget;

constexpr double kSilence = -std::numeric_limits<double>::infinity();

LanePointView point(std::size_t number, double beat, double value,
                    Shape shape = Shape::Straight, double tension = 0) {
  return {number, beat, value, shape, tension};
}

ControlView control(const std::string& name, const char* units, double low, double high,
                    double value = 0, bool flag = false) {
  ControlView view;
  view.name = name;
  view.units = units;
  view.flag = flag;
  view.value = value;
  view.low = low;
  view.high = high;
  return view;
}

ControlView volume(double value = 0) {
  return control("volume", "dB", kSilence, 6, value);
}
ControlView pan(double value = 0) { return control("pan", "", -1, 1, value); }
ControlView mute() { return control("mute", "flag", 0, 1, 0, true); }
// A modulator's depth, which takes any number a float holds.
ControlView depth(const std::string& name, double value, const char* units = "") {
  return control(name, units, -FLT_MAX, FLT_MAX, value);
}

ModulatorView modulator(std::size_t number, const char* kind, const std::string& control,
                        const char* controller = "") {
  ModulatorView view;
  view.number = number;
  view.kind = kind;
  view.depth = daw_gui::modulatorName(control, number) + ".depth";
  if (std::string(kind) == "lfo") {
    view.wave = "sine";
    view.rate = daw_gui::modulatorName(control, number) + ".rate";
  }
  if (std::string(kind) == "follower") {
    view.attack = 10;
    view.release = 150;
  }
  view.controller = controller;
  return view;
}

daw_gui::ArrangementView arrangement() {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 1000}, 20);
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

// A session with one soundfont track, Keys.
struct Song {
  modular::daw::Session session{quietSession()};

  Song() {
    const auto font = std::filesystem::temp_directory_path() /
        ("modular-daw-gui-modulators-" +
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
  TrackView keys() const { return data().tracks.at(0); }
  modular::NodeId track() const { return keys().id; }
  std::string id() const { return modular::daw::idText(track()); }

  ControlView controlNamed(const std::string& name) const {
    for (const ControlView& each : keys().controls)
      if (each.name == name) return each;
    FAIL("no control " << name);
    return {};
  }
};

} // namespace

TEST_CASE("a modulator's lines name its track by id, its control and its number") {
  CHECK(daw_gui::modulatorName("pan", 2) == "pan.mod2");
  CHECK(daw_gui::modAddLine(4, "pan", "lfo") == "mod add #4 pan lfo");
  CHECK(daw_gui::modAddLine(4, "volume", "follower") == "mod add #4 volume follower");
  CHECK(daw_gui::modControllerLine(4, "pan", "cc1") == "mod add #4 pan controller cc1");
  CHECK(daw_gui::modControllerLine(4, "pan.mod1.rate", "pitch-bend") ==
        "mod add #4 pan.mod1.rate controller pitch-bend");
  CHECK(daw_gui::modRemoveLine({4, "pan", 2}) == "mod remove #4 pan 2");
  CHECK(daw_gui::modWaveLine({4, "pan", 1}, "rising-saw") ==
        "mod wave #4 pan 1 rising-saw");
  CHECK(daw_gui::setLine(4, "pan.mod1.depth", "0.5") == "set #4 pan.mod1.depth 0.5");
  CHECK(daw_gui::modTimeLine({4, "volume", 2}, daw_gui::FollowerTime::Attack, "20") ==
        "mod attack #4 volume 2 20");
  CHECK(daw_gui::modTimeLine({4, "volume", 2}, daw_gui::FollowerTime::Release, "150") ==
        "mod release #4 volume 2 150");
  CHECK(daw_gui::sliderLine({Target::Kind::Control, 4, "pan.mod1.rate"}, "0.25") ==
        "set #4 pan.mod1.rate 0.25");
  CHECK(daw_gui::sliderLine({Target::Kind::Attack, 4, "volume", 2}, "5") ==
        "mod attack #4 volume 2 5");
  CHECK(daw_gui::sliderLine({Target::Kind::Release, 4, "volume", 2}, "300") ==
        "mod release #4 volume 2 300");
}

TEST_CASE("a modulator's lines are commands the session takes") {
  Song song;
  const auto track = song.track();
  const daw_gui::ModulatorKey follower{track, "volume", 1};
  for (const std::string& line :
       Lines{daw_gui::modAddLine(track, "pan", "lfo"),
             daw_gui::modWaveLine({track, "pan", 1}, "rising-saw"),
             daw_gui::setLine(track, "pan.mod1.depth", "0.5"),
             daw_gui::setLine(track, "pan.mod1.rate", "0.015625"),
             daw_gui::modAddLine(track, "volume", "follower"),
             daw_gui::modTimeLine(follower, daw_gui::FollowerTime::Attack, "2.5"),
             daw_gui::modTimeLine(follower, daw_gui::FollowerTime::Release, "300"),
             daw_gui::modControllerLine(track, "pan", "cc1"),
             daw_gui::modAddLine(track, "pan", "lfo"),
             daw_gui::modRemoveLine({track, "pan", 2})})
    song.run(line);
  const ControlView panned = song.controlNamed("pan");
  REQUIRE(panned.modulators.size() == 2);
  CHECK(panned.modulators[0].kind == "lfo");
  CHECK(panned.modulators[0].wave == "rising-saw");
  CHECK(panned.modulators[1].kind == "lfo");
  CHECK(*song.controlNamed("pan.mod1.depth").value == 0.5);
  CHECK(*song.controlNamed("pan.mod1.rate").value == 0.015625);
  const ControlView loud = song.controlNamed("volume");
  REQUIRE(loud.modulators.size() == 1);
  CHECK(loud.modulators[0].attack == 2.5);
  CHECK(loud.modulators[0].release == 300);
}

TEST_CASE("a control's menu adds an LFO, an envelope follower or a controller chosen "
          "from a list") {
  TrackView track;
  track.id = 4;
  track.controls = {volume(), pan()};
  auto items = daw_gui::modulatorItems(track, pan());
  REQUIRE(items.size() == 9);
  CHECK(items[0].label == "Add LFO");
  CHECK(items[0].line == "mod add #4 pan lfo");
  CHECK(items[0].menu.empty());
  CHECK(items[1].label == "Add envelope follower");
  CHECK(items[1].line == "mod add #4 pan follower");
  CHECK(items[1].menu.empty());
  // The controllers, under "Add controller": the seven the soundfont hears.
  Lines labels, lines;
  for (std::size_t i = 2; i < items.size(); ++i) {
    CHECK(items[i].menu == "Add controller");
    CHECK(items[i].enabled);
    labels.push_back(items[i].label);
    lines.push_back(items[i].line);
  }
  CHECK(labels == Lines{"cc1 mod wheel", "cc7 volume", "cc10 pan", "cc11 expression",
                        "cc64 sustain", "pitch-bend", "pressure"});
  CHECK(lines.front() == "mod add #4 pan controller cc1");
  CHECK(lines.back() == "mod add #4 pan controller pressure");

  // A controller a clip of the track holds joins them, in the controllers'
  // order, once however many clips hold it.
  for (int clip = 0; clip < 2; ++clip) {
    modular::daw::ClipView held;
    held.controllers = {{1, "cc74", 0, 64, 1}, {1, "cc2", 1, 10, 1}};
    track.clips.push_back(held);
  }
  items = daw_gui::modulatorItems(track, pan());
  labels.clear();
  for (std::size_t i = 2; i < items.size(); ++i) labels.push_back(items[i].label);
  CHECK(labels == Lines{"cc1 mod wheel", "cc2", "cc7 volume", "cc10 pan",
                        "cc11 expression", "cc64 sustain", "cc74", "pitch-bend",
                        "pressure"});

  // A control the DAW cannot read takes none.
  ControlView unknown = pan();
  unknown.value.reset();
  for (const auto& item : daw_gui::modulatorItems(track, unknown))
    CHECK_FALSE(item.enabled);
}

TEST_CASE("every control a track lists takes an LFO and a controller from its menu, and "
          "a follower where the session allows one") {
  Song song;
  const TrackView before = song.keys();
  for (const ControlView& each : before.controls) {
    const auto items = daw_gui::modulatorItems(before, each);
    song.run(items.at(0).line);
    song.run(items.at(2).line);
    // A follower hears the instrument, so the session refuses it on what feeds
    // the instrument, and the refusal changes nothing.
    const std::string follower = items.at(1).line;
    const std::size_t had = song.controlNamed(each.name).modulators.size();
    const std::string reply = song.session.run(follower);
    const bool instrument = each.name.rfind("instrument.", 0) == 0;
    CHECK_MESSAGE(song.session.failed() == instrument, follower << " -> " << reply);
    CHECK(song.controlNamed(each.name).modulators.size() == had + (instrument ? 0 : 1));
  }
}

TEST_CASE("the modulators shown under each track are those added to its controls, none "
          "when its lanes are folded") {
  ViewData view;
  TrackView first;
  first.id = 4;
  first.controls = {volume(), pan(), mute()};
  first.controls[0].modulators = {modulator(1, "follower", "volume")};
  first.controls[1].modulators = {modulator(1, "lfo", "pan"),
                                  modulator(2, "controller", "pan", "cc1")};
  TrackView second;
  second.id = 7;
  second.controls = {volume()};
  view.tracks = {first, second};
  using Rows = std::vector<std::vector<daw_gui::ModulatorRow>>;
  CHECK(daw_gui::shownModulators(view, {}) == Rows{{{0, 0}, {1, 0}, {1, 1}}, {}});
  CHECK(daw_gui::shownModulators(view, {4}) == Rows{{}, {}});
  CHECK(daw_gui::shownModulators(ViewData{}, {}).empty());
}

TEST_CASE("the controller each instrument control is built with has no row; what is "
          "added to one has") {
  Song song;
  // A new soundfont track: seven modulations, one on each instrument control.
  std::size_t built = 0;
  for (const ControlView& each : song.keys().controls) built += each.modulators.size();
  REQUIRE(built == 7);
  CHECK(daw_gui::shownModulators(song.data(), {}).at(0).empty());
  CHECK_FALSE(daw_gui::hasModulatorRows(song.keys()));

  // Added by a hand: an LFO on an instrument control, the same controller a
  // second time, another controller, one on the depth of a built-in one, and
  // the pedal's controller on the pan.
  const auto rowsShown = [&] {
    Lines names;
    const TrackView keys = song.keys();
    const auto shown = daw_gui::shownModulators(song.data(), {});
    for (const auto& row : shown.at(0))
      names.push_back(daw_gui::modulatorName(keys.controls.at(row.control).name,
                                             row.modulator + 1));
    return names;
  };
  song.run("mod add " + song.id() + " instrument.volume lfo");
  CHECK(rowsShown() == Lines{"instrument.volume.mod2"});
  CHECK(daw_gui::hasModulatorRows(song.keys()));
  song.run("mod add " + song.id() + " instrument.volume controller cc7");
  song.run("mod add " + song.id() + " instrument.sustain controller cc1");
  song.run("mod add " + song.id() + " instrument.pitch-bend.mod1.depth lfo");
  song.run("mod add " + song.id() + " pan controller cc64");
  CHECK(rowsShown() == Lines{"pan.mod1", "instrument.sustain.mod2",
                             "instrument.volume.mod2", "instrument.volume.mod3",
                             "instrument.pitch-bend.mod1.depth.mod1"});
}

TEST_CASE("a modulator's row lies under its control's row, which a control with an LFO "
          "has without a lane, and the rows after it move down") {
  ViewData data;
  TrackView first;
  first.id = 4;
  first.controls = {volume(), pan(), mute()};
  first.controls[0].lane = LaneView{false, -96, {point(1, 0, 0)}};
  first.controls[1].modulators = {modulator(1, "lfo", "pan")};
  first.controls[2].lane = LaneView{false, 0, {point(1, 0, 0, Shape::Hold)}};
  first.controls[2].modulators = {modulator(1, "lfo", "mute"),
                                  modulator(2, "follower", "mute")};
  TrackView second;
  second.id = 7;
  second.controls = {volume()};
  data.tracks = {first, second};

  auto view = arrangement();
  view.laneRows = daw_gui::shownLanes(data, {});
  view.modulatorRows = daw_gui::shownModulators(data, {});
  const float tall = view.frame.rowHeight;
  const float short_ = view.frame.modulatorHeight;
  REQUIRE(short_ > 0);
  CHECK(short_ < tall);
  // Under Bass: the volume's lane, the pan's row, which its LFO gives it, and the
  // LFO's own, the mute's lane, then its two modulators; then the second track.
  const float top = daw_gui::rowArea(view, 0).y;
  CHECK(daw_gui::laneRowArea(view, 0, 0).y == doctest::Approx(top + tall));
  CHECK(daw_gui::laneRowArea(view, 0, 1).y == doctest::Approx(top + 2 * tall));
  CHECK(daw_gui::laneRowArea(view, 0, 1).height == doctest::Approx(tall));
  const auto lfo = daw_gui::modulatorRowArea(view, 0, 0);
  CHECK(lfo.y == doctest::Approx(top + 3 * tall));
  CHECK(lfo.height == doctest::Approx(short_));
  CHECK(lfo.x == view.frame.lanes.x);
  CHECK(lfo.width == view.frame.lanes.width);
  CHECK(daw_gui::laneRowArea(view, 0, 2).y == doctest::Approx(top + 3 * tall + short_));
  CHECK(daw_gui::modulatorRowArea(view, 0, 1).y ==
        doctest::Approx(top + 4 * tall + short_));
  CHECK(daw_gui::modulatorRowArea(view, 0, 2).y ==
        doctest::Approx(top + 4 * tall + 2 * short_));
  CHECK(daw_gui::rowArea(view, 1).y == doctest::Approx(top + 4 * tall + 3 * short_));

  // What lies under the pointer in a modulator's row, beside the headers and in
  // them: the modulator, as its track's row.
  const auto middle = [](const daw_gui::Area& area) { return area.y + area.height / 2; };
  const auto second_ = daw_gui::modulatorRowArea(view, 0, 2);
  for (const float x : {view.frame.lanes.x + 50, view.frame.headers.x + 5}) {
    const auto hit = daw_gui::hitTest(view, data, x, middle(second_));
    CHECK(hit.kind == daw_gui::Hit::Kind::Modulator);
    CHECK(hit.track == 0);
    CHECK(hit.control == 2);
    CHECK(hit.modulatorRow == 2);
  }
  CHECK(daw_gui::rowAt(view, middle(second_)) == 0);
  // The pan's row and the mute's lane between them are a control's rows, and the
  // second track a track.
  for (const std::size_t row : {std::size_t{1}, std::size_t{2}}) {
    const auto laneHit = daw_gui::hitTest(view, data, view.frame.lanes.x + 50,
                                          middle(daw_gui::laneRowArea(view, 0, row)));
    CHECK(laneHit.kind == daw_gui::Hit::Kind::Automation);
    CHECK(laneHit.control == row);
    CHECK(laneHit.laneRow == row);
  }
  const auto trackHit = daw_gui::hitTest(view, data, view.frame.lanes.x + 50,
                                         middle(daw_gui::rowArea(view, 1)));
  CHECK(trackHit.kind == daw_gui::Hit::Kind::Lane);
  CHECK(trackHit.track == 1);
  CHECK(daw_gui::rowAt(view, middle(daw_gui::rowArea(view, 1))) == 1);

  // A modulator the view no longer has is nothing.
  data.tracks[0].controls[2].modulators.pop_back();
  CHECK(daw_gui::hitTest(view, data, view.frame.lanes.x + 50, middle(second_)).kind ==
        daw_gui::Hit::Kind::Nothing);

  // The rows scroll as far as every row needs: two tracks, their rows under
  // them and the row after them.
  daw_gui::scrollRows(view, 1e6f, 3);
  CHECK(view.rowScroll ==
        doctest::Approx(std::max(0.0f, 6 * tall + 3 * short_ - view.frame.lanes.height)));
  view.frame.lanes.height = 100;
  daw_gui::scrollRows(view, 1e6f, 3);
  CHECK(view.rowScroll == doctest::Approx(6 * tall + 3 * short_ - 100));
  CHECK(daw_gui::rowArea(view, 1).y ==
        doctest::Approx(view.frame.lanes.y - view.rowScroll + 4 * tall + 3 * short_));
}

TEST_CASE("a control shows its lane's value at the playhead while the lane plays, its "
          "hand-set value otherwise") {
  ControlView fade = volume(-6);
  // A straight segment, in decibels.
  fade.lane = LaneView{false, -96, {point(1, 0, -12), point(2, 4, 0, Shape::Hold)}};
  CHECK(*daw_gui::shownValue(fade, 0.0) == -12);
  CHECK(*daw_gui::shownValue(fade, 2.0) == doctest::Approx(-6));
  CHECK(*daw_gui::shownValue(fade, 3.0) == doctest::Approx(-3));
  CHECK(*daw_gui::shownValue(fade, 4.0) == 0);
  CHECK(*daw_gui::shownValue(fade, 9.0) == 0);
  // A held one keeps its point's value up to the next.
  fade.lane->points[0].shape = Shape::Hold;
  CHECK(*daw_gui::shownValue(fade, 3.9) == -12);
  CHECK(*daw_gui::shownValue(fade, 4.0) == 0);
  // A curved one bends as the lane's node plays it (docs/node-io.md): halfway
  // along a curve of tension t, the share expm1(-6 t / 2) / expm1(-6 t) of
  // the way.
  fade.lane->points[0].shape = Shape::Curve;
  fade.lane->points[0].tension = 0.5;
  CHECK(*daw_gui::shownValue(fade, 2.0) ==
        doctest::Approx(-12 + 12 * std::expm1(-1.5) / std::expm1(-3.0)));
  // From silence, a ramp counts the lane's floor inside it, and the point
  // itself is silence.
  fade.lane = LaneView{false, -96, {point(1, 0, kSilence), point(2, 4, 0)}};
  CHECK(*daw_gui::shownValue(fade, 2.0) == doctest::Approx(-48));
  CHECK(*daw_gui::shownValue(fade, 0.0) == kSilence);

  // Overridden, or with no playhead, it shows its hand-set value; and with no
  // lane.
  CHECK(*daw_gui::shownValue(fade, std::nullopt) == -6);
  fade.lane->overridden = true;
  CHECK(*daw_gui::shownValue(fade, 2.0) == -6);
  CHECK(*daw_gui::shownValue(pan(0.25), 2.0) == 0.25);
  // A control the DAW cannot read shows nothing.
  ControlView unknown = pan();
  unknown.value.reset();
  CHECK_FALSE(daw_gui::shownValue(unknown, 2.0));
}

TEST_CASE("the modulation range around a control comes from its modulators' depths") {
  TrackView track;
  track.controls = {pan(0.2), depth("pan.mod1.depth", 0.3), depth("pan.mod1.rate", 1)};
  track.controls[2].low = 1.0 / 64;
  track.controls[2].high = 16;
  const auto rangeOf = [&](std::optional<double> playhead = std::nullopt) {
    return daw_gui::modulationRange(track, track.controls[0], playhead);
  };
  // None without a modulator.
  CHECK_FALSE(rangeOf());

  // An LFO swings either way by its depth.
  track.controls[0].modulators = {modulator(1, "lfo", "pan")};
  REQUIRE(rangeOf());
  CHECK(rangeOf()->low == doctest::Approx(-0.1));
  CHECK(rangeOf()->high == doctest::Approx(0.5));
  // A follower adds up to its depth, and the mod wheel, resting at 0, too; a
  // negative depth takes them the other way.
  track.controls[0].modulators.push_back(modulator(2, "follower", "pan"));
  track.controls[0].modulators.push_back(modulator(3, "controller", "pan", "cc1"));
  track.controls.push_back(depth("pan.mod2.depth", 0.2));
  track.controls.push_back(depth("pan.mod3.depth", -0.1));
  CHECK(rangeOf()->low == doctest::Approx(-0.2));
  CHECK(rangeOf()->high == doctest::Approx(0.7));
  track.controls[3].value = -0.2;
  CHECK(rangeOf()->low == doctest::Approx(-0.4));
  CHECK(rangeOf()->high == doctest::Approx(0.5));

  // Held to the control's range.
  track.controls[0].value = 0.9;
  CHECK(rangeOf()->low == doctest::Approx(0.3));
  CHECK(rangeOf()->high == 1);

  // A depth with a lane is where its lane is at the playhead, as the control
  // is where its own is.
  track.controls[0].value = 0;
  track.controls[3].value = 0;
  track.controls[4].value = 0;
  track.controls[1].lane = LaneView{false, -FLT_MAX, {point(1, 0, 0.6, Shape::Hold)}};
  CHECK(rangeOf(1.0)->low == doctest::Approx(-0.6));
  CHECK(rangeOf(1.0)->high == doctest::Approx(0.6));
  track.controls[0].lane = LaneView{false, -1, {point(1, 0, -0.5, Shape::Hold)}};
  CHECK(rangeOf(1.0)->low == doctest::Approx(-1));
  CHECK(rangeOf(1.0)->high == doctest::Approx(0.1));
  CHECK(rangeOf()->low == doctest::Approx(-0.3));

  // A depth's own modulators widen it.
  track.controls[0].lane.reset();
  track.controls[1].lane.reset();
  track.controls[1].modulators = {modulator(1, "lfo", "pan.mod1.depth")};
  track.controls.push_back(depth("pan.mod1.depth.mod1.depth", 0.1));
  CHECK(daw_gui::modulationRange(track, track.controls[1], std::nullopt)->low ==
        doctest::Approx(0.2));
  CHECK(rangeOf()->low == doctest::Approx(-0.4));
  CHECK(rangeOf()->high == doctest::Approx(0.4));

  // A volume at silence stays silent; one the DAW cannot read has none.
  ControlView loud = volume(kSilence);
  loud.modulators = {modulator(1, "lfo", "volume")};
  track.controls.push_back(depth("volume.mod1.depth", 6, "dB"));
  const auto silent = daw_gui::modulationRange(track, loud, std::nullopt);
  REQUIRE(silent);
  CHECK(silent->low == kSilence);
  CHECK(silent->high == kSilence);
  loud.value = -12;
  CHECK(daw_gui::modulationRange(track, loud, std::nullopt)->high == doctest::Approx(-6));
  loud.value.reset();
  CHECK_FALSE(daw_gui::modulationRange(track, loud, std::nullopt));
}

TEST_CASE("a modulator's signal: an LFO's either way, a follower's one way, and a "
          "controller's as far as its messages take it from where it rests") {
  const auto signalOf = [](const char* kind, const char* controller = "") {
    return daw_gui::signalRange(modulator(1, kind, "pan", controller));
  };
  const auto same = [](daw_gui::ValueRange range, double low, double high) {
    return range.low == doctest::Approx(low) && range.high == doctest::Approx(high);
  };
  CHECK(same(signalOf("lfo"), -1, 1));
  CHECK(same(signalOf("follower"), 0, 1));
  // The pedal is on or off; the mod wheel and the pressure rest at 0.
  CHECK(same(signalOf("controller", "cc64"), 0, 1));
  CHECK(same(signalOf("controller", "cc1"), 0, 1));
  CHECK(same(signalOf("controller", "pressure"), 0, 1));
  // The volume rests at 100, the pan at 64 and the expression at 127.
  CHECK(same(signalOf("controller", "cc7"), -100.0 / 127, 27.0 / 127));
  CHECK(same(signalOf("controller", "cc10"), -64.0 / 127, 63.0 / 127));
  CHECK(same(signalOf("controller", "cc11"), -1, 0));
  // The pitch bend rests at its centre, a share of 8192.
  CHECK(same(signalOf("controller", "pitch-bend"), -1, 8191.0 / 8192));
  CHECK(same(signalOf("controller", "cc74"), 0, 1));

  // So the expression at full depth only takes its control down.
  TrackView track;
  track.controls = {control("instrument.expression", "", 0, 127, 127),
                    depth("instrument.expression.mod1.depth", 127)};
  track.controls[0].modulators = {
      modulator(1, "controller", "instrument.expression", "cc11")};
  const auto range = daw_gui::modulationRange(track, track.controls[0], std::nullopt);
  REQUIRE(range);
  CHECK(same(*range, 0, 127));
}

TEST_CASE("a modulation range is drawn on a fader as a band across its run") {
  const daw_gui::Area lying{100, 50, 220, 20};
  auto band = daw_gui::rangeBand(lying, 8, -1, 1, {-0.5, 0.5}, false);
  CHECK(band.x == doctest::Approx(159));
  CHECK(band.width == doctest::Approx(102));
  CHECK(band.y == 50);
  CHECK(band.height == 20);
  // Held to the fader's ends, silence at its foot.
  band = daw_gui::rangeBand(lying, 8, -60, 6, {kSilence, 20}, false);
  CHECK(band.x == doctest::Approx(108));
  CHECK(band.width == doctest::Approx(204));
  // Up a standing fader from its foot.
  const daw_gui::Area standing{100, 50, 20, 220};
  band = daw_gui::rangeBand(standing, 8, -1, 1, {0, 1}, true);
  CHECK(band.x == 100);
  CHECK(band.width == 20);
  CHECK(band.y == doctest::Approx(58));
  CHECK(band.height == doctest::Approx(102));
}

TEST_CASE("a depth's slider spans the range of the control it modulates either side of "
          "0; a rate's and a follower's times run on a logarithmic scale") {
  auto scale = daw_gui::depthScale(pan(), depth("pan.mod1.depth", 0));
  CHECK(scale.low == -2);
  CHECK(scale.high == 2);
  CHECK_FALSE(scale.logarithmic);
  CHECK(scale.step == doctest::Approx(0.01));
  CHECK(daw_gui::sliderWord(scale, 0.123) == "0.12");
  CHECK(daw_gui::sliderWord(scale, -0.001) == "0");
  CHECK(daw_gui::sliderWord(scale, 9) == "2");
  CHECK(daw_gui::sliderValue(scale, 0.456) == doctest::Approx(0.46));

  // A volume's, in decibels by a tenth, as far as its lane runs.
  scale = daw_gui::depthScale(volume(), depth("volume.mod1.depth", 0, "dB"));
  CHECK(scale.low == -66);
  CHECK(scale.high == 66);
  CHECK(scale.step == doctest::Approx(0.1));
  CHECK(daw_gui::sliderWord(scale, -6.04) == "-6");
  CHECK(daw_gui::sliderWord(scale, 12.36) == "12.4");
  // A flag's, as far as on is from off; a controller's across its 127.
  scale = daw_gui::depthScale(mute(), depth("mute.mod1.depth", 0));
  CHECK(scale.low == -1);
  CHECK(scale.high == 1);
  scale = daw_gui::depthScale(control("instrument.mod-wheel", "", 0, 127),
                              depth("instrument.mod-wheel.mod1.depth", 127));
  CHECK(scale.low == -127);
  CHECK(scale.high == 127);
  CHECK(scale.step == 1);
  // A depth typed beyond it widens it, as far as the toolkit's sliders run.
  scale = daw_gui::depthScale(pan(), depth("pan.mod1.depth", -3.5));
  CHECK(scale.low == -5);
  CHECK(scale.high == 5);
  scale = daw_gui::depthScale(pan(), depth("pan.mod1.depth", FLT_MAX));
  CHECK(scale.low == -FLT_MAX / 2);
  CHECK(scale.high == FLT_MAX / 2);

  // A rate's: its own range, ends exact, three figures between.
  ControlView rate = control("pan.mod1.rate", "per beat", 1.0 / 64, 16, 1);
  scale = daw_gui::rateScale(rate);
  CHECK(scale.logarithmic);
  CHECK(scale.low == 1.0 / 64);
  CHECK(scale.high == 16);
  CHECK(daw_gui::sliderWord(scale, 1.0 / 64) == "0.015625");
  CHECK(daw_gui::sliderWord(scale, 0.001) == "0.015625");
  CHECK(daw_gui::sliderWord(scale, 0.25) == "0.25");
  CHECK(daw_gui::sliderWord(scale, 1.23456) == "1.23");
  CHECK(daw_gui::sliderWord(scale, 0.0234567) == "0.023");
  CHECK(daw_gui::sliderWord(scale, 40) == "16");
  CHECK(daw_gui::sliderValue(scale, 0.333333) == doctest::Approx(0.333));

  // A follower's attack and release: 0 to 10000 milliseconds.
  scale = daw_gui::timeScale();
  CHECK(scale.logarithmic);
  CHECK(scale.low == 0);
  CHECK(scale.high == 10000);
  CHECK(daw_gui::sliderWord(scale, 12.345) == "12.3");
  CHECK(daw_gui::sliderWord(scale, 1234.5) == "1230");
  CHECK(daw_gui::sliderWord(scale, 0.0001) == "0");
  CHECK(daw_gui::sliderWord(scale, 0.00234) == "0.002");
  CHECK(daw_gui::sliderWord(scale, 20000) == "10000");

  CHECK(daw_gui::sliderText("depth", "0.5", "") == "depth 0.5");
  CHECK(daw_gui::sliderText("depth", "-6", "dB") == "depth -6 dB");
  CHECK(daw_gui::sliderText("rate", "0.25", "per beat") == "rate 0.25 per beat");
  CHECK(daw_gui::sliderText("attack", "10", "ms") == "attack 10 ms");
}

TEST_CASE("a slider's drag is one gesture: its lines share one key, the value let go "
          "sent last") {
  daw_gui::SliderDrag drag;
  const Target depthOf{Target::Kind::Control, 4, "pan.mod1.depth"};
  const auto scale = daw_gui::depthScale(pan(), depth("pan.mod1.depth", 0));
  REQUIRE(drag.press(depthOf, scale, 0));
  CHECK(drag.holds(depthOf));
  CHECK_FALSE(drag.waiting());
  CHECK_FALSE(drag.take());
  drag.move(0.123);
  CHECK(drag.waiting());
  CHECK(drag.take() == "gesture mod-4-1 set #4 pan.mod1.depth 0.12");
  // A move that rounds to the value sent sends nothing.
  drag.move(0.124);
  CHECK_FALSE(drag.take());
  // The moves made while a line runs are one line, the latest.
  drag.move(0.5);
  drag.move(0.7);
  CHECK(drag.take() == "gesture mod-4-1 set #4 pan.mod1.depth 0.7");
  drag.move(0.9);
  drag.release();
  CHECK(drag.busy());
  CHECK(drag.value() == doctest::Approx(0.9));
  CHECK(drag.take() == "gesture mod-4-1 set #4 pan.mod1.depth 0.9");
  CHECK_FALSE(drag.take());
  drag.settle();
  CHECK_FALSE(drag.busy());

  // The next drag, a follower's attack, has a key of its own.
  const Target attack{Target::Kind::Attack, 4, "volume", 2};
  REQUIRE(drag.press(attack, daw_gui::timeScale(), 10));
  CHECK_FALSE(drag.holds(depthOf));
  drag.move(20.04);
  drag.release();
  CHECK(drag.take() == "gesture mod-4-2 mod attack #4 volume 2 20");
  drag.settle();

  // Pressed and let go where it stood, it sends nothing and ends at once.
  REQUIRE(drag.press(depthOf, scale, 0.5));
  drag.release();
  CHECK_FALSE(drag.busy());
  // A press while a drag has a line to send is refused.
  REQUIRE(drag.press(depthOf, scale, 0));
  drag.move(1);
  drag.release();
  CHECK_FALSE(drag.press(attack, daw_gui::timeScale(), 10));
  CHECK(drag.holds(depthOf));
}

TEST_CASE("a slider reads its value to the decimals its drag sends, not rounded to its "
          "steps") {
  using daw_gui::sliderReading;
  // A pan's depth by hundredths, a volume's by tenths of a decibel: a lane's value at
  // the playhead reads no finer, nor does a float the project holds.
  auto scale = daw_gui::depthScale(pan(), depth("pan.mod1.depth", 0));
  CHECK(sliderReading(scale, 0.123456) == "0.12");
  CHECK(sliderReading(scale, 1.2000004f) == "1.2");
  CHECK(sliderReading(scale, -0.75) == "-0.75");
  CHECK(sliderReading(scale, -0.001) == "0");
  scale = daw_gui::depthScale(volume(), depth("volume.mod1.depth", 0, "dB"));
  CHECK(sliderReading(scale, -4.73958) == "-4.7");
  CHECK(sliderReading(scale, -6.04f) == "-6");
  CHECK(sliderReading(scale, 12.36) == "12.4");
  // A depth on a control 0 to 127 in whole numbers; on a pitch bend, whose slider steps
  // by 100, whole numbers too, so 8192 is 8192.
  scale = daw_gui::depthScale(control("instrument.mod-wheel", "", 0, 127),
                              depth("instrument.mod-wheel.mod1.depth", 127));
  CHECK(sliderReading(scale, 63.7) == "64");
  scale = daw_gui::depthScale(control("instrument.pitch-bend", "", -8192, 8191),
                              depth("instrument.pitch-bend.mod1.depth", 8192));
  CHECK(scale.step == 100);
  CHECK(sliderReading(scale, 8192) == "8192");
  CHECK(sliderReading(scale, 8190.4) == "8190");
  // A rate and a follower's time to three significant figures, a whole number whole,
  // and the ends as they are.
  scale = daw_gui::rateScale(control("pan.mod1.rate", "per length", 1.0 / 64, 16, 1));
  CHECK(sliderReading(scale, 1.0 / 64) == "0.015625");
  CHECK(sliderReading(scale, 0.333333) == "0.333");
  CHECK(sliderReading(scale, 1.23456) == "1.23");
  CHECK(sliderReading(scale, 16) == "16");
  scale = daw_gui::timeScale();
  CHECK(sliderReading(scale, 12.345) == "12.3");
  CHECK(sliderReading(scale, 1234.4) == "1234");
  CHECK(sliderReading(scale, 0.5) == "0.5");

  // What a drag sends reads as it is written in its line.
  for (const auto& made : {daw_gui::depthScale(pan(), depth("pan.mod1.depth", 0)),
                           daw_gui::depthScale(volume(),
                                               depth("volume.mod1.depth", 0, "dB")),
                           daw_gui::timeScale()})
    for (double value = made.low; value <= made.high;
         value += (made.high - made.low) / 97)
      CHECK(sliderReading(made, daw_gui::sliderValue(made, value)) ==
            daw_gui::sliderWord(made, value));
}

TEST_CASE("a slider's field opens with the value the project holds, not its own steps") {
  // Off a slider's step: the pitch bend's controller depth, whose slider steps
  // by 100, and a depth typed between two tenths of a decibel, held as a float.
  CHECK(daw_gui::projectWord(8192) == "8192");
  CHECK(daw_gui::projectWord(-8192) == "-8192");
  CHECK(daw_gui::projectWord(-6.04f) == "-6.04");
  // Six significant figures, no finer than a millionth, and no trailing zeros.
  CHECK(daw_gui::projectWord(1.0 / 64) == "0.015625");
  CHECK(daw_gui::projectWord(0.0234567) == "0.023457");
  CHECK(daw_gui::projectWord(1.23456789) == "1.23457");
  CHECK(daw_gui::projectWord(1234.5) == "1234.5");
  CHECK(daw_gui::projectWord(0.7f) == "0.7");
  CHECK(daw_gui::projectWord(150) == "150");
  CHECK(daw_gui::projectWord(0) == "0");
  CHECK(daw_gui::projectWord(-1e-17) == "0");
  // A whole number is never rounded to its figures.
  CHECK(daw_gui::projectWord(1234567) == "1234567");

  // A new soundfont track's pitch bend, and a volume's depth, in a session.
  Song song;
  const auto held = [&](const std::string& name) {
    return daw_gui::projectWord(
        *daw_gui::shownValue(song.controlNamed(name), std::nullopt));
  };
  CHECK(held("instrument.pitch-bend.mod1.depth") == "8192");
  song.run(daw_gui::modAddLine(song.track(), "volume", "lfo"));
  song.run(daw_gui::setLine(song.track(), "volume.mod1.depth", "-6.04"));
  CHECK(held("volume.mod1.depth") == "-6.04");
  // What a drag sends reads the same once it is let go.
  const auto scale = daw_gui::depthScale(song.controlNamed("volume"),
                                         song.controlNamed("volume.mod1.depth"));
  const std::string sent = daw_gui::sliderWord(scale, -12.34);
  CHECK(sent == "-12.3");
  song.run(daw_gui::setLine(song.track(), "volume.mod1.depth", sent));
  CHECK(held("volume.mod1.depth") == sent);
}

TEST_CASE("a pressed slider shows its drag's value only once it moves to one to send") {
  daw_gui::SliderDrag drag;
  const Target bend{Target::Kind::Control, 4, "instrument.pitch-bend.mod1.depth"};
  const Target other{Target::Kind::Control, 4, "pan.mod1.depth"};
  const auto scale =
      daw_gui::depthScale(control("instrument.pitch-bend", "", -8192, 8191),
                          depth("instrument.pitch-bend.mod1.depth", 8192));
  CHECK(scale.step == 100);
  CHECK_FALSE(drag.shows(bend));
  // Pressed where it stands, it has nothing to send, so it shows the 8192 the
  // project holds, not the step nearest it.
  REQUIRE(drag.press(bend, scale, 8192));
  CHECK_FALSE(drag.shows(bend));
  drag.move(8210);
  CHECK_FALSE(drag.take());
  CHECK_FALSE(drag.shows(bend));
  // Moved, it shows the value it is about to send, then the value sent.
  drag.move(8320);
  CHECK(drag.shows(bend));
  CHECK_FALSE(drag.shows(other));
  CHECK(drag.value() == 8300);
  CHECK(drag.take() ==
        "gesture mod-4-1 set #4 instrument.pitch-bend.mod1.depth 8300");
  CHECK(drag.shows(bend));
  // Back by the press it sends the step there, as it did before.
  drag.move(8192);
  drag.release();
  CHECK(drag.take() ==
        "gesture mod-4-1 set #4 instrument.pitch-bend.mod1.depth 8200");
  CHECK(drag.shows(bend));
  // Read back, it shows the project's value again.
  drag.settle();
  CHECK_FALSE(drag.shows(bend));
}

TEST_CASE("a depth's drag in a session is one step of undo") {
  Song song;
  song.run(daw_gui::modAddLine(song.track(), "pan", "lfo"));
  daw_gui::SliderDrag drag;
  const Target depthOf{Target::Kind::Control, song.track(), "pan.mod1.depth"};
  REQUIRE(drag.press(depthOf,
                     daw_gui::depthScale(song.controlNamed("pan"),
                                         song.controlNamed("pan.mod1.depth")),
                     0));
  for (const double value : {0.2, 0.4, 0.6}) {
    drag.move(value);
    song.run(*drag.take());
  }
  drag.release();
  drag.settle();
  CHECK(*song.controlNamed("pan.mod1.depth").value == doctest::Approx(0.6));
  song.run("undo");
  CHECK(*song.controlNamed("pan.mod1.depth").value == 0);
  CHECK(song.controlNamed("pan").modulators.size() == 1);
}

TEST_CASE("a modulator's kind as its row names it") {
  CHECK(daw_gui::modulatorKindLabel(modulator(1, "lfo", "pan")) == "LFO");
  CHECK(daw_gui::modulatorKindLabel(modulator(1, "follower", "pan")) == "follower");
  CHECK(daw_gui::modulatorKindLabel(modulator(1, "controller", "pan", "cc64")) ==
        "cc64 sustain");
  CHECK(daw_gui::modulatorKindLabel(modulator(1, "controller", "pan", "cc74")) == "cc74");
  CHECK(daw_gui::waveLabel("rising-saw") == "Rising saw");
  CHECK(daw_gui::waveLabel("odd") == "odd");
}

// --- an LFO's length and phase (automation ticket 22) ----------------------------------

TEST_CASE("an LFO's length and phase are set by lines the session takes, and its "
          "lengths in beats are the session's list, shortest first") {
  CHECK(daw_gui::modLengthLine({4, "pan", 1}, "1/2.") == "mod length #4 pan 1 1/2.");
  CHECK(daw_gui::modPhaseLine({4, "pan", 1}, "90") == "mod phase #4 pan 1 90");
  CHECK(daw_gui::sliderLine({Target::Kind::Length, 4, "pan", 1}, "350ms") ==
        "mod length #4 pan 1 350ms");
  CHECK(daw_gui::sliderLine({Target::Kind::Phase, 4, "pan", 1}, "270") ==
        "mod phase #4 pan 1 270");

  Song song;
  const daw_gui::ModulatorKey lfo{song.track(), "pan", 1};
  song.run(daw_gui::modAddLine(song.track(), "pan", "lfo"));
  const auto& lengths = daw_gui::lfoLengths();
  CHECK(lengths.size() == 24);
  double before = 0;
  for (const auto& listed : lengths) {
    CAPTURE(listed.word);
    CHECK(listed.value > before);
    before = listed.value;
    song.run(daw_gui::modLengthLine(lfo, listed.word));
    const ModulatorView shown = song.controlNamed("pan").modulators.at(0);
    CHECK(shown.lengthUnit == "beats");
    CHECK(shown.length == listed.value);
    CHECK(shown.lengthWord == listed.word);
  }
  CHECK(std::string(lengths.front().word) == "1/8t");
  CHECK(std::string(lengths.back().word) == "16.");
  song.run(daw_gui::modLengthLine(lfo, "352ms"));
  song.run(daw_gui::modPhaseLine(lfo, "270"));
  const ModulatorView shown = song.controlNamed("pan").modulators.at(0);
  CHECK(daw_gui::lengthOf(shown) == daw_gui::LfoLength{true, 352});
  CHECK(shown.lengthWord == "352ms");
  CHECK(shown.phase == 270);
}

TEST_CASE("a length's word names it, in beats from the list or in milliseconds") {
  using Length = daw_gui::LfoLength;
  CHECK(daw_gui::lengthNamed("1/2.") == Length{false, 0.75});
  CHECK(daw_gui::lengthNamed("1") == Length{false, 1});
  CHECK(daw_gui::lengthNamed("16t") == Length{false, 16 * 2.0 / 3.0});
  CHECK(daw_gui::lengthNamed("350ms") == Length{true, 350});
  CHECK(daw_gui::lengthNamed("12.5ms") == Length{true, 12.5});
  CHECK(daw_gui::lengthNamed("10ms") == Length{true, 10});
  CHECK(daw_gui::lengthNamed("60000ms") == Length{true, 60000});
  for (const char* refused :
       {"1/3", "3", "0.75", "5ms", "70000ms", "ms", "350 ms", "-20ms", "1e3ms", ""})
    CHECK_MESSAGE(!daw_gui::lengthNamed(refused), refused);
  CHECK(daw_gui::lengthWord({false, 0.75}) == "1/2.");
  CHECK(daw_gui::lengthWord({true, 350}) == "350ms");
  // A length in beats off the list, which only a file written elsewhere holds.
  CHECK(daw_gui::lengthWord({false, 0.3}) == "0.3");
}

TEST_CASE("beats or time chosen keeps a length as long at the tempo") {
  using Length = daw_gui::LfoLength;
  CHECK(daw_gui::otherUnit({false, 1}, 120) == Length{true, 500});
  // 351.5625 milliseconds, to three figures as the slider sends them.
  CHECK(daw_gui::otherUnit({false, 0.75}, 128) == Length{true, 352});
  CHECK(daw_gui::otherUnit({false, 24}, 30) == Length{true, 48000});
  CHECK(daw_gui::otherUnit({false, 16}, 1) == Length{true, 60000});
  CHECK(daw_gui::otherUnit({true, 500}, 120) == Length{false, 1});
  // 0.7 of a beat: nearer a triplet beat than a dotted half on the slider's
  // spacing.
  CHECK(daw_gui::otherUnit({true, 350}, 120) == Length{false, 2.0 / 3.0});
  CHECK(daw_gui::otherUnit({true, 60000}, 120) == Length{false, 24});
  CHECK(daw_gui::otherUnit({true, 10}, 60) == Length{false, 0.125 * 2.0 / 3.0});
}

TEST_CASE("an LFO's length's slider snaps to the listed lengths in beats and runs "
          "through milliseconds by three figures; its phase's by whole degrees") {
  const auto beats = daw_gui::lengthScale(false);
  CHECK(beats.logarithmic);
  CHECK(beats.low == 0.125 * 2.0 / 3.0);
  CHECK(beats.high == 24);
  CHECK(daw_gui::sliderValue(beats, 0.7) == 2.0 / 3.0);
  CHECK(daw_gui::sliderWord(beats, 0.7) == "1t");
  CHECK(daw_gui::sentWord(beats, 0.8) == "1/2.");
  CHECK(daw_gui::sentWord(beats, 100) == "16.");
  CHECK(daw_gui::sentWord(beats, 0.001) == "1/8t");

  const auto time = daw_gui::lengthScale(true);
  CHECK(time.logarithmic);
  CHECK(time.low == 10);
  CHECK(time.high == 60000);
  CHECK(daw_gui::sliderValue(time, 351.5625) == 352);
  CHECK(daw_gui::sliderWord(time, 351.5625) == "352");
  CHECK(daw_gui::sentWord(time, 351.5625) == "352ms");
  CHECK(daw_gui::sentWord(time, 12345) == "12300ms");
  CHECK(daw_gui::sentWord(time, 90000) == "60000ms");
  CHECK(daw_gui::sentWord(time, 2) == "10ms");

  const auto phase = daw_gui::phaseScale();
  CHECK_FALSE(phase.logarithmic);
  CHECK(daw_gui::sentWord(phase, 89.6) == "90");
  CHECK(daw_gui::sentWord(phase, 360.4) == "360");
  CHECK(daw_gui::sentWord(phase, -1) == "0");

  // A drag of each is one gesture, its lines the words the session takes.
  daw_gui::SliderDrag drag;
  const Target length{Target::Kind::Length, 4, "pan", 1};
  REQUIRE(drag.press(length, time, 500));
  drag.move(351.5625);
  CHECK(drag.take() == "gesture mod-4-1 mod length #4 pan 1 352ms");
  drag.release();
  drag.settle();
  REQUIRE(drag.press(length, beats, 1));
  drag.move(0.8);
  CHECK(drag.take() == "gesture mod-4-2 mod length #4 pan 1 1/2.");
  drag.release();
  drag.settle();
  REQUIRE(drag.press({Target::Kind::Phase, 4, "pan", 1}, phase, 0));
  drag.move(271.2);
  CHECK(drag.take() == "gesture mod-4-3 mod phase #4 pan 1 271");
}

TEST_CASE("a line sent is drawn as it will leave the track until the project is read "
          "after it") {
  TrackView track;
  track.id = 4;
  track.controls = {pan(0), depth("pan.mod1.depth", 0.5), volume(-6)};
  track.controls[0].modulators = {modulator(1, "lfo", "pan")};
  track.controls[0].modulators[0].lengthUnit = "beats";
  track.controls[0].modulators[0].length = 1;
  track.controls[0].modulators[0].lengthWord = "1";
  track.controls[1].lane = LaneView{false, -FLT_MAX, {point(1, 0, 0.25)}};
  track.controls[2].modulators = {modulator(1, "follower", "volume")};

  // A depth set by hand overrides its lane.
  daw_gui::applyWord(track, {Target::Kind::Control, 4, "pan.mod1.depth"}, "0.75");
  CHECK(*track.controls[1].value == 0.75);
  CHECK(track.controls[1].lane->overridden);
  // An LFO's length in either unit, and its phase.
  const Target length{Target::Kind::Length, 4, "pan", 1};
  daw_gui::applyWord(track, length, "350ms");
  ModulatorView& lfo = track.controls[0].modulators[0];
  CHECK(lfo.lengthUnit == "ms");
  CHECK(lfo.length == 350);
  CHECK(lfo.lengthWord == "350ms");
  daw_gui::applyWord(track, length, "1/2.");
  CHECK(lfo.lengthUnit == "beats");
  CHECK(lfo.length == 0.75);
  CHECK(lfo.lengthWord == "1/2.");
  daw_gui::applyWord(track, {Target::Kind::Phase, 4, "pan", 1}, "270");
  CHECK(lfo.phase == 270);
  // A follower's time.
  daw_gui::applyWord(track, {Target::Kind::Attack, 4, "volume", 1}, "20");
  CHECK(track.controls[2].modulators[0].attack == 20);

  // What the session refuses, and what the track does not have, change nothing.
  const TrackView before = track;
  daw_gui::applyWord(track, length, "1/3");
  daw_gui::applyWord(track, {Target::Kind::Phase, 4, "pan", 1}, "-5");
  daw_gui::applyWord(track, {Target::Kind::Phase, 4, "pan", 1}, "400");
  daw_gui::applyWord(track, {Target::Kind::Control, 4, "pan"}, "2");
  daw_gui::applyWord(track, {Target::Kind::Phase, 4, "pan", 2}, "90");
  daw_gui::applyWord(track, {Target::Kind::Phase, 7, "pan", 1}, "90");
  daw_gui::applyWord(track, {Target::Kind::Control, 4, "pan.mod1.depth"}, "0,5");
  CHECK(track.controls[0].modulators[0].phase == before.controls[0].modulators[0].phase);
  CHECK(track.controls[0].modulators[0].lengthWord == "1/2.");
  CHECK(*track.controls[1].value == 0.75);
  CHECK(*track.controls[0].value == 0);
  CHECK(daw_gui::modulatorOf(track, {4, "pan", 2}) == nullptr);
  CHECK(daw_gui::modulatorOf(track, {4, "pan", 1}) == &track.controls[0].modulators[0]);

  // The value a word on a slider's line is.
  CHECK(daw_gui::wordValue(length, "1/2.") == 0.75);
  CHECK(daw_gui::wordValue(length, "350ms") == 350);
  CHECK_FALSE(daw_gui::wordValue(length, "350"));
  CHECK(daw_gui::wordValue({Target::Kind::Phase, 4, "pan", 1}, "90") == 90);
  CHECK_FALSE(daw_gui::wordValue({Target::Kind::Phase, 4, "pan", 1}, "400"));
  CHECK_FALSE(daw_gui::wordValue({Target::Kind::Attack, 4, "volume", 1}, "20000"));
  CHECK_FALSE(daw_gui::wordValue({Target::Kind::Release, 4, "volume", 1}, "1e3"));
  CHECK(daw_gui::wordValue({Target::Kind::Control, 4, "volume"}, "-inf") ==
        -std::numeric_limits<double>::infinity());
}

TEST_CASE("an LFO's row holds its unit, length and phase after its wave, in a line") {
  const daw_gui::Area row{100, 50, 3000, 28};
  const auto at = daw_gui::modulatorControls(row, 20);
  const daw_gui::Area* order[] = {&at.depth, &at.rate,   &at.wave,
                                  &at.unit,  &at.length, &at.phase};
  for (std::size_t i = 0; i < std::size(order); ++i) {
    CHECK(order[i]->y == at.depth.y);
    CHECK(order[i]->height == 20);
    CHECK(order[i]->width > 0);
    if (i > 0) CHECK(order[i]->x > order[i - 1]->x + order[i - 1]->width);
  }
  CHECK(at.length.width == at.rate.width);
  CHECK(at.phase.width == at.rate.width);
}
