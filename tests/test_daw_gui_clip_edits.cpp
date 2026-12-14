#include "doctest.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "Arrangement.h"
#include "ClipEdits.h"
#include "Console.h"
#include "Gestures.h"
#include "Selection.h"
#include "Session.h"

#include "SoundFontTestFiles.h"

// The arrangement's clip edits as plain C++, with no toolkit: the lines a new
// clip, a trim, a split and a copy send, the trim and copy drags, and the
// selection of several clips with the box that gathers them. Part of
// daw_gui_core_tests, beside test_daw_gui_core.cpp.
namespace {

// The bars of a song in 4/4 alone, as a new project counts them.
const daw_gui::Bars kFourFour;

using modular::daw::ClipView;
using modular::daw::ViewData;
using Kind = daw_gui::ClipEdit::Kind;

ClipView window(modular::NodeId id, double start, double length, double offset = 0) {
  ClipView view;
  view.id = id;
  view.name = "riff";
  view.start = start;
  view.length = length;
  view.offset = offset;
  return view;
}

// Bass with a clip at beats 8 to 24, its content from beat 6; Keys with a clip
// at beats 18 to 24 and a narrow one, two pixels a beat wide at the start zoom
// being 24, at beats 30 to 30.25.
ViewData clips() {
  ViewData view;
  modular::daw::TrackView bass;
  bass.id = 8;
  bass.clips = {window(9, 8, 16, 2)};
  modular::daw::TrackView keys;
  keys.id = 12;
  keys.clips = {window(13, 18, 6), window(14, 30, 0.25)};
  view.tracks = {bass, keys};
  return view;
}

daw_gui::ArrangementView arrangement() {
  daw_gui::ArrangementView view;
  daw_gui::place(view, {0, 0, 4000, 400}, 20);
  return view;
}

float rowMiddle(const daw_gui::ArrangementView& view, std::size_t row) {
  const auto area = daw_gui::rowArea(view, row);
  return area.y + area.height / 2;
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

} // namespace

TEST_CASE("the clip edits' lines name tracks and clips by id") {
  CHECK(daw_gui::clipNewLine(8, 12, kFourFour) == "clip new #8 4:1");
  CHECK(daw_gui::clipTrimLine(8, 9, daw_gui::Edge::Start, 9, kFourFour) ==
        "clip trim #8 #9 start 3:2");
  CHECK(daw_gui::clipTrimLine(8, 9, daw_gui::Edge::End, 20, kFourFour) ==
        "clip trim #8 #9 end 6:1");
  CHECK(daw_gui::clipSplitLine(8, 9, 16, kFourFour) == "clip split #8 #9 5:1");
  CHECK(daw_gui::clipCopyLine(8, 9, 33, 8, kFourFour) == "clip copy #8 #9 9:2");
  CHECK(daw_gui::clipCopyLine(8, 9, 33, 12, kFourFour) == "clip copy #8 #9 9:2 #12");

  const ClipView clip = window(9, 8, 16, 2);
  CHECK(daw_gui::duplicateLine(8, clip, kFourFour) == "clip copy #8 #9 7:1");
  CHECK(daw_gui::splitLine(8, clip, 12, kFourFour) == "clip split #8 #9 4:1");
  // On an edge or outside the window, no split.
  for (const double beat : {8.0, 24.0, 4.0, 30.0})
    CHECK_FALSE(daw_gui::splitLine(8, clip, beat, kFourFour));
}

TEST_CASE("the clip edits' lines are commands the session takes") {
  const auto font = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-clip-edits-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
       ".sf2");
  {
    std::ofstream out(font, std::ios::binary);
    const auto bytes = toneFont();
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  }
  modular::daw::Session session(quietSession());
  session.run("track add Bass " + daw_gui::quotedWord(font.string()));
  std::error_code error;
  std::filesystem::remove(font, error);
  REQUIRE_FALSE(session.failed());
  const auto track = session.view().tracks.at(0).id;
  session.run(daw_gui::clipNewLine(track, 8, kFourFour));
  REQUIRE_FALSE(session.failed());
  auto clip = session.view().tracks[0].clips.at(0);
  CHECK(clip.start == 8);
  CHECK(clip.length == 16);

