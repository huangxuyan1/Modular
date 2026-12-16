#include "doctest.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "ControllerLane.h"
#include "PianoRoll.h"
#include "Session.h"
#include "SoundFontTestFiles.h"

// The controller lane under the piano roll as plain C++: its list, where it
// lies, values to pixels and back, what it draws of a controller's messages,
// the controller commands' lines and what a press, a drag and a release
// become. Part of daw_gui_core_tests.
namespace {

using Numbers = std::vector<std::size_t>;
using daw_gui::ControllerDrag;
using daw_gui::ControllerHit;
using daw_gui::ControllerItem;
using modular::daw::ClipView;
using modular::daw::ControllerView;

const daw_gui::Bars kFourFour;
// Bars of 6/8 from the song's start: each three beats, of six eighths.
const daw_gui::Bars kSixEight({{1, 0, 6, 8}});

// The snap's grid in 4/4 as the tests name it, in beats: a note's length, or
// none (0).
daw_gui::Grid snapOf(double beats) {
  if (beats == 0) return daw_gui::Grid::off(kFourFour);
  return daw_gui::Grid::notes(kFourFour, beats);
}

ControllerView message(const std::string& controller, std::size_t number, double beat,
                       int value, int channel = 1) {
  ControllerView view;
  view.controller = controller;
  view.number = number;
  view.beat = beat;
  view.value = value;
  view.channel = channel;
  return view;
}

// Clip #9 at beat 8, its window from beat 4 of its content, 8 beats long: its
// content begins at beat 4 of the timeline. Its pedal, in content beats, as
// the timeline has it: pressed at 8 and let go at 10, pressed at 13 and let
// go at 14.
ClipView pedalled() {
  ClipView clip;
  clip.id = 9;
  clip.number = 1;
  clip.name = "riff";
  clip.start = 8;
  clip.length = 8;
  clip.offset = 4;
  clip.controllers = {message("cc64", 1, 4, 127), message("cc64", 2, 6, 0),
                      message("cc64", 3, 9, 127), message("cc64", 4, 10, 0)};
  return clip;
}

// The same clip bent: at the timeline's beats 9, 11 and 12.
ClipView bent() {
  ClipView clip = pedalled();
  clip.controllers = {message("pitch-bend", 1, 5, 0), message("pitch-bend", 2, 7, 4096),
                      message("pitch-bend", 3, 8, -8192)};
  return clip;
}

// A piano roll 20 pixels a beat from beat 0, as the piano roll's tests have it,
// with the lane open under it: 800 by 500 pixels at (40, 30), lines 20 pixels
// tall. The lane takes five lines at the foot: its bar from y 430 to 450 and
// its strip from 450 to 530.
struct Lane {
  daw_gui::RollView roll;
  daw_gui::ControllerLane lane;

  explicit Lane(const std::string& controller = daw_gui::kPedal) {
    lane.controller = controller;
    lane.folded = false;
    daw_gui::placeRollAndLane(roll, lane, {40, 30, 800, 500}, 20);
    roll.timeline.pixelsPerBeat = 20;
    roll.timeline.scroll = 0;
  }
  float x(double beat) const { return roll.timeline.x(beat); }
  float y(double value) const { return lane.y(value); }
  // The strip's middle, where a press on a block's body lands.
  float middle() const { return lane.frame.strip.y + lane.frame.strip.height / 2; }
};

constexpr modular::NodeId kTrack = 7;

} // namespace

TEST_CASE("the lane lies at the piano roll's foot, lined up with its keyboard and grid") {
  Lane view;
  const auto& roll = view.roll.frame;
  const auto& lane = view.lane.frame;
  // The roll above keeps the layout it had in 400 pixels.
  CHECK(roll.ruler.y == 30);
  CHECK(roll.grid.y + roll.grid.height == 430);
  CHECK(lane.bar.x == 40);
  CHECK(lane.bar.y == 430);
  CHECK(lane.bar.width == 800);
  CHECK(lane.bar.height == 20);
  CHECK(lane.scale.x == roll.keyboard.x);
  CHECK(lane.scale.width == roll.keyboard.width);
  CHECK(lane.strip.x == roll.grid.x);
  CHECK(lane.strip.width == roll.grid.width);
  CHECK(lane.strip.y == 450);
  CHECK(lane.strip.y + lane.strip.height == 530);
  CHECK(lane.scale.y == lane.strip.y);
  CHECK(lane.scale.height == lane.strip.height);

  // Folded, as it starts, the lane is its bar alone.
  daw_gui::ControllerLane folded;
  CHECK(folded.folded);
  daw_gui::placeRollAndLane(view.roll, folded, {40, 30, 800, 500}, 20);
  CHECK(folded.frame.bar.y == 510);
  CHECK(folded.frame.bar.height == 20);
  CHECK(folded.frame.strip.height == 0);
  CHECK(folded.frame.scale.height == 0);
  CHECK(view.roll.frame.grid.y + view.roll.frame.grid.height == 510);

  // A short roll gives the lane at most two fifths of its height.
  daw_gui::placeRollAndLane(view.roll, view.lane, {0, 0, 600, 150}, 20);
  CHECK(view.lane.frame.bar.y == 90);
  CHECK(view.lane.frame.strip.y + view.lane.frame.strip.height == 150);
  CHECK(view.roll.frame.grid.y + view.roll.frame.grid.height == 90);
  // And no part of a tiny one has a negative size.
  daw_gui::placeRollAndLane(view.roll, view.lane, {0, 0, 10, 5}, 20);
  for (const auto* area : {&view.lane.frame.bar, &view.lane.frame.scale,
                           &view.lane.frame.strip, &view.roll.frame.grid}) {
    CHECK(area->width >= 0);
    CHECK(area->height >= 0);
  }
}

