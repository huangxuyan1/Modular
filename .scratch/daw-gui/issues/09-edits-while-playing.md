# 09: Edits while playing in `daw_cli`

**What to build:** editing a song without stopping it. See the [spec](../spec.md): "Editing while playing".

**Musician.** While it plays I move a clip, remove a clip, add a track and undo. Each is
heard within about a tenth of a second. The tracks I did not touch play on with no
click, no restart and no cut note. A track I add during playback does not make the sound
stutter while its soundfont loads.

**Blocked by:** 03 (A recompile carries running nodes over), 07 (DAW commands on the
                journal, `undo` and `redo`).

**Status:** done

**Behaviour**

- [x] Commands that change the project run while playing. `error: stop before editing`
      remains only for `new`, `open` and `bounce`.
- [x] The play loop and the session share one lock: the loop holds it for a block, a
      command takes it between two blocks. After a structural edit the next Engine is
      built under the carry-over contract.
- [x] A value change (tempo, a clip's start) sets its node between blocks and does not
      rebuild the Engine.
- [x] Reading and parsing files and building a new track apart from the project happen
      before the lock is taken.
- [x] After a structural edit while playing, the transport sends its current place again
      as an anchor that does not jump the timeline. A clip added by the edit starts from
      there and sounds no note that began earlier.
- [x] A clip whose start changed while it runs finds its place from the last anchor at its
      next block, releases any held note the edit moved away, and sends nothing twice.
- [x] `undo` and `redo` work while playing.

**Proof**

- [x] Session tests by stepping the loop: a clip removed mid-song is silent from the next
      block; an untouched track's samples are identical to an uninterrupted run through an
      edit elsewhere; a track added mid-song sounds from the current place.
- [x] A clip moved while it holds a note releases it and plays on; no note is sent twice.
- [x] Undo of a removal mid-song brings the track back sounding.
- [x] The lock is exercised with the real worker thread: commands issued while it plays,
      repeated, with no deadlock and no failure message.
- [x] `docs/daw.md` replaces the stop-before-editing section with what applies while
      playing.

## Delivery record (2026-12-04)

Built in `apps/daw/` (`Playback`, `Session`, `GraphShape`, and the split of `makeTrack`
and `setTrackSound`) and in three nodes (`TimerNode`, `ClipNode`, `LoopNode` in
`TimelineNodes.h`; `EventMergeNode`; `SoundFontNode`). Tested in
`tests/test_daw_session.cpp` and `tests/test_nodes.cpp`; documented in
[daw.md](../../../docs/daw.md#editing-while-playing) and
[node-io.md](../../../docs/node-io.md#the-transport-message). No kernel or workspace code
changed, and nothing goes beyond ADR-0011.

**How it works**

- *One lock.* `Playback` owns a mutex. The play loop holds it for each block (the Engine's
  block and the write to the device). `Session::command` takes it, through
  `Playback::hold()`, around every batched command and around `undo` and `redo`. The
  worker never waits for the lock: it tries, and yields to a waiting command after the
  block it is in, so a command waits one block at most and `stop` can end the worker
  while the command holds the lock.
- *The shape decides.* After the command's edits, still inside its batch,
  `Playback::follow` compares the graph's shape (`GraphShape`: every node object, port and
  wire at every depth) with the shape the Engine was compiled for. Equal: a value change,
  and nothing is built. Different: a structural edit, and the next Engine is built with
  `Engine(Graph&, Engine&&)`. No list of commands exists, so commands that arrive later
  are safe while playing as written.
- *Slow work first.* `track add`, `track sound` and `clip import` are in two parts: the
  command function checks its words, reads and parses its file and (for `track add`)
  builds the track apart from the project, then returns the edit, which the session runs
  under the lock. `makeTrack` is `buildTrack` then `insertTrack`; `setTrackSound` takes a
  parsed soundfont.

**Decided while building** (node and app policy; recorded here as the ticket asks)

- **A new anchor kind, `Place`,** is how the transport "sends its current place again".
  A tempo anchor would have re-anchored every follower, and the frames computed from the
  new anchor can differ from the old ones in the last bit, which would break "identical
  to an uninterrupted run". A clip that follows ignores `Place` altogether; one that
  follows nothing starts from it. `TimerNode::announce()` asks for one, sent after a
  tempo anchor when the same block has one, and the timer's own anchor does not move. The existing rule that a tempo anchor before any play-from is
  ignored stands.
- **A removed clip's held notes are released through the merge it fed.** A removed node
  gets no more blocks, so the clip cannot send its own note-offs, and a looping sample
  would sound forever. `ClipNode::releases()` says what it holds;
  `EventMergeNode::sendNext()` sends an event first in the next block; `follow` joins the
  two for every clip the edit took away whose merge still runs. A removed track needs
  nothing: its instrument goes with it.
- **A moved clip releases everything it holds.** The spec says it "releases any held note
  the edit removed or moved away". A move moves every note, so all are released; the clip
  then plays the entries not yet due at the next block's first frame under its anchor.
  Keeping a held note that an edit did not touch is for ticket 12's note edits.
- **`track sound` while playing cuts what the old soundfont node was sounding.** The
  command replaces the node (ticket 07), so the old voices end with it and the next notes
  play the new sound.
- **Nodes that read settings in `prepare()` only** (ticket 03's note). Of the clip, the
  timer, the MIDI file node and the soundfont node, the DAW's commands change only the
  clip's start and the timer's tempo and position in place. The timer was already safe;
  the clip is handled above. `track sound` replaces its soundfont node, which is then
  prepared as a new node. The MIDI file node is not in a DAW project. Nothing else needed
  a change.
- **Undo and redo of a removal start a new running life.** The journal gives the same
  nodes back, but the recompile at the removal released them, so they are prepared again
  and join at the place anchor: a track that comes back sounds from the current place.
- **A failed recompile is a failed command.** `follow` throws with the running Engine
  whole; the session rolls the batch back (or walks an undo or redo back) and calls
  `Playback::settle`, which recompiles for the restored graph, as the kernel contract
  asks. Only if that also fails does the loop stop, and the next reply prints
  `playback stopped:` with the reason.
- **The timer and the main output are found again after each recompile.** A timer that
  was replaced gets the old one's position and plays on from there. No command does this
  today; ticket 14's first `loop` on an older project will.
- **`Session::enginesBuilt()`** is a counter for tests. A recompile is built to be
  inaudible, so nothing heard can prove that a value change built none.
- **A mistyped command while playing** now answers `unknown command`, as when stopped.
- **`track sound` with a file that does not parse** now fails before the batch, since the
  file is parsed first; one whose file lacks the preset still fails halfway and is rolled
  back, which ticket 07's test keeps checking.

**Checks**

- *Red, then green.* The session tests were written first and run against stubs: eleven
  cases failed, each on `error: stop before editing` or on a missing rebuild, and passed
  with the code in. The node tests were written before the node code but first ran with
  it, so they were then checked by breaking the code on purpose: with the merge's
  `sendNext`, the timer's `announce` and the clip's re-placing each switched off, the
  removed-clip, removed-track, added-track and moved-clip cases failed. The tempo case
  below was written failing after review.
- *Full Windows suite*, `scripts/build_windows.ps1`, on the final code: Debug 25 of 25
  and Release 25 of 25, the two `desktop` tests included. One earlier Debug run had
  `graph_editor_app` time out at 30 seconds while three other sessions were building; it
  passed in each of the next two full runs, and this ticket does not touch the editor.
- `python scripts/check_docs.py` (0 problems), `check_line_length.py`,
  `check_public_content.py` and `git diff --check`: clean.
- The `web` preset was not run locally; CI runs it.

**Review**

`/code-review` over `git diff origin/main...HEAD`, two separate reviewers.

- Spec: every Behaviour and Proof item is met and each Proof item has a test that proves
  it. One real fault, fixed: a tempo change and a structural edit between the same two
  blocks left the new clip silent, because the timer dropped its place anchor when it
  sent a tempo anchor, which starts nobody. The place anchor now follows the tempo
  anchor, with a session test that failed first. Raised and kept: no test proves that
  files are read before the lock is taken (the order is plain in `Session::command`, and
  a test would need a hook inside the lock); the timer replacement and `enginesBuilt()`
  go beyond the ticket's letter (both explained above).
- Standards: no hard violation; the kernel and the workspace are untouched and the new
  process paths neither throw nor allocate. Fixed: the worker noted a failure after
  letting go of the lock, which could race with `settle`; the comment on `hold()` now
  excepts `step()`; an `Edit` says it runs once. Kept, as judgement calls: command names
  are tested in several places in `Session.cpp` (a table would gather them, and three
  sibling tickets are adding commands there now); `Playback` knows that a clip feeds a
  MIDI merge; `ClipNode::releases()` repeats the loop of `releaseHeld()`;
  `sendNext` takes any payload type; the names `Ends`, `planned` and `walks`.
  Noted: `GraphShape` reads a supernode's ports and its inner graph, boundary nodes
  included, which is where a port's mapping lives.

**Left open**

- Nobody has heard this through a sound card. The tests step the loop into a device of
  their own, and one drives a real worker thread against a paced device.
- The milestone's bar of an edit heard within a few blocks at a 256-frame buffer needs a
  callback-driven backend (ADR-0011).
- A new soundfont node is prepared, and the Engine compiled, between two blocks. Neither
  is felt at this spec's sizes; the probe's two findings stay open.
- The play loop holds the lock while the device takes a block, so a command waits up to
  one block. A device that blocks for long would make commands wait as long.

## After merging tickets 08, 11, 13 and 14 (2026-12-05)

`main` moved four times before this ticket's turn to merge. What changed here beyond
the merge itself:

- **The loop command** no longer refuses while playing. Its range and switch are values
  the loop node reads at its next block. The first `loop` on a project saved before the
  transport supernode replaces the timer while it plays: the new timer and its loop node
  take the beat heard, and `undo` hands it back the same way (the beat heard is the loop
  node's where there is one).
- **The mixer commands** had no refusal of their own; they were refused by the session's
  old list of allowed commands, which this ticket replaced. They are value changes and
  build no Engine.
- **A fault the merge brought out, fixed.** Ticket 13's meters were read by walking the
  project on the play loop's thread. With commands now reading the project while the
  song plays, two threads read a supernode's ports at once, which re-derives them into
  one buffer: the worker-thread test crashed or lost a track. `LevelMeters::find()` now
  notes the meter nodes on the session's thread, at Play and after each command while
  the loop is held, and `take()` reads those nodes only. Decision: the play loop's
  thread never walks the project.
- **`ClipNode::setWindow()`** marks the clip edited as `setStart()` does, and a clip
  finding its place again keeps to its window: a window whose end is behind has ended.
  So `clip trim` is a value change heard at the next block. `clip split` trims the clip
  and adds one: a note sounding across the cut is released (the decision above for a
  moved clip; ticket 12 may refine it).
- **`BuiltTrack`** carries the transport and its output in place of the timer.
- **Tests** for each new family while playing, undo and redo included: clip trim, split,
  copy, new, rename and a gesture's run (`test_daw_session.cpp`); volume, pan, mute, solo,
  a gesture, and the meters following a track added and removed (`test_daw_mixer.cpp`);
  the loop switched, moved, and the upgrade (`test_daw_transport.cpp`). The two tests
  that expected the old refusals are replaced by these.
- A mixer change is compared from the block after its 5 ms ramp. A bounce made in a test
  while its session plays moves the loop node's position, so one test reads `status`
  first; the product refuses bounce while playing.
- **After PR 79** (the race fix on `main`): one mechanism. `LevelMeters::find()` is
  `main`'s, with its preallocated levels, and runs at Play and again after each command
  while the loop is held, so a removed track's meter is gone before the next `take()`.
  It builds its list apart and keeps the levels when the meters found are the same, so
  a command does not blank the meters for a block. The worker-thread test adds and
  removes a track forty times with the meters read; a stepped test checks the levels
  follow.
