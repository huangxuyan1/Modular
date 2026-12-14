#pragma once

#include <optional>
#include <string>

#include "Console.h"
#include "ControllerLaneView.h"
#include "Layout.h"
#include "PianoRoll.h"
#include "ViewData.h"

// The piano roll's drawing code: the selected clip's notes on a grid of keys and
// beats, the keyboard down its side and a bar of its own above them with the
// snap, the selected notes' velocity and the count of the clip's other
// messages, and the controller lane under them (ControllerLaneView). It draws
// from the console's view data and changes the project only by lines handed to
// the console: a drag's one line on release, the right button's removal on
// release, a velocity typed, Delete's removal and the keyboard's audition.
namespace daw_gui {

class PianoRollView {
public:
  explicit PianoRollView(Console& console) : console_(console) {}

  // The pane, from the toolkit's cursor to the end of the space left, for the
  // clip `clip` of the track `track`; a hint when they name no clip. The
  // playhead is drawn at `playhead`, where the window shows it, if anywhere.
  void draw(modular::NodeId track, modular::NodeId clip,
            std::optional<double> playhead);

  // Delete or Backspace: sends the removal of the selected items in the
  // controller lane, or else of the selected notes of the clip shown. False,
  // sending nothing, when nothing is selected.
  bool removeSelected();
  // A click elsewhere: no note, and no item in the lane, is selected.
  void clearSelection() {
    selection_.clear();
    lane_.clearSelection();
  }
  // The console has read the project after every line sent: a drag pending
  // its line ends, and the notes show from the view data.
  void settle() {
    drag_.settle();
    erase_.settle();
    velocitySent_.reset();
    lane_.settle();
  }
  // Whether a press of either button on the grid, or on the lane, is held.
  bool dragging() const {
    return drag_.pressed() || erase_.active() || lane_.dragging();
  }
  // Whether notes, or items in the lane, are selected.
  bool anySelected() const { return !selection_.empty() || !lane_.selection().empty(); }

  // Where the user is looking, as last drawn: the geometry, the drag, the
  // selection and the snap, and where the bar's velocity field and snap
  // chooser are.
  const RollView& roll() const { return roll_; }
  const NoteDrag& drag() const { return drag_; }
  const NoteErase& erase() const { return erase_; }
  const NoteSelection& selection() const { return selection_; }
  const Snap& snap() const { return snap_; }
  const Area& velocityField() const { return velocityField_; }
  const Area& snapField() const { return snapField_; }
  // The controller lane under the grid.
  const ControllerLaneView& controllerLane() const { return lane_; }

private:
  void drawTopBar(const modular::daw::TrackView& track,
                  const modular::daw::ClipView& clip);
  void pointer(const modular::daw::TrackView& track, const modular::daw::ClipView& clip);
  void drawGrid(const modular::daw::ClipView& clip);
  void drawNotes(const modular::daw::ClipView& clip, std::optional<double> playhead);
  void drawKeyboard();
  // Sends the line unless one runs; returns whether it did.
  bool send(const std::string& line);

  Console& console_;
  RollView roll_;
  NoteSelection selection_;
  NoteDrag drag_;
  NoteErase erase_;
  Snap snap_ = kStartSnap;
  // The clip shown, by its track's id and its own; a new one is shown whole.
  modular::NodeId track_ = modular::kNoNode;
  modular::NodeId clip_ = modular::kNoNode;
  bool show_ = false;
  // The velocity as it is being typed, until Enter sends it.
  int velocity_ = 0;
  bool typingVelocity_ = false;
  // A velocity sent, shown in the field until the project has been read after
  // its line, as a drag's preview is.
  std::optional<int> velocitySent_;
  // The key held down on the keyboard, or -1.
  int heldKey_ = -1;
  Area velocityField_;
  Area snapField_;
  ControllerLaneView lane_{console_};
};

} // namespace daw_gui
