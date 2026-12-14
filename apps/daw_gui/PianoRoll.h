#pragma once

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Layout.h"
#include "Signatures.h"
#include "ViewData.h"

// The piano roll as plain C++, with no toolkit type: keys and beats to pixels and
// back, what is under the pointer, the snap, the selected notes, and what a
// press, a drag and a release become as note commands, with the preview a drag
// shows meanwhile. Time runs on the song's bars, as in the arrangement; a note
// of a clip lies at the clip's start - offset + its start. A note is named by
// its number in the clip's view data, read when the drag began. Scroll, zoom,
// the snap, the selection and a drag in progress are where the user is looking
// and never reach the project; only a finished gesture's line does.
namespace daw_gui {

// MIDI's keys, 0 to 127; key 60 is middle C, "C4".
inline constexpr int kHighestKey = 127;
// How tall a key's row is, in pixels: the zoom's limits and where it starts.
inline constexpr float kFewestPixelsPerKey = 6.0f;
inline constexpr float kMostPixelsPerKey = 40.0f;
inline constexpr float kStartPixelsPerKey = 14.0f;

// The keys down the piano roll, the highest at the top: the top edge of key
// 127's row lies `scroll` rows above y `top`, and each row is `pixelsPerKey`
// tall.
struct KeyAxis {
  float top = 0;
  double scroll = 0;
  float pixelsPerKey = kStartPixelsPerKey;

