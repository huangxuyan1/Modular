#include "doctest.h"

#include <cfloat>
#include <cmath>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

#include "LfoCurve.h"
#include "ModulatorEdits.h"

// A control's curve with its LFOs, as plain C++ with no toolkit: the value it
// takes along the song when the song plays from bar 1, checked against the LFO's
// formula as docs/node-io.md documents it (Modulator nodes), each expected value
// worked out here from that formula. Part of daw_gui_core_tests.
namespace {

using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;

constexpr double kSilence = -std::numeric_limits<double>::infinity();
constexpr double kTurn = 2 * std::numbers::pi;

// The waves at a place in the cycle, as docs/node-io.md describes them.
double sine(double place) { return std::sin(kTurn * place); }
double fraction(double place) { return place - std::floor(place); }
double triangle(double place) {
  const double p = fraction(place);
  if (p < 0.25) return 4 * p;
  if (p < 0.75) return 2 - 4 * p;
  return 4 * p - 4;
}
double square(double place) { return fraction(place) < 0.5 ? 1 : -1; }
double risingSaw(double place) { return 2 * fraction(place) - 1; }
double fallingSaw(double place) { return 1 - 2 * fraction(place); }

LanePointView point(std::size_t number, double beat, double value,
                    Shape shape = Shape::Straight, double tension = 0) {
  return {number, beat, value, shape, tension};
}

ControlView control(const std::string& name, const char* units, double low, double high,
                    double value) {
  ControlView view;
  view.name = name;
  view.units = units;
  view.value = value;
  view.low = low;
  view.high = high;
  return view;
}

// A modulator's depth, which takes any number a float holds, and an LFO's rate.
ControlView depth(const std::string& name, double value) {
  return control(name, "", -FLT_MAX, FLT_MAX, value);
}
ControlView rate(const std::string& name, double value) {
  return control(name, "per length", 1.0 / 64, 16, value);
}

// An LFO, numbered so among the control's modulators: a sine one beat long at
// phase 0 unless told otherwise.
ModulatorView lfo(const std::string& on, std::size_t number, const char* wave = "sine",
                  double length = 1, double phase = 0, bool milliseconds = false) {
  ModulatorView view;
  view.number = number;
  view.kind = "lfo";
  view.wave = wave;
  const std::string name = on + ".mod" + std::to_string(number);
  view.depth = name + ".depth";
  view.rate = name + ".rate";
  view.lengthUnit = milliseconds ? "ms" : "beats";
  view.length = length;
  view.phase = phase;
  return view;
}

ModulatorView follower(const std::string& on, std::size_t number) {
  ModulatorView view;
  view.number = number;
  view.kind = "follower";
  view.depth = on + ".mod" + std::to_string(number) + ".depth";
  view.attack = 10;
  view.release = 150;
  return view;
}

// A track whose pan, at `at`, has the LFOs given, each with its depth and its
// rate at the values given.
struct Swing {
  ModulatorView lfo;
  double depth = 0.5;
  double rate = 1;
};
TrackView panned(double at, const std::vector<Swing>& swings) {
  TrackView track;
  track.id = 4;
  track.controls.push_back(control("pan", "", -1, 1, at));
  for (const Swing& swing : swings) {
    track.controls[0].modulators.push_back(swing.lfo);
    track.controls.push_back(depth(swing.lfo.depth, swing.depth));
    track.controls.push_back(rate(swing.lfo.rate, swing.rate));
  }
  return track;
}

ControlView& named(TrackView& track, const std::string& name) {
  for (ControlView& each : track.controls)
    if (each.name == name) return each;
  FAIL("no control " << name);
  return track.controls.front();
}

ViewData song(double tempo = 120) {
  ViewData view;
  view.tempo = tempo;
  return view;
}

// The columns from beat 0 to `last`, `width` beats each.
daw_gui::CurveColumns upTo(double last, double width, double first = 0) {
  return {first, width, static_cast<std::size_t>(std::llround((last - first) / width))};
}
double beatOf(const daw_gui::CurveColumns& columns, std::size_t edge) {
  return columns.first + static_cast<double>(edge) * columns.width;
}

// Checks the curve's value at each column's left edge against `expected` at its
// beat, to within `tolerance`.
template <class Expected>
void checkCurve(const ViewData& view, const TrackView& track,
                const daw_gui::CurveColumns& columns, Expected expected,
                double tolerance = 1e-9) {
  const auto curve = daw_gui::lfoCurve(view, track, track.controls.front(), columns);
  REQUIRE(curve.size() == columns.count + 1);
  for (std::size_t edge = 0; edge < curve.size(); ++edge) {
    const double beat = beatOf(columns, edge);
    CHECK_MESSAGE(std::abs(curve[edge].value - expected(beat)) <= tolerance,
                  "beat " << beat << ": " << curve[edge].value << " for "
                          << expected(beat));
  }
}

} // namespace

