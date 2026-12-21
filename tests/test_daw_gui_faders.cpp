#include "doctest.h"

#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Faders.h"
#include "Numbers.h"
#include "Session.h"

// The mixer's controls as plain C++: their lines, a fader's drag as one gesture,
// the meters and where the controls lie. Part of daw_gui_core_tests.
namespace {

using Lines = std::vector<std::string>;

constexpr double kSilence = -std::numeric_limits<double>::infinity();

// Every line a drag has to send now, as a caller that can always send takes them.
Lines takeAll(daw_gui::FaderDrag& drag) {
  Lines lines;
  while (const auto line = drag.take()) lines.push_back(*line);
  return lines;
}

modular::daw::TrackView track(modular::NodeId id, bool mute, bool solo) {
  modular::daw::TrackView view;
  view.id = id;
  view.mute = mute;
  view.solo = solo;
  return view;
}

bool inside(const daw_gui::Area& inner, const daw_gui::Area& outer) {
  return inner.x >= outer.x && inner.y >= outer.y &&
         inner.x + inner.width <= outer.x + outer.width + 0.01f &&
         inner.y + inner.height <= outer.y + outer.height + 0.01f;
}

bool apart(const daw_gui::Area& a, const daw_gui::Area& b) {
  return a.x + a.width <= b.x || b.x + b.width <= a.x || a.y + a.height <= b.y ||
         b.y + b.height <= a.y;
}

} // namespace

TEST_CASE("the mixer's lines name the track by id and write values as typed") {
  CHECK(daw_gui::volumeLine(7, -6) == "track volume #7 -6");
  CHECK(daw_gui::volumeLine(7, -3.54) == "track volume #7 -3.5");
  CHECK(daw_gui::volumeLine(7, 0.01) == "track volume #7 0");
  CHECK(daw_gui::volumeLine(7, -0.01) == "track volume #7 0");
  CHECK(daw_gui::volumeLine(7, 9) == "track volume #7 6");
  // At the fader's floor and below, and minus infinity itself: silence.
  CHECK(daw_gui::volumeLine(7, -60) == "track volume #7 -inf");
  CHECK(daw_gui::volumeLine(7, -75) == "track volume #7 -inf");
  CHECK(daw_gui::volumeLine(7, kSilence) == "track volume #7 -inf");
  CHECK(daw_gui::volumeLine(7, -59.9) == "track volume #7 -59.9");
  CHECK(daw_gui::panLine(12, -0.5) == "track pan #12 -0.5");
  CHECK(daw_gui::panLine(12, 0.333) == "track pan #12 0.33");
  CHECK(daw_gui::panLine(12, -0.001) == "track pan #12 0");
  CHECK(daw_gui::panLine(12, 1.4) == "track pan #12 1");
  CHECK(daw_gui::muteLine(7, true) == "track mute #7 on");
  CHECK(daw_gui::muteLine(7, false) == "track mute #7 off");
  CHECK(daw_gui::soloLine(12, true) == "track solo #12 on");
  CHECK(daw_gui::soloLine(12, false) == "track solo #12 off");
  CHECK(daw_gui::gestureLine("volume-7-1", "track volume #7 -1") ==
        "gesture volume-7-1 track volume #7 -1");
}

TEST_CASE("the mixer's lines are commands the session takes") {
  modular::daw::Session::Options quiet;
  quiet.device = {};
  modular::daw::Session session(quiet);
  // No track #99: the session reads each line, then finds no such track.
  for (const std::string& line :
       Lines{daw_gui::volumeLine(99, -6), daw_gui::volumeLine(99, kSilence),
             daw_gui::panLine(99, -0.25), daw_gui::muteLine(99, true),
             daw_gui::soloLine(99, false),
             daw_gui::gestureLine("volume-99-1", daw_gui::volumeLine(99, -1))}) {
    const std::string reply = session.run(line);
    CHECK_MESSAGE(session.failed(), line);
    CHECK_MESSAGE(reply == "error: track: no track #99\n", line << " -> " << reply);
  }
}

TEST_CASE("the controls show volume in decibels and pan by side") {
  CHECK(daw_gui::volumeText(0) == "0.0 dB");
  CHECK(daw_gui::volumeText(-0.01) == "0.0 dB");
  CHECK(daw_gui::volumeText(-6) == "-6.0 dB");
  CHECK(daw_gui::volumeText(5.96) == "6.0 dB");
  CHECK(daw_gui::volumeText(kSilence) == "-inf dB");
  CHECK(daw_gui::volumeText(-60) == "-inf dB");
  CHECK(daw_gui::decibelsText(-12.46) == "-12.5");
  CHECK(daw_gui::decibelsText(kSilence) == "-inf");
  CHECK(daw_gui::panText(0) == "C");
  CHECK(daw_gui::panText(0.004) == "C");
  CHECK(daw_gui::panText(-0.5) == "L50");
  CHECK(daw_gui::panText(0.25) == "R25");
  CHECK(daw_gui::panText(-1) == "L100");
}

