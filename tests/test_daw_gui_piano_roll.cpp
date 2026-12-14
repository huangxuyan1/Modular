#include "doctest.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "Arrangement.h"
#include "PianoRoll.h"
#include "Session.h"
#include "SoundFontTestFiles.h"

// The piano roll as plain C++: keys and beats to pixels and back, what is under
// the pointer, the snap, the note commands' lines and what a press, a drag and a
// release become. Part of daw_gui_core_tests.
namespace {

// The bars of a song in 4/4 alone, as a new project counts them.
const daw_gui::Bars kFourFour;

// The snap's grid in 4/4 as the tests name it, in beats: a note's length, a
// beat (1), a bar (4), or none (0).
daw_gui::Grid snapOf(double beats) {
  if (beats == 0) return daw_gui::Grid::off(kFourFour);
  if (beats == 1) return daw_gui::Grid::beats(kFourFour);
  if (beats == 4) return daw_gui::Grid::barLines(kFourFour);
  return daw_gui::Grid::notes(kFourFour, beats);
}

using Lines = std::vector<std::string>;
using Numbers = std::vector<std::size_t>;
using daw_gui::NoteDrag;
using daw_gui::RollHit;
using modular::daw::ClipView;
using modular::daw::NoteView;

NoteView note(std::size_t number, double start, double length, int key,
              int velocity = 100) {
  NoteView view;
  view.number = number;
  view.start = start;
  view.length = length;
  view.key = key;
  view.velocity = velocity;
  return view;
}

// Clip #9 at beat 8, its window from beat 4 of its content, 8 beats long: its
// content begins at beat 4 of the timeline. Notes (in content beats):
// 1. beat 4, half a beat, key 60
// 2. beat 5, a beat, key 64
// 3. beat 6, a beat, key 67
// 4. beat 7, half a beat, key 72
ClipView riff() {
  ClipView clip;
  clip.id = 9;
  clip.number = 1;
  clip.name = "riff";
  clip.start = 8;
  clip.length = 8;
  clip.offset = 4;
  clip.notes = {note(1, 4, 0.5, 60), note(2, 5, 1, 64), note(3, 6, 1, 67),
                note(4, 7, 0.5, 72)};
  return clip;
}

// A piano roll 20 pixels a beat from beat 0 and 10 pixels a key, with key 79
// at the top.
daw_gui::RollView roll() {
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {40, 30, 800, 400}, 20);
  view.timeline.pixelsPerBeat = 20;
  view.timeline.scroll = 0;
  view.keys.pixelsPerKey = 10;
  view.keys.scroll = 127 - 79;
  return view;
}

// The middle of a key's row, and the x of a timeline beat.
float keyY(const daw_gui::RollView& view, int key) {
  return view.keys.y(key) + view.keys.pixelsPerKey / 2;
}
float beatX(const daw_gui::RollView& view, double beat) { return view.timeline.x(beat); }

constexpr modular::NodeId kTrack = 7;

} // namespace

TEST_CASE("keys and pixels map both ways, the highest key at the top") {
  daw_gui::KeyAxis keys;
  keys.top = 100;
  keys.pixelsPerKey = 10;
  CHECK(keys.y(127) == 100);
  CHECK(keys.y(126) == 110);
  CHECK(keys.y(0) == 1370);
  CHECK(keys.key(100) == 127);
  CHECK(keys.key(109.9f) == 127);
  CHECK(keys.key(110) == 126);
  CHECK(keys.key(99) == 128);
  keys.scroll = 67;
  keys.pixelsPerKey = 16;
  CHECK(keys.y(60) == 100);
  CHECK(keys.key(100) == 60);
  CHECK(keys.key(116) == 59);
  for (int key : {0, 33, 60, 127}) CHECK(keys.key(keys.y(key) + 1) == key);
}

TEST_CASE("the piano roll lays out a ruler, the keyboard and the grid") {
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {40, 30, 800, 400}, 20);
  const auto& frame = view.frame;
  CHECK(frame.keyboard.x == 40);
  CHECK(frame.grid.x == frame.keyboard.x + frame.keyboard.width);
  CHECK(frame.grid.x + frame.grid.width == 840);
  CHECK(frame.ruler.x == frame.grid.x);
  CHECK(frame.ruler.y == 30);
  CHECK(frame.grid.y == frame.ruler.y + frame.ruler.height);
  CHECK(frame.keyboard.y == frame.grid.y);
  CHECK(frame.grid.y + frame.grid.height == 430);
  CHECK(view.timeline.left == frame.grid.x);
  CHECK(view.keys.top == frame.grid.y);
  // Beats along the grid as in the arrangement.
  view.timeline.pixelsPerBeat = 20;
  view.timeline.scroll = 2;
  CHECK(view.timeline.x(2) == frame.grid.x);
  CHECK(view.timeline.beat(frame.grid.x + 50) == doctest::Approx(4.5));

  // A small area gives no part a negative size.
  daw_gui::placeRoll(view, {0, 0, 10, 5}, 20);
  for (const auto* area : {&frame.ruler, &frame.keyboard, &frame.grid}) {
    CHECK(area->width >= 0);
    CHECK(area->height >= 0);
  }
}