  session.run(daw_gui::clipTrimLine(track, clip.id, daw_gui::Edge::Start, 12, kFourFour));
  REQUIRE_FALSE(session.failed());
  session.run(daw_gui::clipTrimLine(track, clip.id, daw_gui::Edge::End, 20, kFourFour));
  REQUIRE_FALSE(session.failed());
  clip = session.view().tracks[0].clips.at(0);
  CHECK(clip.start == 12);
  CHECK(clip.length == 8);
  CHECK(clip.offset == 4);

  session.run(*daw_gui::splitLine(track, clip, 16, kFourFour));
  REQUIRE_FALSE(session.failed());
  session.run(
      daw_gui::duplicateLine(track, session.view().tracks[0].clips.at(1), kFourFour));
  REQUIRE_FALSE(session.failed());
  session.run(daw_gui::clipCopyLine(track, clip.id, 40, track, kFourFour));
  REQUIRE_FALSE(session.failed());
  const auto clips = session.view().tracks[0].clips;
  REQUIRE(clips.size() == 4);
  CHECK(clips[0].start == 12);
  CHECK(clips[0].length == 4);
  CHECK(clips[1].start == 16);
  CHECK(clips[2].start == 20);
  CHECK(clips[3].start == 40);
}

TEST_CASE("the console reads whether undo and redo have a step to take") {
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  CHECK_FALSE(console.canUndo());
  CHECK_FALSE(console.canRedo());
  console.send("tempo 90");
  CHECK(console.canUndo());
  CHECK_FALSE(console.canRedo());
  console.send("undo");
  CHECK_FALSE(console.canUndo());
  CHECK(console.canRedo());
  console.send("redo");
  CHECK(console.canUndo());
  CHECK_FALSE(console.canRedo());
  // A new project starts with an empty journal.
  console.send("new");
  console.send("new");
  CHECK_FALSE(console.canUndo());
}

TEST_CASE("a double click on an empty lane makes a clip at the grid cell there") {
  const auto data = clips();
  auto view = arrangement();
  const auto& timeline = view.timeline;
  const float bass = rowMiddle(view, 0);
  const float keys = rowMiddle(view, 1);
  CHECK(daw_gui::newClipLine(view, data, timeline.x(2.7), bass) == "clip new #8 1:3");
  CHECK(daw_gui::newClipLine(view, data, timeline.x(40.2), keys) == "clip new #12 11:1");
  view.timeline.pixelsPerBeat = 6;
  CHECK(daw_gui::newClipLine(view, data, timeline.x(43.9), keys) == "clip new #12 11:1");
  // On a clip, a header, the ruler or below the tracks: nothing.
  view.timeline.pixelsPerBeat = 24;
  CHECK_FALSE(daw_gui::newClipLine(view, data, timeline.x(10), bass));
  CHECK_FALSE(daw_gui::newClipLine(view, data, view.frame.headers.x + 1, bass));
  CHECK_FALSE(daw_gui::newClipLine(view, data, timeline.x(2), view.frame.ruler.y + 1));
  CHECK_FALSE(daw_gui::newClipLine(view, data, timeline.x(2), rowMiddle(view, 2)));
}