TEST_CASE("values lie up the strip, the least at its foot, and back") {
  Lane pedal;
  // The strip runs from y 450 to 530; values stand 4 pixels in from each end.
  CHECK(pedal.y(0) == 526);
  CHECK(pedal.y(127) == 454);
  CHECK(pedal.y(63.5) == doctest::Approx(490));
  CHECK(pedal.lane.value(526) == 0);
  CHECK(pedal.lane.value(454) == 127);
  CHECK(pedal.lane.value(490) == 64);
  // Beyond the ends, the controller's own ends.
  CHECK(pedal.lane.value(600) == 0);
  CHECK(pedal.lane.value(400) == 127);

  Lane bend("pitch-bend");
  CHECK(bend.y(-8192) == 526);
  CHECK(bend.y(8191) == 454);
  CHECK(bend.lane.value(526) == -8192);
  CHECK(bend.lane.value(454) == 8191);
  CHECK(bend.lane.value(400) == 8191);
  for (int value : {-8192, -1000, 0, 4096, 8191})
    CHECK(bend.lane.value(bend.y(value)) == value);
}

TEST_CASE("the pedal is drawn as blocks from each press to its release") {
  const auto items = daw_gui::controllerItems(pedalled(), "cc64");
  REQUIRE(items.size() == 2);
  CHECK(items[0].block);
  CHECK(items[0].numbers == Numbers{1, 2});
  CHECK(items[0].from == 8);
  CHECK(items[0].to == 10);
  CHECK(items[0].value == 127);
  CHECK_FALSE(items[0].open);
  CHECK(items[0].heard);
  CHECK(items[1].numbers == Numbers{3, 4});
  CHECK(items[1].from == 13);
  CHECK(items[1].to == 14);
  // Other controllers' messages are not drawn in the pedal's lane.
  CHECK(daw_gui::controllerItems(pedalled(), "cc1").empty());
}

TEST_CASE("a drag on an empty pedal strip draws one block: one controller add of its "
          "press and release") {
  Lane view;
  const ClipView clip = pedalled();
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // From the cell under the press, at beat 10.5, to the grid line nearest the
  // pointer, 12.5: bar 3 beat 3.5 to bar 4 beat 1.5.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(10.6), view.middle(),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::Draw);
  drag.move(view.roll, view.lane, view.x(11.4), view.middle());
  drag.move(view.roll, view.lane, view.x(12.4), view.y(10));
  CHECK(drag.beat() == 10.5);
  CHECK(drag.end() == 12.5);
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 3:3.5 127 4:1.5 0");
  CHECK(drag.pending());
  // The block drawn is selected: its press at beat 6.5 of the content.
  ControllerItem drawn;
  drawn.numbers = {3, 4};
  drawn.from = 10.5;
  drawn.block = true;
  CHECK(selection.holds(clip, drawn));
}

