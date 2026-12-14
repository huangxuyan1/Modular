#pragma once

#include <cstdint>
#include <filesystem>

#include "modular/Workspace.h"
#include "modular/nodes/SoundFont.h"

// The DAW's edits to tracks and clips that already exist: the graph and
// annotation changes behind `track move`, `track remove`, `track sound`,
// `clip move`, `clip remove` and the clip window's edits. Each makes its
// changes through the workspace's edit calls, so inside a batch, as the
// session runs every command, it is one step of undo, and an edit that throws
// part-way leaves what it had changed for the batch's rollback to take back
// (ADR-0010).
// Called with no batch open, they are applied and not recorded.
namespace modular::daw {

// Puts the track at `place`, counted from 1, among tracks() by rewriting every
// track's order annotation to its new place. Nothing else changes, so nothing
// heard does. Throws on a place outside 1 to the number of tracks, or on a
// node that is not one of them.
void moveTrack(Workspace& project, NodeId track, std::size_t place);

// Deletes the track's supernode with its wires and every annotation on it or
// inside it, then frees its mix input: trailing free inputs of the mix node
// are removed, down to the one input a new project has. The solo node's
// inputs it fed go, and the solo node too once it has no wire left.
void removeTrack(Workspace& project, NodeId track);

// Puts a new soundfont node, linked to `file`, which `font` is, parsed, at the
// preset given, in the place of the one in the track's instrument: on its
// wires, with its voice limit. The old node leaves with what it had loaded
// and its annotations, so an undo puts it back without reading its file. A
// node whose file was missing is so repaired and its warning goes. A file that
// lacks the preset throws once the old node is out. Throws for a track whose
// instrument holds no soundfont node. The file is parsed by the caller, so
// that while the song plays only this exchange falls between two blocks.
//
// Then the instrument's level stage (Project.h) is set to `gain` as a setting
// change. An instrument without one, whose soundfont node feeds its audio
// output directly, is given one there (addLevelStage); any other is left as it
// is.
//
// The new node has control inputs (InstrumentControls.h), on the old one's
// wires where it had them. An instrument made before control inputs gains its
// seven controls here, each at rest and carrying its clips' controller
// (wireDefaultControllers), so that from now on it hears its clips' pedal and
// controllers.
void setTrackSound(Workspace& project, NodeId track, const std::filesystem::path& file,
                   nodes::SoundFont font, std::uint16_t bank, std::uint16_t program,
                   float gain);

// Sets the clip's start in beats as a setting change; nothing else changes.
// The start it already has changes nothing and records nothing.
void moveClip(Workspace& project, NodeId track, NodeId clip, double start);

// Removes the clip node with its annotations, its two wires and the merge
// input it fed.
void removeClip(Workspace& project, NodeId track, NodeId clip);

// --- the clip's window --------------------------------------------------------
//
// A clip plays a window of its content (ClipNode): `start` and `length` on the
// timeline, from `offset` into the content. The content sits on the timeline
// from start - offset, and no edit here moves it, so a trim keeps every
// message and trimming back gives the window back.

// Sets the clip's window as one setting change. The window it already has
// changes nothing and records nothing. Throws for a window the clip refuses.
void setClipWindow(Workspace& project, NodeId track, NodeId clip, double start,
                   double length, double offset);

// One edge of a clip's window.
enum class ClipEdge { Start, End };

// Moves one edge of the window to the timeline beat `at`. The start edge
// stays at or after where the content begins and before the end; the end edge
// stays after the start, and may pass the content's last message, which plays
// silence. Throws otherwise.
void trimClip(Workspace& project, NodeId track, NodeId clip, ClipEdge edge, double at);

// Adds a copy of the clip, with all its content, its window's length and
// offset, and its name, at `start` on the track `to`, the same track or
// another. The copy shares nothing with the clip. Returns its id.
NodeId copyClip(Workspace& project, NodeId track, NodeId clip, NodeId to, double start);

// Cuts the clip in two at the timeline beat `at`, which must lie inside its
// window: a copy from `at` to the end, and the clip itself trimmed to end at
// `at`. Both keep the whole content. Returns the copy's id.
NodeId splitClip(Workspace& project, NodeId track, NodeId clip, double at);

} // namespace modular::daw
