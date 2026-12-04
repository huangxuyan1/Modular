#pragma once

#include <cstdint>
#include <filesystem>

#include "modular/Workspace.h"
#include "modular/nodes/SoundFont.h"

// The DAW's edits to tracks and clips that already exist: the graph and
// annotation changes behind `track move`, `track remove`, `track sound`,
// `clip move` and `clip remove`. Each makes its changes through the
// workspace's edit calls, so inside a batch, as the session runs every
// command, it is one step of undo, and an edit that throws part-way leaves
// what it had changed for the batch's rollback to take back (ADR-0010).
// Called with no batch open, they are applied and not recorded.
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

// Puts a new soundfont node, linked to `file`, which `font` is, parsed, at the
// preset given, in the place of the one in the track's instrument: on its
// wires, with its voice limit. The old node leaves with what it had loaded
// and its annotations, so an undo puts it back without reading its file. A
// node whose file was missing is so repaired and its warning goes. A file that
// lacks the preset throws once the old node is out. Throws for a track whose
// instrument holds no soundfont node. The file is parsed by the caller, so
// that while the song plays only this exchange falls between two blocks.
void setTrackSound(Workspace& project, NodeId track, const std::filesystem::path& file,
                   nodes::SoundFont font, std::uint16_t bank, std::uint16_t program);

// Sets the clip's start in beats as a setting change; nothing else changes.
// The start it already has changes nothing and records nothing.
void moveClip(Workspace& project, NodeId track, NodeId clip, double start);

// Removes the clip node with its annotations, its two wires and the merge
// input it fed.
void removeClip(Workspace& project, NodeId track, NodeId clip);

} // namespace modular::daw