TEST_CASE("the list offers the clip's controllers and the seven the soundfont hears") {
  ClipView clip = pedalled();
  clip.controllers.push_back(message("cc91", 1, 5, 40));
  clip.controllers.push_back(message("pitch-bend", 1, 5, 100));
  std::vector<std::string> names;
  std::vector<std::string> labels;
  std::vector<std::size_t> counts;
  for (const auto& choice : daw_gui::controllerChoices(clip)) {
    names.push_back(choice.controller);
    labels.push_back(choice.label);
    counts.push_back(choice.count);
  }
  CHECK(names == std::vector<std::string>{"cc1", "cc7", "cc10", "cc11", "cc64", "cc91",
                                          "pitch-bend", "pressure"});
  CHECK(labels == std::vector<std::string>{"cc1 mod wheel", "cc7 volume", "cc10 pan",
                                           "cc11 expression", "cc64 sustain", "cc91",
                                           "pitch-bend", "pressure"});
  CHECK(counts == Numbers{0, 0, 0, 0, 4, 1, 1, 0});

  // A clip first shown shows the controller shown before if it holds it, or
  // holds none, and otherwise the first it holds.
  CHECK(daw_gui::controllerToShow(clip, "pitch-bend") == "pitch-bend");
  CHECK(daw_gui::controllerToShow(clip, "cc1") == "cc64");
  CHECK(daw_gui::controllerToShow(bent(), "cc64") == "pitch-bend");
  CHECK(daw_gui::controllerToShow(ClipView{}, "cc11") == "cc11");
}

TEST_CASE("a pedal's blocks: an open press, a half pedal and messages outside blocks") {
  ClipView clip = pedalled();
  // Content beats: a release with no press at 2, a half pedal at 11 to 13
  // (rising past the half and falling again) and a press at 14 never let go.
  clip.controllers = {message("cc64", 1, 2, 0),    message("cc64", 2, 11, 30),
                      message("cc64", 3, 11.5, 90), message("cc64", 4, 12, 127),
                      message("cc64", 5, 12.5, 40), message("cc64", 6, 13, 0),
                      message("cc64", 7, 14, 127)};
  const auto items = daw_gui::controllerItems(clip, "cc64");
  REQUIRE(items.size() == 5);
  // At timeline beats 6 and 15, points at their values.
  CHECK_FALSE(items[0].block);
  CHECK(items[0].numbers == Numbers{1});
  CHECK(items[0].from == 6);
  CHECK(items[0].value == 0);
  CHECK_FALSE(items[1].block);
  CHECK(items[1].value == 30);
  // From 90 up to 40 down: one block of three messages.
  CHECK(items[2].block);
  CHECK(items[2].numbers == Numbers{3, 4, 5});
  CHECK(items[2].from == 15.5);
  CHECK(items[2].to == 16.5);
  CHECK(items[2].value == 90);
  CHECK(items[3].numbers == Numbers{6});
  // Never let go: open, drawn to the end of the window, or from its press
  // when that is later.
  CHECK(items[4].block);
  CHECK(items[4].open);
  CHECK(items[4].from == 18);
  CHECK(items[4].to == 18);
  clip.length = 20;
  CHECK(daw_gui::controllerItems(clip, "cc64")[4].to == 28);
}

TEST_CASE("each channel's pedal makes blocks of its own") {
  ClipView clip = pedalled();
  clip.controllers = {message("cc64", 1, 5, 127, 1), message("cc64", 2, 6, 127, 2),
                      message("cc64", 3, 7, 0, 1), message("cc64", 4, 8, 0, 2)};
  const auto items = daw_gui::controllerItems(clip, "cc64");
  REQUIRE(items.size() == 2);
  CHECK(items[0].numbers == Numbers{1, 3});
  CHECK(items[0].channel == 1);
  CHECK(items[1].numbers == Numbers{2, 4});
  CHECK(items[1].channel == 2);
}

TEST_CASE("what the clip sends is drawn as heard, the value in force at its start too") {
  // The window plays content beats 4 to 12. Content beats: a press at 1 let go
  // at 2, a press at 3 let go at 5, a press at 12 (the window's end, which is
  // sent) let go at 13, and a press at 14.
  ClipView clip = pedalled();
  clip.controllers = {message("cc64", 1, 1, 127), message("cc64", 2, 2, 0),
                      message("cc64", 3, 3, 127), message("cc64", 4, 5, 0),
                      message("cc64", 5, 12, 127), message("cc64", 6, 13, 0),
                      message("cc64", 7, 14, 127)};
  auto items = daw_gui::controllerItems(clip, "cc64");
  REQUIRE(items.size() == 4);
  // Wholly before the window: not heard. Pressed before the window and held
  // into it: in force at its start, so heard.
  CHECK_FALSE(items[0].heard);
  CHECK(items[1].heard);
  CHECK(items[2].heard);
  CHECK_FALSE(items[3].heard);
  // Let go before the window: the release is what the clip's start hears, so
  // the block is not.
  clip.controllers[3].beat = 3.5;
  items = daw_gui::controllerItems(clip, "cc64");
  CHECK_FALSE(items[1].heard);

  // Values: the last before the window is heard at its start; the one before
  // it, and one after the window, are not.
  ClipView bend = bent();
  bend.controllers = {
      message("pitch-bend", 1, 1, 100), message("pitch-bend", 2, 3, 200),
      message("pitch-bend", 3, 4, 300), message("pitch-bend", 4, 13, 400)};
  std::vector<bool> heard;
  for (const auto& item : daw_gui::controllerItems(bend, "pitch-bend"))
    heard.push_back(item.heard);
  CHECK(heard == std::vector<bool>{false, true, true, false});
}