TEST_CASE("a press near a clip's edge takes the edge, and in its middle the clip") {
  const auto data = clips();
  const auto view = arrangement();
  const float bass = rowMiddle(view, 0);
  const float keys = rowMiddle(view, 1);
  const auto box = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  const float right = box.x + box.width;

  auto edge = daw_gui::edgeAt(view, data, box.x, bass);
  REQUIRE(edge);
  CHECK(edge->track == 0);
  CHECK(edge->clip == 0);
  CHECK(edge->edge == daw_gui::Edge::Start);
  CHECK(daw_gui::edgeAt(view, data, box.x + daw_gui::kEdgePixels - 1, bass));
  CHECK_FALSE(daw_gui::edgeAt(view, data, box.x + daw_gui::kEdgePixels + 1, bass));
  edge = daw_gui::edgeAt(view, data, right - 1, bass);
  REQUIRE(edge);
  CHECK(edge->edge == daw_gui::Edge::End);
  CHECK_FALSE(daw_gui::edgeAt(view, data, right - daw_gui::kEdgePixels - 1, bass));
  // Past the right edge is the lane.
  CHECK_FALSE(daw_gui::edgeAt(view, data, right, bass));

  // A clip six pixels wide: two pixels at each side are edges, the middle is
  // the clip.
  const auto narrow = daw_gui::clipArea(view, 1, data.tracks[1].clips[1]);
  REQUIRE(narrow.width == doctest::Approx(6));
  CHECK(daw_gui::edgeAt(view, data, narrow.x + 1, keys)->edge == daw_gui::Edge::Start);
  CHECK(daw_gui::edgeAt(view, data, narrow.x + 5, keys)->edge == daw_gui::Edge::End);
  CHECK_FALSE(daw_gui::edgeAt(view, data, narrow.x + 3, keys));
}

TEST_CASE("an edge dragged and let go sends one clip trim to the snapped edge") {
  const auto data = clips();
  auto view = arrangement();
  const auto& timeline = view.timeline;
  const float bass = rowMiddle(view, 0);
  const auto box = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  daw_gui::ClipEdit edit;

  // The right edge, at beat 24, dragged 3.4 beats left: 20.6 snaps to 21.
  REQUIRE(edit.press(view, data, box.x + box.width - 2, bass, false));
  CHECK(edit.kind() == Kind::Trim);
  CHECK(edit.edge() == daw_gui::Edge::End);
  CHECK(edit.track() == 8);
  CHECK(edit.clip() == 9);
  CHECK_FALSE(edit.dragging());
  edit.move(view, box.x + box.width - 2 - 3.4f * 24, bass + 5);
  CHECK(edit.dragging());
  CHECK(edit.preview().start == 8);
  CHECK(edit.preview().length == 13);
  CHECK(edit.preview().offset == 2);
  CHECK(edit.release() == "clip trim #8 #9 end 6:2");
  CHECK_FALSE(edit.pressed());
  CHECK_FALSE(edit.release());

  // The left edge, at beat 8, dragged 2.6 beats right: the window starts at
  // 11 and its offset grows by 3.
  REQUIRE(edit.press(view, data, box.x + 1, bass, false));
  CHECK(edit.edge() == daw_gui::Edge::Start);
  edit.move(view, box.x + 1 + 2.6f * 24, bass);
  CHECK(edit.preview().start == 11);
  CHECK(edit.preview().length == 13);
  CHECK(edit.preview().offset == 5);
  CHECK(edit.release() == "clip trim #8 #9 start 3:4");

  // The start edge goes no earlier than where the content begins, beat 6,
  // and stays before the end; the end edge stays after the start.
  edit.press(view, data, box.x + 1, bass, false);
  edit.move(view, timeline.x(-20), bass);
  CHECK(edit.preview().start == 6);
  CHECK(edit.preview().offset == 0);
  edit.move(view, timeline.x(60), bass);
  CHECK(edit.preview().start == 23);
  CHECK(edit.preview().length == 1);
  CHECK(edit.release() == "clip trim #8 #9 start 6:4");
  edit.press(view, data, box.x + box.width - 1, bass, false);
  edit.move(view, timeline.x(-20), bass);
  CHECK(edit.preview().length == 1);
  edit.move(view, timeline.x(70.2), bass);
  CHECK(edit.preview().length == 62);
  CHECK(edit.release() == "clip trim #8 #9 end 18:3");

  // Zoomed out, a bar's grid: the content's start, beat 6, is off it, so the
  // start edge goes no earlier than beat 8, where it is.
  view.timeline.pixelsPerBeat = 6;
  const auto small = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  edit.press(view, data, small.x + 1, bass, false);
  edit.move(view, timeline.x(-20), bass);
  CHECK(edit.preview().start == 8);
  CHECK_FALSE(edit.release());
  edit.press(view, data, small.x + 1, bass, false);
  edit.move(view, small.x + 1 + 9 * 6, bass);
  CHECK(edit.preview().start == 16);
  CHECK(edit.release() == "clip trim #8 #9 start 5:1");
}