TEST_CASE("the keys scroll from key 127 to key 0 and zoom around the pointer") {
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {0, 0, 600, 220}, 20);
  const float height = view.frame.grid.height;
  view.keys.pixelsPerKey = 10;
  view.keys.scroll = 0;
  daw_gui::scrollKeys(view, -50);
  CHECK(view.keys.scroll == 0);
  daw_gui::scrollKeys(view, 55);
  CHECK(view.keys.scroll == doctest::Approx(5.5));
  daw_gui::scrollKeys(view, 100000);
  // Key 0's row ends at the grid's foot.
  CHECK(view.keys.y(0) + 10 == doctest::Approx(view.frame.grid.y + height));

  view.keys.scroll = 40;
  const float y = view.frame.grid.y + 63;
  const int under = view.keys.key(y);
  daw_gui::zoomKeysAt(view, y, 2);
  CHECK(view.keys.pixelsPerKey == 20);
  CHECK(view.keys.key(y) == under);
  daw_gui::zoomKeysAt(view, y, 100);
  CHECK(view.keys.pixelsPerKey == daw_gui::kMostPixelsPerKey);
  daw_gui::zoomKeysAt(view, y, 0.001f);
  CHECK(view.keys.pixelsPerKey == daw_gui::kFewestPixelsPerKey);
  CHECK(view.keys.scroll >= 0);
}

TEST_CASE("the zoom buttons zoom time and keys around the grid's middle") {
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {0, 0, 600, 300}, 20);
  view.timeline.pixelsPerBeat = 20;
  view.timeline.scroll = 8;
  view.keys.pixelsPerKey = 10;
  view.keys.scroll = 40;
  const auto& grid = view.frame.grid;
  const float across = grid.x + grid.width / 2;
  const float down = grid.y + grid.height / 2;
  const double beat = view.timeline.beat(across);
  const int key = view.keys.key(down);

  daw_gui::zoomRollTime(view, daw_gui::kZoomButtonFactor);
  CHECK(view.timeline.pixelsPerBeat ==
        doctest::Approx(20 * daw_gui::kZoomButtonFactor));
  CHECK(view.timeline.beat(across) == doctest::Approx(beat));
  daw_gui::zoomRollTime(view, 1 / daw_gui::kZoomButtonFactor);
  CHECK(view.timeline.pixelsPerBeat == doctest::Approx(20));
  daw_gui::zoomRollKeys(view, daw_gui::kZoomButtonFactor);
  CHECK(view.keys.pixelsPerKey == doctest::Approx(10 * daw_gui::kZoomButtonFactor));
  CHECK(view.keys.key(down) == key);

  // Pressed often enough, each stops at its limit.
  for (int i = 0; i < 40; ++i) {
    daw_gui::zoomRollTime(view, daw_gui::kZoomButtonFactor);
    daw_gui::zoomRollKeys(view, daw_gui::kZoomButtonFactor);
  }
  CHECK(view.timeline.pixelsPerBeat == daw_gui::kMostPixelsPerBeat);
  CHECK(view.keys.pixelsPerKey == daw_gui::kMostPixelsPerKey);
  for (int i = 0; i < 40; ++i) {
    daw_gui::zoomRollTime(view, 1 / daw_gui::kZoomButtonFactor);
    daw_gui::zoomRollKeys(view, 1 / daw_gui::kZoomButtonFactor);
  }
  CHECK(view.timeline.pixelsPerBeat == daw_gui::kFewestPixelsPerBeat);
  CHECK(view.keys.pixelsPerKey == daw_gui::kFewestPixelsPerKey);
}

TEST_CASE("zoomed in all the way, a 1/32 note is wide enough to draw, move and resize") {
  // The finest snap, an eighth of a beat.
  const double finest = daw_gui::snapChoices()[1].snap.length;
  CHECK(finest == 0.125);
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {0, 0, 900, 300}, 20);
  view.timeline.pixelsPerBeat = daw_gui::kMostPixelsPerBeat;
  view.timeline.scroll = 0;
  view.keys.pixelsPerKey = 10;
  view.keys.scroll = 127 - 79;
  ClipView clip;
  clip.start = 0;
  clip.length = 4;
  clip.notes = {note(1, 1, finest, 72)};
  const auto area = daw_gui::noteArea(view, clip, clip.notes[0]);
  // Its body and its end each have room of their own.
  CHECK(area.width >= 4 * daw_gui::kNoteEndPixels);
  const float y = keyY(view, 72);
  CHECK(daw_gui::hitRoll(view, clip, area.x + 2, y).kind == RollHit::Kind::Note);
  CHECK(daw_gui::hitRoll(view, clip, area.x + area.width - 2, y).kind ==
        RollHit::Kind::NoteEnd);
}