TEST_CASE("what is under the pointer: a point, a block, a block's edges or the strip") {
  Lane pedal;
  const auto items = daw_gui::controllerItems(pedalled(), "cc64");
  const auto hit = [&](float x, float y) {
    return daw_gui::hitControllerLane(pedal.roll, pedal.lane, items, x, y);
  };
  // Block 1 lies from beat 8 to beat 10.
  CHECK(hit(pedal.x(9), pedal.middle()).kind == ControllerHit::Kind::Item);
  CHECK(hit(pedal.x(9), pedal.middle()).item == 0);
  CHECK(hit(pedal.x(8) + 3, pedal.middle()).kind == ControllerHit::Kind::Start);
  CHECK(hit(pedal.x(10) - 3, pedal.middle()).kind == ControllerHit::Kind::End);
  CHECK(hit(pedal.x(13.5), pedal.middle()).item == 1);
  const auto empty = hit(pedal.x(11.5), pedal.y(100));
  CHECK(empty.kind == ControllerHit::Kind::Strip);
  CHECK(empty.beat == doctest::Approx(11.5));
  CHECK(empty.value == 100);
  // Above the strip, in the lane's bar, nothing.
  CHECK(hit(pedal.x(9), pedal.lane.frame.bar.y + 5).kind == ControllerHit::Kind::Nothing);

  // An open block has no end to take.
  ClipView open = pedalled();
  open.controllers.pop_back();
  const auto openItems = daw_gui::controllerItems(open, "cc64");
  CHECK(daw_gui::hitControllerLane(pedal.roll, pedal.lane, openItems,
                                   pedal.x(16) - 2, pedal.middle())
            .kind == ControllerHit::Kind::Item);

  // A point is hit within its square around its beat and value.
  Lane bend("pitch-bend");
  const auto points = daw_gui::controllerItems(bent(), "pitch-bend");
  const auto at = [&](float x, float y) {
    return daw_gui::hitControllerLane(bend.roll, bend.lane, points, x, y);
  };
  CHECK(at(bend.x(11) + 3, bend.y(4096) - 3).kind == ControllerHit::Kind::Item);
  CHECK(at(bend.x(11) + 3, bend.y(4096) - 3).item == 1);
  CHECK(at(bend.x(11) + 6, bend.y(4096)).kind == ControllerHit::Kind::Strip);
  CHECK(at(bend.x(12), bend.y(-8192)).item == 2);
}

TEST_CASE("the controller commands' lines name the track, the clip and the controller") {
  CHECK(daw_gui::controllerAddLine(7, 9, "cc64", {{8, 127}, {10.5, 0}}, kFourFour) ==
        "controller add #7 #9 cc64 3:1 127 3:3.5 0");
  CHECK(daw_gui::controllerAddLine(7, 9, "pitch-bend", {{0.1234, -100}}, kFourFour) ==
        "controller add #7 #9 pitch-bend 1:1.123 -100");
  CHECK(daw_gui::controllerMoveLine(7, 9, "cc64", {3, 1, 2, 5}, 12, std::nullopt,
                                    kFourFour) == "controller move #7 #9 cc64 1-3,5 4:1");
  CHECK(daw_gui::controllerMoveLine(7, 9, "cc1", {2}, 12.25, 64, kFourFour) ==
        "controller move #7 #9 cc1 2 4:1.25 64");
  // In 6/8 a position counts the bar's eighths: beat 8 is bar 3's fifth.
  CHECK(daw_gui::controllerAddLine(7, 9, "cc64", {{8, 127}, {10.5, 0}}, kSixEight) ==
        "controller add #7 #9 cc64 3:5 127 4:4 0");
  CHECK(daw_gui::controllerMoveLine(7, 9, "cc1", {2}, 13.25, 64, kSixEight) ==
        "controller move #7 #9 cc1 2 5:3.5 64");
  CHECK(daw_gui::controllerRemoveLine(7, 9, "pressure", {4, 2}) ==
        "controller remove #7 #9 pressure 2,4");
}

