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

// A clip, by its place in its track. `id` is the clip node's id inside the
// track's graph; `number` counts from 1 by start. Start and length in beats.
struct ClipView {
  NodeId id = kNoNode;
  std::size_t number = 0;
  std::string name;
  double start = 0.0;
  double length = 0.0;
};

// A track, in the order the views list them. `id` is its supernode's id at
// the top level; `number` counts from 1. `instrument` describes what plays:
// "soundfont bass.sf2, preset 0:33", "instrument" or "no instrument".
struct TrackView {
  NodeId id = kNoNode;
  std::size_t number = 0;
  std::string name;
  std::string instrument;
  std::vector<ClipView> clips;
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

// Whether the song plays, and the position heard in beats: the loop node's
// while playing, the timer's otherwise (Transport.h). No position without
// exactly one transport; no loop for a bare timer.
struct TransportView {
  bool playing = false;
  std::optional<double> position;
  std::optional<LoopView> loop;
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
//   track #4 number 1 name "Bass" instrument "soundfont bass.sf2, preset 0:33"
//     clip #9 number 1 name "riff" start 0 length 16
//   other #7 kind supernode name "Bass"
//   violation track #7 text "Bass: track: needs exactly one audio output, has 0"
//   warning text "..."
//
// Each record is a keyword and then pairs of a key and a value. Numbers are
// written in their shortest exact form; text is quoted, with a quote and a
// backslash escaped by a backslash and a line feed written \n. A missing value
// is `none`; an empty kind, an absent track and the range of an absent loop
// (`loop none`) are left out. A later field is a new pair, so the form only
// grows.
std::string serializeView(const ViewData& view);

} // namespace modular::daw