TEST_CASE("every C on the keyboard is named with its octave at every key zoom") {
  constexpr float kText = 16;
  for (const float perKey : {daw_gui::kFewestPixelsPerKey, daw_gui::kStartPixelsPerKey,
                             daw_gui::kMostPixelsPerKey}) {
    CAPTURE(perKey);
    daw_gui::RollView view;
    daw_gui::placeRoll(view, {0, 0, 600, 400}, 20);
    view.keys.pixelsPerKey = perKey;
    for (const double scroll : {0.0, 31.5, 1000.0}) {
      view.keys.scroll = scroll;
      daw_gui::scrollKeys(view, 0);
      const auto& keyboard = view.frame.keyboard;
      const auto labels = daw_gui::octaveLabels(view, kText);
      // One label for each C whose row shows, highest first, and no other.
      std::vector<int> shown;
      for (int key = 120; key >= 0; key -= 12) {
        const float top = view.keys.y(key);
        if (top + perKey > keyboard.y && top < keyboard.y + keyboard.height)
          shown.push_back(key);
      }
      REQUIRE(labels.size() == shown.size());
      for (std::size_t i = 0; i < labels.size(); ++i) {
        const auto& label = labels[i];
        CHECK(label.key == shown[i]);
        CHECK(label.text == daw_gui::keyName(shown[i]));
        // As tall as a line of text, its foot on the C's row's foot, across the
        // keyboard.
        CHECK(label.box.height >= kText);
        CHECK(label.box.y + label.box.height ==
              doctest::Approx(view.keys.y(label.key) + perKey));
        CHECK(label.box.x == keyboard.x);
        CHECK(label.box.width == keyboard.width);
        // No two overlap.
        if (i > 0) CHECK(labels[i - 1].box.y + labels[i - 1].box.height <=
                         label.box.y + 0.01f);
      }
    }
  }
  // C9 down to C-1, middle C being C4.
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {0, 0, 600, 20000}, 20);
  view.keys.pixelsPerKey = daw_gui::kFewestPixelsPerKey;
  const auto all = daw_gui::octaveLabels(view, kText);
  REQUIRE(all.size() == 11);
  CHECK(all.front().text == "C9");
  CHECK(all[5].text == "C4");
  CHECK(all[5].key == 60);
  CHECK(all.back().text == "C-1");
}

TEST_CASE("a clip shown fills the grid with its window and centres its keys") {
  daw_gui::RollView view;
  daw_gui::placeRoll(view, {0, 0, 840, 300}, 20);
  const ClipView clip = riff();
  daw_gui::showClip(view, clip);
  CHECK(view.timeline.x(clip.start) == doctest::Approx(view.frame.grid.x));
  CHECK(view.timeline.x(clip.start + clip.length) <=
        view.frame.grid.x + view.frame.grid.width + 0.01f);
  // Keys 60 to 72: their middle, 66, at the grid's middle.
  const float middle = view.frame.grid.y + view.frame.grid.height / 2;
  CHECK(view.keys.key(middle) == 66);

  ClipView empty = clip;
  empty.notes.clear();
  daw_gui::showClip(view, empty);
  CHECK(view.keys.key(middle) == 60);
}

TEST_CASE("notes lie on their key's row at the clip's start - offset + their start") {
  const auto view = roll();
  const ClipView clip = riff();
  CHECK(daw_gui::contentOrigin(clip) == 4);
  const daw_gui::Area area = daw_gui::noteArea(view, clip, clip.notes[1]);
  CHECK(area.x == beatX(view, 9));
  CHECK(area.width == doctest::Approx(20));
  CHECK(area.y == view.keys.y(64));
  CHECK(area.height == 10);
}

TEST_CASE("what is under the pointer: a note, its end, the grid or the keyboard") {
  const auto view = roll();
  const ClipView clip = riff();
  // Note 2 runs from beat 9 to 10 on key 64.
  RollHit hit = daw_gui::hitRoll(view, clip, beatX(view, 9.2), keyY(view, 64));
  CHECK(hit.kind == RollHit::Kind::Note);
  CHECK(hit.note == 1);
  CHECK(hit.key == 64);
  CHECK(hit.beat == doctest::Approx(9.2));
  // Its left edge is on it; within 6 pixels of its right edge is its end, the
  // right edge itself not.
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 9), keyY(view, 64)).kind ==
        RollHit::Kind::Note);
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 10) - 5, keyY(view, 64)).kind ==
        RollHit::Kind::NoteEnd);
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 10), keyY(view, 64)).kind ==
        RollHit::Kind::Grid);
  // Another key's row at the same time: the grid.
  hit = daw_gui::hitRoll(view, clip, beatX(view, 9.5), keyY(view, 65));
  CHECK(hit.kind == RollHit::Kind::Grid);
  CHECK(hit.key == 65);
  // A note 10 pixels wide: only its right half takes the end.
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 8) + 3, keyY(view, 60)).kind ==
        RollHit::Kind::Note);
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 8) + 7, keyY(view, 60)).kind ==
        RollHit::Kind::NoteEnd);
  // The keyboard, by key; the ruler and outside, nothing.
  hit = daw_gui::hitRoll(view, clip, view.frame.keyboard.x + 3, keyY(view, 70));
  CHECK(hit.kind == RollHit::Kind::Keyboard);
  CHECK(hit.key == 70);
  CHECK(daw_gui::hitRoll(view, clip, beatX(view, 9.2), view.frame.ruler.y + 2).kind ==
        RollHit::Kind::Nothing);
  CHECK(daw_gui::hitRoll(view, clip, 900, keyY(view, 64)).kind == RollHit::Kind::Nothing);
  // Below key 0 or above key 127, on the grid: nothing.
  daw_gui::RollView high = view;
  high.keys.scroll = -2;
  CHECK(daw_gui::hitRoll(high, clip, beatX(view, 3), high.keys.top + 1).kind ==
        RollHit::Kind::Nothing);
}