TEST_CASE("a trim without a drag, back to the edge, or cancelled sends nothing") {
  const auto data = clips();
  const auto view = arrangement();
  const float bass = rowMiddle(view, 0);
  const auto box = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  const float x = box.x + box.width - 1;
  daw_gui::ClipEdit edit;

  edit.press(view, data, x, bass, false);
  edit.move(view, x - daw_gui::kDragPixels + 1, bass);
  CHECK_FALSE(edit.dragging());
  CHECK_FALSE(edit.release());

  edit.press(view, data, x, bass, false);
  edit.move(view, x - 100, bass);
  edit.move(view, x + 3, bass);
  CHECK(edit.dragging());
  CHECK_FALSE(edit.release());

  edit.press(view, data, x, bass, false);
  edit.move(view, x - 100, bass);
  edit.cancel();
  CHECK(edit.kind() == Kind::None);
  CHECK_FALSE(edit.release());

  // An edge off the grid never snaps against the pointer's way: the narrow
  // clip's end, at 30.25, dragged left cannot grow it to the line at 31.
  const float keys = rowMiddle(view, 1);
  const auto narrow = daw_gui::clipArea(view, 1, data.tracks[1].clips[1]);
  const float end = narrow.x + narrow.width - 1;
  REQUIRE(edit.press(view, data, end, keys, false));
  REQUIRE(edit.edge() == daw_gui::Edge::End);
  edit.move(view, end - daw_gui::kDragPixels - 1, keys);
  CHECK(edit.dragging());
  CHECK(edit.preview().length == 0.25);
  CHECK_FALSE(edit.release());

  // Not on an edge, without the copy modifier, the press is the move drag's.
  CHECK_FALSE(edit.press(view, data, box.x + 50, bass, false));
  CHECK(edit.kind() == Kind::None);
  CHECK_FALSE(edit.press(view, data, view.timeline.x(40), bass, false));
  CHECK_FALSE(edit.press(view, data, view.timeline.x(40), bass, true));
}

TEST_CASE("a clip dragged with the copy modifier sends one clip copy") {
  const auto data = clips();
  const auto view = arrangement();
  const auto& timeline = view.timeline;
  const float bass = rowMiddle(view, 0);
  const float keys = rowMiddle(view, 1);
  daw_gui::ClipEdit edit;

  // Grabbed at beat 12, moved 20.3 beats later on its own track: the copy
  // starts at 28.
  REQUIRE(edit.press(view, data, timeline.x(12), bass, true));
  CHECK(edit.kind() == Kind::Copy);
  CHECK(edit.track() == 8);
  CHECK(edit.clip() == 9);
  edit.move(view, timeline.x(32.3), bass);
  CHECK(edit.dragging());
  CHECK(edit.to() == 8);
  CHECK(edit.preview().start == 28);
  CHECK(edit.preview().length == 16);
  CHECK(edit.preview().offset == 2);
  CHECK(edit.release() == "clip copy #8 #9 8:1");

  // To another track, even at the same start; below the last track it is the
  // last one.
  edit.press(view, data, timeline.x(12), bass, true);
  edit.move(view, timeline.x(12), keys);
  CHECK(edit.dragging());
  CHECK(edit.to() == 12);
  CHECK(edit.preview().start == 8);
  edit.move(view, timeline.x(12), rowMiddle(view, 5));
  CHECK(edit.to() == 12);
  CHECK(edit.release() == "clip copy #8 #9 3:1 #12");

  // An edge with the modifier copies too; back where it began, nothing.
  const auto box = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  edit.press(view, data, box.x + 1, bass, true);
  CHECK(edit.kind() == Kind::Copy);
  edit.move(view, box.x + 60, bass);
  edit.move(view, box.x + 1, bass);
  CHECK_FALSE(edit.release());
}

