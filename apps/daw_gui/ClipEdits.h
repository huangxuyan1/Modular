#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Signatures.h"
#include "ViewData.h"

// The arrangement's clip edits as plain C++, with no toolkit type: a new clip,
// a trim, a split and a copy, as the lines they send, and the drags that end in
// a trim or a copy with the preview they show meanwhile. As in Gestures.h, a
// line names tracks and clips by id, and a drag in progress is where the user
// is looking: only its one line on release reaches the project.
namespace daw_gui {

// One edge of a clip's window.
enum class Edge { Start, End };

// The lines, each position written through the song's bars. A copy's line
// names the track it goes to only when that is not the clip's own.
std::string clipNewLine(modular::NodeId track, double beat, const Bars& bars);
std::string clipTrimLine(modular::NodeId track, modular::NodeId clip, Edge edge,
                         double beat, const Bars& bars);
std::string clipSplitLine(modular::NodeId track, modular::NodeId clip, double beat,
                          const Bars& bars);
std::string clipCopyLine(modular::NodeId track, modular::NodeId clip, double beat,
                         modular::NodeId to, const Bars& bars);

// The clip of the track the ids name, or nothing when the view has no such
// clip.
const modular::daw::ClipView* findClip(const modular::daw::ViewData& data,
                                       modular::NodeId track, modular::NodeId clip);

// The line a double click at (x, y) sends: `clip new` on the track whose lane
// is there, at the grid cell under the pointer. Nothing on a clip or anywhere
// else.
std::optional<std::string> newClipLine(const ArrangementView& view,
                                       const modular::daw::ViewData& data, float x,
                                       float y);
// The split of the clip at `beat`, when that lies inside its window, after its
// start and before its end; nothing otherwise.
std::optional<std::string> splitLine(modular::NodeId track,
                                     const modular::daw::ClipView& clip, double beat,
                                     const Bars& bars);
// A copy of the clip on its own track, starting where the clip ends.
std::string duplicateLine(modular::NodeId track, const modular::daw::ClipView& clip,
                          const Bars& bars);

// How near to a clip's edge, in pixels inside it, a press takes the edge rather
// than the clip: at most a third of the clip's width, so the middle of a
// narrow clip still takes the clip.
inline constexpr float kEdgePixels = 5.0f;

// The edge under (x, y), of the clip hitTest() finds there. `track` indexes the
// view data's tracks and `clip` that track's clips.
struct EdgeHit {
  std::size_t track = 0;
  std::size_t clip = 0;
  Edge edge = Edge::Start;
};
std::optional<EdgeHit> edgeAt(const ArrangementView& view,
                              const modular::daw::ViewData& data, float x, float y);

// A drag that trims a clip by an edge, or copies it to another place. Like
// Drag, it becomes a drag once the pointer has moved kDragPixels, is given the
// arrangement as it stands at each event and keeps its own preview until the
// release, and after it while its line is pending. It snaps to the bars of
// the view data read at the press.
class ClipEdit {
public:
  enum class Kind { None, Trim, Copy };

  // The left button pressed at (x, y). With `copy`, the modifier held, a press
  // on a clip takes a copy of it; without, a press on a clip's edge takes the
  // edge. Anything else takes nothing. Returns whether it took the press.
  bool press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y, bool copy);
  // The pointer moved with the button held. A trimmed edge follows it by the
  // beats moved, snapped to the grid and kept where the clip allows: the start
  // edge from the grid line at or after where the content begins and before
  // the end, the end edge after the start. A copy's start follows it the same
  // way, and the track it goes to is the one under the pointer.
  void move(const ArrangementView& view, float x, float y);
  // The button let go: the drag's one line, or nothing when it changed
  // nothing. With a line, the drag is pending: it keeps its preview, and
  // nothing moves it, until settle(). With none, it ends.
  std::optional<std::string> release();
  // Escape: a drag held ends and sends nothing. One pending stays.
  void cancel();
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends, so the view data shows.
  void settle();

  Kind kind() const { return kind_; }
  // Whether the button holds it.
  bool pressed() const { return kind_ != Kind::None && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  // Whether the pointer has moved far enough to be dragging, held or pending.
  bool dragging() const { return dragging_; }
  // The clip, by its track's id and its own.
  modular::NodeId track() const { return track_; }
  modular::NodeId clip() const { return from_.id; }
  // The trimmed edge.
  Edge edge() const { return edge_; }
  // The track a copy would go to.
  modular::NodeId to() const { return to_; }
  // The preview: the clip as the drop would leave it, its window trimmed, or
  // the copy where it would start.
  const modular::daw::ClipView& preview() const { return preview_; }

private:
  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  Edge edge_ = Edge::Start;
  modular::NodeId track_ = modular::kNoNode;
  modular::NodeId to_ = modular::kNoNode;
  std::vector<modular::NodeId> tracks_;
  float pressX_ = 0, pressY_ = 0;
  double grabBeat_ = 0;
  modular::daw::ClipView from_, preview_;
  Bars bars_;
};

} // namespace daw_gui