TEST_CASE("the snap: the nearest grid line, the cell below, or a thousandth when off") {
  CHECK(snapOf(0.25).nearest(9.3) == 9.25);
  CHECK(snapOf(0.25).nearest(9.4) == 9.5);
  CHECK(snapOf(1).nearest(9.4) == 9);
  CHECK(snapOf(4).nearest(10.1) == 12);
  CHECK(snapOf(1).nearest(-0.4) == 0);
  CHECK(snapOf(0).nearest(9.12345) == doctest::Approx(9.123));
  CHECK(snapOf(0.25).down(9.4) == 9.25);
  CHECK(snapOf(1).down(9.99) == 9);
  CHECK(snapOf(0).down(9.12345) == doctest::Approx(9.123));
  CHECK(snapOf(0.5).step(3) == 0.5);
  CHECK(snapOf(0).step(3) == 0.125);
  // The choices, from none to a bar; a sixteenth to start with.
  using Kind = daw_gui::Grid::Kind;
  const auto& choices = daw_gui::snapChoices();
  REQUIRE(choices.size() >= 3);
  CHECK(std::string(choices.front().name) == "Off");
  CHECK(choices.front().snap.kind == Kind::Off);
  CHECK(choices.back().snap.kind == Kind::Bars);
  bool start = false;
  for (const auto& choice : choices) start = start || choice.snap == daw_gui::kStartSnap;
  CHECK(start);
  CHECK(daw_gui::kStartSnap.kind == Kind::Notes);
  CHECK(daw_gui::kStartSnap.length == 0.25);
  // Each choice's grid on the bars.
  const daw_gui::Bars waltz({modular::daw::SignatureView{1, 0, 3, 4}});
  CHECK(daw_gui::snapGrid({Kind::Bars, 0}, waltz).nearest(4) == 3);
  CHECK(daw_gui::snapGrid({Kind::Beats, 0}, waltz).nearest(4.4) == 4);
  CHECK(daw_gui::snapGrid({Kind::Notes, 0.5}, waltz).nearest(4.3) == 4.5);
  CHECK(daw_gui::snapGrid({Kind::Off, 0}, waltz).nearest(4.3) == 4.3);
}

TEST_CASE("keys are named from middle C, C4, and the piano's black keys are known") {
  CHECK(daw_gui::keyName(60) == "C4");
  CHECK(daw_gui::keyName(61) == "C#4");
  CHECK(daw_gui::keyName(59) == "B3");
  CHECK(daw_gui::keyName(0) == "C-1");
  CHECK(daw_gui::keyName(127) == "G9");
  CHECK_FALSE(daw_gui::blackKey(60));
  CHECK(daw_gui::blackKey(61));
  CHECK(daw_gui::blackKey(70));
  CHECK_FALSE(daw_gui::blackKey(71));
}

TEST_CASE("the note commands' lines name the track and clip by id") {
  CHECK(daw_gui::noteNumbersText({3}) == "3");
  CHECK(daw_gui::noteNumbersText({4, 1}) == "1,4");
  CHECK(daw_gui::noteNumbersText({2, 3, 4, 5}) == "2-5");
  CHECK(daw_gui::noteNumbersText({5, 1, 3, 4}) == "1,3-5");
  CHECK(daw_gui::noteNumbersText({1, 2, 4, 5, 7}) == "1-2,4-5,7");
  CHECK(daw_gui::noteAddLine(7, 9, 9.25, 0.5, 64, kFourFour) ==
        "note add #7 #9 3:2.25 0.5 64");
  CHECK(daw_gui::noteMoveLine(7, 9, {2, 3}, 10, 62, kFourFour) ==
        "note move #7 #9 2-3 3:3 62");
  CHECK(daw_gui::noteResizeLine(7, 9, {2}, 1.5) == "note resize #7 #9 2 1.5");
  CHECK(daw_gui::noteResizeByLine(7, 9, {1, 3}, 0.25) == "note resize #7 #9 1,3 +0.25");
  CHECK(daw_gui::noteResizeByLine(7, 9, {1, 3}, -0.5) == "note resize #7 #9 1,3 -0.5");
  CHECK(daw_gui::noteVelocityLine(7, 9, {1, 2, 3}, 80) == "note velocity #7 #9 1-3 80");
  CHECK(daw_gui::noteRemoveLine(7, 9, {4}) == "note remove #7 #9 4");
  CHECK(daw_gui::auditionLine(7, 60) == "audition #7 60");
}

TEST_CASE("the note commands' lines are commands the session takes") {
  modular::daw::Session::Options quiet;
  quiet.device = {};
  modular::daw::Session session(quiet);
  for (const std::string& line :
       Lines{daw_gui::noteAddLine(99, 9, 9.25, 0.5, 64, kFourFour),
             daw_gui::noteMoveLine(99, 9, {2, 3}, 10, 62, kFourFour),
             daw_gui::noteResizeLine(99, 9, {2}, 1.5),
             daw_gui::noteResizeByLine(99, 9, {1, 3}, -0.5),
             daw_gui::noteVelocityLine(99, 9, {1}, 80),
             daw_gui::noteRemoveLine(99, 9, {4}), daw_gui::auditionLine(99, 60)}) {
    const std::string reply = session.run(line);
    CHECK_MESSAGE(session.failed(), line);
    CHECK_MESSAGE(reply == "error: track: no track #99\n", line << " -> " << reply);
  }
}

TEST_CASE("a click on the grid draws a note a grid step long in the cell under it") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  selection.add(clip.notes[0]);
  NoteDrag drag;
  drag.press(view, kTrack, clip, selection, beatX(view, 11.6), keyY(view, 62), false,
             snapOf(0.25));
  CHECK(drag.kind() == NoteDrag::Kind::Draw);
  CHECK(drag.start() == 11.5);
  CHECK(drag.length() == 0.25);
  CHECK(drag.key() == 62);
  CHECK(selection.empty());
  CHECK(drag.release(selection) == "note add #7 #9 3:4.5 0.25 62");
  CHECK_FALSE(drag.pressed());
  // The drawn note is selected alone, once the view reads it.
  ClipView drawn = clip;
  drawn.notes.push_back(note(5, 7.5, 0.25, 62));
  CHECK(selection.numbers(drawn) == Numbers{5});
}

