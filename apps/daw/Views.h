#pragma once

#include <string>

#include "Bars.h"
#include "ViewData.h"

// The DAW's text views: printings of the structured view data (ViewData.h),
// which is read again for each. Their layout is fixed by tests that compare it
// character by character; docs/daw.md shows it.
namespace modular::daw {

// One line per track: "1. #4 Bass: soundfont bass.sf2, preset 0:33, 2 clips",
// its number, its id and its name. "no tracks" when there are none. Both
// views are total: after the tracks comes one generic line for each top-level
// node they do not know, such as a supernode declaring Track without its
// shape or a clip outside any track: "other: node 7, a supernode named Bass".
std::string tracksView(const ViewData& view);

// The tempo, then each track and below it each clip, by number and id:
//
//   tempo 128
//   1. #4 Bass: soundfont bass.sf2, preset 0:33
//      1. #9 riff: bar 9:1 at 15.000 s, 4 bars
//      2. #12 riff: bar 13:1 at 22.500 s, 2 bars, content from 3:1
//
// A clip's start is its bar and beat, and the seconds it falls at, through the
// tempo lane while it plays (secondsAt); its length is in bars. A window that
// does not begin at the start of the clip's content says where it does begin,
// as a bar and beat counted in the content. Bars are read through the time
// signatures (Bars.h): a length in bars as the ruler counts them from the
// clip's start, so a short bar counts as one, and the content's bars as if it
// began at bar 1.
std::string arrangementView(const ViewData& view);

// A clip's notes, one line each, by number, then the count of its other
// messages:
//
//   1. bar 9:1, 0.5 beats, key 60, velocity 100, channel 1
//   2. bar 9:2, 1 beat, key 64, velocity 90, channel 2, not heard
//   1 other message
//
// A note's place is its bar and beat on the timeline, through `bars`; its
// length is in beats. A note that starts outside the clip's window is not
// heard. "no notes" when there are none, and "no other messages".
std::string notesView(const ClipView& clip, const Bars& bars);

// One line per track's strip, by number and id, or "no tracks":
//
//   1. #4 Bass: volume -6 dB, pan 0, mute off, solo off
//   2. #10 Keys: volume -inf dB, pan -0.5, mute on, solo on
//
// Volume is in decibels, -inf for silence; pan runs from -1, full left, to 1,
// full right. A track without a strip shows the defaults.
std::string mixerView(const ViewData& view);

// A track's controls, one line each, in the table's order, each followed by
// its modulators' controls:
//
//   volume: -6 dB, lane on with 3 points, modulators mod1 lfo sine length 1/2.
//     beat phase 0 degrees
//   volume.mod1.depth: -3 dB, lane none, modulators none
//   volume.mod1.rate: 0.25 per length, lane on with 2 points, modulators none
//   pan: -0.5, lane overridden with 2 points, modulators none
//   mute: off, lane none, modulators mod1 follower attack 10 ms release 150 ms
//   mute.mod1.depth: 0, lane none, modulators none
//   volume: unknown
//
// Each with its hand-set value, then its lane (laneText) and its modulators, by
// number with their kind and settings; a control's line is one line, which the
// first above wraps. A control the DAW cannot read is
// unknown, and says nothing more.
std::string controlsView(const TrackView& track);

// A control's hand-set value as the views print it: "-6 dB", "-inf dB",
// "-0.5", "on", or "unknown" for none.
std::string controlValueText(const ControlView& control);

// A control's lane as `controls` prints it: "lane none", "lane on with 3
// points", "lane overridden with 1 point".
std::string laneText(const ControlView& control);

// A control's lane's points, one line each, by number, in beat order:
//
//   1. bar 1:1, -6 dB, straight
//   2. bar 5:1, -12 dB, curve 0.5
//   3. bar 9:1, -inf dB, hold
//
// Each with its place as a bar and beat through `bars`, its value as the
// control's is printed and the shape of the segment leaving it, a curve with
// its tension. Empty for a control without a lane.
std::string pointsView(const ControlView& control, const Bars& bars);

// A volume as the views print it: "-6 dB", "-inf dB".
std::string volumeText(double decibels);

// "bar 9:3, tempo 128, stopped". Throws without a timer.
std::string statusView(const ViewData& view);

// One line per violation, then one per node warning:
//
//   violation: Bass: track: not driven by the timer
//   warning: Lead: soundfont: cannot find sounds/lead.sf2
//
// Empty when nothing is wrong.
std::string problemLines(const ViewData& view);

// What `problems` prints: problemLines, or "no problems".
std::string problemsView(const ViewData& view);

} // namespace modular::daw