TEST_CASE("a fader opens for typing with the value the project holds, as it reads it") {
  using daw_gui::Fader;
  using daw_gui::openedText;
  // Off the steps a drag sends, below the fader's floor, and silence.
  CHECK(openedText(Fader::Volume, -6) == "-6");
  CHECK(openedText(Fader::Volume, -6.04f) == "-6.04");
  CHECK(openedText(Fader::Volume, 0) == "0");
  CHECK(openedText(Fader::Volume, -75) == "-75");
  CHECK(openedText(Fader::Volume, kSilence) == "-inf");
  CHECK(openedText(Fader::Pan, -0.5) == "L50");
  CHECK(openedText(Fader::Pan, -0.333f) == "L33.3");
  CHECK(openedText(Fader::Pan, 0.25) == "R25");
  CHECK(openedText(Fader::Pan, 0.004f) == "R0.4");
  CHECK(openedText(Fader::Pan, 1) == "R100");
  CHECK(openedText(Fader::Pan, 0) == "C");
  CHECK(openedText(Fader::Pan, -1e-12) == "C");
}

TEST_CASE("what is typed into a fader goes out as typed, a pan as it reads, as a "
          "number") {
  using daw_gui::Fader;
  using daw_gui::typedWord;
  for (const char* words : {"-6.04", "0", "6", "7", "0,5", "loud", "inf", "dB", "-6 d"})
    CHECK(typedWord(Fader::Volume, words) == words);
  CHECK(typedWord(Fader::Volume, "-inf") == "-inf");
  CHECK(typedWord(Fader::Volume, "-Inf") == "-inf");

  CHECK(typedWord(Fader::Pan, "L50") == "-0.5");
  CHECK(typedWord(Fader::Pan, "r25") == "0.25");
  CHECK(typedWord(Fader::Pan, "L 33.3") == "-0.333");
  CHECK(typedWord(Fader::Pan, "R0.4") == "0.004");
  CHECK(typedWord(Fader::Pan, "L0") == "0");
  CHECK(typedWord(Fader::Pan, "C") == "0");
  CHECK(typedWord(Fader::Pan, "c") == "0");
  // Past the side's end, the number it says, for the session to refuse.
  CHECK(typedWord(Fader::Pan, "L150") == "-1.5");
  // The command's own numbers, and what reads as neither.
  for (const char* words : {"-0.25", "0.333", "1", "50", "L", "R", "L-5", "Left", "L5e1",
                            "Linf", "C5", "L%s", "5L", "L1 2"})
    CHECK(typedWord(Fader::Pan, words) == words);

  // Every pan a drag sends, opened and entered as it reads, is that pan again.
  for (int step = -100; step <= 100; ++step) {
    const auto pan = static_cast<float>(step / 100.0);
    const auto word = typedWord(Fader::Pan, daw_gui::openedText(Fader::Pan, pan));
    const auto number = daw_gui::numberIn(word);
    REQUIRE_MESSAGE(number, word);
    CHECK_MESSAGE(static_cast<float>(*number) == pan, word);
  }
}

TEST_CASE("a volume typed with its unit, as a header reads it, goes out as its number") {
  using daw_gui::Fader;
  using daw_gui::typedWord;
  CHECK(typedWord(Fader::Volume, "-3 dB") == "-3");
  CHECK(typedWord(Fader::Volume, "-3dB") == "-3");
  CHECK(typedWord(Fader::Volume, "-3   db") == "-3");
  CHECK(typedWord(Fader::Volume, "2.5 DB") == "2.5");
  CHECK(typedWord(Fader::Volume, "-6.04 Db") == "-6.04");
  CHECK(typedWord(Fader::Volume, "-inf dB") == "-inf");
  CHECK(typedWord(Fader::Volume, "-INFdb") == "-inf");
  // What is left is the session's, as it would be typed alone; a unit alone is too.
  CHECK(typedWord(Fader::Volume, "loud dB") == "loud");
  CHECK(typedWord(Fader::Volume, "0,5 dB") == "0,5");
  CHECK(typedWord(Fader::Volume, "dB") == "dB");
  // A pan has no unit.
  CHECK(typedWord(Fader::Pan, "0.5 dB") == "0.5 dB");
}