TEST_CASE("a drag on the grid stretches the drawn note along the grid") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  NoteDrag drag;
  drag.press(view, kTrack, clip, selection, beatX(view, 12.1), keyY(view, 48), false,
             snapOf(1));
  CHECK(drag.start() == 12);
  drag.move(view, beatX(view, 14.4), keyY(view, 50));
  CHECK(drag.dragging());
  CHECK(drag.length() == 2);
  // The key stays the one pressed; a drag back before the start keeps a step.
  CHECK(drag.key() == 48);
  drag.move(view, beatX(view, 10), keyY(view, 48));
  CHECK(drag.length() == 1);
  drag.move(view, beatX(view, 15.2), keyY(view, 48));
  CHECK(drag.release(selection) == "note add #7 #9 4:1 3 48");

  SUBCASE("with no snap, to a thousandth") {
    drag.press(view, kTrack, clip, selection, beatX(view, 12.1), keyY(view, 48), false,
               snapOf(0));
    CHECK(drag.start() == doctest::Approx(12.1));
    CHECK(drag.length() == 0.125);
    drag.move(view, beatX(view, 13.35), keyY(view, 48));
    CHECK(drag.release(selection) == "note add #7 #9 4:1.1 1.25 48");
  }
  SUBCASE("not before the clip's content begins") {
    drag.press(view, kTrack, clip, selection, beatX(view, 3.5), keyY(view, 48), false,
               snapOf(1));
    CHECK(drag.kind() == NoteDrag::Kind::None);
    CHECK_FALSE(drag.release(selection));
  }
}

TEST_CASE("a note dragged gives one move to the snapped time and the key under it") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  NoteDrag drag;
  // Note 3 at beat 10, key 67, grabbed a quarter beat in.
  drag.press(view, kTrack, clip, selection, beatX(view, 10.25), keyY(view, 67), false,
             snapOf(0.5));
  CHECK(drag.kind() == NoteDrag::Kind::Move);
  CHECK(selection.numbers(clip) == Numbers{3});
  drag.move(view, beatX(view, 10.27), keyY(view, 67));
  CHECK_FALSE(drag.dragging());
  for (const double beat : {11.0, 12.1, 12.95})
    drag.move(view, beatX(view, beat), keyY(view, 69));
  CHECK(drag.dragging());
  // 10 + 12.95 - 10.25 = 12.7, snapped to 12.5; key 69.
  CHECK(drag.beats() == 2.5);
  CHECK(drag.keys() == 2);
  CHECK(drag.release(selection) == "note move #7 #9 3 4:1.5 69");
  // The selection follows the note to where it went.
  ClipView moved = clip;
  moved.notes[2] = note(3, 8.5, 1, 69);
  CHECK(selection.numbers(moved) == Numbers{3});

  SUBCASE("a press and release without a drag selects the note alone") {
    selection.clear();
    for (const auto& each : clip.notes) selection.add(each);
    drag.press(view, kTrack, clip, selection, beatX(view, 9.5), keyY(view, 64), false,
               snapOf(0.5));
    CHECK(selection.numbers(clip) == Numbers{1, 2, 3, 4});
    CHECK_FALSE(drag.release(selection));
    CHECK(selection.numbers(clip) == Numbers{2});
  }
  SUBCASE("a drag back to where it began sends nothing") {
    drag.press(view, kTrack, clip, selection, beatX(view, 10.25), keyY(view, 67), false,
               snapOf(0.5));
    drag.move(view, beatX(view, 13), keyY(view, 60));
    drag.move(view, beatX(view, 10.3), keyY(view, 67));
    CHECK(drag.dragging());
    CHECK_FALSE(drag.release(selection));
  }
  SUBCASE("Escape sends nothing") {
    drag.press(view, kTrack, clip, selection, beatX(view, 10.25), keyY(view, 67), false,
               snapOf(0.5));
    drag.move(view, beatX(view, 13), keyY(view, 60));
    drag.cancel();
    CHECK(drag.kind() == NoteDrag::Kind::None);
    CHECK_FALSE(drag.release(selection));
  }
}

TEST_CASE("a box selection then a drag gives one command naming every selected note") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  NoteDrag drag;
  // With the modifier, from empty space: a box over notes 2 and 3 (beats 9 to
  // 11, keys 64 and 67), not over 1 or 4.
  drag.press(view, kTrack, clip, selection, beatX(view, 9.2), keyY(view, 68), true,
             snapOf(0.25));
  CHECK(drag.kind() == NoteDrag::Kind::Box);
  drag.move(view, beatX(view, 10.5), keyY(view, 63));
  CHECK(drag.boxFrom() == doctest::Approx(9.2));
  CHECK(drag.boxTo() == doctest::Approx(10.5));
  CHECK(drag.boxLow() == 63);
  CHECK(drag.boxHigh() == 68);
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.numbers(clip) == Numbers{2, 3});
  // The modifier on note 4 adds it, and on note 3 takes it out again.
  const auto modifierPress = [&](double beat, int key) {
    drag.press(view, kTrack, clip, selection, beatX(view, beat), keyY(view, key), true,
               snapOf(0.25));
  };
  modifierPress(11.1, 72);
  CHECK(drag.kind() == NoteDrag::Kind::None);
  modifierPress(10.1, 67);
  modifierPress(10.2, 67);
  CHECK(selection.numbers(clip) == Numbers{2, 3, 4});

  // A drag of note 3 moves all three: the first, note 2, from beat 9 by the
  // same 1.5 beats and down three keys.
  drag.press(view, kTrack, clip, selection, beatX(view, 10.1), keyY(view, 67), false,
             snapOf(0.25));
  drag.move(view, beatX(view, 11.6), keyY(view, 64));
  CHECK(drag.beats() == 1.5);
  CHECK(drag.keys() == -3);
  CHECK(drag.release(selection) == "note move #7 #9 2-4 3:3.5 61");
}

