#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Console.h"
#include "LaneEdits.h"
#include "ViewData.h"

struct ImDrawList;

// The lanes' drawing code: each control's lane in a row under its track, its
// header with the control's name and, while a hand overrides it, a way to
// re-enable it; its line and points drawn from the view data, dimmed while
// overridden; the row of a control with an LFO and no lane, its hand-set value
// along it; a track's fold button; the gestures on a lane's points; and the
// menus: a control's, wherever it opens, and a point's, which shapes the
// segment leaving it. It changes the project only by lines handed to the
// console, one a gesture.
namespace daw_gui {

// A lane's ground, line, curves' handles and points in its row, as `lane`
// holds them, or as the drag previews them while it changes this lane; the
// points selected, or moved or added by the drag, marked; all of it dimmed
// while `overridden`. The tempo lane is drawn the same way.
void drawLaneLine(ImDrawList* draw, const ShownLane& lane,
                  const PointSelection& selection, const PointDrag& drag,
                  bool overridden);

class LanesView {
public:
  explicit LanesView(Console& console) : console_(console) {}

  // Lays out the lanes under the tracks for this frame (ArrangementView::lanes):
  // every lane a track has, none for a track whose lanes are folded. It also
  // forgets selected points the view no longer holds, and the fold of a track
  // left with no row.
  void place(ArrangementView& arrangement);
  // Each track's fold button, in its header while it has a row to fold, and each
  // overridden lane's Re-enable, in its header; in the toolkit window the
  // arrangement is drawn in, before its own item, so the pointer finds them
  // first.
  void drawButtons(const ArrangementView& arrangement);
  // The controls' rows: a lane's header, line and points, a drag's preview in place
  // of what it changes; and a control's with no lane, its name, "no lane" and its
  // hand-set value, where its LFO's curve is drawn (ModulatorsView).
  void draw(ImDrawList* draw, const ArrangementView& arrangement);
  // The tempo lane under the signature lane, while the song has one, drawn as
  // a lane's row with its name, `tempo`, and the tempos at its top and foot
  // beside it; its Re-enable is among drawButtons()'s.
  void drawTempo(ImDrawList* draw, const ArrangementView& arrangement);

  // The left button pressed on a lane's row (Hit::Kind::Automation) or on the
  // tempo lane (TempoLane): a point, a curve's handle or a new point, as
  // PointDrag takes it. `modifier` (Ctrl) selects, `free` (Alt) places off the
  // grid, and `twice` is a double click's second press, which adds a point.
  // Nothing while a line runs.
  void press(const ArrangementView& arrangement, const Hit& hit, float x, float y,
             bool modifier, bool free, bool twice);
  // The same on a lane the caller shows, such as the tempo lane.
  void press(const ShownLane& lane, float x, float y, bool modifier, bool free,
             bool twice);
  void move(float x, float y, bool free);
  // Let go: the drag's line, if any, is sent.
  void release();
  // Escape during a drag.
  void cancel() { drag_.cancel(); }
  // The right button on a lane's row, or the tempo lane: on a point it removes
  // the point; on a segment it opens the point's menu; anywhere else, and on the
  // lane's header or the tempo lane's name, it opens its control's menu, as it
  // does anywhere on the row of a control with no lane.
  void rightClick(const ArrangementView& arrangement, const Hit& hit, float x, float y);
  // The same on a lane the caller shows.
  void rightClick(const ShownLane& lane, float x, float y);

  // Opens the control's menu, as its fader, its button or its lane's header do.
  // The tempo lane's key opens the tempo's menu (tempoItems()).
  void openControlMenu(const LaneKey& control);
  // The menus opened here, in the toolkit window where they were opened.
  void drawMenus();
  // Inside a track's header menu: every control the view data lists for it,
  // each opening the same items as its control's menu.
  void drawControlList(modular::NodeId track);

  // Whether points are selected, so Delete removes them.
  bool canDelete() const { return !selection_.empty(); }
  // Delete: one `point remove` of the points selected; whether it took them.
  bool removeSelected();
  // A press elsewhere leaves no point selected.
  void clearSelection() { selection_.clear(); }
  // The console has read the project after every line sent: a drag let go
  // shows the view data again.
  void settle() { drag_.settle(); }

  // Whether the button holds a drag in a lane.
  bool pressed() const { return drag_.pressed(); }
  const PointDrag& drag() const { return drag_; }
  const PointSelection& selection() const { return selection_; }
  // The tracks whose lanes are folded: where the user is looking, not saved.
  const std::set<modular::NodeId>& folded() const { return folded_; }

private:
  // The lane a hit is on: the tempo lane, or a track's lane by shownLane().
  std::optional<ShownLane> shownAt(const ArrangementView& arrangement,
                                   const Hit& hit) const;
  // A lane's header, line and points: its row's line and points clipped to
  // `visible`, its name and, while overridden, `overridden` in `header`.
  void drawLane(ImDrawList* draw, const ShownLane& shown, const Area& header,
                const Area& visible) const;
  // An overridden lane's Re-enable, along the foot of its row, while it lies
  // inside `visible`: the headers' column, or the tempo lane's name.
  void drawReenable(const ShownLane& shown, const Area& visible);
  // The lane in the `lane`th row under the track in `row`, as shown now.
  std::optional<ShownLane> shownLane(const ArrangementView& arrangement, std::size_t row,
                                     std::size_t lane) const;
  // The control whose row that is, lane or none, if the view still has it.
  const modular::daw::ControlView* rowControl(const ArrangementView& arrangement,
                                              std::size_t row, std::size_t lane) const;
  // The row of a control with no lane: its header and its hand-set value along
  // `strip`, clipped to `visible`.
  void drawControlRow(ImDrawList* draw, const modular::daw::ControlView& control,
                      const Area& strip, const Area& header, const Area& visible) const;
  // The items of the control's menu (controlItems()), each sending its line.
  void menuItems(const LaneKey& control);
  bool send(const std::string& line);

  Console& console_;
  PointDrag drag_;
  PointSelection selection_;
  std::set<modular::NodeId> folded_;
  // The control whose menu is open.
  LaneKey menuControl_;
  // The point whose menu is open: its lane, the point, the points the menu
  // shapes, and whether the lane is a flag's, which holds every segment.
  struct PointMenu {
    LaneKey lane;
    modular::daw::LanePointView point;
    std::vector<std::size_t> numbers;
    bool flag = false;
  };
  PointMenu pointMenu_;
};

} // namespace daw_gui
