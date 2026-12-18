#pragma once

#include <cstddef>
#include <vector>

#include "ModulatorEdits.h"
#include "ViewData.h"

// A control's curve with its LFOs as plain C++, with no toolkit type: the value the
// control takes along the song when the song plays from bar 1, worked out from the
// view data alone, as a lane's line is, so the window never asks the graph.
//
// At a beat the control is where it would be without its LFOs, its lane's value
// while the lane plays and its hand-set value otherwise, plus each LFO's depth
// times its signal (lfoSignalAt()), held to the control's range, as the sum and the
// node that reads it hold it. An LFO's depth and rate are controls of their own,
// worked out the same way, their lanes and LFOs included, the rate held from 1/64
// to 16. An LFO's place in its wave is the sum, from beat 0, of its speed, the rate
// over the length, times the beats, or in milliseconds the seconds (secondsAt()),
// that pass: with a rate that never moves, the beats or the seconds times the speed
// exactly, as docs/node-io.md gives the formula. A follower and a controller move a
// control by what is heard or what the clips hold, so they are left out, on the
// control and on its LFOs' depths and rates.
namespace daw_gui {

// Whether a modulator of the control is an LFO, so its row draws a curve.
bool hasLfo(const modular::daw::ControlView& control);

// Columns along the timeline: `count` of them, each `width` beats wide, the first
// from `first`, zero or later.
struct CurveColumns {
  double first = 0;
  double width = 1;
  std::size_t count = 0;
};

// The curve in a column: its value at the column's left edge, the least and most it
// reaches inside the column, and whether a wave moves more than an eighth of its
// cycle across it, faster than a line through the columns' edges can show.
struct CurveColumn {
  double value = 0;
  ValueRange reach;
  bool fast = false;
};

// The control's curve over the columns: one entry for each column's left edge and
// one for the last column's right edge, which holds its value alone. The control
// and the depths and rates of its LFOs are looked up in `track`, the tempo and the
// tempo lane in `view`. None for a control the DAW cannot read.
std::vector<CurveColumn> lfoCurve(const modular::daw::ViewData& view,
                                  const modular::daw::TrackView& track,
                                  const modular::daw::ControlView& control,
                                  const CurveColumns& columns);

} // namespace daw_gui
