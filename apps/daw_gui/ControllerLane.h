#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Layout.h"
#include "PianoRoll.h"
#include "ViewData.h"

// The controller lane under the piano roll as plain C++, with no toolkit type:
// which controllers its list offers, where it lies under the roll, values to
// pixels and back, what it draws of a controller's messages, what is under the
// pointer, and what a press, a drag and a release become as controller
// commands, with the preview a drag shows meanwhile. It shares the piano roll's
// time: a message of a clip lies at the clip's start - offset + its beat. A
// message is named by its number among its controller's messages in the clip's
// view data, read when the drag began. The controller shown, the selection and
// a drag in progress are where the user is looking and never reach the
// project; only a finished gesture's line does.
namespace daw_gui {

// The sustain pedal, drawn as on and off blocks; every other controller is
// drawn as values over time. A pedal message of kPedalOn or more presses it,
// one below lets it go, as the soundfont node hears it ("on from one half").
inline constexpr char kPedal[] = "cc64";
inline constexpr int kPedalOn = 64;
// A pedal block drawn by a drag: its press's value and its release's.
inline constexpr int kPressValue = 127;
inline constexpr int kReleaseValue = 0;

bool isPedal(const std::string& controller);
// The values a message of the controller holds, as the controller commands
// take them: 0 to 127, and -8192 to 8191 for the pitch bend.
int leastControllerValue(const std::string& controller);
int mostControllerValue(const std::string& controller);
// The controller's name with what the soundfont makes of it: "cc64 sustain",
// "cc1 mod wheel", "pitch-bend"; the name alone for any other.
std::string controllerLabel(const std::string& controller);

// An entry of the lane's list: a controller, its label and how many messages
// of it the clip holds.
struct ControllerChoice {
  std::string controller;
  std::string label;
  std::size_t count = 0;
};
// The list: every controller the clip holds a message of, and the seven the
// soundfont hears, held or not (cc1, cc7, cc10, cc11, cc64, pitch-bend and
// pressure), in the controllers' order: cc0 to cc127, pitch-bend, pressure.
std::vector<ControllerChoice> controllerChoices(const modular::daw::ClipView& clip);
// The controller a clip shows when it is first shown: `current` when the clip
// holds a message of it or holds no controller at all, otherwise the first the
// clip holds.
std::string controllerToShow(const modular::daw::ClipView& clip,
                             const std::string& current);

// How tall the lane is when open, in lines of text, its bar included, and the
// most of the piano roll's height it takes, open or folded.
inline constexpr float kControllerLaneLines = 5.0f;
inline constexpr float kControllerLaneShare = 0.4f;
// Values lie this many pixels in from the strip's top and foot, so a point at
// either end is drawn whole.
inline constexpr float kValueInset = 4.0f;

// The lane's parts, across the piano roll's foot: a bar a line of text tall
// with the list, and below it the scale, under the keyboard, and the strip,
// under the grid, where the messages lie on the roll's time.
struct ControllerLaneFrame {
  Area bar;
  Area scale;
  Area strip;
};

// The lane as the window shows it: its frame, the controller it shows, and
// whether it is folded to its bar, as it starts, so the piano roll keeps its
// height until the lane is asked for.
struct ControllerLane {
  ControllerLaneFrame frame;
  std::string controller = kPedal;
  bool folded = true;

