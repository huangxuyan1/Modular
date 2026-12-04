#pragma once

#include <string>

#include "modular/Workspace.h"

// The DAW's text views: pure functions of the graph, its annotations and the
// timer, asked again on every call. Their layout is fixed by tests that compare
// it character by character; docs/daw.md shows it.
namespace modular::daw {

// One line per track: "1. Bass: soundfont bass.sf2, preset 0:33, 2 clips".
// "no tracks" when there are none. Both views are total: after the tracks
// comes one generic line for each top-level node they do not know, such as a
// supernode declaring Track without its shape or a clip outside any track:
// "other: node 7, a supernode named Bass".
std::string tracksView(const Workspace& project);

// The tempo, then each track and below it each clip:
//
//   tempo 128
//   1. Bass: soundfont bass.sf2, preset 0:33
//      1. riff: bar 9:1 at 15.000 s, 4 bars
//
// A clip's start is its bar and beat, and the seconds it falls at under the
// current tempo; its length is in bars.
std::string arrangementView(const Workspace& project);

} // namespace modular::daw
