#pragma once

#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Layout.h"
#include "ViewData.h"

// What the user selected in the arrangement, as plain C++ with no toolkit type:
// nothing, a track alone, its header clicked, or one clip or several, gathered
// by Ctrl with a click or by a box drawn from empty lane space, and the one line
// Delete sends for them. Like scroll and zoom, the selection is where the user is
// looking and never reaches the project.
namespace daw_gui {

// A clip by its track's id and its own, or a track alone, with no clip.
struct Pick {
  modular::NodeId track = modular::kNoNode;
  modular::NodeId clip = modular::kNoNode;
  bool operator==(const Pick&) const = default;
};

// The line removing the clips, one or several, as one command and so one step
// of undo: "clip remove #8 #10 #12 #14".
std::string clipsRemoveLine(const std::vector<Pick>& clips);

class ArrangementSelection {
public:
  // The track selected alone, or the clip selected last: the clip the piano
  // roll shows and the clip edits act on. No track when nothing is selected.
  const Pick& current() const { return current_; }
  // Every clip selected, in the order selected; none for a track alone.
  const std::vector<Pick>& clips() const { return clips_; }
  bool empty() const { return current_.track == modular::kNoNode; }
  bool holds(const Pick& clip) const;

  void clear();
  // A header clicked: the track alone.
  void trackAlone(modular::NodeId track);
  // A clip clicked: the clip alone.
  void only(const Pick& clip);
  // Ctrl with a click on a clip: the clip is added, or taken out when it is
  // selected, and the clip selected last before it is current again. A track
  // selected alone gives way to the clip.
  void toggle(const Pick& clip);
  // A box let go: the clips it touched are selected alone, or, with `add`,
  // besides those selected; a box adding nothing changes nothing.
  void box(const std::vector<Pick>& clips, bool add);
  // A clip right-clicked: a clip of the selection keeps it, so the clip's
  // Remove takes every selected clip; any other clip is selected alone.
  void rightClick(const Pick& clip);
  // Forgets the tracks and clips the view no longer holds.
  void keepOnly(const modular::daw::ViewData& view);

  // Delete: one line removing every selected clip, or the track selected
  // alone; nothing when nothing is selected.
  std::optional<std::string> removeLine() const;

private:
  Pick current_;
  std::vector<Pick> clips_;
};

// The clips of the view's tracks whose boxes in the lanes `box` touches, track
// by track and each track's clips in its order. A clip's left edge is on it and
// its right edge is not, as hitTest() has it; a box no wider or taller than a
// line still touches what it crosses.
std::vector<Pick> clipsIn(const ArrangementView& view, const modular::daw::ViewData& data,
                          const Area& box);

// A box drawn with the left button from empty space in the lanes. Like Drag
// (Gestures.h), it is a box once the pointer has moved kDragPixels; a press and
// release closer together is a click, which selects nothing. Its corners are
// kept in beats and in the rows' own pixels, so they stay on the song when the
// arrangement scrolls; it is given the arrangement and the view data as they
// stand at each event.
class ClipBox {
public:
  // The button pressed at (x, y): in the lanes on no clip, it starts a box,
  // whose clips are added to the selection when `add` and replace it
  // otherwise; anywhere else it takes nothing. Returns whether it took the
  // press.
  bool press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y, bool add);
  // The pointer moved with the button held: the box's far corner follows it.
  void move(const ArrangementView& view, const modular::daw::ViewData& data, float x,
            float y);
  // The button let go: once a box, the clips it touched are selected. The box
  // ends either way.
  void release(ArrangementSelection& selection);
  // Escape: the box ends and selects nothing.
  void cancel() { *this = ClipBox{}; }

  bool pressed() const { return pressed_; }
  bool dragging() const { return dragging_; }
  // The preview: the box as it lies now, and the clips it touches.
  Area area(const ArrangementView& view) const;
  const std::vector<Pick>& touched() const { return touched_; }

private:
  bool pressed_ = false;
  bool dragging_ = false;
  bool add_ = false;
  float pressX_ = 0, pressY_ = 0;
  // The corners: beats across, and pixels down from the first row's top.
  double fromBeat_ = 0, toBeat_ = 0;
  float fromDown_ = 0, toDown_ = 0;
  std::vector<Pick> touched_;
};

} // namespace daw_gui