TEST_CASE("an LFO's curve is the hand-set value plus its depth times its wave at the "
          "beats times its rate over its length, turned by its phase") {
  // A sine one beat long at rate 1: one cycle a beat, around the pan at 0.2.
  auto track = panned(0.2, {{lfo("pan", 1), 0.5, 1}});
  checkCurve(song(), track, upTo(4, 0.125),
             [](double b) { return 0.2 + 0.5 * sine(b); });

  // Two cycles in each dotted half beat.
  track.controls[0].modulators[0].length = 0.75;
  named(track, "pan.mod1.rate").value = 2.0;
  checkCurve(song(), track, upTo(4, 0.125),
             [](double b) { return 0.2 + 0.5 * sine(b * 2 / 0.75); });

  // A phase of 270 degrees starts the sine at its lowest.
  track.controls[0].modulators[0].phase = 270;
  checkCurve(song(), track, upTo(4, 0.125),
             [](double b) { return 0.2 + 0.5 * sine(b * 2 / 0.75 + 0.75); });
  CHECK(daw_gui::lfoCurve(song(), track, track.controls[0], upTo(1, 0.5)).front().value ==
        doctest::Approx(0.2 - 0.5));
}

TEST_CASE("each wave is drawn as the LFO's formula gives it") {
  struct Wave {
    const char* name;
    double (*at)(double);
  };
  for (const Wave wave : {Wave{"sine", sine}, Wave{"triangle", triangle},
                          Wave{"square", square}, Wave{"rising-saw", risingSaw},
                          Wave{"falling-saw", fallingSaw}}) {
    CAPTURE(wave.name);
    const auto track = panned(0, {{lfo("pan", 1, wave.name, 2), 0.75, 1}});
    // Between the places a square or a saw jumps at, two cycles over.
    checkCurve(song(), track, upTo(4 + 1.0 / 32, 0.0625, 1.0 / 32),
               [&](double b) { return 0.75 * wave.at(b / 2); });
  }
}

TEST_CASE("in milliseconds the place is the time from bar 1 times the rate over the "
          "length, through the tempo lane, and the beats are the beats") {
  // 350 ms at 120 beats per minute: a beat is half a second.
  auto track = panned(0, {{lfo("pan", 1, "sine", 350, 0, true), 0.5, 1}});
  checkCurve(song(120), track, upTo(8, 0.25),
             [](double b) { return 0.5 * sine(b / 2 * 1000 / 350); });

  // Over a tempo lane holding 60 until beat 4, then 120: beat 6 is heard at five
  // seconds.
  ViewData slowing = song(120);
  slowing.transport.tempoLane =
      LaneView{false, 1, {point(1, 0, 60, Shape::Hold), point(2, 4, 120)}};
  const auto seconds = [](double b) { return b <= 4 ? b : 4 + (b - 4) / 2; };
  checkCurve(slowing, track, upTo(8, 0.25),
             [&](double b) { return 0.5 * sine(seconds(b) * 1000 / 350); });

  // The lane overridden by a typed tempo: the hand-set tempo throughout.
  slowing.transport.tempoLane->overridden = true;
  checkCurve(slowing, track, upTo(8, 0.25),
             [](double b) { return 0.5 * sine(b / 2 * 1000 / 350); });

  // An LFO in beats goes on with the beats, whatever the tempo.
  track.controls[0].modulators[0] = lfo("pan", 1, "sine", 1);
  slowing.transport.tempoLane->overridden = false;
  checkCurve(slowing, track, upTo(8, 0.25), [](double b) { return 0.5 * sine(b); });
}

TEST_CASE("the curve swings around the lane's line while it plays, and around the "
          "hand-set value while a hand overrides it") {
  auto track = panned(0.1, {{lfo("pan", 1), 0.25, 1}});
  track.controls[0].lane = LaneView{false, -1, {point(1, 0, 0), point(2, 4, 0.5)}};
  checkCurve(song(), track, upTo(6, 0.125),
             [](double b) { return std::min(b, 4.0) / 8 + 0.25 * sine(b); });
  track.controls[0].lane->overridden = true;
  checkCurve(song(), track, upTo(6, 0.125),
             [](double b) { return 0.1 + 0.25 * sine(b); });
}

