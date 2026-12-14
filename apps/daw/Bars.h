#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ViewData.h"
#include "modular/Workspace.h"
#include "modular/nodes/TimelineNodes.h"

// The bars of a song, as its time signatures make them (docs/daw.md, "Time
// signatures"). A bar exists only here, in the views and in what the user
// types; nothing saved holds one (ADR-0006). The timer holds the signatures
// (TimelineNodes.h): each change starts a bar at its beat, and its bars, of
// numerator × 4 / denominator beats, run to the next change. When they do not
// fill that space, the last of them is short: a change keeps its beat when an
// earlier one changes, so nothing on the timeline moves.
namespace modular::daw {

class Bars {
public:
  // 4/4 from bar 1.
  Bars();
  // A list checkTimeSignatures takes; throws std::invalid_argument on any other.
  explicit Bars(std::vector<nodes::TimeSignature> signatures);

  const std::vector<nodes::TimeSignature>& signatures() const { return signatures_; }
  // The bar the change at `index` in signatures() starts, counted from 1.
  std::int64_t firstBar(std::size_t index) const { return firstBars_.at(index); }

  // The beat where the bar starts. Before bar 1, the first signature's bars
  // count back from beat 0.
  double start(std::int64_t bar) const;
  // How many beats the bar holds: its signature's bar, or fewer for the last
  // bar before a change that its bars do not reach exactly.
  double length(std::int64_t bar) const;
  // How many beats one of the bar's own beats takes, the note its signature's
  // denominator names: 4 / the denominator, so half a beat in 6/8 and 2 beats
  // in 2/2. The beat of a typed or printed position counts these.
  double ownBeat(std::int64_t bar) const;
  // How many of its own beats the bar holds: 6 in 6/8, 4 in a short bar of 6/8
  // that is 2 beats long.
  double ownLength(std::int64_t bar) const { return length(bar) / ownBeat(bar); }
  // The bar the beat falls in.
  std::int64_t barAt(double beat) const;
  // Whether a bar starts at the beat.
  bool isBarLine(double beat) const { return start(barAt(beat)) == beat; }
  // Where the beat falls counted in bars, as the ruler counts them: its bar,
  // and how far into the bar as a share of the bar's length. 9.5 is halfway
  // through bar 9.
  double inBars(double beat) const;
  // How many beats `bars` bars take from `beat`, counted as inBars counts:
  // exactly bars × the bar's beats where they lie in whole bars of one
  // signature. A new clip's length.
  double beatsIn(double beat, double bars) const;
  // How many bars `beats` beats take from `beat`, counted the same way. A
  // clip's length in bars.
  double barsIn(double beat, double beats) const;

private:
  // Where a beat falls: the change whose bars hold it, the bar, its start and
  // its length.
  struct Place {
    std::size_t change = 0;
    std::int64_t bar = 1;
    double start = 0.0;
    double length = 4.0;
  };
  Place place(double beat) const;
  std::size_t changeOfBar(std::int64_t bar) const;
  // The beat where the whole bars of the change at `index` end: its next
  // change, or the start of the short bar before that; none for the last.
  double wholeBarsEnd(std::size_t index) const;
  double beatAtBars(double bars) const;

  std::vector<nodes::TimeSignature> signatures_;
  std::vector<std::int64_t> firstBars_;
};

// The project's bars: its timer's time signatures, or 4/4 without exactly one
// transport.
Bars barsOf(const Workspace& project);
// The bars of the view data's transport, or 4/4 when it holds no signature.
Bars barsOf(const ViewData& view);

// "9" or "9:3", counted from 1: bar 9 of `bars`, and the beat in it, counted
// in the bar's own beat (Bars::ownBeat): a quarter note in 4/4 and 3/4, an
// eighth in 6/8 and 7/8, a half note in 2/2. That beat may have a fraction of
// its own, 9:4.5 halfway through the fourth eighth of a bar of 6/8, and lies
// from 1 to below 1 + the bar's own beats: below 4 in 3/4, 7 in 6/8, 8 in 7/8
// and 3 in 2/2. Returns the timeline's beat, a quarter note. Throws on
// anything else.
double parsePosition(const std::string& text, const Bars& bars);
// "9:1", or "9:2.5": the bar of `bars` the beat falls in and the beat in it,
// counted as parsePosition counts it. It prints to a thousandth of the bar's
// own beat, or of a beat where its own beat is longer, so every 32nd note
// prints exactly: "9:1.0625" in 2/2.
std::string formatPosition(double beat, const Bars& bars);
// `beats` beats counted in the own beats of the bar, as formatPosition prints
// the beat in it: "4" for 2 beats in 6/8, "0.4375" for 0.875 in 2/2.
std::string formatOwnBeats(double beats, std::int64_t bar, const Bars& bars);

} // namespace modular::daw