TEST_CASE("a move stops at the content's start and at the keys' ends") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  for (const auto& each : clip.notes) selection.add(each);
  NoteDrag drag;
  // Note 1 starts the content at its beat 4 (timeline 8): no earlier.
  drag.press(view, kTrack, clip, selection, beatX(view, 10.2), keyY(view, 67), false,
             snapOf(1));
  drag.move(view, beatX(view, 2), keyY(view, 67));
  CHECK(drag.beats() == -4);
  drag.move(view, beatX(view, 2), view.keys.y(127) - 500);
  // Note 4 is key 72: at most 55 keys up.
  CHECK(drag.keys() == 55);
  CHECK(drag.release(selection) == "note move #7 #9 1-4 2:1 115");
}

TEST_CASE("a note's end dragged resizes it, and several by the same change") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  NoteDrag drag;
  // Note 2 ends at beat 10.
  drag.press(view, kTrack, clip, selection, beatX(view, 10) - 2, keyY(view, 64), false,
             snapOf(0.5));
  CHECK(drag.kind() == NoteDrag::Kind::Resize);
  drag.move(view, beatX(view, 11.3), keyY(view, 70));
  CHECK(drag.change() == 1.5);
  CHECK(drag.release(selection) == "note resize #7 #9 2 2.5");
  CHECK(selection.numbers(clip) == Numbers{2});

  // Never shorter than a grid step.
  drag.press(view, kTrack, clip, selection, beatX(view, 10) - 2, keyY(view, 64), false,
             snapOf(0.5));
  drag.move(view, beatX(view, 5), keyY(view, 64));
  CHECK(drag.change() == -0.5);
  CHECK(drag.release(selection) == "note resize #7 #9 2 0.5");

  // Several: notes 1 (half a beat) and 2 (a beat) by the same change, which
  // leaves the shortest at least a grid step.
  selection.add(clip.notes[0]);
  drag.press(view, kTrack, clip, selection, beatX(view, 10) - 2, keyY(view, 64), false,
             snapOf(0.25));
  drag.move(view, beatX(view, 10.6), keyY(view, 64));
  CHECK(drag.release(selection) == "note resize #7 #9 1-2 +0.5");
  drag.press(view, kTrack, clip, selection, beatX(view, 10) - 2, keyY(view, 64), false,
             snapOf(0.25));
  drag.move(view, beatX(view, 9.1), keyY(view, 64));
  CHECK(drag.change() == -0.25);
  CHECK(drag.release(selection) == "note resize #7 #9 1-2 -0.25");
}

TEST_CASE("a right-click on a note removes it, and on empty grid does nothing") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteErase erase;
  CHECK_FALSE(erase.active());
  // On note 2, its end included.
  erase.press(view, kTrack, clip, beatX(view, 9.5), keyY(view, 64));
  CHECK(erase.active());
  CHECK(erase.numbers() == Numbers{2});
  CHECK(erase.takes(clip.notes[1]));
  CHECK_FALSE(erase.takes(clip.notes[0]));
  CHECK(erase.release() == "note remove #7 #9 2");
  CHECK_FALSE(erase.active());
  erase.press(view, kTrack, clip, beatX(view, 10) - 1, keyY(view, 64));
  CHECK(erase.release() == "note remove #7 #9 2");
  // Empty grid: beside note 2 on its key, and above it.
  erase.press(view, kTrack, clip, beatX(view, 10) + 1, keyY(view, 64));
  CHECK(erase.active());
  CHECK(erase.numbers().empty());
  CHECK_FALSE(erase.release());
  erase.press(view, kTrack, clip, beatX(view, 9.5), keyY(view, 65));
  CHECK_FALSE(erase.release());
}

TEST_CASE("a right-drag takes every note the pointer passes over, however fast") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteErase erase;
  // Pressed on note 1, straight up past key 72 at its beat, then along key 72
  // over note 4: notes 2 and 3 lie between, and are not passed over.
  erase.press(view, kTrack, clip, beatX(view, 8.2), keyY(view, 60));
  erase.move(view, beatX(view, 8.2), keyY(view, 75));
  erase.move(view, beatX(view, 8.2), keyY(view, 72));
  CHECK(erase.numbers() == Numbers{1});
  erase.move(view, beatX(view, 14), keyY(view, 72));
  CHECK(erase.numbers() == Numbers{1, 4});
  CHECK(erase.takes(clip.notes[3]));
  CHECK(erase.release() == "note remove #7 #9 1,4");

  // One move from empty grid down across beat 9.5 passes over note 2 alone,
  // and one along key 67 over note 3; back over note 3, it is taken once.
  erase.press(view, kTrack, clip, beatX(view, 9.5), keyY(view, 70));
  erase.move(view, beatX(view, 9.5), keyY(view, 50));
  CHECK(erase.numbers() == Numbers{2});
  erase.move(view, beatX(view, 2), keyY(view, 67));
  CHECK(erase.numbers() == Numbers{2});
  erase.move(view, beatX(view, 20), keyY(view, 67));
  erase.move(view, beatX(view, 2), keyY(view, 67));
  CHECK(erase.numbers() == Numbers{2, 3});
  CHECK(erase.release() == "note remove #7 #9 2-3");

  // Escape: nothing.
  erase.press(view, kTrack, clip, beatX(view, 8.2), keyY(view, 60));
  erase.move(view, beatX(view, 14), keyY(view, 72));
  erase.cancel();
  CHECK_FALSE(erase.active());
  CHECK_FALSE(erase.release());
}

