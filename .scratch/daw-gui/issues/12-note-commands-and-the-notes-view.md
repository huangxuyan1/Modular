# 12: Note commands and the notes view

**What to build:** writing and fixing notes from the command line. See the [spec](../spec.md): "Notes and
clips".

**Musician.** `notes Bass riff` lists the clip's notes with their numbers. I add a
note, move it in time and key, change its length and velocity, and remove it. Pedal and
pitch-bend messages in an imported clip survive all of it.

**Blocked by:** 11 (Clip window and clip commands).

**Status:** done

**Behaviour**

- [x] A note is a start, a length, a key, a velocity and a channel, read from the clip's
      MIDI messages: a note-on paired with the next note-off of the same channel and key;
      one with no note-off ends at the content's end.
- [x] A text view lists a clip's notes, numbered by start and then key, and counts its
      other messages. The view data carries the same.
- [x] Commands: add, move, resize, remove, set velocity. Each takes a track, a clip and,
      where it applies, one or more note numbers. Key 0 to 127, velocity 1 to 127, channel
      1 to 16 with 1 the default. A position is typed as a timeline position.
- [x] A note added past the content's end extends the content; the window follows only
      when it ended at the content's end.
- [x] Messages that are not notes stay in place, untouched.
- [x] A command that sounds a key on a track without changing the project, for the piano
      roll's keyboard. It is not journaled and is not a change.
- [x] Each editing command is one undoable batch. `help` lists them.

**Proof**

- [x] Session tests: notes written from nothing in an empty clip bounce on the frames the
      clip formula gives; move, resize, velocity and remove by the bounce and the notes
      view; several notes in one command.
- [x] An imported clip with controller messages keeps every one of them, in place, through
      each note command.
- [x] Each refusal (a number that names no note, a key or velocity out of range) changes
      nothing; undo and redo of each command.
- [x] The fresh-process comparison of ticket 01 covers notes.
- [x] `docs/daw.md` follows.

## Delivery record (2026-12-04)

Built in `nodes/` (`ClipNode::setEntries` in `TimelineNodes.h`) and `apps/daw/` (new
`Notes.*` and `Audition.*`; `Session`, `ViewData`, `Views`); tested in
`tests/test_nodes.cpp`, `tests/test_daw_session.cpp` and `tests/test_daw_cli.cpp`;
documented in [daw.md](../../../docs/daw.md#notes),
[node-io.md](../../../docs/node-io.md#clipnode) and `CONTEXT.md` (**Note** sharpened,
**Audition** added). No kernel or workspace code changed. `origin/main` with ticket 13
(mixer) merged in.

**Decided while building**

- **Spellings.** `notes <track> <clip>`;
  `note add <track> <clip> <position> <beats> <key> [velocity] [channel]` (velocity 100,
  channel 1 by default); `note move <track> <clip> <notes> <position> [key]`;
  `note resize <track> <clip> <notes> [+|-]<beats>`;
  `note velocity <track> <clip> <notes> <velocity>`; `note remove <track> <clip> <notes>`;
  `audition <track> <key> [velocity]`. Lengths are in beats. `<notes>` is one number,
  several (`1,4`), a range (`2-5`) or a mix, so a GUI selection is one command.
- **Several notes move together:** the first by number goes to the position and key, the
  others keep their distance. Resize sets each length, or with `+`/`-` changes each.
- **Pairing.** Several note-ons of one key waiting pair oldest first, as the soundfont
  plays them (spec: "the next note-off"). An edit that would make an edited note overlap
  another of its key and channel is refused, since the messages would pair anew and
  read back as other notes (found in review).
- **Content end** (ticket 11 left it open): the later of the last message and the
  window's end; no codec change. So an empty clip's window follows a note written past
  it, as an imported clip's does, and a trimmed window does not.
- **Written notes** are a note-on and a note-off; a moved note keeps its messages' other
  bytes, a new note-off has velocity 0. A note-on goes after the messages at its beat and
  a note-off before them. Velocity is changed in place.
- **View data.** `NoteView` (number, start in content beats, length, key, velocity,
  channel) and `ClipView::others`; `view` adds ` others N` to each clip line and a
  `note` record per note, indented by four spaces. The notes view marks a note whose
  note-on is outside the window `not heard`.
- **Audition** renders the key as a one-note bounce of a private project holding a track
  with the same soundfont and preset (held one beat at 120 BPM, then the bounce's
  ring-out), and plays it on a sound device of its own, beside Play's, on a worker
  thread. It ignores the track's mixer strip and anything else in its chain, and works
  for soundfont instruments only. It is no batch, runs while playing and changes nothing.
- **While playing** (ticket 09 merged in): the note commands are value changes that run
  between two blocks and build no Engine. `setEntries` marks the clip edited, as
  `setWindow` does, so a clip that follows finds its place in the new content at its next
  block: it releases what it holds and plays on with what is not yet due. An edit to one
  note so also ends the clip's other held notes, as a trim does. `audition` runs before
  the play loop is held, so rendering a key never stalls it; its worker thread reads only
  its own samples and device, never the project (PR 79's rule), and the notes code runs on
  the session thread under the hold.

**Checks**

- Red then green: the node test failed to compile before `setEntries`. The session tests
  were written with the code, so red was shown by mutation instead: disabling the window
  follow fails the content-growth test; pairing newest-first fails the overlap reading.
- Full Windows suite, `scripts/build_windows.ps1`, after merging `origin/main` (tickets 13, 14, 10, 09 and the meters fix):
  Debug 27 of 27, Release 27 of 27, the `desktop` tests included.
- `python scripts/check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check`: clean.

**Review** (`/code-review` over `git diff origin/main...HEAD`, two separate reviewers)

- Standards: no hard violation. Fixed: an unused include; the audition's device now
  closes once its key has played out. Left as judgement calls: `requireClip` repeated
  from `Edits.cpp` (to keep that file, which sibling tickets edit, untouched); range
  checks in both the session (for messages quoting the typed word) and the edits; the
  `bool change` flag of `resizeNotes`; the `note` dispatch chain, as for `clip`.
- Spec: fixed the overlap finding above and widened the fresh-process script to an
  imported clip with a pedal and a note-on with no note-off. Raised as decisions,
  recorded above: the audition's narrower reach, and the number ranges, relative
  resize, default velocity and `not heard` mark as small additions.

**Left open**

- An unpaired note-on's length follows the content's end, so it grows when a later note
  extends the content.
- Audition re-parses the soundfont's bytes for each key; a large font may lag a click.
  Real sound through a second device beside Play is not checked by hand.
