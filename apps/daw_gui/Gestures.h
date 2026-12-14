#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "Arrangement.h"
#include "Signatures.h"
#include "ViewData.h"

// The arrangement's gestures as plain C++, with no toolkit type: what a press,
// a drag and a release, a dropped file or a finished form become as command
// lines, and the preview a drag shows meanwhile. A gesture names tracks and
// clips by id. A drag in progress is where the user is looking and never
// reaches the project; only its one line on release does.
namespace daw_gui {

// The grid the arrangement snaps to, the lines the ruler draws: a bar's own
// beats where the ruler draws them, kBeatLinePixels wide or more, and the bar
// lines alone in bars whose beats are narrower.
Grid gridOf(const Timeline& timeline, const Bars& bars);

// A word of a command line in double quotes, so its spaces stay in it. A
// quote cannot be written inside a word; one in `text` is left out.
std::string quotedWord(const std::string& text);

// The lines the gestures send. A preset is `program` or `bank:program`; an
// empty one is left out, so `track add` plays 0:0 and `track sound` keeps the
// track's preset. A position is written through the song's bars.
std::string trackAddLine(const std::string& name, const std::string& soundFont,
                         const std::string& preset);
std::string trackSoundLine(modular::NodeId track, const std::string& soundFont,
                           const std::string& preset);
std::string trackRenameLine(modular::NodeId track, const std::string& name);
std::string trackMoveLine(modular::NodeId track, std::size_t place);
std::string trackRemoveLine(modular::NodeId track);
std::string clipImportLine(modular::NodeId track, const std::string& midiFile,
                           double beat, const Bars& bars);
std::string clipMoveLine(modular::NodeId track, modular::NodeId clip, double beat,
                         const Bars& bars);
std::string clipRenameLine(modular::NodeId track, modular::NodeId clip,
                           const std::string& name);
// The rename of what a selection names: the clip when there is one, otherwise
// the track. Removing what is selected is Selection.h's line.
std::string renameLine(modular::NodeId track, modular::NodeId clip,
                       const std::string& name);

// The name a track added with this soundfont gets unless the user types one:
// the file's name without its folder and extension.
std::string nameFromFile(const std::string& file);

// The line a file dropped at (x, y) sends: `clip import` onto the track whose
// lane or clip is there, at the grid cell under the pointer. Nothing for a drop
// anywhere else.
std::optional<std::string> dropLine(const ArrangementView& view,
                                    const modular::daw::ViewData& data, float x,
                                    float y, const std::string& file);

// How far the pointer moves, in pixels, before a press becomes a drag. A press
// and release closer together than this is a click, which moves nothing.
inline constexpr float kDragPixels = 4.0f;

// A drag across the arrangement with the left button: a clip along its track,
// or a track's header up or down. It is given the arrangement and the view data
// as they stand at each event and keeps its own preview until the release, and
// after it while its line is pending (RulerPress has the same rule). It snaps
// to the bars of the view data read at the press.
class Drag {
public:
  enum class Kind { None, Clip, Header };

  // The button pressed at (x, y): on a clip it takes the clip, on a track's
  // header the track; anywhere else it takes nothing.
  void press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y);
  // The pointer moved with the button held. The clip's start follows it by
  // the beats moved, snapped to the grid; the track's place follows the row
  // under the pointer.
  void move(const ArrangementView& view, float x, float y);
  // The button let go: the drag's one line, or nothing when it moved nothing.
  // With a line, the drag is pending: it keeps its preview, and nothing moves
  // it, until settle(). With none, it ends.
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
  modular::NodeId track() const { return track_; }
  modular::NodeId clip() const { return clip_; }
  // The preview: where the clip would start, in beats, and the place, counted
  // from 1, the track would take.
  double start() const { return start_; }
  std::size_t place() const { return place_; }

private:
  Kind kind_ = Kind::None;
  bool dragging_ = false;
  bool pending_ = false;
  modular::NodeId track_ = modular::kNoNode;
  modular::NodeId clip_ = modular::kNoNode;
  float pressX_ = 0, pressY_ = 0;
  double grabBeat_ = 0;
  double fromStart_ = 0, start_ = 0;
  std::size_t fromPlace_ = 0, place_ = 0, tracks_ = 0;
  Bars bars_;
};

} // namespace daw_gui
