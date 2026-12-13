#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "modular/Workspace.h"

// The structured view data: one reading of the project that every view comes
// from. The text views (Views.h) print it and a window draws it; neither reads
// the graph itself. It is read from the graph, its annotations and the timer,
// and from whether the session plays, and holds nothing of its own.
//
// Later fields, such as a track's mixer values or a clip's notes, are added as
// members with defaults, so code reading the members it knows is unchanged.
namespace modular::daw {

// A note of a clip (Notes.h), by its number, counted from 1 by start and then
// key. `start` is in the clip's content beats: the note sits on the timeline
// at the clip's start - offset + start. `channel` counts from 1.
struct NoteView {
  std::size_t number = 0;
  double start = 0.0;
  double length = 0.0;
  int key = 0;
  int velocity = 0;
  int channel = 1;
};

// A controller message of a clip (Controllers.h), by its number among its
// controller's messages, counted from 1 by beat. `controller` is the name
// commands take: "cc64", "pitch-bend" or "pressure". `beat` is in the clip's
// content beats, as a note's start is. `value` is 0 to 127, or -8192 to 8191
// for the pitch bend; `channel` counts from 1.
struct ControllerView {
  std::size_t number = 0;
  std::string controller;
  double beat = 0.0;
  int value = 0;
  int channel = 1;
};

// A clip, by its place in its track. `id` is the clip node's id inside the
// track's graph; `number` counts from 1 by start. The window it plays, in
// beats: from `offset` into its content, `length` long, at `start` on the
// timeline. `notes` are all its notes, inside the window or not, and `others`
// counts its messages that are no part of a note.
// `controllers` are all its controller messages, inside the window or not, in
// the controllers' order, cc0 to cc127, pitch-bend and pressure, and each
// controller's by number; they are counted among the others too.
struct ClipView {
  NodeId id = kNoNode;
  std::size_t number = 0;
  std::string name;
  double start = 0.0;
  double length = 0.0;
  double offset = 0.0;
  std::vector<NoteView> notes;
  std::size_t others = 0;
  std::vector<ControllerView> controllers;
};

// A control of a track (Controls.h), in the order the table lists them: its
// name in commands, its units as a value is printed after its number ("dB",
// or empty; "flag" for a flag), and its hand-set value in those units: 1 or 0
// for a flag, minus infinity for silence, none for a control the DAW cannot
// read.
struct ControlView {
  std::string name;
  std::string units;
  bool flag = false;
  std::optional<double> value;
};

// A track, in the order the views list them. `id` is its supernode's id at
// the top level; `number` counts from 1. `instrument` describes what plays:
// "soundfont bass.sf2, preset 0:33", "instrument" or "no instrument".
//
// Its strip's values (Mixer.h), or the defaults for a track without one:
// `volume` in decibels, minus infinity for silence; `pan` from -1, full
// left, to 1, full right.
//
// `controls` are every control it has (Controls.h), a track without a strip
// listing its strip's at their defaults.
struct TrackView {
  NodeId id = kNoNode;
  std::size_t number = 0;
  std::string name;
  std::string instrument;
  std::vector<ClipView> clips;
  double volume = 0.0;
  double pan = 0.0;
  bool mute = false;
  bool solo = false;
  std::vector<ControlView> controls;
};

// A top-level node the DAW does not recognize. `kind` is "supernode", "clip"
// or empty for any other node; `name` is its name annotation, or empty.
struct OtherView {
  NodeId id = kNoNode;
  std::string kind;
  std::string name;
};

// A violation of the DAW's rules or a node warning (Rules.h). `track` is the
// top-level node declaring Track that it concerns, or kNoNode; `text` is the
// line the problems view prints after "violation: " or "warning: ".
struct ProblemView {
  enum class Kind { Violation, Warning };
  Kind kind = Kind::Violation;
  NodeId track = kNoNode;
  std::string text;
};

// The loop: its range in beats, start included and end not, and whether it
// is on.
struct LoopView {
  double start = 0.0;
  double end = 0.0;
  bool on = false;
};

// A track's meter level while playing: `track` is its id at the top level.
struct MeterView {
  NodeId track = kNoNode;
  double level = 0.0;
};

// A time signature change (Bars.h): from `beat` on, bars of `numerator` notes
// of 1/`denominator`, each numerator × 4 / denominator beats; `bar` is the bar
// it starts, counted from 1. The bar before it may be short: its bars run from
// the change before it, and need not reach this one exactly.
struct SignatureView {
  std::size_t bar = 1;
  double beat = 0.0;
  int numerator = 4;
  int denominator = 4;
};

// Whether the song plays, and the position heard in beats: the loop node's
// while playing, the timer's otherwise (Transport.h). No position without
// exactly one transport; no loop for a bare timer. While playing, `level` is
// the song's and `levels` each track's with a strip, in the order of the
// tracks: the largest sample magnitude of the last block played. Stopped,
// there are none. `signatures` are the timer's time signatures, by beat, the
// first at bar 1; none without exactly one transport.
struct TransportView {
  bool playing = false;
  std::optional<double> position;
  std::optional<LoopView> loop;
  std::optional<double> level;
  std::vector<MeterView> levels;
  std::vector<SignatureView> signatures;
};

struct ViewData {
  // In beats per minute; none without exactly one transport.
  std::optional<double> tempo;
  TransportView transport;
  std::vector<TrackView> tracks;
  std::vector<OtherView> others;
  // The violations, then the node warnings.
  std::vector<ProblemView> problems;
};

// "#12": a node's id as the views print it and commands take it.
std::string idText(NodeId node);

// "violation" or "warning".
const char* kindWord(ProblemView::Kind kind);

// Reads the project. `playing` is the session's; a linked file in a warning
// is named relative to `projectFile`'s folder where the project has a file.
ViewData readView(const Workspace& project, bool playing,
                  const std::filesystem::path& projectFile = {});

// The view data in one stable text form, a line per record, the same bytes for
// the same data:
//
//   tempo 128
//   transport stopped position 0 loop off start 0 end 16
//   transport playing position 4.5 loop on start 16 end 32 level 0.25
//   signature bar 1 beat 0 numerator 4 denominator 4
//   signature bar 9 beat 32 numerator 7 denominator 8
//   meter track #4 level 0.25
//   track #4 number 1 name "Bass" instrument "soundfont bass.sf2, preset 0:33"
//     volume -6 pan 0 mute off solo off
//     control name "volume" units "dB" value -6
//     control name "pan" units "" value 0
//     control name "mute" units "flag" value off
//     clip #9 number 1 name "riff" start 0 length 16 offset 0 others 1
//       note number 1 start 0 length 0.5 key 60 velocity 100 channel 1
//       controller name cc64 number 1 beat 0 value 127 channel 1
//   other #7 kind supernode name "Bass"
//   violation track #7 text "Bass: track: needs exactly one audio output, has 0"
//   warning text "..."
//
// Each record is a keyword and then pairs of a key and a value. Numbers are
// written in their shortest exact form, silence's volume as -inf, and a flag
// as on or off; text is quoted, with a quote and a
// backslash escaped by a backslash and a line feed written \n. A missing value
// is `none`; an empty kind, an absent track, the range of an absent loop
// (`loop none`) and a level while stopped are left out. A track's record is
// one line; the example above wraps it. A later field is a new pair, so the
// form only grows.
//
// A track's controls follow its record, each on a line of its own, and a
// control's value the DAW cannot read is `none`. The time signatures follow
// the transport's record, one record each, by beat.
std::string serializeView(const ViewData& view);

} // namespace modular::daw
