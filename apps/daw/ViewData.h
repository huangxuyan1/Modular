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

// A point of a control's lane (Lanes.h), by its number, counted from 1 in beat
// order: its beat on the timeline, its value in the control's units (1 or 0
// for a flag, minus infinity for silence), and the shape of the segment that
// leaves it, with a curve's tension from -1 to 1 and 0 for the others.
struct LanePointView {
  enum class Shape { Straight, Hold, Curve };
  std::size_t number = 0;
  double beat = 0.0;
  double value = 0.0;
  Shape shape = Shape::Straight;
  double tension = 0.0;
};

// A control's lane: whether a hand moved the control and so overrides it, the
// value a point at minus infinity counts as inside a ramp, and its points, at
// least one.
struct LaneView {
  bool overridden = false;
  double floor = 0.0;
  std::vector<LanePointView> points;
};

// A modulator of a control (Modulators.h), by its number among the control's
// modulators, counted from 1. `kind` is "lfo", "follower" or "controller". Its
// settings: an LFO's `wave` ("sine", "triangle", "square", "rising-saw" or
// "falling-saw", empty for any other), a follower's `attack` and `release` in
// milliseconds (0 for any other), and the `controller` a controller
// modulation follows ("cc64", "pitch-bend", "pressure"; empty for any other).
// Its own controls by their names, each listed among the track's controls:
// `depth`, "pan.mod1.depth", and an LFO's `rate`, "pan.mod1.rate" (empty for
// any other).
//
// An LFO's length: `lengthUnit` "beats", following the beat, or "ms", keeping
// its own time (empty for any other), `length` in those units, and
// `lengthWord` as `mod length` takes it, "1/2." or "350ms" (a length in beats
// none of the list names, which only a file written elsewhere holds, is its
// number of beats, "0.3", which `mod length` does not take); and its `phase` in
// degrees, from 0 to 360. Its rate counts cycles in each length, so at a rate
// r its signal at the place p cycles, the beats or the seconds since beat 0
// times its speed, is its wave's at p + phase / 360 (ModulatorNodes.h): the
// speed is r / length cycles a beat, or r * 1000 / length cycles a second.
struct ModulatorView {
  std::size_t number = 0;
  std::string kind;
  std::string wave;
  double attack = 0.0;
  double release = 0.0;
  std::string depth;
  std::string rate;
  std::string controller;
  std::string lengthUnit;
  double length = 0.0;
  std::string lengthWord;
  double phase = 0.0;
};

// A control of a track (Controls.h), in the order the table lists them, each
// followed by its modulators' controls: its name in commands ("volume",
// "pan.mod1.depth"), its units as a value is printed after its number ("dB",
// "per length", or empty; "flag" for a flag), and its hand-set value in those
// units: 1 or 0 for a flag, minus infinity for silence, none for a control the
// DAW cannot read. `lane` is its lane, if it has one, and `modulators` are its
// modulators by number. `low` and `high` are the values a hand may set it to,
// in its units: `low` is minus infinity where silence is one (volume), a
// flag's are 0 and 1, and a modulator's depth takes any number a float holds.
struct ControlView {
  std::string name;
  std::string units;
  bool flag = false;
  std::optional<double> value;
  std::optional<LaneView> lane;
  std::vector<ModulatorView> modulators;
  double low = 0.0;
  double high = 0.0;
};

// The lane's value at a beat, as its line node gives it at that beat
// (Line.h): what a window draws a lane's line and a control's place with.
// While playing, the lane steps on a grid of about a millisecond, so what is
// heard reaches this value at the grid's frames.
double laneValueAt(const LaneView& lane, double beat);

// An LFO's signal, from -1 to 1, at a place in its wave in cycles, turned by its
// phase, as the LFO node gives it (ModulatorNodes.h, LfoNode::signalAt): what a
// window draws an LFO's curve with. 0 for any other modulator, and for a wave the
// node does not name.
double lfoSignalAt(const ModulatorView& lfo, double place);

// A track, in the order the views list them. `id` is its supernode's id at
// the top level; `number` counts from 1. `instrument` describes what plays:
// "soundfont bass.sf2, preset 0:33", "instrument" or "no instrument".
//
// Its strip's values (Mixer.h), or the defaults for a track without one:
// `volume` in decibels, minus infinity for silence; `pan` from -1, full
// left, to 1, full right.
//
// `controls` are every control it has (Controls.h), a track without a strip
// listing its strip's at their defaults, each followed by its modulators'
// controls.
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
//
// `tempoLane` is the tempo lane (TempoLane.h), if there is one: its points'
// values in beats per minute, and overridden while `tempo` put the hand-set
// tempo back. Its floor is the lowest tempo, 1, which no point goes below.
struct TransportView {
  bool playing = false;
  std::optional<double> position;
  std::optional<LoopView> loop;
  std::optional<double> level;
  std::vector<MeterView> levels;
  std::vector<SignatureView> signatures;
  std::optional<LaneView> tempoLane;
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

// The second a beat is heard at when the song plays from beat 0, as a bounce
// plays it at 48 kHz: through the tempo lane's steps while it plays, and at the
// hand-set tempo, beat * 60 / tempo, otherwise. 0 without a tempo.
double secondsAt(const ViewData& view, double beat);
// The same for several beats, in their order, the lane's steps walked once.
std::vector<double> secondsAt(const ViewData& view, const std::vector<double>& beats);

// "straight", "hold" or "curve", as commands take a shape and the views print
// it.
const char* shapeWord(LanePointView::Shape shape);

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
//   tempo-lane state on
//     point number 1 beat 0 value 128 shape straight tension 0
//     point number 2 beat 32 value 96 shape hold tension 0
//   meter track #4 level 0.25
//   track #4 number 1 name "Bass" instrument "soundfont bass.sf2, preset 0:33"
//     volume -6 pan 0 mute off solo off
//     control name "volume" units "dB" value -6 low -inf high 6
//     control name "pan" units "" value 0 low -1 high 1
//       modulator number 1 kind lfo wave sine depth "pan.mod1.depth"
//         rate "pan.mod1.rate" length "1/2." unit beats amount 0.75 phase 0
//       modulator number 2 kind follower attack 10 release 150
//         depth "pan.mod2.depth"
//     control name "pan.mod1.depth" units "" value 0.5
//       low -3.4028234663852886e+38 high 3.4028234663852886e+38
//     control name "pan.mod1.rate" units "per length" value 1 low 0.015625 high 16
//     control name "pan.mod2.depth" units "" value 0
//       low -3.4028234663852886e+38 high 3.4028234663852886e+38
//     control name "mute" units "flag" value off low off high on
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
// control's value the DAW cannot read is `none`. A control's range follows its
// value, written as its value is; a control record is one line, as a track's
// is. The time signatures follow
// the transport's record, one record each, by beat. A control's lane follows
// it, and the lane's points follow the lane, a point's value as its control's
// is written:
//
//     control name "volume" units "dB" value -6 low -inf high 6
//       lane state on floor -96
//         point number 1 beat 0 value -6 shape straight tension 0
//         point number 2 beat 16 value -inf shape curve tension 0.5
//
// A lane's state is on, or overridden while a hand moved its control. The
// tempo lane follows the time signatures, its state as a control lane's and
// overridden while `tempo` set the tempo by hand, and its points follow it,
// each value in beats per minute.
//
// A control's modulators follow its lane, each on a line of its own, and a
// modulator's own controls follow as control records; a modulator's record is
// one line, as a track's is.
std::string serializeView(const ViewData& view);

} // namespace modular::daw
