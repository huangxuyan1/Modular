#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Layout.h"
#include "ViewData.h"

// The arrangement's geometry as plain C++, with no toolkit type: where time and
// the tracks lie on screen, and what is under the pointer. Scroll and zoom are
// where the user is looking and never reach the project. All coordinates are
// pixels in the window, like Layout's.
namespace daw_gui {

// Four beats to a bar, as the DAW's views and commands count them.
inline constexpr double kBeatsPerBar = 4.0;

// How far the arrangement zooms, in pixels per beat, and where it starts.
inline constexpr float kFewestPixelsPerBeat = 2.0f;
inline constexpr float kMostPixelsPerBeat = 400.0f;
inline constexpr float kStartPixelsPerBeat = 24.0f;
// From this many pixels per beat the ruler draws a faint line for each beat.
inline constexpr float kBeatLinePixels = 16.0f;

// Time across the arrangement: the beat `scroll`, zero or later, lies at x
// `left`, and each beat is `pixelsPerBeat` wide.
struct Timeline {
  float left = 0;
  double scroll = 0;
  float pixelsPerBeat = kStartPixelsPerBeat;

  float x(double beat) const;
  double beat(float x) const;
};

// Zooms by `factor`, keeping the beat under `x` where it is, within the zoom
// limits. Beat 0 never moves right of the left edge.
void zoomAt(Timeline& timeline, float x, float factor);
// Scrolls by `pixels`, later in time when positive, never before beat 0.
void scrollBy(Timeline& timeline, float pixels);

// The arrangement's parts: the bar ruler along the top, the track headers on
// the left below it and the lanes, where clips lie, beside them. Each row, a
// track's or an unknown node's, is `rowHeight` tall. The loop strip is the top
// of the ruler, where the loop's handles are (LoopRegion.h); the bar numbers
// and the playhead's head are below it.
struct ArrangementFrame {
  Area ruler;
  Area loopStrip;
  Area headers;
  Area lanes;
  float rowHeight = 0;
};

// The arrangement as the window shows it: its frame, its time and how far its
// rows are scrolled down, in pixels. `laneRows` are the controls' lanes drawn
// under each track (LaneEdits.h), in the view data's order of tracks: for each, the
// indexes into its controls of those whose lanes show, a row each, `rowHeight`
// tall, under the track's own row. A track past its end shows none.
struct ArrangementView {
  ArrangementFrame frame;
  Timeline timeline;
  float rowScroll = 0;
  std::vector<std::vector<std::size_t>> laneRows;
};

// Lays the arrangement out in `area`, for text lines `line` tall, and puts time's
// left edge at the lanes'. Scroll and zoom are kept.
void place(ArrangementView& view, const Area& area, float line);

// Scrolls the rows by `pixels`, down when positive, within what `rows` rows
// and the lanes' rows under them need beyond the lanes' height.
void scrollRows(ArrangementView& view, float pixels, std::size_t rows);

// The row under y in the lanes or the headers, which share their rows; below
// zero above the first row. A lane's row counts as its track's.
long long rowAt(const ArrangementView& view, float y);

// The row's strip across the lanes, counting the tracks' rows first, then
// those of the nodes the DAW does not recognize, each below the lanes' rows
// above it. It may lie outside the lanes.
Area rowArea(const ArrangementView& view, std::size_t row);
// The strip across the lanes of a lane's row: the `lane`th shown under the
// track in that row (ArrangementView::laneRows). It may lie outside the lanes.
Area laneRowArea(const ArrangementView& view, std::size_t row, std::size_t lane);
// A clip of the track in that row: from its start, as long as its length.
Area clipArea(const ArrangementView& view, std::size_t row,
              const modular::daw::ClipView& clip);

// What lies under a point. `beat` is the time under it on the ruler and in a
// lane; `track` indexes the view data's tracks and `clip` that track's clips.
// A control's lane, in a row under its track, is `Automation` beside the
// headers and `AutomationHeader` in them; `control` indexes the track's
// controls and `laneRow` the lanes' rows under it.
struct Hit {
  enum class Kind { Nothing, Ruler, Header, Lane, Clip, Automation, AutomationHeader };
  Kind kind = Kind::Nothing;
  double beat = 0;
  std::size_t track = 0;
  std::size_t clip = 0;
  std::size_t control = 0;
  std::size_t laneRow = 0;
};

// Where clips overlap, the one later in the track's list, drawn on top, is hit.
// A clip's left edge is on it and its right edge is not.
Hit hitTest(const ArrangementView& view, const modular::daw::ViewData& data, float x,
            float y);

// A position as the DAW's commands take it: "3:2.5", bar and beat from 1, the
// beat to a thousandth.
std::string positionText(double beat);
// The transport bar's counter: bar, beat and sixteenth, each counted from 1,
// "2.2.4", playing or stopped. The sixteenth is the one the place is in,
// rounded down, once the place is rounded to a thousandth as positionText()
// rounds it.
std::string counterText(double beat);
// The counter's longest text up to bar 999.
inline constexpr char kLongestCounter[] = "999.4.4";
// The line a click on the ruler sends: a seek to the start of the beat under
// it, "seek 3:2"; never before the song's start.
std::string seekLine(double beat);
// A number in its shortest form: "128", "92.5".
std::string numberText(double value);

} // namespace daw_gui