TEST_CASE("a click on an empty pedal strip draws a block one grid step long, clear of "
          "the blocks around it") {
  Lane view;
  const ClipView clip = pedalled();
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11.2), view.middle(),
             false, snapOf(0.5));
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 3:4 127 3:4.5 0");
  drag.settle();

  // Stretched past the next block, it stops a thousandth short of its press,
  // which a release on its beat would follow and let go.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11.2), view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(15.6), view.middle());
  CHECK(drag.end() == doctest::Approx(12.999));
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 3:4 127 4:1.999 0");
  drag.settle();

  // With the snap off, from just after the last release, to the thousandth.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(10.3), view.middle(),
             false, snapOf(0));
  drag.move(view.roll, view.lane, view.x(10.9), view.middle());
  CHECK(drag.beat() == doctest::Approx(10.3));
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 3:3.3 127 3:3.9 0");
  drag.settle();

  // Before the clip's content begins, at beat 4, nothing is drawn.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(3.5), view.middle(),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::None);
  CHECK_FALSE(drag.release(selection));
}

TEST_CASE("a pedal block drawn in 6/8 on the beat grid takes the eighth under the "
          "pointer and writes it in the bar's eighths") {
  Lane view;
  const ClipView clip = pedalled();
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // Beat 11.2 lies in bar 4 (from beat 9), in its fifth eighth, 11 to 11.5.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11.2), view.middle(),
             false, daw_gui::Grid::beats(kSixEight));
  CHECK(drag.beat() == doctest::Approx(11));
  CHECK(drag.end() == doctest::Approx(11.5));
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 4:5 127 4:6 0");
}

TEST_CASE("a pedal block dragged gives one controller move of its press and release") {
  Lane view;
  const ClipView clip = pedalled();
  const auto items = daw_gui::controllerItems(clip, "cc64");
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // Block 2, at beat 13, grabbed at 13.5 and let go at 15.6: to beat 15, bar 4
  // beat 4. Up and down moves no pedal message's value.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(13.5), view.middle(),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::Move);
  CHECK(drag.takes(items[1]));
  CHECK_FALSE(drag.takes(items[0]));
  drag.move(view.roll, view.lane, view.x(14.4), view.y(10));
  drag.move(view.roll, view.lane, view.x(15.6), view.y(120));
  CHECK(drag.beats() == 2);
  CHECK(drag.values() == 0);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 3-4 4:4");
  drag.settle();

  // Both blocks selected, the second taken with Ctrl, moved together: the line
  // names the first's new place. None goes before the content's start.
  selection.only(clip, items[0]);
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(13.5), view.middle(),
             true, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::None);
  CHECK(selection.numbers(clip, items) == Numbers{1, 2, 3, 4});
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9), view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(1), view.middle());
  CHECK(drag.beats() == -4);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 1-4 2:1");
}

TEST_CASE("a pedal block's edge dragged moves its press or its release alone") {
  Lane view;
  const ClipView clip = pedalled();
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // Block 1's release, at 10, let go at 11: bar 3 beat 4.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(10) - 2, view.middle(),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::End);
  drag.move(view.roll, view.lane, view.x(11.1), view.middle());
  CHECK(drag.beat() == 11);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 2 3:4");
  drag.settle();

  // Past the next block's press, the release stops a thousandth short of it;
  // before its own press, a grid step after it.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(10) - 2, view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(16), view.middle());
  CHECK(drag.beat() == doctest::Approx(12.999));
  drag.move(view.roll, view.lane, view.x(2), view.middle());
  CHECK(drag.beat() == 8.5);
  drag.cancel();

  // Block 2's press, at 13, back to 12, then past block 1's release, where it
  // stops.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(13) + 2, view.middle(),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::Start);
  drag.move(view.roll, view.lane, view.x(12.1), view.middle());
  CHECK(drag.beat() == 12);
  drag.move(view.roll, view.lane, view.x(4), view.middle());
  CHECK(drag.beat() == 10);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 3 3:3");
  // The block follows the selection by its press.
  ControllerItem moved;
  moved.from = 10;
  CHECK(selection.holds(clip, moved));
  drag.settle();

  // An edge dragged back where it was sends nothing.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(13) + 2, view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(12), view.middle());
  drag.move(view.roll, view.lane, view.x(13.1), view.middle());
  CHECK_FALSE(drag.release(selection));
}

