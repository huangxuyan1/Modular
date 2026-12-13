#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "modular/Workspace.h"
#include "modular/nodes/TimelineNodes.h"

// A clip's notes. The clip node keeps MIDI messages at beats; a note is read
// from them and written back as them, and nothing else is stored. Messages
// that are not notes, such as a pedal or a pitch bend, stay where they are
// through every note edit.
//
// Every beat here is a content beat: counted from the start of the clip's
// content, as the clip node keeps its messages (ClipNode). A note's timeline
// beat is the clip's start - offset + its start.
namespace modular::daw {

// A note: a start, a length, a key, a velocity and a channel counted from 1.
struct Note {
  double start = 0.0;
  double length = 0.0;
  std::uint8_t key = 0;
  std::uint8_t velocity = 0;
  std::uint8_t channel = 1;
};

// A clip's notes, numbered from 1 in this order: by start, then by key, then
// in the order of their note-ons. `others` counts the messages that are no
// part of a note.
struct ClipNotes {
  std::vector<Note> notes;
  std::size_t others = 0;
};

// Where the clip's content ends: at its last message, or at its window's end
// when that is later.
double contentEnd(const nodes::ClipNode& clip);

// The clip's notes. A note-on is paired with the next note-off of its channel
// and key; when several note-ons of one key wait, the oldest is paired first,
// as a soundfont plays them. A note-on with no note-off ends at the content's
// end. A note-off with no note-on is one of the other messages.
ClipNotes readNotes(const nodes::ClipNode& clip);

// --- edits --------------------------------------------------------------------
//
// Each writes the clip's content as one setting change through the
// workspace's edit calls, so inside a batch it is one step of undo (ADR-0010).
// `numbers` name notes by their number in readNotes, counted from 1; each must
// name a note and none may repeat. An edited note is written as a note-on and
// a note-off, so a note that had no note-off gains one. A note that comes to
// end past the content's end extends the content, and the window follows when
// it ended at the content's end. Each throws, changing nothing, for a note
// starting before the content, a length that is not more than zero, a key
// outside 0 to 127, a velocity outside 1 to 127 or a channel outside 1 to 16.

// Adds the note.
void addNote(Workspace& project, NodeId track, NodeId clip, const Note& note);

// Moves the notes together: the first of them, by number, to `start` and, if
// given, `key`; each other keeps its distance in time and key from it.
void moveNotes(Workspace& project, NodeId track, NodeId clip,
               std::span<const std::size_t> numbers, double start,
               std::optional<int> key);

// Sets each note's length to `length`, or, with `change`, adds `length` to
// each one's, which may then be negative. Its start stays.
void resizeNotes(Workspace& project, NodeId track, NodeId clip,
                 std::span<const std::size_t> numbers, double length, bool change);

// Sets each note's velocity. Its messages stay where they are.
void setNoteVelocity(Workspace& project, NodeId track, NodeId clip,
                     std::span<const std::size_t> numbers, int velocity);

// Removes each note's note-on and note-off.
void removeNotes(Workspace& project, NodeId track, NodeId clip,
                 std::span<const std::size_t> numbers);

// --- the clip's content ---------------------------------------------------------
//
// What every note edit, and every controller edit (Controllers.h), reads and
// writes.

// The track's clip node. Throws for a track that is no supernode, or a clip
// that is no clip node inside it.
const nodes::ClipNode& clipContent(Workspace& project, NodeId track, NodeId clip);

// Writes the clip's content whole as one setting change. Content equal to the
// clip's changes nothing and records nothing. When the window ended at the
// content's end, or the clip had no content, and the content now ends later,
// the window follows to its new end.
void writeClipContent(Workspace& project, NodeId track, NodeId clip,
                      std::vector<nodes::ClipNode::Entry> entries);

} // namespace modular::daw