TEST_CASE("a right-drag takes only the notes the grid shows") {
  auto view = roll();
  const ClipView clip = riff();
  // Key 70 at the top: note 4, key 72, lies above the grid, under the ruler.
  view.keys.scroll = 127 - 70;
  daw_gui::NoteErase erase;
  erase.press(view, kTrack, clip, beatX(view, 2), keyY(view, 66));
  erase.move(view, beatX(view, 2), keyY(view, 72));
  erase.move(view, beatX(view, 14), keyY(view, 72));
  CHECK(erase.numbers().empty());
  CHECK_FALSE(erase.release());
}

TEST_CASE("the selection keeps notes by what they are and forgets those gone") {
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  selection.add(clip.notes[1]);
  selection.add(clip.notes[3]);
  selection.add(clip.notes[3]);
  CHECK(selection.numbers(clip) == Numbers{2, 4});
  CHECK(selection.holds(clip.notes[3]));
  selection.toggle(clip.notes[3]);
  CHECK(selection.numbers(clip) == Numbers{2});
  // Renumbered: a note added before it does not change what is selected.
  ClipView more = clip;
  more.notes.insert(more.notes.begin(), note(1, 4, 0.25, 50));
  for (std::size_t i = 0; i < more.notes.size(); ++i) more.notes[i].number = i + 1;
  CHECK(selection.numbers(more) == Numbers{3});
  selection.shift(1, 2);
  CHECK(selection.numbers(clip).empty());
  selection.keepOnly(clip);
  CHECK(selection.empty());
}

TEST_CASE("a clip in the arrangement shows the notes of its window in miniature") {
  daw_gui::Timeline timeline;
  timeline.left = 100;
  timeline.pixelsPerBeat = 10;
  const ClipView clip = riff();
  // The clip from beat 8 to 16: x 180 to 260.
  const daw_gui::Area box{180, 40, 80, 26};
  const auto notes = daw_gui::miniatureNotes(timeline, box, clip);
  REQUIRE(notes.size() == 4);
  // Note 2, from beat 9 to 10, key 64 of keys 60 to 72.
  CHECK(notes[1].x == 190);
  CHECK(notes[1].width == 10);
  for (const auto& each : notes) {
    CHECK(each.y >= box.y);
    CHECK(each.y + each.height <= box.y + box.height + 0.01f);
  }
  // The highest key at the top, the lowest at the foot.
  CHECK(notes[3].y == doctest::Approx(box.y));
  CHECK(notes[0].y + notes[0].height == doctest::Approx(box.y + box.height));
  CHECK(notes[1].y > notes[2].y);

  // A note before the window is not shown; one crossing its end is cut there.
  ClipView trimmed = clip;
  trimmed.notes.push_back(note(5, 1, 1, 50));
  trimmed.notes.push_back(note(6, 11, 4, 55));
  const auto cut = daw_gui::miniatureNotes(timeline, box, trimmed);
  REQUIRE(cut.size() == 5);
  CHECK(cut[4].x == 250);
  CHECK(cut[4].width == 10);

  ClipView empty = clip;
  empty.notes.clear();
  CHECK(daw_gui::miniatureNotes(timeline, box, empty).empty());
}

namespace {

// A folder of the test's own, removed afterwards.
struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-roll-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
};

std::string toneFont(const Folder& folder) {
  sf2test::File file;
  file.samples = {sf2test::Sample{"tone", std::vector<std::int16_t>(64, 1000)}};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{sf2test::set(sf2test::gen::kSampleId, 0)}}}});
  file.presets.push_back(
      {"piano", 0, 0, {{{sf2test::set(sf2test::gen::kInstrument, 0)}}}});
  const auto bytes = sf2test::build(file);
  const auto path = (folder.path / "tone.sf2").string();
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
  return path;
}

} // namespace