  // The top edge of the key's row.
  float y(int key) const;
  // The key whose row holds y; it may lie outside 0 to 127.
  int key(float y) const;
};

// The piano roll's parts: the bar ruler along the top, the keyboard on the
// left below it and the grid of keys and beats beside it.
struct RollFrame {
  Area ruler;
  Area keyboard;
  Area grid;
};

struct RollView {
  RollFrame frame;
  Timeline timeline;
  KeyAxis keys;
};

// Lays the piano roll out in `area`, for text lines `line` tall. Scroll and
// zoom are kept, within their limits for the grid's new height.
void placeRoll(RollView& view, const Area& area, float line);
// Scrolls the keys by `pixels`, down (to lower keys) when positive, no further
// than key 127 at the top and key 0 at the foot.
void scrollKeys(RollView& view, float pixels);
// Zooms the keys by `factor`, keeping the key under y where it is, within the
// zoom's limits.
void zoomKeysAt(RollView& view, float y, float factor);
// The zoom buttons: each press zooms by this factor, or by its inverse, around
// the grid's middle, within the zoom's limits, time and keys apart.
inline constexpr float kZoomButtonFactor = 1.5f;
void zoomRollTime(RollView& view, float factor);
void zoomRollKeys(RollView& view, float factor);
// Shows the clip: its window across the grid's width, within the time zoom's
// limits, and its notes' keys, or middle C when it has none, in the middle.
void showClip(RollView& view, const modular::daw::ClipView& clip);

// Where the clip's content begins on the timeline, in beats.
double contentOrigin(const modular::daw::ClipView& clip);
// A note of the clip, on its key's row from its start, as long as its length.
Area noteArea(const RollView& view, const modular::daw::ClipView& clip,
              const modular::daw::NoteView& note);

// A press this many pixels or less from a note's right edge, and in the right
// half of the note, takes its end.
inline constexpr float kNoteEndPixels = 6.0f;

// What lies under a point. `beat` is the time and `key` the key under it on the
// grid; `key` is the key under it on the keyboard too. `note` indexes the
// clip's notes.
struct RollHit {
  enum class Kind { Nothing, Keyboard, Grid, Note, NoteEnd };
  Kind kind = Kind::Nothing;
  double beat = 0;
  int key = 0;
  std::size_t note = 0;
};
// Where notes overlap, the one later in the clip's list is hit.
RollHit hitRoll(const RollView& view, const modular::daw::ClipView& clip, float x,
                float y);

// The snap: none, a note's length, a bar's own beat or the bar, on the song's
// bars (Grid). A choice of the pane's own, and never in the project.
struct Snap {
  Grid::Kind kind = Grid::Kind::Notes;
  // A note's length in beats, for Notes.
  double length = 0.25;
  bool operator==(const Snap&) const = default;
};
struct SnapChoice {
  const char* name;
  Snap snap;
};
const std::vector<SnapChoice>& snapChoices();
// A sixteenth note.
inline constexpr Snap kStartSnap{Grid::Kind::Notes, 0.25};
// The grid the snap gives on the song's bars. With none, a position is the beat
// to a thousandth, which is as fine as a position is typed, and the shortest
// note a gesture makes is an eighth of a beat; with one, a grid step.
Grid snapGrid(const Snap& snap, const Bars& bars);

// "C4", "F#2": a key's name, middle C being C4.
std::string keyName(int key);
// Whether a key is a black key of the piano.
bool blackKey(int key);

// The name of each C whose row the keyboard shows, "C4", highest first, and
// the box it is drawn in: across the keyboard, its foot on the foot of the C's
// row and at least a line of text, `textHeight`, tall, so a C is named however
// short the keys are; an octave is always taller than a line, so no two meet.
struct KeyLabel {
  int key = 0;
  std::string text;
  Area box;
};
std::vector<KeyLabel> octaveLabels(const RollView& view, float textHeight);

// Note numbers as the note commands take them, ascending, with runs as ranges:
// "3", "1,4", "2-5", "1,3-5".
std::string noteNumbersText(std::vector<std::size_t> numbers);

// The lines the piano roll sends, naming the track and the clip by id. A
// position is the timeline's, written through the song's bars, and a length is
// in beats, both to a thousandth.
std::string noteAddLine(modular::NodeId track, modular::NodeId clip, double beat,
                        double length, int key, const Bars& bars);
std::string noteMoveLine(modular::NodeId track, modular::NodeId clip,
                         const std::vector<std::size_t>& numbers, double beat, int key,
                         const Bars& bars);
// Sets each note's length.
std::string noteResizeLine(modular::NodeId track, modular::NodeId clip,
                           const std::vector<std::size_t>& numbers, double length);
// Changes each note's length by `change`, "+0.5" or "-0.25".
std::string noteResizeByLine(modular::NodeId track, modular::NodeId clip,
                             const std::vector<std::size_t>& numbers, double change);
std::string noteVelocityLine(modular::NodeId track, modular::NodeId clip,
                             const std::vector<std::size_t>& numbers, int velocity);
std::string noteRemoveLine(modular::NodeId track, modular::NodeId clip,
                           const std::vector<std::size_t>& numbers);
std::string auditionLine(modular::NodeId track, int key);

// The selected notes of one clip. A note is kept by what it is, its start in
// the content, its key and its channel, since its number changes with every
// edit; no two notes of one key and channel start together.
class NoteSelection {
public:
  void clear() { marks_.clear(); }
  bool empty() const { return marks_.empty(); }
  bool holds(const modular::daw::NoteView& note) const;
  void add(const modular::daw::NoteView& note);
  void toggle(const modular::daw::NoteView& note);
  // The note alone.
  void only(const modular::daw::NoteView& note);
  // A note drawn and not read yet: it is selected alone.
  void onlyNew(double start, int key, int channel);
  // The selected notes moved by a command just sent.
  void shift(double beats, int keys);
  // The numbers of the selected notes in the clip, ascending.
  std::vector<std::size_t> numbers(const modular::daw::ClipView& clip) const;
  // Forgets what the clip no longer holds.
  void keepOnly(const modular::daw::ClipView& clip);

private:
  struct Mark {
    double start = 0;
    int key = 0;
    int channel = 1;
  };
  bool same(const Mark& mark, const modular::daw::NoteView& note) const;
  std::vector<Mark> marks_;
};

// A drag on the grid with the left button, from press to release:
// - on empty space, drawing a note: it starts at the grid cell under the
//   pointer on that key, a grid step long, and a drag stretches it along the
//   grid; a click draws the step alone;
// - on a note, moving the selected notes, the note pressed selected alone first
//   unless it was selected; its start follows the pointer, snapped, and its key
//   is the key under the pointer, and the others keep their distance from it;
// - on a note's end, resizing the selected notes the same way;
// - with the modifier (Ctrl) on empty space, a box that selects the notes it
//   touches besides those selected; on a note, the modifier selects it or
//   takes it out of the selection, and drags nothing.
// A press and release closer than kDragPixels on a note selects it alone. The
// drag is given the piano roll as it stands at each event, and keeps its
// preview after the release while its line is pending (RulerPress has the same
// rule). It snaps to the grid it is pressed with, whose bars write its line.
class NoteDrag {
public:
  enum class Kind { None, Draw, Move, Resize, Box };

