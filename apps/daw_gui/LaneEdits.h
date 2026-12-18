#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Layout.h"
#include "ViewData.h"

// A control's lane as plain C++, with no toolkit type: the lines a control's
// menu and a lane's gestures send, which lanes show under each track, how a
// lane's values lie up its row, where its points, its curves' handles and its
// line are drawn, the points selected, and the drag of a point, a new point or
// a curve's tension with its preview. A lane is named in its lines by its
// words: "#4 volume" for a track's control, or "tempo" for the tempo lane,
// which the same drawing and gestures serve. A drag in progress, the
// selection and which lanes are folded are where the user is looking and
// never reach the project; only a gesture's one line on release does.
namespace daw_gui {

// A lane by the track whose control it is, and the control's name as commands
// name it ("volume", "pan.mod1.depth"). The tempo lane has no track and is
// named "tempo".
struct LaneKey {
  modular::NodeId track = modular::kNoNode;
  std::string control;
  bool operator==(const LaneKey&) const = default;
};

// The lane's words in a line: "#4 volume", or "tempo".
std::string laneWords(const LaneKey& lane);

// The lane a key names in the view data, or none: a track's control's, or
// the tempo lane. The one place a lane is looked up.
const modular::daw::LaneView* laneOf(const modular::daw::ViewData& view,
                                     const LaneKey& lane);

// A segment's shape as a line writes it: "straight", "hold" or "curve".
const char* shapeName(modular::daw::LanePointView::Shape shape);

// The lines a lane's menu and its gestures send. A position is the timeline's,
// `bar:beat` to a thousandth; a value is a word valueWord() writes; points are
// named by their numbers, ascending, with runs as ranges ("1,3-5").
std::string laneAddLine(const LaneKey& lane);
std::string laneRemoveLine(const LaneKey& lane);
std::string laneEnableLine(const LaneKey& lane);
inline constexpr char kLaneEnableAllLine[] = "lane enable all";
std::string pointAddLine(const LaneKey& lane, double beat, const std::string& value,
                         const Bars& bars);
// Moves the points, the first by number to `beat` and, when given, `value`.
std::string pointMoveLine(const LaneKey& lane, const std::vector<std::size_t>& numbers,
                          double beat, const std::optional<std::string>& value,
                          const Bars& bars);
// A curve without a tension takes the session's default one.
std::string pointShapeLine(const LaneKey& lane, const std::vector<std::size_t>& numbers,
                           modular::daw::LanePointView::Shape shape,
                           std::optional<double> tension = std::nullopt);
std::string pointRemoveLine(const LaneKey& lane, const std::vector<std::size_t>& numbers);

// An item of a control's menu: its label, the line it sends, and whether it
// can be chosen; `menu` names the submenu it sits in, if any, such as the
// modulators' "Add controller" (ModulatorEdits.h).
struct ControlItem {
  std::string label;
  std::string line;
  bool enabled = true;
  std::string menu;
};
// The items of the menu of a control of the track, the same wherever it
// opens: on its fader or button in a track's header or the mixer, or from the
// track's header menu, which lists every control the view data lists. A
// control without a lane has "Add lane"; one with a lane has "Re-enable lane",
// which can be chosen while a hand overrides the lane, and "Remove lane". A
// control the DAW cannot read can take no lane.
std::vector<ControlItem> controlItems(modular::NodeId track,
                                      const modular::daw::ControlView& control);
// The lane's items of any lane's menu, a control's or the tempo's: "Add lane",
// which can be chosen when `canAdd`, while there is no `lane`; else "Re-enable
// lane" and "Remove lane".
std::vector<ControlItem> laneItems(const LaneKey& key, const modular::daw::LaneView* lane,
                                   bool canAdd);

// Whether a lane of the project is overridden, the tempo lane's included, so
// "Re-enable all" has one to enable.
bool anyOverridden(const modular::daw::ViewData& view);

// The controls' rows shown under each track (ArrangementView::laneRows): every
// control with a lane or an LFO, whose row draws the curve the LFO makes of it
// (LfoCurve.h), by the index of the control, in the order of the controls; none
// for a track whose id is in `folded`.
std::vector<std::vector<std::size_t>> shownLanes(const modular::daw::ViewData& view,
                                                 const std::set<modular::NodeId>& folded);

// How a lane's values lie up its row: `bottom` at its foot and `top` at its
// top, in a straight line between. Where `silence` is set, a value at or below
// the foot is silence, minus infinity; a flag's values are off, 0, at the foot
// and on, 1, at the top. A value the pointer gives is rounded to `step` and
// held to `low` and `high`.
struct LaneScale {
  double bottom = 0;
  double top = 1;
  bool silence = false;
  bool flag = false;
  double low = 0;
  double high = 1;
  double step = 0.01;
};

// A control's lane's scale, from its range in the view data: a volume in
// decibels from the faders' floor, silence, to its top; a flag off and on; any
// other control across its range, rounded to about a two-hundredth of it, or,
// for a control whose range has no sensible end, such as a modulator's depth,
// the same distance either side of 0, the most its points and hand-set value
// reach, at least 1, rounded up to 1, 2 or 5 of a power of ten.
LaneScale laneScale(const modular::daw::ControlView& control);

// Where a value lies up the row `row`, and the value at a height, rounded and
// held as the scale says. Points keep kLaneMarginPixels clear of the row's edges.
inline constexpr float kLaneMarginPixels = 4.0f;
float valueY(const LaneScale& scale, const Area& row, double value);
double valueAtY(const LaneScale& scale, const Area& row, float y);
// A value as a line writes it: "on" or "off" for a flag, "-inf" for silence,
// else the number to a thousandth: "-6.5".
std::string valueWord(const LaneScale& scale, double value);

// A lane as the window shows it: which lane, its points from the view data
// (or a preview), its scale, its row across the lanes, the time across it, and
// the grid a position snaps to, on the song's bars, which write its lines'
// positions.
struct ShownLane {
  LaneKey key;
  modular::daw::LaneView lane;
  LaneScale scale;
  Area row;
  Timeline timeline;
  Grid grid;
};

// A place on screen.
struct Spot {
  float x = 0;
  float y = 0;
};

// Where a point is drawn: at its beat, at its value's height.
Spot pointSpot(const ShownLane& lane, const modular::daw::LanePointView& point);
// A press within this many pixels of a point, or a curve's handle, takes it.
inline constexpr float kGrabPixels = 6.0f;
// The point under (x, y), by its index in the lane's points: the nearest
// within kGrabPixels across and up, the later on a tie; none elsewhere.
std::optional<std::size_t> pointAt(const ShownLane& lane, float x, float y);
// The point whose segment the beat lies in, by index: the last at or before
// the beat, with a point after it. None before the first point or from the
// last on.
std::optional<std::size_t> segmentAt(const modular::daw::LaneView& lane, double beat);
// The handle of the curve leaving the point: in the middle of its segment in
// time, at the curve's value there. None for a point leaving no curve.
std::optional<Spot> curveHandle(const ShownLane& lane, std::size_t point);
// The curve whose handle is under (x, y), by its point's index.
std::optional<std::size_t> handleAt(const ShownLane& lane, float x, float y);
// The lane's line across its row: a spot at each pixel from its left edge to
// its right, at the lane's value there (laneValueAt()), the line a lane's node
// plays.
std::vector<Spot> lanePath(const ShownLane& lane);

// The selected points of one lane. A point is kept by its beat and value,
// since its number changes with every edit.
class PointSelection {
public:
  void clear();
  bool empty() const { return marks_.empty(); }
  const LaneKey& lane() const { return lane_; }
  bool holds(const LaneKey& lane, const modular::daw::LanePointView& point) const;
  // The point alone.
  void only(const LaneKey& lane, const modular::daw::LanePointView& point);
  // Ctrl with a click: added to the selection of its lane, or taken out.
  void toggle(const LaneKey& lane, const modular::daw::LanePointView& point);
  // Points sent and not read yet, by their beats and values: selected alone.
  void onlyNew(const LaneKey& lane,
               const std::vector<modular::daw::LanePointView>& points);
  // The numbers of the selected points in the lane, ascending.
  std::vector<std::size_t> numbers(const modular::daw::LaneView& lane) const;
  // Forgets the points the lane no longer holds; all of them when it is gone.
  void keepOnly(const modular::daw::LaneView* lane);

private:
  struct Mark {
    double beat = 0;
    double value = 0;
  };
  static bool same(const Mark& mark, const modular::daw::LanePointView& point);
  bool marked(const modular::daw::LanePointView& point) const;
  LaneKey lane_;
  std::vector<Mark> marks_;
};

// A drag in a lane's row with the left button, from press to release:
// - on a curve's handle, bending the curve: its tension follows the pointer up
//   and down, so the handle goes where the pointer goes, from -1 to 1 by a
//   hundredth; letting go sends `point shape ... curve <tension>`;
// - on a point, moving the selected points, the point pressed selected alone
//   first unless it was selected: its beat follows the pointer, snapped to the
//   grid, and its value the pointer's height, and the others keep their
//   distance from it in beats and in value, as `point move` moves them.
//   Letting go sends one `point move`, or nothing when nothing moved; a press
//   and release closer than kDragPixels selects the point alone;
// - with the modifier on a point, selecting it or taking it out of the
//   selection, dragging nothing;
// - anywhere else in the row, with a double click, a new point at the grid
//   line nearest the pointer and the value at its height, which follows the
//   pointer while the second press is held; letting go sends `point add`
//   there. One click there leaves no point selected and drags nothing.
// `free` places a beat to a thousandth instead of on the grid. The drag keeps
// its preview after the release while its line is pending, as the others do.
class PointDrag {
public:
  enum class Kind { None, Add, Move, Tension };

