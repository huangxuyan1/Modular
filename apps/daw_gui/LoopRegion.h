#pragma once

#include <optional>
#include <string>

#include "Arrangement.h"
#include "Layout.h"
#include "Signatures.h"
#include "ViewData.h"

// The ruler as plain C++, with no toolkit type: a press that moves the playhead,
// the loop's two handles, where the loop's range lies on the ruler and the lines
// they and the loop button send. The range and the switch are the project's,
// read from the view data; a press in progress is where the user is looking and
// never reaches the project until its one line on release.
namespace daw_gui {

// "loop 5:1 9:1": sets the range, from `start` up to, not including, `end`, and
// keeps the loop on or off as it was. The positions are written through the
// song's bars.
std::string loopRangeLine(double start, double end, const Bars& bars);
// "loop on" or "loop off": only the loop button sends these.
std::string loopSwitchLine(bool on);

// The shortest range `loop` takes, in beats.
inline constexpr double kShortestLoop = 1.0 / 16;
// A handle's grip reaches this many pixels either side of its end of the range.
inline constexpr float kHandlePixels = 8.0f;

// The loop the ruler shows: the view data's; for a transport that is a bare
// timer, the range `loop` gives it, beats 0 to 16 (bar 1 to bar 5 in 4/4),
// off; none without a single transport.
struct LoopRange {
  double start = 0;
  double end = 0;
  bool on = false;
};
std::optional<LoopRange> shownLoop(const modular::daw::ViewData& data);

// The part of the loop strip (ArrangementFrame::loopStrip) from beat `start`
// to beat `end`. It may lie partly or wholly outside the ruler, as a clip may
// lie outside the lanes.
Area loopArea(const ArrangementView& view, double start, double end);
// The grip of the handle at beat `beat`: kHandlePixels either side of it, the
// loop strip's height.
Area handleArea(const ArrangementView& view, double beat);

// Whether a press at (x, y) would take a loop handle (RulerPress).
bool handleAt(const ArrangementView& view, const modular::daw::ViewData& data, float x,
              float y);

// A press on the ruler with the left button, and what it takes:
// - in the loop strip within a handle's grip, that handle, the nearer of the
//   two: dragged, it follows the pointer, snapped to the grid the arrangement
//   snaps to (gridOf), never before bar 1 and never closer to the other end
//   than a grid step or kShortestLoop; let go, it sends one `loop <start>
//   <end>`, or nothing when it moved nothing or less than kDragPixels;
// - anywhere else on the ruler, the playhead: it is at the start of the bar's
//   own beat under the pointer at once and follows the pointer beat by beat;
//   let go, it sends one `seek` there.
// It is given the arrangement as it stands at each event and keeps its own
// preview until the release, and after it while its line is pending, so what it
// moved never shows at its old place before the line has run. It counts the
// bars of the view data read at the press.
class RulerPress {
public:
  enum class Kind { None, Playhead, LoopStart, LoopEnd };

  // The button pressed at (x, y): on the ruler it takes the playhead or a
  // handle; anywhere else it takes nothing.
  void press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y);
  void move(const ArrangementView& view, float x, float y);
  // The button let go: the playhead's `seek`, a handle's `loop` range or
  // nothing. With a line, the press is pending: it keeps its preview, and
  // nothing moves it, until settle(). With none, it ends.
  std::optional<std::string> release();
  // Escape: a press held ends and sends nothing. One pending stays.
  void cancel();
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending press ends, so the view data shows.
  void settle();

  Kind kind() const { return kind_; }
  // Whether the button holds it.
  bool pressed() const { return kind_ != Kind::None && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  bool holdsHandle() const {
    return pressed() && (kind_ == Kind::LoopStart || kind_ == Kind::LoopEnd);
  }
  // Whether a handle has moved far enough to be dragging, held or pending.
  bool dragging() const { return dragging_; }
  // The preview: the beat the playhead is drawn at while it is pressed, and the
  // range while a handle is.
  double playhead() const { return playhead_; }
  double start() const { return start_; }
  double end() const { return end_; }

private:
  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  float pressX_ = 0, pressY_ = 0;
  // How far the handle lay from the pointer when pressed, in beats.
  double grab_ = 0;
  double playhead_ = 0;
  double fromStart_ = 0, fromEnd_ = 0;
  double start_ = 0, end_ = 0;
  Bars bars_;
};

} // namespace daw_gui
