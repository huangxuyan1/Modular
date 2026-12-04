#pragma once

#include <cstdint>
#include <filesystem>
#include <span>

#include "Project.h"
#include "modular/Workspace.h"

// The DAW's edits to tracks and clips that already exist: the graph and
// annotation changes behind `track move`, `track remove`, `track sound`,
// `track plugin`, `clip move` and `clip remove`. Each checks what can fail
// before it changes anything, so a refused edit leaves the project as it was.
// The steps after the checks cannot be refused: removing a free merge or mix
// input, and a node with no wires left, is always allowed.
namespace modular::daw {

// Puts the track at `place`, counted from 1, among tracks() by rewriting every
// track's order annotation to its new place. Nothing else changes, so nothing
// heard does. Throws on a place outside 1 to the number of tracks, or on a
// node that is not one of them.
void moveTrack(Workspace& project, NodeId track, std::size_t place);

// Deletes the track's supernode with its wires and every annotation on it or
// inside it, then frees its mix input: trailing free inputs of the mix node
// are removed, down to the one input a new project has.
void removeTrack(Workspace& project, NodeId track);

// Links the soundfont node in the track's instrument to `file`, whose bytes
// these are, at the preset given. The bytes are checked on a node of their
// own first, so a file that does not parse or lacks the preset throws and
// changes nothing. A node whose file was missing is repaired and its warning
// goes. Throws for a track whose instrument holds no soundfont node.
void setTrackSound(Workspace& project, NodeId track, const std::filesystem::path& file,
                   std::span<const std::uint8_t> bytes, std::uint16_t bank,
                   std::uint16_t program);

// Replaces the track's instrument with the one the template builds, wired
// where the old one was, and declares it the Instrument. The template builds
// on a graph of its own and its result is checked first, so a template that
// throws, or builds something other than a supernode whose MIDI input and
// audio output fit the old one's wires, changes nothing. An annotation key the
// workspace refuses is refused after the new node is placed, and takes only
// the track graph's next id with it. The old instrument then goes with its
// wires and annotations. Throws for a track with no instrument.
void replaceInstrument(Workspace& project, NodeId track,
                       const InstrumentTemplate& instrument);

// Sets the clip's start in beats; nothing else changes.
void moveClip(Workspace& project, NodeId track, NodeId clip, double start);

// Removes the clip node, its two wires, the merge input it fed and its
// annotations.
void removeClip(Workspace& project, NodeId track, NodeId clip);

} // namespace modular::daw