TEST_CASE("a lane on an LFO's depth or rate changes its swing or its speed as heard "
          "from bar 1") {
  // The depth rising from 0 to 1 over four beats.
  auto track = panned(0, {{lfo("pan", 1), 0, 1}});
  named(track, "pan.mod1.depth").lane =
      LaneView{false, -FLT_MAX, {point(1, 0, 0), point(2, 4, 1)}};
  checkCurve(song(), track, upTo(4, 0.125),
             [](double b) { return b / 4 * sine(b); });

  // The rate held at 1 until beat 2, then at 2: the wave goes on from where it was,
  // twice as fast.
  track = panned(0, {{lfo("pan", 1), 0.5, 1}});
  named(track, "pan.mod1.rate").lane =
      LaneView{false, 1.0 / 64, {point(1, 0, 1, Shape::Hold), point(2, 2, 2)}};
  const auto stepped = [](double b) { return b <= 2 ? b : 2 + 2 * (b - 2); };
  checkCurve(song(), track, upTo(4, 0.125),
             [&](double b) { return 0.5 * sine(stepped(b)); });
  // The same off the columns' edges: the step at beat 2.3.
  named(track, "pan.mod1.rate").lane->points[1].beat = 2.3;
  checkCurve(song(), track, upTo(4, 0.125), [](double b) {
    return 0.5 * sine(b <= 2.3 ? b : 2.3 + 2 * (b - 2.3));
  });

  // The rate rising straight from 1 to 3 over four beats: the place is the sum of
  // the speeds, b + b^2 / 4.
  named(track, "pan.mod1.rate").lane =
      LaneView{false, 1.0 / 64, {point(1, 0, 1), point(2, 4, 3)}};
  checkCurve(song(), track, upTo(4, 0.125),
             [](double b) { return 0.5 * sine(b + b * b / 4); }, 1e-9);

  // And on a curve of tension 0.5: the sum of 1 + 2 share(b / 4), where
  // share(x) = (1 - e^(-3x)) / (1 - e^(-3)), to within the drawing's steps.
  named(track, "pan.mod1.rate").lane->points[0] = point(1, 0, 1, Shape::Curve, 0.5);
  const auto curved = [](double b) {
    const double k = 3, x = b / 4;
    return b + 2 * 4 * (x - (1 - std::exp(-k * x)) / k) / (1 - std::exp(-k));
  };
  checkCurve(song(), track, upTo(4, 0.125),
             [&](double b) { return 0.5 * sine(curved(b)); }, 2e-3);
}

TEST_CASE("several LFOs on one control add, and the sum is held to the control's "
          "range") {
  const auto track = panned(0, {{lfo("pan", 1, "sine", 1), 0.5, 1},
                                {lfo("pan", 2, "square", 4), 0.75, 1}});
  checkCurve(song(), track, upTo(8, 0.125), [](double b) {
    return std::clamp(0.5 * sine(b) + 0.75 * square(b / 4), -1.0, 1.0);
  });

  // A volume in decibels adds its depth's decibels, held at +6 dB at the top; a
  // silent volume stays silent.
  TrackView loud;
  loud.controls = {control("volume", "dB", kSilence, 6, -6),
                   depth("volume.mod1.depth", 20), rate("volume.mod1.rate", 1)};
  loud.controls[0].modulators = {lfo("volume", 1)};
  checkCurve(song(), loud, upTo(2, 0.125),
             [](double b) { return std::min(6.0, -6 + 20 * sine(b)); });
  loud.controls[0].value = kSilence;
  for (const auto& column :
       daw_gui::lfoCurve(song(), loud, loud.controls[0], upTo(2, 0.125)))
    CHECK(column.value == kSilence);
}

TEST_CASE("a follower or a controller, which the sound or the clips move, is left out "
          "of the curve, on the control and on an LFO's depth") {
  auto track = panned(0, {{lfo("pan", 2), 0.25, 1}});
  track.controls[0].modulators.insert(track.controls[0].modulators.begin(),
                                      follower("pan", 1));
  track.controls.push_back(depth("pan.mod1.depth", 0.5));
  ModulatorView wheel;
  wheel.number = 1;
  wheel.kind = "controller";
  wheel.controller = "cc1";
  wheel.depth = "pan.mod2.depth.mod1.depth";
  named(track, "pan.mod2.depth").modulators = {wheel};
  track.controls.push_back(depth(wheel.depth, 0.5));
  checkCurve(song(), track, upTo(4, 0.125), [](double b) { return 0.25 * sine(b); });
  CHECK(daw_gui::hasLfo(track.controls[0]));
  CHECK_FALSE(daw_gui::hasLfo(named(track, "pan.mod2.depth")));
}