// --- several clips selected ----------------------------------------------------

namespace {

using daw_gui::Pick;
using Picks = std::vector<Pick>;

} // namespace

TEST_CASE("Ctrl with a click adds a clip to the selection or takes it out") {
  daw_gui::ArrangementSelection selection;
  CHECK(selection.empty());
  CHECK_FALSE(selection.removeLine());

  // A track alone gives way to the first clip added.
  selection.trackAlone(8);
  CHECK(selection.removeLine() == "track remove #8");
  selection.toggle({8, 9});
  CHECK(selection.clips() == Picks{{8, 9}});
  CHECK(selection.current() == Pick{8, 9});
  selection.toggle({12, 14});
  selection.toggle({12, 13});
  CHECK(selection.clips() == Picks{{8, 9}, {12, 14}, {12, 13}});
  CHECK(selection.current() == Pick{12, 13});
  CHECK(selection.removeLine() == "clip remove #8 #9 #12 #14 #12 #13");

  // Taken out, the clip selected last before it is current again.
  selection.toggle({12, 13});
  CHECK(selection.current() == Pick{12, 14});
  selection.toggle({8, 9});
  CHECK(selection.clips() == Picks{{12, 14}});
  CHECK(selection.current() == Pick{12, 14});
  selection.toggle({12, 14});
  CHECK(selection.empty());
  CHECK(selection.clips().empty());

  // A click without Ctrl selects the clip alone, a header the track alone.
  selection.toggle({8, 9});
  selection.toggle({12, 13});
  selection.only({12, 14});
  CHECK(selection.clips() == Picks{{12, 14}});
  CHECK(selection.removeLine() == "clip remove #12 #14");
  selection.trackAlone(12);
  CHECK(selection.clips().empty());
  CHECK(selection.current() == Pick{12, modular::kNoNode});
}

TEST_CASE("a clip right-clicked keeps the selection it is in, or is selected alone") {
  daw_gui::ArrangementSelection selection;
  selection.only({8, 9});
  selection.toggle({12, 13});
  selection.rightClick({8, 9});
  CHECK(selection.clips() == Picks{{8, 9}, {12, 13}});
  CHECK(selection.removeLine() == "clip remove #8 #9 #12 #13");
  selection.rightClick({12, 14});
  CHECK(selection.clips() == Picks{{12, 14}});
  CHECK(selection.current() == Pick{12, 14});
  selection.trackAlone(8);
  selection.rightClick({8, 9});
  CHECK(selection.clips() == Picks{{8, 9}});
}

TEST_CASE("the selection forgets the clips and the track the view no longer holds") {
  auto data = clips();
  daw_gui::ArrangementSelection selection;
  selection.only({8, 9});
  selection.toggle({12, 13});
  selection.toggle({12, 14});
  // Clip 14 gone: 13, selected before it, is current.
  data.tracks[1].clips.pop_back();
  selection.keepOnly(data);
  CHECK(selection.clips() == Picks{{8, 9}, {12, 13}});
  CHECK(selection.current() == Pick{12, 13});
  // The Keys track gone, its clips go with it.
  data.tracks.pop_back();
  selection.keepOnly(data);
  CHECK(selection.clips() == Picks{{8, 9}});
  CHECK(selection.current() == Pick{8, 9});

  selection.trackAlone(8);
  selection.keepOnly(data);
  CHECK(selection.current() == Pick{8, modular::kNoNode});
  data.tracks.clear();
  selection.keepOnly(data);
  CHECK(selection.empty());
}

