#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "Layout.h"
#include "Signatures.h"
#include "ViewData.h"

// The arrangement's geometry as plain C++, with no toolkit type: where time and
// the tracks lie on screen, and what is under the pointer. Scroll and zoom are
// where the user is looking and never reach the project. All coordinates are
// pixels in the window, like Layout's.
namespace daw_gui {

// How far the arrangement zooms, in pixels per beat, and where it starts.
inline constexpr float kFewestPixelsPerBeat = 2.0f;
inline constexpr float kMostPixelsPerBeat = 400.0f;
inline constexpr float kStartPixelsPerBeat = 24.0f;
// From this many pixels per beat of a bar's own the ruler draws a faint line
// for each.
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
// and the playhead's head are below it. The signature lane lies between the
// ruler and the lanes, under the ruler, where the time signatures are
// (SignatureLane.h); `signatureName` is the headers' column beside it.
struct ArrangementFrame {
  Area ruler;
  Area loopStrip;
  Area headers;
  Area lanes;
  float rowHeight = 0;
  Area signatureLane;
  Area signatureName;
  // The tempo lane, a row's height under the signature lane while the song has
  // one (TempoEdits.h), and none, no height, while it has none; `tempoName`
  // is the headers' column beside it.
  Area tempoLane;
  Area tempoName;
  // A modulator's row (ModulatorEdits.h) is this tall: one control and a gap.
  float modulatorHeight = 0;
};

// A modulator's row under its track: the index of its control among the
// track's controls, and of the modulator among the control's modulators.
struct ModulatorRow {
  std::size_t control = 0;
  std::size_t modulator = 0;
  bool operator==(const ModulatorRow&) const = default;
};

// The arrangement as the window shows it: its frame, its time and how far its
// rows are scrolled down, in pixels. `laneRows` are the controls' rows drawn
// under each track (LaneEdits.h), in the view data's order of tracks: for each, the
// indexes into its controls of those whose rows show, a lane's or the row of a
// control with an LFO and no lane, a row each, `rowHeight` tall, under the track's
// own row. A track past its end shows none.
// `modulatorRows` are the modulators' rows drawn under each track
// (ModulatorEdits.h), `modulatorHeight` tall: each under its control's lane,
// or where the lane would be when it has none, so the rows under a track run
// in the order of its controls, a control's lane before its modulators.
struct ArrangementView {
  ArrangementFrame frame;
  Timeline timeline;
  float rowScroll = 0;
  std::vector<std::vector<std::size_t>> laneRows;
  std::vector<std::vector<ModulatorRow>> modulatorRows;
};

// Lays the arrangement out in `area`, for text lines `line` tall, and puts time's
// left edge at the lanes'. Scroll and zoom are kept. With `tempoLane`, the song
// has a tempo lane, laid out under the signature lane above the tracks.
void place(ArrangementView& view, const Area& area, float line, bool tempoLane = false);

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
// The strip across the lanes of a modulator's row: the `modulator`th shown
// under the track in that row (ArrangementView::modulatorRows).
Area modulatorRowArea(const ArrangementView& view, std::size_t row,
                      std::size_t modulator);
// A clip of the track in that row: from its start, as long as its length.
Area clipArea(const ArrangementView& view, std::size_t row,
              const modular::daw::ClipView& clip);

// What lies under a point. `beat` is the time under it on the ruler, the
// signature lane and in a lane; `track` indexes the view data's tracks and
// `clip` that track's clips. A control's row under its track, its lane's or one
// with an LFO and no lane, is `Automation` beside the headers and
// `AutomationHeader` in them; `control` indexes the track's controls and `laneRow`
// the controls' rows under it. A
// modulator's row, in the headers or beside them, is `Modulator`: `control`
// indexes the track's controls and `modulatorRow` the modulators' rows under
// it.
struct Hit {
  enum class Kind {
    Nothing,
    Ruler,
    Header,
    Lane,
    Clip,
    Automation,
    AutomationHeader,
    SignatureLane,
    // The tempo lane, at a beat, and its name beside it.
    TempoLane,
    TempoHeader,
    Modulator
  };
  Kind kind = Kind::Nothing;
  double beat = 0;
  std::size_t track = 0;
  std::size_t clip = 0;
  std::size_t control = 0;
  std::size_t laneRow = 0;
  std::size_t modulatorRow = 0;
};

// Where clips overlap, the one later in the track's list, drawn on top, is hit.
// A clip's left edge is on it and its right edge is not.
Hit hitTest(const ArrangementView& view, const modular::daw::ViewData& data, float x,
            float y);

// A number in its shortest form, to a thousandth: "128", "92.5". Positions,
// the counter and the seek a ruler click sends are Signatures.h's.
std::string numberText(double value);

} // namespace daw_gui