TEST_CASE("a number typed with the unit it is read in is the number alone") {
  using daw_gui::withoutUnit;
  CHECK(withoutUnit("-6 dB", "dB") == "-6");
  CHECK(withoutUnit("-6dB", "dB") == "-6");
  CHECK(withoutUnit("-6   DB", "dB") == "-6");
  CHECK(withoutUnit("-inf db", "dB") == "-inf");
  CHECK(withoutUnit("20 ms", "ms") == "20");
  CHECK(withoutUnit("20MS", "ms") == "20");
  CHECK(withoutUnit("0.5 per length", "per length") == "0.5");
  CHECK(withoutUnit("0.5 Per Length", "per length") == "0.5");
  // Another unit, none, and the unit alone are as typed.
  CHECK(withoutUnit("-6 dB", "ms") == "-6 dB");
  CHECK(withoutUnit("0.5 dB", "") == "0.5 dB");
  CHECK(withoutUnit("dB", "dB") == "dB");
  CHECK(withoutUnit("-6", "dB") == "-6");
  CHECK(withoutUnit("", "dB").empty());
}

TEST_CASE("a word typed is a number when the whole of it is one") {
  CHECK(daw_gui::trimmed("  -6.5 ") == "-6.5");
  CHECK(daw_gui::trimmed("   ").empty());
  CHECK(daw_gui::numberIn("-6.5") == -6.5);
  CHECK(daw_gui::numberIn("-inf") == kSilence);
  for (const char* words : {"", "inf", "nan", "0,5", "5 dB", "%s%s"})
    CHECK_FALSE(daw_gui::numberIn(words));
}

TEST_CASE("a pressed fader shows its drag's value only once it moves to one to send") {
  daw_gui::FaderDrag drag;
  const auto shows = [&] { return drag.shows(7, daw_gui::Fader::Volume); };
  // Off the steps a drag sends, so its value is not the one the project holds.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, -6.04));
  CHECK(drag.value() == -6);
  CHECK_FALSE(shows());
  drag.move(-6.5);
  CHECK(shows());
  CHECK_FALSE(drag.shows(7, daw_gui::Fader::Pan));
  // Moved back before anything was sent, the project's again.
  drag.move(-6.02);
  CHECK_FALSE(shows());
  drag.move(-7);
  CHECK(takeAll(drag) == Lines{"gesture volume-7-1 track volume #7 -7"});
  CHECK(shows());
  // Let go, until the project has been read after its line.
  drag.release();
  CHECK(shows());
  drag.settle();
  CHECK_FALSE(shows());
}

TEST_CASE("a fader drag sends lines under one key and ends at the value let go") {
  daw_gui::FaderDrag drag;
  CHECK_FALSE(drag.busy());
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, 0));
  CHECK(drag.holds(7, daw_gui::Fader::Volume));
  CHECK_FALSE(drag.holds(7, daw_gui::Fader::Pan));
  CHECK_FALSE(drag.holds(12, daw_gui::Fader::Volume));
  // The press alone sends nothing.
  CHECK(takeAll(drag).empty());

  drag.move(-1.04);
  CHECK(drag.value() == doctest::Approx(-1));
  CHECK(takeAll(drag) == Lines{"gesture volume-7-1 track volume #7 -1"});
  // A move that rounds to the value already sent sends nothing.
  drag.move(-0.98);
  CHECK(takeAll(drag).empty());
  // Moves made while the caller cannot send are one line when it can.
  drag.move(-2);
  drag.move(-3.5);
  CHECK(takeAll(drag) == Lines{"gesture volume-7-1 track volume #7 -3.5"});
  // Let go before the last value was sent: it is still sent, and last.
  CHECK_FALSE(drag.waiting());
  drag.move(-4.25);
  CHECK(drag.waiting());
  drag.release();
  CHECK(drag.busy());
  CHECK(drag.waiting());
  drag.move(-20);
  CHECK(takeAll(drag) == Lines{"gesture volume-7-1 track volume #7 -4.3"});
  // It shows that value until the project has been read after it.
  CHECK(drag.holds(7, daw_gui::Fader::Volume));
  CHECK(drag.value() == doctest::Approx(-4.3));
  drag.settle();
  CHECK_FALSE(drag.busy());
  CHECK_FALSE(drag.holds(7, daw_gui::Fader::Volume));

  // The next drag has a key of its own, so it is a step of undo of its own.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, -4.3));
  drag.move(-70);
  drag.release();
  CHECK(takeAll(drag) == Lines{"gesture volume-7-2 track volume #7 -inf"});
}