TEST_CASE("the lines a drag sends move, resize and remove the notes in the session") {
  Folder folder;
  modular::daw::Session::Options quiet;
  quiet.device = {};
  modular::daw::Session session(quiet);
  const auto run = [&](const std::string& line) {
    const std::string reply = session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line << " -> " << reply);
  };
  run("track add Bass \"" + toneFont(folder) + '"');
  run("clip new Bass 3 2 riff");
  const auto clipOf = [&] { return session.view().tracks.at(0).clips.at(0); };
  const auto track = session.view().tracks.at(0).id;
  auto view = roll();
  daw_gui::NoteSelection selection;
  NoteDrag drag;

  // Four notes drawn by clicks, from bar 3 (beat 8), a beat apart.
  const std::vector<std::pair<double, int>> phrase{{8, 60}, {9, 64}, {10, 67}, {11, 72}};
  for (const auto& [beat, key] : phrase) {
    drag.press(view, track, clipOf(), selection, beatX(view, beat + 0.1), keyY(view, key),
               false, snapOf(0.5));
    run(*drag.release(selection));
  }
  REQUIRE(clipOf().notes.size() == 4);
  CHECK(selection.numbers(clipOf()) == Numbers{4});

  // Box notes 2 and 3, then drag them a beat later and a key up.
  drag.press(view, track, clipOf(), selection, beatX(view, 8.9), keyY(view, 68), true,
             snapOf(0.5));
  drag.move(view, beatX(view, 10.2), keyY(view, 63));
  CHECK_FALSE(drag.release(selection));
  selection.toggle(clipOf().notes[3]);
  REQUIRE(selection.numbers(clipOf()) == Numbers{2, 3});
  drag.press(view, track, clipOf(), selection, beatX(view, 9.2), keyY(view, 64), false,
             snapOf(0.5));
  drag.move(view, beatX(view, 10.2), keyY(view, 65));
  run(*drag.release(selection));
  ClipView clip = clipOf();
  CHECK(clip.notes[1].start == 2);
  CHECK(clip.notes[1].key == 65);
  CHECK(clip.notes[2].start == 3);
  CHECK(clip.notes[2].key == 68);
  CHECK(selection.numbers(clip) == Numbers{2, 3});

  // Their ends a half beat longer, then both removed.
  drag.press(view, track, clip, selection, beatX(view, 10.5) - 2, keyY(view, 65), false,
             snapOf(0.5));
  drag.move(view, beatX(view, 11), keyY(view, 65));
  run(*drag.release(selection));
  CHECK(clipOf().notes[1].length == 1);
  CHECK(clipOf().notes[2].length == 1);
  run(daw_gui::noteRemoveLine(track, clip.id, selection.numbers(clipOf())));
  CHECK(clipOf().notes.size() == 2);
}

TEST_CASE("a note drag or a right-drag let go with a line keeps its preview, pending") {
  const auto view = roll();
  const ClipView clip = riff();
  daw_gui::NoteSelection selection;
  NoteDrag drag;

  // Note 3 moved 2.5 beats later and two keys up: let go, its preview stays
  // while the move is pending, and nothing moves it, sends it again or cancels
  // it. The notes it acts on are those it was given at the press.
  drag.press(view, kTrack, clip, selection, beatX(view, 10.25), keyY(view, 67), false,
             snapOf(0.5));
  CHECK(drag.pressed());
  drag.move(view, beatX(view, 12.95), keyY(view, 69));
  CHECK(drag.release(selection) == "note move #7 #9 3 4:1.5 69");
  CHECK(drag.pending());
  CHECK_FALSE(drag.pressed());
  CHECK(drag.kind() == NoteDrag::Kind::Move);
  CHECK(drag.dragging());
  CHECK(drag.beats() == 2.5);
  CHECK(drag.keys() == 2);
  CHECK(drag.takes(clip.notes[2]));
  CHECK_FALSE(drag.takes(clip.notes[1]));
  CHECK(drag.numbers() == Numbers{3});
  drag.move(view, beatX(view, 15), keyY(view, 60));
  CHECK(drag.beats() == 2.5);
  CHECK_FALSE(drag.release(selection));
  drag.cancel();
  CHECK(drag.pending());
  drag.settle();
  CHECK_FALSE(drag.pending());
  CHECK(drag.kind() == NoteDrag::Kind::None);
  CHECK_FALSE(drag.takes(clip.notes[2]));

  // A click on empty grid draws a note: it is pending, though never dragged.
  drag.press(view, kTrack, clip, selection, beatX(view, 13.1), keyY(view, 62), false,
             snapOf(0.5));
  CHECK(drag.release(selection) == "note add #7 #9 4:2 0.5 62");
  CHECK(drag.pending());
  CHECK(drag.kind() == NoteDrag::Kind::Draw);
  CHECK(drag.start() == 13);
  drag.settle();

  // A click on a note selects it and sends nothing: it ends at once. Held, a
  // drag does not settle.
  drag.press(view, kTrack, clip, selection, beatX(view, 10.25), keyY(view, 67), false,
             snapOf(0.5));
  drag.settle();
  CHECK(drag.pressed());
  CHECK_FALSE(drag.release(selection));
  CHECK_FALSE(drag.pending());
  CHECK(drag.kind() == NoteDrag::Kind::None);

  // A right-drag: the notes it took stay taken while their removal is pending.
  daw_gui::NoteErase erase;
  erase.press(view, kTrack, clip, beatX(view, 8.2), keyY(view, 60));
  erase.move(view, beatX(view, 8.2), keyY(view, 72));
  erase.move(view, beatX(view, 14), keyY(view, 72));
  CHECK(erase.release() == "note remove #7 #9 1,4");
  CHECK(erase.pending());
  CHECK_FALSE(erase.active());
  CHECK(erase.takes(clip.notes[0]));
  CHECK(erase.takes(clip.notes[3]));
  erase.move(view, beatX(view, 10), keyY(view, 64));
  CHECK_FALSE(erase.takes(clip.notes[1]));
  CHECK_FALSE(erase.release());
  erase.cancel();
  CHECK(erase.pending());
  erase.settle();
  CHECK_FALSE(erase.pending());
  CHECK_FALSE(erase.takes(clip.notes[0]));
  // Nothing taken: it ends at once.
  erase.press(view, kTrack, clip, beatX(view, 9.5), keyY(view, 65));
  erase.settle();
  CHECK(erase.active());
  CHECK_FALSE(erase.release());
  CHECK_FALSE(erase.pending());
}
