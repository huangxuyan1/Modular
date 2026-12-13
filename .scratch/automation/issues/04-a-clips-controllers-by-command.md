# 04: A clip's controllers by command

**What to build:** listing and editing the controllers in a clip from the command line,
and a clip that chases them when it starts playing mid-song. See the
[spec](../spec.md): "Controllers in clips" and "Commands".

**Musician.** `controllers Keys 1 cc64` lists the piano clip's pedal messages by number.
`controller add Keys 1 cc64 5 127 5:3 0` draws a press and its release as one step of
undo, and `controller move` and `controller remove` fix a pedal without another program.
A clip that starts playing from bar 5 first sends the pedal and controllers set before
it.

**Blocked by:** None (can start immediately).

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] A controller is named as the controller node (09) names it: `cc0` to `cc127`,
      `pitch-bend` and `pressure` (channel pressure). Values are 0 to 127, and -8192 to
      8191 for pitch bend.
- [x] `controllers <track> <clip> [controller]` lists the clip's controller messages, or
      one controller's: each controller's messages numbered in the clip by beat, as notes
      are, with its beat, value and channel.
- [x] `controller add <track> <clip> <controller> <position> <value> [<position>
      <value>]...` adds messages on channel 1. One add may carry several messages, so a
      pedal block, its press and its release, is one step of undo.
- [x] `controller move <track> <clip> <controller> <messages> <position> [value]` moves
      the messages together, as `note move` does; a moved message keeps its channel.
      `controller remove <track> <clip> <controller> <messages>` removes them.
- [x] Positions are read as `note add` reads them. Each command is one batch, refuses what
      it cannot do and changes nothing then, and is no step of undo when it changes
      nothing.
- [x] The view data gains each clip's controller messages: number, controller, beat,
      value and channel. `view` prints them as new records.
- [x] The notes view and the piano roll keep counting every message that is not a note as
      an other message, controllers included, so their layouts do not change.
