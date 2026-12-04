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
  follows nothing starts from it. `TimerNode::announce()` asks for one, and the timer's
  own anchor does not move. The existing rule that a tempo anchor before any play-from is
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

EVIDENCE

**Review**

REVIEW

**Left open**

- Nobody has heard this through a sound card. The tests step the loop into a device of
  their own, and one drives a real worker thread against a paced device.
- The milestone's bar of an edit heard within a few blocks at a 256-frame buffer needs a
  callback-driven backend (ADR-0011).
- A new soundfont node is prepared, and the Engine compiled, between two blocks. Neither
  is felt at this spec's sizes; the probe's two findings stay open.
- The play loop holds the lock while the device takes a block, so a command waits up to
  one block. A device that blocks for long would make commands wait as long.
