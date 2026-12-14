#pragma once

#include <optional>
#include <string>

#include "Console.h"
#include "ControllerLane.h"
#include "Layout.h"
#include "PianoRoll.h"
#include "ViewData.h"

// The controller lane's drawing code, under the piano roll: a bar with the list
// of controllers, and below it the strip where the one chosen is drawn on the
// roll's time, the pedal as on and off blocks and any other as values over
// time, beside a scale under the keyboard. It draws from the console's view
// data and changes the project only by lines handed to the console: a drag's
// one line on release, the right button's removal on release and Delete's
// removal of the selected items.
namespace daw_gui {

class ControllerLaneView {
public:
  explicit ControllerLaneView(Console& console) : console_(console) {}

  // Lays the piano roll out in `area` above the lane (placeRollAndLane).
  void place(RollView& roll, const Area& area, float line) {
    placeRollAndLane(roll, lane_, area, line);
  }
  // A clip shown anew, or none: nothing is selected or dragged, and the lane
  // shows the controller controllerToShow() picks for it. A clip that holds
  // controllers opens the lane, unless the user folded it by its arrow.
  void show(const modular::daw::ClipView& clip);
  // Draws the lane for the clip of the track, the playhead at `playhead` if
  // anywhere, its gestures on the roll's snap grid and its lines on that grid's
  // bars. The wheel over the strip moves the roll's time. Returns whether a
  // press on the strip began, so the notes selected give way to it.
  bool draw(RollView& roll, const modular::daw::TrackView& track,
            const modular::daw::ClipView& clip, std::optional<double> playhead,
            const Grid& grid);

  // Delete or Backspace: sends the removal of the selected items of the clip.
  // False, sending nothing, when none is selected.
  bool removeSelected(modular::NodeId track, const modular::daw::ClipView& clip);
  // A press elsewhere: no item is selected.
  void clearSelection() { selection_.clear(); }
  // The console has read the project after every line sent: a drag pending its
  // line ends.
  void settle() {
    drag_.settle();
    erase_.settle();
  }
  // Whether a press of either button on the strip is held.
  bool dragging() const { return drag_.pressed() || erase_.active(); }

  // Where the user is looking, as last drawn: the lane's frame, the controller
  // it shows and whether it is folded, the drag, the selection, and where the
  // list and the fold's arrow are.
  const ControllerLane& state() const { return lane_; }
  const ControllerDrag& drag() const { return drag_; }
  const ControllerErase& erase() const { return erase_; }
  const ControllerSelection& selection() const { return selection_; }
  const Area& chooser() const { return chooser_; }
  const Area& fold() const { return fold_; }

private:
  void choose(const std::string& controller);
  void drawBar(const modular::daw::ClipView& clip);
  bool pointer(RollView& roll, const modular::daw::TrackView& track,
               const modular::daw::ClipView& clip, const Grid& grid);
  void drawStrip(const RollView& roll, const modular::daw::ClipView& clip,
                 std::optional<double> playhead, const Bars& bars);
  void drawScale();
  // Sends the line unless one runs; returns whether it did.
  bool send(const std::string& line);

  Console& console_;
  ControllerLane lane_;
  ControllerSelection selection_;
  ControllerDrag drag_;
  ControllerErase erase_;
  Area chooser_;
  Area fold_;
  // Whether the user folded the lane by its arrow, so that a clip with
  // controllers does not open it again until the user does.
  bool foldedByHand_ = false;
};

} // namespace daw_gui