  // The y of a value on the strip, the least at its foot and the most at its
  // top, kValueInset in.
  float y(double value) const;
  // The value under y, rounded, within the controller's values.
  int value(float y) const;
};

// Lays the piano roll out in `area` above the lane, which takes the foot:
// kControllerLaneLines lines of `line` pixels, or its bar's one line when it is
// folded, and at most kControllerLaneShare of the height. The lane's scale and
// strip line up with the keyboard and the grid above them; folded, they have
// no height.
void placeRollAndLane(RollView& roll, ControllerLane& lane, const Area& area,
                      float line);

// What the lane draws of the controller's messages in a clip: each message a
// point at its value, or, for the pedal, each press with the messages after
// it up to its release one block, and each message outside a block a point.
// `numbers` are the messages it holds, ascending; `from` is the timeline beat
// of its first and `value` that message's value. A block reaches `to`, its
// release's beat, or, `open` with none, the end of the clip's window (or its
// press, if later). `heard` is whether the clip sends any of its messages: one
// inside its window, its end included, or the last of its controller and
// channel before its window, which is in force at its start (the chase).
struct ControllerItem {
  std::vector<std::size_t> numbers;
  double from = 0;
  double to = 0;
  int value = 0;
  int channel = 1;
  bool block = false;
  bool open = false;
  bool heard = false;
};
// By their first message's number. A pedal's blocks follow its messages on
// each channel apart.
std::vector<ControllerItem> controllerItems(const modular::daw::ClipView& clip,
                                            const std::string& controller);

// Where an item lies on the strip: a point, a square kPointPixels wide around
// its beat and value; a block, from its beat to its end, the strip's height
// less the inset.
inline constexpr float kPointPixels = 9.0f;
// A block is drawn at least this wide, so one whose press and release share a
// beat can still be taken.
inline constexpr float kLeastBlockPixels = 4.0f;
Area itemArea(const RollView& roll, const ControllerLane& lane,
              const ControllerItem& item);

// A block narrower than this offers its end alone, as a note does.
inline constexpr float kStartBlockPixels = 3 * kNoteEndPixels;

// What lies under a point on the strip. `beat` and `value` are the time and
// the value under it; `item` indexes the items. A press within kNoteEndPixels
// of a block's edge, on that edge's half of the block, takes the edge: the
// end of a block with a release, or the start of one at least
// kStartBlockPixels wide.
struct ControllerHit {
  enum class Kind { Nothing, Strip, Item, Start, End };
  Kind kind = Kind::Nothing;
  double beat = 0;
  int value = 0;
  std::size_t item = 0;
};
// Points are hit before blocks, and of either, the later in the list first.
ControllerHit hitControllerLane(const RollView& roll, const ControllerLane& lane,
                                const std::vector<ControllerItem>& items, float x,
                                float y);

// The lines the lane sends, naming the track and the clip by id. A position is
// the timeline's, written in the song's bars as positionText() writes it;
// messages are named as notes are, "1,3-5".
std::string controllerAddLine(modular::NodeId track, modular::NodeId clip,
                              const std::string& controller,
                              const std::vector<std::pair<double, int>>& messages,
                              const Bars& bars);
std::string controllerMoveLine(modular::NodeId track, modular::NodeId clip,
                               const std::string& controller,
                               const std::vector<std::size_t>& numbers, double beat,
                               std::optional<int> value, const Bars& bars);
std::string controllerRemoveLine(modular::NodeId track, modular::NodeId clip,
                                 const std::string& controller,
                                 const std::vector<std::size_t>& numbers);

// The selected items of one controller of one clip. An item is kept by what it
// is, its first message's beat in the content and its channel, since numbers
// change with every edit.
class ControllerSelection {
public:
  void clear() { marks_.clear(); }
  bool empty() const { return marks_.empty(); }
  bool holds(const modular::daw::ClipView& clip, const ControllerItem& item) const;
  void add(const modular::daw::ClipView& clip, const ControllerItem& item);
  void toggle(const modular::daw::ClipView& clip, const ControllerItem& item);
  // The item alone.
  void only(const modular::daw::ClipView& clip, const ControllerItem& item);
  // An item drawn and not read yet, by its first message: selected alone.
  void onlyNew(double contentBeat, int channel);
  // The selected items moved by a command just sent.
  void shift(double beats);
  // The numbers of the messages the selected items hold, ascending.
  std::vector<std::size_t> numbers(const modular::daw::ClipView& clip,
                                   const std::vector<ControllerItem>& items) const;
  // Forgets what the items no longer hold.
  void keepOnly(const modular::daw::ClipView& clip,
                const std::vector<ControllerItem>& items);

private:
  struct Mark {
    double beat = 0;
    int channel = 1;
  };
  bool same(const Mark& mark, const modular::daw::ClipView& clip,
            const ControllerItem& item) const;
  std::vector<Mark> marks_;
};

// A drag on the strip with the left button, from press to release, on the grid
// given at the press, whose bars write its line:
// - on empty strip, for the pedal, drawing a block: its press at the grid cell
//   under the pointer, a drag stretching its release along the grid, a click
//   drawing one grid step; it stays clear of the blocks either side, its
//   release a thousandth short of the next press. For any
//   other controller, a double click adds a point at the grid line nearest the
//   pointer and the value under it, which a drag carries before its second
//   press (`twice`) is let go; one click only leaves nothing selected. Let go,
//   one `controller add`: a block's press and release, or the point;
// - on an item, moving the selected items, the item pressed selected alone
//   first unless it was selected; its beat follows the pointer, snapped, and
//   for values its value too, and the others keep their distance. A pedal's
//   items stay between the others of their channel, as a block drawn does.
//   Let go, one `controller move` of every message they hold;
// - on a block's start or end, moving its press or its release alone, kept
//   clear of its other end and of the blocks either side, as a block drawn
//   is: one `controller move`;
// - with the modifier (Ctrl) on an item, selecting it or taking it out of the
//   selection, dragging nothing.
// Nothing goes before the clip's content begins or outside the controller's
// values. A press and release closer than kDragPixels on an item selects it
// alone. The drag keeps its preview after the release while its line is
// pending, as NoteDrag does.
class ControllerDrag {
public:
  enum class Kind { None, Add, Draw, Move, Start, End };