TEST_CASE("a pedal block keeps to its channel and stays between the items around it") {
  Lane view;
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // Channel 1 held from beat 5 to beat 12, channel 2 from 7 to 11: each
  // block's edges answer to its own channel alone.
  ClipView channels = pedalled();
  channels.controllers = {message("cc64", 1, 1, 127, 1), message("cc64", 2, 3, 127, 2),
                          message("cc64", 3, 7, 0, 2), message("cc64", 4, 8, 0, 1)};
  drag.press(view.roll, view.lane, kTrack, channels, selection, view.x(7) + 2,
             view.middle(), false, snapOf(0.5));
  REQUIRE(drag.kind() == ControllerDrag::Kind::Start);
  drag.move(view.roll, view.lane, view.x(5.1), view.middle());
  CHECK(drag.beat() == 5);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 2 2:2");
  drag.settle();
  drag.press(view.roll, view.lane, kTrack, channels, selection, view.x(12) - 2,
             view.middle(), false, snapOf(0.5));
  REQUIRE(drag.kind() == ControllerDrag::Kind::End);
  drag.move(view.roll, view.lane, view.x(12.6), view.middle());
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 4 4:1.5");
  drag.settle();

  // Block 2 dragged back onto block 1 stops at its release; block 1 dragged
  // on to block 2 stops a thousandth short of its press.
  const ClipView clip = pedalled();
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(13.5), view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(9.6), view.middle());
  CHECK(drag.beats() == -3);
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 3-4 3:3");
  drag.settle();
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9), view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(14), view.middle());
  CHECK(drag.beats() == doctest::Approx(2.999));
  CHECK(drag.release(selection) == "controller move #7 #9 cc64 1-2 3:3.999");
  drag.settle();

  // A release left between the blocks, at beat 12, stops a block drawn
  // before it.
  ClipView stray = pedalled();
  stray.controllers = {message("cc64", 1, 4, 127), message("cc64", 2, 6, 0),
                       message("cc64", 3, 8, 0), message("cc64", 4, 9, 127),
                       message("cc64", 5, 10, 0)};
  drag.press(view.roll, view.lane, kTrack, stray, selection, view.x(10.6), view.middle(),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(15), view.middle());
  CHECK(drag.release(selection) == "controller add #7 #9 cc64 3:3.5 127 4:1 0");
}

TEST_CASE("a block pressed and let go on one beat can still be taken") {
  Lane view;
  ClipView clip = pedalled();
  clip.controllers = {message("cc64", 1, 6, 127), message("cc64", 2, 6, 0)};
  const auto items = daw_gui::controllerItems(clip, "cc64");
  REQUIRE(items.size() == 1);
  CHECK(items[0].from == items[0].to);
  const auto area = daw_gui::itemArea(view.roll, view.lane, items[0]);
  CHECK(area.width == daw_gui::kLeastBlockPixels);
  // Its left half moves it and its right half takes its end, as a note's.
  const auto hit = [&](float x) {
    return daw_gui::hitControllerLane(view.roll, view.lane, items, x, view.middle()).kind;
  };
  CHECK(hit(view.x(10) + 1) == ControllerHit::Kind::Item);
  CHECK(hit(view.x(10) + 3) == ControllerHit::Kind::End);
}

TEST_CASE("one click on an empty strip of values adds nothing and selects nothing") {
  Lane view("pitch-bend");
  const ClipView clip = bent();
  daw_gui::ControllerSelection selection;
  selection.only(clip, daw_gui::controllerItems(clip, "pitch-bend")[0]);
  ControllerDrag drag;
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(14), view.y(0), false,
             snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::None);
  drag.move(view.roll, view.lane, view.x(15), view.y(4096));
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.empty());
}

TEST_CASE("a value is added by a double click, carried by a drag, and moved by one "
          "controller move on release") {
  Lane view("pitch-bend");
  const ClipView clip = bent();
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;

  // A double click at beat 9.9 on the value 0: a point on the grid line at 10.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9.9), view.y(0),
             false, snapOf(0.5), true);
  CHECK(drag.kind() == ControllerDrag::Kind::Add);
  CHECK(drag.release(selection) == "controller add #7 #9 pitch-bend 3:3 0");
  drag.settle();
  // Pressed, carried and let go at 14.2, up the strip.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9.9), view.y(0),
             false, snapOf(0.5), true);
  drag.move(view.roll, view.lane, view.x(14.2), view.y(8191));
  CHECK(drag.release(selection) == "controller add #7 #9 pitch-bend 4:3 8191");
  drag.settle();

  // Point 2, at beat 11 and 4096, dragged a beat later and down the strip.
  // Nothing is sent before the release; the line names its new place and value.
  const auto items = daw_gui::controllerItems(clip, "pitch-bend");
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11), view.y(4096),
             false, snapOf(0.5));
  CHECK(drag.kind() == ControllerDrag::Kind::Move);
  drag.move(view.roll, view.lane, view.x(11.5), view.y(2000));
  drag.move(view.roll, view.lane, view.x(12.1), view.y(0));
  CHECK(drag.beats() == 1);
  CHECK(drag.values() == -4096);
  CHECK(drag.release(selection) == "controller move #7 #9 pitch-bend 2 4:1 0");
  drag.settle();

  // Moved in time alone, it keeps its value; and no value goes past the
  // controller's: points 2 and 3 dragged down keep point 3 at the least.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11), view.y(4096),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(13), view.y(4096));
  CHECK(drag.release(selection) == "controller move #7 #9 pitch-bend 2 4:2");
  drag.settle();
  selection.only(clip, items[1]);
  selection.add(clip, items[2]);
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11), view.y(4096),
             false, snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(11), view.y(-8192));
  CHECK(drag.values() == 0);
  CHECK_FALSE(drag.release(selection));
}