TEST_CASE("a box from empty lane space selects the clips it touches") {
  const auto data = clips();
  const auto view = arrangement();
  const auto& timeline = view.timeline;
  const float bass = rowMiddle(view, 0);
  const float keys = rowMiddle(view, 1);
  daw_gui::ArrangementSelection selection;
  selection.only({12, 14});
  daw_gui::ClipBox box;

  // Not on a clip, a header, the ruler or outside the lanes.
  CHECK_FALSE(box.press(view, data, timeline.x(12), bass, false));
  CHECK_FALSE(box.press(view, data, view.frame.headers.x + 4, bass, false));
  CHECK_FALSE(box.press(view, data, timeline.x(2), view.frame.ruler.y + 2, false));
  CHECK_FALSE(box.pressed());

  // From beat 2 on Bass down to beat 20 on Keys: Bass's clip and Keys's first,
  // not the narrow one at 30.
  REQUIRE(box.press(view, data, timeline.x(2), bass, false));
  CHECK(box.pressed());
  CHECK_FALSE(box.dragging());
  box.move(view, data, timeline.x(2) + 2, bass + 1);
  CHECK_FALSE(box.dragging());
  box.move(view, data, timeline.x(20), keys);
  CHECK(box.dragging());
  CHECK(box.touched() == Picks{{8, 9}, {12, 13}});
  const auto area = box.area(view);
  CHECK(area.x == doctest::Approx(timeline.x(2)));
  CHECK(area.width == doctest::Approx(timeline.x(20) - timeline.x(2)));
  CHECK(area.y == doctest::Approx(bass));
  CHECK(area.height == doctest::Approx(keys - bass));
  // Nothing is selected until the release, which replaces the selection.
  CHECK(selection.clips() == Picks{{12, 14}});
  box.release(selection);
  CHECK_FALSE(box.pressed());
  CHECK(selection.clips() == Picks{{8, 9}, {12, 13}});
  CHECK(selection.current() == Pick{12, 13});

  // Along one row only, right to left, and with `add` besides those selected:
  // the box's left edge at a clip's right edge does not touch it.
  REQUIRE(box.press(view, data, timeline.x(40), keys, true));
  box.move(view, data, timeline.x(24), keys);
  CHECK(box.touched() == Picks{{12, 14}});
  box.release(selection);
  CHECK(selection.clips() == Picks{{8, 9}, {12, 13}, {12, 14}});
  CHECK(selection.removeLine() == "clip remove #8 #9 #12 #13 #12 #14");

  // A click selects nothing more, and a cancelled box nothing at all.
  box.press(view, data, timeline.x(40), keys, false);
  box.release(selection);
  CHECK(selection.clips().size() == 3);
  box.press(view, data, timeline.x(40), keys, false);
  box.move(view, data, timeline.x(4), bass);
  CHECK(box.touched().size() == 3);
  box.cancel();
  box.release(selection);
  CHECK(selection.clips().size() == 3);
  // A box over nothing adds nothing, and without `add` leaves nothing
  // selected; with a track selected alone, one adding a clip replaces it.
  const auto emptyBox = [&](bool add) {
    box.press(view, data, timeline.x(40), keys, add);
    box.move(view, data, timeline.x(50), bass);
    box.release(selection);
  };
  emptyBox(true);
  CHECK(selection.clips().size() == 3);
  emptyBox(false);
  CHECK(selection.empty());
  selection.trackAlone(8);
  emptyBox(true);
  CHECK(selection.current() == Pick{8, modular::kNoNode});
  box.press(view, data, timeline.x(40), keys, true);
  box.move(view, data, timeline.x(24), keys);
  box.release(selection);
  CHECK(selection.clips() == Picks{{12, 14}});
  CHECK(selection.current() == Pick{12, 14});
}

TEST_CASE("a box keeps its corners on the song when the arrangement scrolls") {
  const auto data = clips();
  auto view = arrangement();
  daw_gui::ClipBox box;
  const float bass = rowMiddle(view, 0);
  REQUIRE(box.press(view, data, view.timeline.x(2), bass, false));
  box.move(view, data, view.timeline.x(6), bass + 20);
  daw_gui::scrollBy(view.timeline, 24);
  view.rowScroll = 10;
  const auto area = box.area(view);
  CHECK(area.x == doctest::Approx(view.timeline.x(2)));
  CHECK(area.x + area.width == doctest::Approx(view.timeline.x(6)));
  CHECK(area.y == doctest::Approx(bass - 10));
}