- [x] **A clip chases its controllers.** At an anchor that starts it playing from a beat
      (Play, a seek, a loop's wrap), the clip sends, on the anchor's frame and before its
      notes, the last message of each controller and channel in its window before that
      beat. Where two clips of a track chase one controller, the merge's input order
      decides, as for any tie. A bounce from beat 0 sends nothing more than today.
      Changed by the user's answer on the held pedal: the content before the window
      counts too, and a clip played into sends the chase at its start (see "Decided
      here").
- [x] A controller edit is a value change: set between two blocks while playing, never
      recompiling. A clip whose controllers are edited while playing finds its place
      again, as for its notes, and does not chase.
- [x] Controller messages are saved with the clip and come back on reopen.
- [x] `help` lists the commands.

**Proof**

- [x] Session tests: each command, each refusal changing nothing, undo and redo, a pedal
      block as one undo; save and reopen; `notes` and the notes view unchanged on a clip
      with controllers; an edit while playing building no Engine.
- [x] Clip node tests, by the MIDI the clip sends: the chase at Play, a seek and a loop's
      wrap, at several block sizes with odd anchor frames; nothing more from beat 0; two
      clips chasing one controller; no chase after an edit while playing. After the
      user's answer on the held pedal: a clip split across a held pedal, sought into,
      looped inside and played from beat 0; a clip played into its window's start.
- [x] Every existing render and DAW test is unchanged: today's soundfont node ignores
      controllers, so no bounce changes.
- [x] The fresh-process comparison of `view` covers controller messages.
- [x] Test data is made up: the helpers make every MIDI content with controllers.
- [x] `docs/daw.md` and `docs/node-io.md` (the chase) follow.

**Shared files.** The timeline nodes' header, where 03 changes the timer and 08 the loop
node. The clip's content editing, beside the note commands. The position parser, which
03 changes: whichever merges second converts the other's calls. The session's dispatch
and `help`, the view data and the text views.

## Decided here

Details the ticket and the spec left open, decided within the ticket and reported:

- **The chase at a place anchor too.** A clip that follows nothing starts at a `Place`
  anchor "as at a play-from" (a clip or track added while playing, an undone removal),
  so it chases there as well: it starts playing from a beat. A clip already following
  ignores the anchor, as before, and chases nothing.
- **Only a window the beat is in chases.** A clip chases when the anchor's beat lies in
  its window, its end included; played from past its end it sends nothing, as before.
  A first version chased from ended windows too, so that a pedal one clip leaves
  pressed, as the first half of a `clip split` across a held pedal does, would hold
  after a seek. The Spec review showed the cost: the merge orders its inputs as clips
  were added, not by their place on the timeline, so an earlier clip's leftover value
  could win over a later clip's on the anchor's frame, for every pair of clips setting
  one controller. The pedal across a split was the gap left, put to the user, whose
  answer the next item records.
- **What the content sets before the window is in force at its start (user,
  held-pedal question).** Asked whether a pedal held across a `clip split` should hold
  after a seek past the cut, the user answered that a controller is a continuous value,
  not an event: keep the rule above, and "since when split you know the state of pedal
  is down at the new start you inherit that". `clip split` is a copy whose start is
  trimmed to the cut, so the right-hand clip still holds the press in its content,
  before its window. The chase now reads the whole content before the beat, the part
  before the window included, and a clip played into from before its window sends that
  chase on reaching its start, on the start's frame and before the messages there. So
  a seek or a loop inside the right-hand clip hears the pedal down, and no message is
  written. By the same code a clip trimmed at its start inherits too; the user named
  only split. An edit that moves a window's start ahead of the playhead chases there
  when it is reached; one whose start is already behind still does not chase.
  Played from beat 0 across the cut, the right-hand clip sets the pedal down again
  where it already is: one more message, and the pedal changes on the same frames.
- **The spec's "A bounce from beat 0 sends nothing more than today"** now holds for a
  clip with nothing set before its window; a trimmed or split one sends what is set
  there at its start. Its reason, that no project made before this work changes, still
  holds: every node that takes MIDI today, the soundfont node, the voice allocator and
  the test tone, ignores controllers, so no bounce changes. The spec text is left to
  its owner.
- **`controllers` marks the inherited message.** Of the messages before the window, the
  last of each controller and channel is listed `heard at the clip's start`, not `not
  heard`, as the clip sends it there. The controller lane (ticket 12) should draw it as
  heard too.
- **Which messages chase, and in what order.** Every control change, 0 to 127, the
  pitch bend and the channel pressure, per channel; the chosen messages go out in the
  content's order, so a reset of all controllers (CC121) keeps its place among them.
  Program changes and polyphonic pressure do not chase.
- **`controllers`' layout.** Each controller with messages, cc0 to cc127, then
  `pitch-bend`, then `pressure`, as `cc64: 3 messages`, then its messages indented by
  three spaces, `1. bar 5:1, value 127, channel 1`, marked `not heard` outside the
  window as notes are; a message on the window's end is heard, since the clip sends it.
  `no controller messages`, or `cc7: no messages` for a named controller with none.
- **The `view` record.** `    controller name cc64 number 1 beat 0 value 127 channel 1`,
  after the clip's notes. A controller name is a fixed word, so it is not quoted.
- **Names as printed.** `cc01` is refused, as is any word not printed by `controllers`.
- **Where a written message goes.** After every message on its beat, in the order typed,
  as a note-on goes. A move that leaves every message where it is, with its value, is no
  change and no step of undo. A message past the content's end extends the content, and
  the window follows when it ended there, as for a note.
- **`move`'s value**, like `note move`'s key, moves every named message by the lead's
  change, and a value pushed out of range refuses the whole move.

## Delivery record

**Built.** Branch `claude/auto-04-clip-controllers-ca2428`, from `origin/main` at
`662646b`.

- *The chase* (`nodes/include/modular/nodes/TimelineNodes.h`, by added lines). The clip
  node chases after `startFrom` at a `PlayFrom` and at a `Place`. It reads its window
  backwards from the cursor, marking each controller and channel in a bitset, and sends
  the chosen entries forwards; the list's room is reserved when the content is set.
- *The model* (`apps/daw/Controllers.h`, `.cpp`). Controller names, reading a clip's
  controller messages, and add, move and remove, written through the note edits'
  content writer, now `clipContent` and `writeClipContent` in `Notes.h`.
- *The commands* (`apps/daw/ControllerCommands.h`, `.cpp`). `controllers`, `controller
  add|move|remove`, their usages and the `controllers` view. `Session.cpp` gains, by
  added lines only, the help lines, two functions that find the track and the clip as
  the note commands do, and two dispatch lines.
- *The view data* (`ViewData.h`, `.cpp`, by added lines). `ControllerView`,
  `ClipView::controllers` and the `controller` record.
- *Docs.* `docs/daw.md`: the command table, a **Controllers** section with the chase,
  the view data, editing while playing and the verification list. `docs/node-io.md`:
  the clip node's chase and its status.
- *The held pedal*, after the user's answer. The clip node reads the content from the
  cursor back to its first entry, and keeps a `begun_` flag beside `ended_`: set where
  the anchor's beat is at or past the window's start, and on reaching the start, where
  `emitDueBefore` and `emitBeatsBefore` send the chase before the start's entries. The
  `controllers` view marks the inherited message. Merged with `origin/main` at
  `d6715b9` (ticket 02) first, without conflicts.

**Red and green.** The node tests were written first and failed for the chase (six
cases, every block size); with the chase they pass, and every existing node test passes
unchanged. The session tests
were written before the commands but could not compile without them, so their first
run was after the code: all twelve passed but for one refusal the test itself got
wrong (a valid move), now replaced by one that is refused. For the held pedal, the
node tests were written first and four cases failed at every block size (the split
sought into, the loop inside it, a window played into and a window's start trimmed
ahead while playing); with the change they pass, and every other node test passes
unchanged. The view tests for the inherited message were written before the view
change and pass with it; they were not run red first.

## Review

**2026-12-12, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* Shared files only gained lines. Fixed: 17 lines past 90 columns, which the
line-length check would have failed; `controller move` with numbers typed out of order
could swap two messages on one beat, so a pedal's press could land after its release
(the moved messages now go back in the content's order, and a test covers it); the
bare 128, 129 and 130 in `Controllers.cpp` are named; `clipContent` is `clipNodeOf`, as
it returns the node, and `kChased` is `kChaseSlots`; `runController` no longer checks
its words a second time. Declined: the number parser, the position reader and the
target that repeat `Session.cpp`'s note ones, since the shared-file rule keeps
`Session.cpp` to added lines while tickets 01 and 03 change it; `insertAfter` and
`without`, which repeat two small helpers of `Notes.cpp`, kept beside the edits that
use them; the controller mapping that the clip node and `Controllers.cpp` both spell,
since the node layer knows no DAW controller name and its slot is private; `Notes.h`
holding the content section both edit files share. Put to the user: `CONTEXT.md` calls
a **Controller** a MIDI message, where the code and the spec name the kind (`cc64`) a
controller and its messages controller messages, and has no entry for the chase.

*Spec.* Every Behaviour and Proof item implemented and proved; no scope creep. Fixed:
the move that could reorder messages on one beat (as above); `docs/daw.md`'s "Editing
while playing" now says a clip added or split while playing chases. On the two choices
put to it: the chase at a `Place` is kept, as the clip already starts there as at a
play-from; the chase from an ended window was withdrawn, as "Decided here" records, and
the existing node test line it had changed is back as it was.

**Checks.** Debug, all targets: 27 of 28 tests passed in the first full run; the 28th,
`graph_editor_app`, failed with "app did not close normally" while two other sessions
built beside it, and passed when run again; it never uses a clip. After the review
fixes: Debug, all targets, 28 of 28 pass. The `web` preset, built here with emsdk under
Node on this Windows host: `node_tests` passes, and `daw_controller_tests` passes but
for its save-and-reopen case, which cannot find the linked soundfont again; `daw_tests`'
own save-and-reopen case fails the same way on this host, on code this ticket does not
touch, so it is Node on Windows, and CI runs the web job on Linux.
`daw_controller_tests` links with memory growth and Node's raw file system, as
`daw_tests` does. `check_docs.py`, `git diff --check`, `check_public_content.py` and
`check_line_length.py origin/main HEAD` pass.

**2026-12-13, the held pedal.** Reviewed by one sub-agent for correctness over the
uncommitted change, by reading, not by running: no bug found in the clip node or the
view, the chase neither late nor sent twice at any block size, `begun_` and `ended_`
consistent, nothing allocated in `process()`. It found two gaps in the tests, both
closed: the tempo change in the played-into case lay more than a block after the
window's start, so the start's chase on the tempo path never ran (now 108 frames
after, in the start's block at sizes 331 and 4096; with that chase removed the case
fails at both, and passes with it); and the view tests had no two channels before a
window (now the last on channel 1 and the last on channel 2 are both marked). Checks:
Debug, all targets, 30 of 30 pass after merging `origin/main` at `d6715b9`;
`node_tests` and `daw_controller_tests` pass again after the review's test changes.
`check_docs.py`, `git diff --check` and the 90-column rule pass on the change.