TEST_CASE("a pan drag, a drag that moves nothing, and a press while one finishes") {
  daw_gui::FaderDrag drag;
  REQUIRE(drag.press(12, daw_gui::Fader::Pan, 0));
  drag.move(-0.5);
  CHECK(takeAll(drag) == Lines{"gesture pan-12-1 track pan #12 -0.5"});
  drag.move(0.25);
  drag.release();
  // Another press waits until the last line of this drag is sent and has been
  // read back.
  CHECK_FALSE(drag.press(7, daw_gui::Fader::Volume, 0));
  CHECK(takeAll(drag) == Lines{"gesture pan-12-1 track pan #12 0.25"});
  CHECK_FALSE(drag.press(7, daw_gui::Fader::Volume, 0));
  drag.settle();

  // Pressed and let go where it was: nothing, and the drag is over.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, -6));
  drag.move(-6.01);
  drag.release();
  CHECK_FALSE(drag.busy());
  CHECK(takeAll(drag).empty());
  // A fader at silence pressed and let go there sends nothing either.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, kSilence));
  drag.move(-60);
  drag.release();
  CHECK(takeAll(drag).empty());
}

TEST_CASE("a run of a drag's lines is one step of undo in the session") {
  daw_gui::FaderDrag drag;
  REQUIRE(drag.press(99, daw_gui::Fader::Volume, 0));
  Lines lines;
  for (const double value : {-1.0, -2.0, -3.0}) {
    drag.move(value);
    lines.push_back(*drag.take());
  }
  drag.release();
  drag.settle();
  CHECK_FALSE(drag.busy());
  const std::string key = "gesture volume-99-1 ";
  for (const std::string& line : lines) CHECK(line.rfind(key, 0) == 0);
  CHECK(lines.back() == key + "track volume #99 -3");
}

TEST_CASE("a meter shows a track's level while playing and rests otherwise") {
  modular::daw::ViewData view;
  view.tracks = {track(7, false, false), track(12, false, false)};
  CHECK_FALSE(daw_gui::trackLevel(view, 7));
  CHECK(daw_gui::meterFill(daw_gui::trackLevel(view, 7)) == 0.0f);
  CHECK(daw_gui::levelText(daw_gui::trackLevel(view, 7)) == "-inf");

  view.transport.playing = true;
  view.transport.level = 1.0;
  view.transport.levels = {{7, 0.5}, {12, 0.0}};
  REQUIRE(daw_gui::trackLevel(view, 7));
  CHECK(*daw_gui::trackLevel(view, 7) == 0.5);
  CHECK(daw_gui::levelText(0.5) == "-6.0");
  CHECK(daw_gui::meterFill(0.5) == doctest::Approx(1.0 - 6.0206 / 60.0).epsilon(0.001));
  CHECK(daw_gui::levelText(daw_gui::trackLevel(view, 12)) == "-inf");
  CHECK(daw_gui::meterFill(0.0) == 0.0f);
  CHECK(daw_gui::levelText(view.transport.level) == "0.0");
  CHECK(daw_gui::meterFill(1.0) == 1.0f);
  CHECK(daw_gui::meterFill(2.0) == 1.0f);
  CHECK(daw_gui::meterFill(0.0005) == 0.0f);
  CHECK_FALSE(daw_gui::trackLevel(view, 99));
}

TEST_CASE("a track is heard unless muted, or another is soloed and it is not") {
  modular::daw::ViewData view;
  view.tracks = {track(7, false, false), track(12, true, false), track(15, false, false)};
  CHECK(daw_gui::heard(view, view.tracks[0]));
  CHECK_FALSE(daw_gui::heard(view, view.tracks[1]));
  view.tracks[2].solo = true;
  CHECK_FALSE(daw_gui::heard(view, view.tracks[0]));
  CHECK_FALSE(daw_gui::heard(view, view.tracks[1]));
  CHECK(daw_gui::heard(view, view.tracks[2]));
  // Muted and soloed: muted wins, as the gate has it.
  view.tracks[1].solo = true;
  CHECK_FALSE(daw_gui::heard(view, view.tracks[1]));
}