TEST_CASE("the line removing several clips is one command the session takes") {
  const auto font = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-selection-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) +
       ".sf2");
  {
    std::ofstream out(font, std::ios::binary);
    const auto bytes = toneFont();
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  }
  modular::daw::Session session(quietSession());
  session.run("track add Bass " + daw_gui::quotedWord(font.string()));
  session.run("track add Keys " + daw_gui::quotedWord(font.string()));
  std::error_code error;
  std::filesystem::remove(font, error);
  REQUIRE_FALSE(session.failed());
  const auto bass = session.view().tracks.at(0).id;
  const auto keys = session.view().tracks.at(1).id;
  for (const auto& line : {daw_gui::clipNewLine(bass, 0, kFourFour),
                           daw_gui::clipNewLine(bass, 16, kFourFour),
                           daw_gui::clipNewLine(keys, 0, kFourFour)}) {
    session.run(line);
    REQUIRE_FALSE(session.failed());
  }
  const auto before = session.run("view");
  const auto& view = session.view();
  const Picks picks{{bass, view.tracks[0].clips.at(1).id},
                    {keys, view.tracks[1].clips.at(0).id}};
  session.run(daw_gui::clipsRemoveLine(picks));
  REQUIRE_FALSE(session.failed());
  CHECK(session.view().tracks[0].clips.size() == 1);
  CHECK(session.view().tracks[1].clips.empty());
  session.run("undo");
  CHECK(session.run("view") == before);
}

TEST_CASE("a trim or a copy let go with a line keeps its preview, pending") {
  const auto data = clips();
  const auto view = arrangement();
  const auto& timeline = view.timeline;
  const float bass = rowMiddle(view, 0);
  const float keys = rowMiddle(view, 1);
  const auto box = daw_gui::clipArea(view, 0, data.tracks[0].clips[0]);
  daw_gui::ClipEdit edit;

  // The right edge trimmed to 21: let go, the preview stays while the trim is
  // pending, and nothing moves it, sends it again or cancels it.
  REQUIRE(edit.press(view, data, box.x + box.width - 2, bass, false));
  CHECK(edit.pressed());
  edit.move(view, box.x + box.width - 2 - 3.4f * 24, bass);
  CHECK(edit.release() == "clip trim #8 #9 end 6:2");
  CHECK(edit.pending());
  CHECK_FALSE(edit.pressed());
  CHECK(edit.kind() == Kind::Trim);
  CHECK(edit.dragging());
  CHECK(edit.preview().length == 13);
  edit.move(view, box.x + 10, bass);
  CHECK(edit.preview().length == 13);
  CHECK_FALSE(edit.release());
  edit.cancel();
  CHECK(edit.pending());
  edit.settle();
  CHECK_FALSE(edit.pending());
  CHECK(edit.kind() == Kind::None);

  // A copy to Keys at beat 28, likewise.
  REQUIRE(edit.press(view, data, timeline.x(12), bass, true));
  edit.move(view, timeline.x(32.3), keys);
  CHECK(edit.release() == "clip copy #8 #9 8:1 #12");
  CHECK(edit.pending());
  CHECK(edit.kind() == Kind::Copy);
  CHECK(edit.to() == 12);
  CHECK(edit.preview().start == 28);
  edit.settle();
  CHECK(edit.kind() == Kind::None);

  // Let go with no line, it ends at once; held, it does not settle.
  REQUIRE(edit.press(view, data, timeline.x(12), bass, true));
  edit.settle();
  CHECK(edit.pressed());
  CHECK_FALSE(edit.release());
  CHECK_FALSE(edit.pending());
  CHECK(edit.kind() == Kind::None);
}