  void press(const RollView& view, modular::NodeId track,
             const modular::daw::ClipView& clip, NoteSelection& selection, float x,
             float y, bool modifier, const Grid& grid);
  void move(const RollView& view, float x, float y);
  // The button let go: the drag's one line, or nothing when it changed
  // nothing. The selection follows: a drawn note is selected, moved notes stay
  // selected, a box adds what it touched. With a line, the drag is pending: it
  // keeps its preview, and nothing moves it, until settle(). With none, it
  // ends.
  std::optional<std::string> release(NoteSelection& selection);
  // Escape: a drag held ends and sends nothing. One pending stays.
  void cancel() {
    if (!pending_) *this = NoteDrag{};
  }
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends, so the view data shows.
  void settle() {
    if (pending_) *this = NoteDrag{};
  }

  Kind kind() const { return kind_; }
  // Whether the button holds it.
  bool pressed() const { return kind_ != Kind::None && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  // Whether the pointer has moved far enough to be dragging, held or pending.
  bool dragging() const { return dragging_; }
  // Whether a move or a resize acts on the note: one of the notes selected at
  // the press, by its number in the clip's view data then. Pending a move, the
  // selection already names the notes where they will be.
  bool takes(const modular::daw::NoteView& note) const;
  // The numbers of the notes a move or a resize acts on, ascending.
  const std::vector<std::size_t>& numbers() const { return numbers_; }
  modular::NodeId clip() const { return clip_.id; }
  // The preview. Draw: the note drawn, its start on the timeline, its length
  // and key. Move: the beats and keys the selected notes move by. Resize: the
  // change of their lengths. Box: its corners, in beats and keys.
  double start() const { return start_; }
  double length() const { return length_; }
  int key() const { return key_; }
  double beats() const { return beats_; }
  int keys() const { return keys_; }
  double change() const { return change_; }
  double boxFrom() const { return std::min(pressBeat_, beat_); }
  double boxTo() const { return std::max(pressBeat_, beat_); }
  int boxLow() const { return std::min(pressKey_, pointerKey_); }
  int boxHigh() const { return std::max(pressKey_, pointerKey_); }

private:
  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  modular::NodeId track_ = modular::kNoNode;
  modular::daw::ClipView clip_;
  // The notes the drag acts on, by number, and the one pressed, by index.
  std::vector<std::size_t> numbers_;
  std::size_t grabbed_ = 0;
  Grid grid_;
  float pressX_ = 0, pressY_ = 0;
  double pressBeat_ = 0, beat_ = 0;
  int pressKey_ = 0, pointerKey_ = 0;
  double start_ = 0, length_ = 0;
  int key_ = 0;
  double beats_ = 0;
  int keys_ = 0;
  double change_ = 0;
};

// A drag on the grid with the right button, removing notes as FL Studio does:
// a press on a note takes it, and the pointer then takes every note it passes
// over, on the grid, however fast it moves. Letting go sends one `note remove`
// of every note taken, one step of undo, or nothing when it took none, so a
// right-click on empty grid does nothing. Notes are named by their numbers in
// the clip's view data read at the press, and the drag is given the piano roll
// as it stands at each event. Let go with its line, it is pending, as a NoteDrag
// is, until settle().
class NoteErase {
public:
  void press(const RollView& view, modular::NodeId track,
             const modular::daw::ClipView& clip, float x, float y);
  void move(const RollView& view, float x, float y);
  // The button let go: the one line, or nothing. With the line, the drag is
  // pending, its notes still taken; with none, it ends.
  std::optional<std::string> release();
  // Escape: a drag held ends and removes nothing. One pending stays.
  void cancel() {
    if (!pending_) *this = NoteErase{};
  }
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends.
  void settle() {
    if (pending_) *this = NoteErase{};
  }

  // Whether the button holds it.
  bool active() const { return active_; }
  // Whether it was let go with its line not yet read back.
  bool pending() const { return pending_; }
  // The preview, held or pending: whether the note is taken, and the numbers
  // of those taken, ascending.
  bool takes(const modular::daw::NoteView& note) const;
  std::vector<std::size_t> numbers() const { return numbers_; }

private:
  void take(const modular::daw::NoteView& note);

  bool active_ = false;
  bool pending_ = false;
  modular::NodeId track_ = modular::kNoNode;
  modular::daw::ClipView clip_;
  std::vector<std::size_t> numbers_;
  float lastX_ = 0, lastY_ = 0;
};

// The notes a clip in the arrangement shows in miniature inside `box`: each
// note of its window that it plays, across the time it sounds there, its keys
// spread over the box's height from the clip's lowest to its highest.
std::vector<Area> miniatureNotes(const Timeline& timeline, const Area& box,
                                 const modular::daw::ClipView& clip);

} // namespace daw_gui
