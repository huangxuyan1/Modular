#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "ViewData.h"

// The song's bars in the window, as the time signatures in the view data make
// them (docs/daw.md, "Time signatures"), as plain C++ with no toolkit type: the
// bars, the positions the window's lines name and the counter reads, and the
// grids that gestures snap to. The build check keeps the DAW's own bars and
// formatting out of reach, so the window counts them here, from the list of
// changes the view data holds, as the DAW counts them.
//
// A beat on the timeline is a quarter note. A bar's own beat, the one a
// position's `bar:beat` and the counter count, is the note its signature's
// denominator names: a quarter in 4/4 and 3/4, an eighth in 6/8 and 7/8, a half
// in 2/2.
namespace daw_gui {

class Bars {
public:
  // 4/4 from bar 1.
  Bars();
  // The changes as the view data lists them, by beat, the first at beat 0;
  // none is 4/4 from bar 1. Each starts a bar at its beat and its bars run to
  // the next change; the last of them is short where they do not fill that
  // space. Each change's `bar` is counted here, not read.
  explicit Bars(std::vector<modular::daw::SignatureView> changes);

  // The changes, each with the bar it starts.
  const std::vector<modular::daw::SignatureView>& changes() const { return changes_; }
  // The same bars with the change at `index` taken out: the bars a change
  // moved to another bar is placed in. The first change stays.
  Bars without(std::size_t index) const;

  // The beat where the bar starts. Before bar 1, the first change's bars count
  // back from beat 0.
  double start(long long bar) const;
  // How many beats the bar holds: its signature's bar, or fewer for the last
  // bar before a change that its bars do not reach exactly.
  double length(long long bar) const;
  // The bar the beat falls in.
  long long barAt(double beat) const;
  // The change whose bars hold the bar, by its index in changes(), and the
  // change itself.
  std::size_t changeOf(long long bar) const;
  const modular::daw::SignatureView& signatureOf(long long bar) const {
    return changes_[changeOf(bar)];
  }
  // How many beats one of the bar's own beats takes, the note its signature's
  // denominator names: 4 / the denominator, as the DAW's Bars::ownBeat.
  double ownBeat(long long bar) const;
  // The start of the bar's own beat the beat falls in.
  double beatStart(double beat) const;

private:
  std::vector<modular::daw::SignatureView> changes_;
};

// The bars of the view data's transport, or 4/4 when it holds no signature.
Bars barsOf(const modular::daw::ViewData& data);

// A position as the DAW's commands take it and its views write it: "3:2.5", the
// bar and its own beat, each from 1; never before the song's start. The place
// is rounded to a thousandth of the bar's own beat, or of a beat where its own
// beat is longer, which every bar line, every 32nd note and every thousandth of
// a beat is a whole number of, and written in the digits that step needs: a
// 32nd note into a bar of 2/2 is "x:1.0625". Nearer a bar's end than half a
// step, it is the next bar's first.
std::string positionText(double beat, const Bars& bars);
// The transport bar's counter: the bar, its own beat and the sixteenth note in
// that beat, each counted from 1, "2.2.4", playing or stopped. The place is
// rounded first as positionText() and the console round it, so where the
// console names 2:1 the counter reads 2.1.1; then the sixteenth is the one it
// is in, rounded down. An eighth holds two sixteenths, a half note eight; a beat
// shorter than a sixteenth, in x/32, holds one.
std::string counterText(double beat, const Bars& bars);
// The counter's longest text up to bar 999 in these bars: "999.4.4" in 4/4.
std::string longestCounter(const Bars& bars);
// The line a click on the ruler sends: a seek to the start of the bar's own
// beat under it, "seek 3:2"; never before the song's start.
std::string seekLine(double beat, const Bars& bars);

// Grid lines on the song's bars, which gestures snap to: every bar line, and
// inside each bar lines from its start, each a note's length apart or each of
// its own beats, up to the next bar line.
class Grid {
public:
  enum class Kind { Off, Notes, Beats, Bars };

  // No grid, in 4/4.
  Grid() : Grid(Bars(), Kind::Off, 0) {}
  // No grid: a position is the beat to a thousandth, as fine as one is typed.
  static Grid off(Bars bars);
  // A line every `length` beats from each bar's start.
  static Grid notes(Bars bars, double length);
  // A line on each of a bar's own beats, in the bars whose own beat is at
  // least `shortest` beats long; in others the bar lines alone.
  static Grid beats(Bars bars, double shortest = 0);
  // The bar lines alone.
  static Grid barLines(Bars bars);

  // The bars the grid lies on, which write the positions of its lines.
  const Bars& bars() const { return bars_; }

  // The line nearest the beat, the later of two as near; never before the
  // song's start.
  double nearest(double beat) const;
  // The line at or before the beat, the cell it is in; never before the song's
  // start.
  double down(double beat) const;
  // The first line at or after the beat, the first after it and the last
  // before it. A beat within a billionth of a line counts as on it, so a limit
  // that lies on one is not pushed to the next.
  double atOrAfter(double beat) const;
  double after(double beat) const;
  double before(double beat) const;
  // How long the cell the beat is in is: from down() to the next line. With no
  // grid, an eighth of a beat.
  double step(double beat) const;

private:
  Grid(Bars bars, Kind kind, double value);
  // How far apart the lines inside the bar are, or 0 for the bar line alone.
  double spacing(long long bar) const;
  // The line after `line`, a line of the grid at or after beat 0.
  double next(double line) const;

  Bars bars_;
  Kind kind_ = Kind::Off;
  double value_ = 0;
};

// A line across a ruler's grid: a bar line, one of a bar's own beats, or a step
// of a finer grid between them.
struct GridLine {
  enum class Kind { Bar, Beat, Step };
  Kind kind = Kind::Bar;
  double beat = 0;
};
// The lines from beat `from` up to `to`, from bar 1 on: each bar line; each of
// a bar's own beats where it is at least `shortestBeat` long; and where `step`
// is shorter than the bar's own beat and at least `shortestBeat` long, a line
// every `step` beats from the bar's start that is no beat line. In order.
std::vector<GridLine> gridLines(const Bars& bars, double from, double to,
                                double shortestBeat, double step = 0);

// A bar a ruler numbers, and where the room for its number ends: the next bar
// it numbers.
struct NumberedBar {
  long long bar = 1;
  double start = 0;
  double end = 0;
};
// The bars a ruler numbers from beat `from` up to `to`: the first bar of each
// change and every second, fourth or further one after it, the fewest that
// keep each number `spacing` beats from the next in that change's bars.
std::vector<NumberedBar> numberedBars(const Bars& bars, double from, double to,
                                      double spacing);

} // namespace daw_gui