TEST_CASE("an LFO on an LFO's depth or rate is drawn as heard from bar 1") {
  // The depth swells: 0.5 and a sine four beats long at depth 0.5 on it.
  auto track = panned(0, {{lfo("pan", 1), 0.5, 1}});
  named(track, "pan.mod1.depth").modulators = {lfo("pan.mod1.depth", 1, "sine", 4)};
  track.controls.push_back(depth("pan.mod1.depth.mod1.depth", 0.5));
  track.controls.push_back(rate("pan.mod1.depth.mod1.rate", 1));
  checkCurve(song(), track, upTo(8, 0.125),
             [](double b) { return (0.5 + 0.5 * sine(b / 4)) * sine(b); });

  // The rate sways: 1 and a square four beats long at depth 0.5 on it, so 1.5 for
  // two beats and 0.5 for the next two.
  track = panned(0, {{lfo("pan", 1), 0.5, 1}});
  named(track, "pan.mod1.rate").modulators = {lfo("pan.mod1.rate", 1, "square", 4)};
  track.controls.push_back(depth("pan.mod1.rate.mod1.depth", 0.5));
  track.controls.push_back(rate("pan.mod1.rate.mod1.rate", 1));
  const auto place = [](double b) {
    const double whole = std::floor(b / 4) * 4, in = b - whole;
    return whole + 1.5 * std::min(in, 2.0) + 0.5 * std::max(in - 2, 0.0);
  };
  checkCurve(song(), track, upTo(8, 0.125),
             [&](double b) { return 0.5 * sine(place(b)); });
}

TEST_CASE("a column a wave moves more than an eighth of its cycle across is the band it "
          "sweeps; a slower one reaches what its wave passes through") {
  // 128 cycles a beat over columns of a quarter beat: every column sweeps the
  // whole wave.
  auto track = panned(0.25, {{lfo("pan", 1, "sine", 0.125), 0.5, 16}});
  auto curve = daw_gui::lfoCurve(song(), track, track.controls[0], upTo(4, 0.25));
  for (std::size_t i = 0; i + 1 < curve.size(); ++i) {
    CHECK(curve[i].fast);
    CHECK(curve[i].reach.low == doctest::Approx(-0.25));
    CHECK(curve[i].reach.high == doctest::Approx(0.75));
  }

  // One cycle a beat over columns of a tenth: slow, and the column from 0.2 to
  // 0.3 reaches the sine's top between its edges.
  track = panned(0, {{lfo("pan", 1), 0.5, 1}});
  curve = daw_gui::lfoCurve(song(), track, track.controls[0], upTo(1, 0.1));
  for (std::size_t i = 0; i + 1 < curve.size(); ++i) CHECK_FALSE(curve[i].fast);
  CHECK(curve[2].reach.high == doctest::Approx(0.5));
  CHECK(curve[2].value < 0.5);
  CHECK(curve[3].value < 0.5);
  CHECK(curve[2].reach.low == doctest::Approx(std::min(curve[2].value, curve[3].value)));
  // A square's edge inside the column from 0.45 to 0.55: it reaches both sides,
  // and the column before it one.
  track.controls[0].modulators[0].wave = "square";
  curve = daw_gui::lfoCurve(song(), track, track.controls[0], upTo(1.05, 0.1, 0.05));
  CHECK(curve[4].reach.low == doctest::Approx(-0.5));
  CHECK(curve[4].reach.high == doctest::Approx(0.5));
  CHECK(curve[3].reach.low == doctest::Approx(0.5));
  CHECK(curve[3].reach.high == doctest::Approx(0.5));
}

TEST_CASE("a control without an LFO draws its value alone, and one the DAW cannot read "
          "draws nothing") {
  auto track = panned(0.3, {});
  CHECK_FALSE(daw_gui::hasLfo(track.controls[0]));
  checkCurve(song(), track, upTo(2, 0.5), [](double) { return 0.3; });
  track.controls[0].value.reset();
  CHECK(daw_gui::lfoCurve(song(), track, track.controls[0], upTo(2, 0.5)).empty());
}