TEST_CASE("a click on an item selects it alone and sends nothing; Escape cancels a "
          "drag") {
  Lane view("pitch-bend");
  const ClipView clip = bent();
  const auto items = daw_gui::controllerItems(clip, "pitch-bend");
  daw_gui::ControllerSelection selection;
  selection.only(clip, items[0]);
  selection.add(clip, items[2]);
  ControllerDrag drag;

  // Pressed on an unselected point: it alone is selected, even with no drag.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(11), view.y(4096),
             false, snapOf(0.5));
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.numbers(clip, items) == Numbers{2});
  // A press on a selected one, among others, and no drag: it alone.
  selection.add(clip, items[0]);
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9), view.y(0), false,
             snapOf(0.5));
  CHECK(selection.numbers(clip, items) == Numbers{1, 2});
  CHECK_FALSE(drag.release(selection));
  CHECK(selection.numbers(clip, items) == Numbers{1});

  // Escape: the drag ends and sends nothing.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(9), view.y(0), false,
             snapOf(0.5));
  drag.move(view.roll, view.lane, view.x(12), view.y(100));
  drag.cancel();
  CHECK_FALSE(drag.pressed());
  CHECK_FALSE(drag.release(selection));

  // An empty strip pressed clears the selection.
  drag.press(view.roll, view.lane, kTrack, clip, selection, view.x(14), view.y(0), false,
             snapOf(0.5));
  CHECK(selection.empty());
}

TEST_CASE("a right-click removes an item, a right-drag every item it passes over") {
  Lane view;
  const ClipView clip = pedalled();
  daw_gui::ControllerErase erase;

  // On block 2: one controller remove of its press and release.
  erase.press(view.roll, view.lane, kTrack, clip, view.x(13.5), view.middle());
  CHECK(erase.release() == "controller remove #7 #9 cc64 3-4");
  CHECK(erase.pending());
  erase.settle();
  // On empty strip: nothing.
  erase.press(view.roll, view.lane, kTrack, clip, view.x(11.5), view.middle());
  CHECK_FALSE(erase.release());
  CHECK_FALSE(erase.active());

  // From empty strip across both blocks in one move.
  erase.press(view.roll, view.lane, kTrack, clip, view.x(7), view.middle());
  erase.move(view.roll, view.lane, view.x(15), view.middle());
  CHECK(erase.release() == "controller remove #7 #9 cc64 1-4");
  erase.settle();
  // Cancelled, nothing.
  erase.press(view.roll, view.lane, kTrack, clip, view.x(9), view.middle());
  erase.cancel();
  CHECK_FALSE(erase.release());

  // Points, however fast the pointer passes over them.
  Lane bend("pitch-bend");
  const ClipView bentClip = bent();
  erase.press(bend.roll, bend.lane, kTrack, bentClip, bend.x(10.5), bend.y(8191));
  erase.move(bend.roll, bend.lane, bend.x(11), bend.y(4096));
  erase.move(bend.roll, bend.lane, bend.x(12), bend.y(-8192));
  CHECK(erase.release() == "controller remove #7 #9 pitch-bend 2-3");
}

TEST_CASE("the selection keeps items by what they are and forgets those gone") {
  const ClipView clip = pedalled();
  auto items = daw_gui::controllerItems(clip, "cc64");
  daw_gui::ControllerSelection selection;
  selection.only(clip, items[1]);
  CHECK(selection.numbers(clip, items) == Numbers{3, 4});
  // Block 1 removed: block 2's messages renumber, and it stays selected.
  ClipView after = clip;
  after.controllers = {message("cc64", 1, 9, 127), message("cc64", 2, 10, 0)};
  items = daw_gui::controllerItems(after, "cc64");
  CHECK(selection.numbers(after, items) == Numbers{1, 2});
  // Moved by a line just sent, it follows.
  selection.shift(1.5);
  after.controllers = {message("cc64", 1, 10.5, 127), message("cc64", 2, 11.5, 0)};
  items = daw_gui::controllerItems(after, "cc64");
  CHECK(selection.numbers(after, items) == Numbers{1, 2});
  // Gone, it is forgotten.
  after.controllers.clear();
  selection.keepOnly(after, daw_gui::controllerItems(after, "cc64"));
  CHECK(selection.empty());
}