  void press(const RollView& roll, const ControllerLane& lane, modular::NodeId track,
             const modular::daw::ClipView& clip, ControllerSelection& selection, float x,
             float y, bool modifier, const Grid& grid, bool twice = false);
  void move(const RollView& roll, const ControllerLane& lane, float x, float y);
  // The button let go: the drag's one line, or nothing when it changed
  // nothing. The selection follows: an item drawn is selected, moved items
  // stay selected. With a line, the drag is pending until settle(); with none,
  // it ends.
  std::optional<std::string> release(ControllerSelection& selection);
  // Escape: a drag held ends and sends nothing. One pending stays.
  void cancel() {
    if (!pending_) *this = ControllerDrag{};
  }
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends.
  void settle() {
    if (pending_) *this = ControllerDrag{};
  }

  Kind kind() const { return kind_; }
  // Whether the button holds it.
  bool pressed() const { return kind_ != Kind::None && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  // Whether the pointer has moved far enough to be dragging, held or pending.
  bool dragging() const { return dragging_; }
  // Whether a move, or a block's edge, acts on the item: one of the items
  // taken at the press, by its first message's number then.
  bool takes(const ControllerItem& item) const;
  // The preview. Add: the point's beat on the timeline and its value. Draw: the
  // block's beats on the timeline, `beat()` to `end()`. Move: the beats and
  // values the items move by. Start and End: the edge's beat on the timeline.
  double beat() const { return beat_; }
  double end() const { return end_; }
  int value() const { return value_; }
  double beats() const { return beats_; }
  int values() const { return values_; }

private:
  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  modular::NodeId track_ = modular::kNoNode;
  modular::daw::ClipView clip_;
  std::string controller_;
  double origin_ = 0;
  Grid grid_;
  // The items taken, and the one pressed, by index.
  std::vector<ControllerItem> items_;
  std::vector<std::size_t> taken_;
  std::size_t grabbed_ = 0;
  // The messages of the controller at the press, by number from 1.
  std::vector<std::pair<double, int>> messages_;
  // Where a block drawn or an edge moved must stay on its channel, on the
  // timeline: a press from the end of the item before, a release up to the
  // item after, a thousandth short of a block's press. And how far a move of
  // the pedal's items may go, in beats, and keep them between the others.
  double after_ = 0;
  double before_ = 0;
  double fewestBeats_ = 0;
  double mostBeats_ = 0;
  float pressX_ = 0, pressY_ = 0;
  double pressBeat_ = 0;
  int pressValue_ = 0;
  double beat_ = 0, end_ = 0;
  int value_ = 0;
  double beats_ = 0;
  int values_ = 0;
};

// A drag on the strip with the right button, removing items as the piano roll
// removes notes: a press on an item takes it, and the pointer then takes every
// item it passes over on the strip, however fast it moves. Letting go sends one
// `controller remove` of every message they hold, or nothing when it took
// none. Let go with its line, it is pending until settle().
class ControllerErase {
public:
  // The right button pressed at (x, y): it takes the item there, if any.
  void press(const RollView& roll, const ControllerLane& lane, modular::NodeId track,
             const modular::daw::ClipView& clip, float x, float y);
  // The pointer moved with the button held: every item it passed over is taken.
  void move(const RollView& roll, const ControllerLane& lane, float x, float y);
  // The button let go: the one line, or nothing. With the line, the drag is
  // pending, its items still taken; with none, it ends.
  std::optional<std::string> release();
  // Escape: a drag held ends and removes nothing. One pending stays.
  void cancel() {
    if (!pending_) *this = ControllerErase{};
  }
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends.
  void settle() {
    if (pending_) *this = ControllerErase{};
  }

  // Whether the button holds it.
  bool active() const { return active_; }
  // Whether it was let go with its line not yet read back.
  bool pending() const { return pending_; }
  // Whether the item is taken, held or pending.
  bool takes(const ControllerItem& item) const;

private:
  bool active_ = false;
  bool pending_ = false;
  modular::NodeId track_ = modular::kNoNode;
  modular::NodeId clip_ = modular::kNoNode;
  std::string controller_;
  std::vector<ControllerItem> items_;
  // The first message's number of each item taken.
  std::vector<std::size_t> taken_;
  float lastX_ = 0, lastY_ = 0;
};

} // namespace daw_gui