  // `twice` is whether the press is a double click's second.
  void press(const ShownLane& lane, PointSelection& selection, float x, float y,
             bool modifier, bool free, bool twice = false);
  void move(float x, float y, bool free);
  // The button let go: the drag's one line, or nothing when it changed nothing.
  // The selection follows: a new point is selected, moved points stay
  // selected. With a line, the drag is pending: it keeps its preview, and
  // nothing moves it, until settle(). With none, it ends.
  std::optional<std::string> release(PointSelection& selection);
  // Escape: a drag held ends and sends nothing. One pending stays.
  void cancel() {
    if (!pending_) *this = PointDrag{};
  }
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends, so the view data shows.
  void settle() {
    if (pending_) *this = PointDrag{};
  }

  Kind kind() const { return kind_; }
  const LaneKey& lane() const { return shown_.key; }
  // Whether the button holds it.
  bool pressed() const { return kind_ != Kind::None && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  // Whether it changes the lane as it stands: a new point from the press, a
  // move or a bend once the pointer has moved kDragPixels, held or pending.
  bool shows() const { return kind_ == Kind::Add || dragging_; }
  // The preview: the lane's points as the line would leave them, numbered as
  // they would be then.
  const modular::daw::LaneView& preview() const { return preview_; }
  // Whether the preview's point is one the drag adds or moves.
  bool marks(const modular::daw::LanePointView& point) const;

private:
  void update(float x, float y, bool free);

  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  // Whether the pointer has gone kDragPixels up or down, so a move changes
  // values, and whether a move changes anything.
  bool vertical_ = false;
  bool changed_ = false;
  ShownLane shown_;
  modular::daw::LaneView preview_;
  // The points a move acts on, by index, ascending, and the one pressed.
  std::vector<std::size_t> moved_;
  std::size_t grabbed_ = 0;
  float pressX_ = 0, pressY_ = 0;
  // What the release sends: a move's lead beat and value word, a new point's
  // beat and value, a curve's tension.
  double beat_ = 0;
  double value_ = 0;
  std::optional<std::string> valueWord_;
  double tension_ = 0;
  std::vector<modular::daw::LanePointView> marks_;
};

} // namespace daw_gui