namespace {

// A folder of the test's own, removed afterwards.
struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-lane-" + std::to_string(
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

// A made-up soundfont of one quiet tone.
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

// Each message of a controller of the clip: its content beat and value.
std::vector<std::pair<double, int>> messagesOf(const ClipView& clip,
                                               const std::string& controller) {
  std::vector<std::pair<double, int>> found;
  for (const auto& each : clip.controllers)
    if (each.controller == controller) found.push_back({each.beat, each.value});
  return found;
}

} // namespace

TEST_CASE("the lines the lane's gestures send draw, move and remove a clip's "
          "controllers in the session") {
  Folder folder;
  modular::daw::Session::Options quiet;
  quiet.device = {};
  modular::daw::Session session(quiet);
  const auto run = [&](const std::string& line) {
    const std::string reply = session.run(line);
    REQUIRE_MESSAGE(!session.failed(), line << " -> " << reply);
  };
  run("track add Keys \"" + toneFont(folder) + '"');
  // A clip of two bars from bar 3: its content begins at beat 8.
  run("clip new Keys 3 2 riff");
  const auto clipOf = [&] { return session.view().tracks.at(0).clips.at(0); };
  const auto track = session.view().tracks.at(0).id;
  Lane pedal;
  daw_gui::ControllerSelection selection;
  ControllerDrag drag;
  daw_gui::ControllerErase erase;

  // A press drawn from beat 9 to beat 11.
  drag.press(pedal.roll, pedal.lane, track, clipOf(), selection, pedal.x(9.1),
             pedal.middle(), false, snapOf(0.5));
  drag.move(pedal.roll, pedal.lane, pedal.x(10.9), pedal.middle());
  run(*drag.release(selection));
  drag.settle();
  using Messages = std::vector<std::pair<double, int>>;
  CHECK(messagesOf(clipOf(), "cc64") == Messages{{1, 127}, {3, 0}});

  // Moved a beat later, then its release dragged a beat later still.
  drag.press(pedal.roll, pedal.lane, track, clipOf(), selection, pedal.x(10),
             pedal.middle(), false, snapOf(0.5));
  drag.move(pedal.roll, pedal.lane, pedal.x(11.1), pedal.middle());
  run(*drag.release(selection));
  drag.settle();
  CHECK(messagesOf(clipOf(), "cc64") == Messages{{2, 127}, {4, 0}});
  drag.press(pedal.roll, pedal.lane, track, clipOf(), selection, pedal.x(12) - 2,
             pedal.middle(), false, snapOf(0.5));
  drag.move(pedal.roll, pedal.lane, pedal.x(13.1), pedal.middle());
  run(*drag.release(selection));
  drag.settle();
  CHECK(messagesOf(clipOf(), "cc64") == Messages{{2, 127}, {5, 0}});

  // A bend added at beat 10, then dragged to beat 11 and up.
  Lane bend("pitch-bend");
  drag.press(bend.roll, bend.lane, track, clipOf(), selection, bend.x(10), bend.y(1000),
             false, snapOf(0.5), true);
  run(*drag.release(selection));
  drag.settle();
  CHECK(messagesOf(clipOf(), "pitch-bend") == Messages{{2, 1000}});
  drag.press(bend.roll, bend.lane, track, clipOf(), selection, bend.x(10), bend.y(1000),
             false, snapOf(0.5));
  drag.move(bend.roll, bend.lane, bend.x(11), bend.y(3000));
  run(*drag.release(selection));
  drag.settle();
  CHECK(messagesOf(clipOf(), "pitch-bend") == Messages{{3, 3000}});

  // The pedal's block removed by the right button, and the removal undone.
  erase.press(pedal.roll, pedal.lane, track, clipOf(), pedal.x(11), pedal.middle());
  run(*erase.release());
  CHECK(messagesOf(clipOf(), "cc64").empty());
  run("undo");
  CHECK(messagesOf(clipOf(), "cc64") == Messages{{2, 127}, {5, 0}});

  // A press drawn up to the block after it ends just short of that block's
  // press, so both blocks stay whole.
  drag.press(pedal.roll, pedal.lane, track, clipOf(), selection, pedal.x(8.6),
             pedal.middle(), false, snapOf(0.5));
  drag.move(pedal.roll, pedal.lane, pedal.x(12), pedal.middle());
  run(*drag.release(selection));
  drag.settle();
  const auto items = daw_gui::controllerItems(clipOf(), "cc64");
  REQUIRE(items.size() == 2);
  CHECK(items[0].numbers == Numbers{1, 2});
  CHECK(items[0].to == doctest::Approx(9.999));
  CHECK(items[1].numbers == Numbers{3, 4});
  CHECK_FALSE(items[1].open);
}
