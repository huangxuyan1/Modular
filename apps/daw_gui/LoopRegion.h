#pragma once

#include <optional>
#include <string>

#include "Arrangement.h"
#include "Layout.h"
#include "ViewData.h"

// The loop on the ruler as plain C++, with no toolkit type: where the loop's
// range lies on the ruler, the lines the loop button and a drag across the
// ruler send, and the range a drag previews meanwhile. The range itself is the
// project's, read from the view data; a drag in progress is where the user is
// looking and never reaches the project until its one line on release.
namespace daw_gui {

// "loop 5:1 9:1 on": sets the range, from `start` up to, not including, `end`,
// and switches the loop on, in one step.
std::string loopRangeLine(double start, double end);
// "loop on" or "loop off".
std::string loopSwitchLine(bool on);

// The strip of the ruler from beat `start` to beat `end`. It may lie partly or
// wholly outside the ruler, as a clip may lie outside the lanes.
Area loopArea(const ArrangementView& view, double start, double end);

// A press on the ruler with the left button, and what it becomes: a click,
// pressed and let go within kDragPixels, seeks to the start of the beat under
// it; a drag sets the loop's range across the beats it covered and switches the
// loop on. It is given the arrangement as it stands at each event and keeps its
// own preview until the release.
class RulerDrag {
public:
  // The button pressed at (x, y): on the ruler it takes the beat there;
  // anywhere else it takes nothing.
  void press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y);
  // The pointer moved with the button held. Both ends of the range snap to the
  // nearest line of the grid the arrangement snaps to (gridOf), one where the
  // press was and one under the pointer, whichever way the pointer went.
  void move(const ArrangementView& view, float x, float y);
  // The button let go: a click's `seek`, a drag's `loop <start> <end> on`, or
  // nothing for a drag whose ends snapped to the same line. The press ends
  // either way.
  std::optional<std::string> release();
  // Escape: the press ends and sends nothing, not even a click's seek.
  void cancel();

  // Whether the ruler is pressed, and whether the pointer has moved far enough
  // to be dragging.
  bool pressed() const { return pressed_; }
  bool dragging() const { return dragging_; }
  // The preview while dragging: the range, in beats, start before end, or the
  // same line when the ends snapped together.
  double start() const { return start_; }
  double end() const { return end_; }

private:
  bool pressed_ = false;
  bool dragging_ = false;
  float pressX_ = 0, pressY_ = 0;
  double pressBeat_ = 0;
  double start_ = 0, end_ = 0;
};

} // namespace daw_gui