TEST_CASE("a header's controls lie along the foot of its row, inside the header") {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 1200, 600}, 20);
  for (const std::size_t row : {0u, 2u}) {
    const auto strip = daw_gui::rowArea(view, row);
    const daw_gui::Area header{view.frame.headers.x, strip.y, view.frame.headers.width,
                               strip.height};
    const auto controls = daw_gui::headerControls(view, row, 20);
    for (const auto& box :
         {controls.mute, controls.solo, controls.volume, controls.pan}) {
      CHECK(inside(box, header));
      CHECK(box.height == 20);
      // Below the header's two lines of text, its name and its instrument.
      CHECK(box.y >= strip.y + 2 * 20);
    }
    CHECK(apart(controls.mute, controls.solo));
    CHECK(apart(controls.solo, controls.volume));
    CHECK(apart(controls.volume, controls.pan));
    CHECK(controls.volume.width > controls.pan.width);
    // The volume is typed in its fader's place.
    CHECK(controls.volumeField.x == controls.volume.x);
    CHECK(controls.volumeField.y == controls.volume.y);
    CHECK(controls.volumeField.width == controls.volume.width);
    CHECK(controls.volumeField.height == controls.volume.height);
    CHECK(controls.pan.width > 20);
  }
  // Scrolled, they move with their row.
  const auto before = daw_gui::headerControls(view, 1, 20);
  view.rowScroll = 10;
  CHECK(daw_gui::headerControls(view, 1, 20).volume.y == before.volume.y - 10);
}

TEST_CASE("channel strips stand side by side, the volume fader beside the meter") {
  const auto first = daw_gui::stripAt(10, 50, 300, 0, 20);
  const auto second = daw_gui::stripAt(10, 50, 300, 1, 20);
  CHECK(first.name.x == 10);
  CHECK(first.name.y == 50);
  CHECK(second.name.x == doctest::Approx(10 + daw_gui::stripStride(20)));
  CHECK(apart(first.name, second.name));
  CHECK(first.name.x + first.name.width < second.name.x);
  const daw_gui::Area column{10, 50, first.name.width, 300};
  const auto& controls = first.controls;
  for (const auto& box : {first.name, controls.mute, controls.solo, controls.pan,
                          controls.volume, first.meter, first.readout})
    CHECK(inside(box, column));
  // Top to bottom: the name, the buttons, the pan, the fader and meter, the readout.
  CHECK(controls.mute.y > first.name.y);
  CHECK(controls.solo.y == controls.mute.y);
  CHECK(apart(controls.mute, controls.solo));
  CHECK(controls.pan.y > controls.mute.y);
  CHECK(controls.volume.y > controls.pan.y);
  CHECK(first.meter.y == controls.volume.y);
  CHECK(first.meter.x > controls.volume.x);
  CHECK(apart(controls.volume, first.meter));
  CHECK(first.readout.y >= controls.volume.y + controls.volume.height);
  CHECK(first.readout.y + first.readout.height == doctest::Approx(350));
  CHECK(controls.volume.height > 100);
  // The volume is typed across the strip, over its fader's head.
  CHECK(inside(controls.volumeField, column));
  CHECK(controls.volumeField.y == controls.volume.y);
  CHECK(controls.volumeField.width == controls.pan.width);
  CHECK(controls.volumeField.height == 20);
  // A pane too short for a fader gives it no negative height.
  const auto squeezed = daw_gui::stripAt(0, 0, 30, 0, 20);
  CHECK(squeezed.controls.volume.height == 0);
  CHECK(squeezed.meter.height == 0);
}

TEST_CASE("a fader let go shows the value sent until it settles") {
  daw_gui::FaderDrag drag;
  // Let go once its last line is sent: it holds the value, busy, until the
  // project has been read after that line.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, 0));
  drag.move(-12);
  CHECK(takeAll(drag) == Lines{"gesture volume-7-1 track volume #7 -12"});
  drag.release();
  CHECK(drag.busy());
  CHECK_FALSE(drag.waiting());
  CHECK(drag.holds(7, daw_gui::Fader::Volume));
  CHECK(drag.value() == -12);
  CHECK_FALSE(drag.press(7, daw_gui::Fader::Volume, -12));
  drag.settle();
  CHECK_FALSE(drag.busy());

  // Let go before its last line is sent: that line goes, then it holds.
  REQUIRE(drag.press(7, daw_gui::Fader::Volume, -12));
  drag.move(-20);
  drag.release();
  drag.settle();
  CHECK(drag.waiting());
  CHECK(takeAll(drag) == Lines{"gesture volume-7-2 track volume #7 -20"});
  CHECK(drag.holds(7, daw_gui::Fader::Volume));
  CHECK(drag.value() == -20);
  drag.settle();
  CHECK_FALSE(drag.busy());

  // Held, it does not settle; let go having sent nothing, it ends at once.
  REQUIRE(drag.press(7, daw_gui::Fader::Pan, 0));
  drag.settle();
  CHECK(drag.holds(7, daw_gui::Fader::Pan));
  drag.release();
  CHECK_FALSE(drag.busy());
}
