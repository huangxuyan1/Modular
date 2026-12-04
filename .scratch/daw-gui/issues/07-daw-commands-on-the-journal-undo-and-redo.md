# 07: DAW commands on the journal, `undo` and `redo`

**What to build:** every DAW command as one atomic batch, and undo in `daw_cli`. See the
[spec](../spec.md): "The journal".

**Musician.** `undo` takes back my last command, whatever it was, and prints what it
undid. `redo` brings it back. `track remove Bass` then `undo` gives Bass back with its
clips, name, place and sound, and its soundfont is not read from disk again.

**Blocked by:** 01 (Structured view data and ids), 02 (The workspace journal).

**Status:** done

**Behaviour**

- [x] The DAW's templates and edits go through the workspace's edit calls. Each command
      that changes the project is one batch.
- [x] A command that fails leaves the project as it was by rolling its batch back.
- [x] `undo` and `redo` are commands. Each prints one line naming what it undid or redid,
      or says there is nothing to undo or redo.
- [x] New and Open clear the journal.
- [x] Undoing back to the saved state reads as saved: the unsaved-changes notice does not
      fire.
- [x] The violations and warnings print after `undo` and `redo` as after any change.
- [x] `help` lists both commands.

**Proof**

- [x] Session tests: after each existing command, `undo` gives back the views, the saved
      bytes and the bounce from before it, and `redo` those from after it.
- [x] A removed track returns with the same ids; its soundfont loader is not called again.
- [x] A command made to fail halfway leaves the saved bytes unchanged.
- [x] Every existing session, project-file, rules and program test passes.
- [x] `docs/daw.md` describes `undo`, `redo` and what a failed command leaves.

## Delivery record (2026-12-04)

Built in `apps/daw/` (`Session`, `Project`, `Edits`), tested in
`tests/test_daw_session.cpp`, documented in [daw.md](../../../docs/daw.md#undo-and-redo).
No kernel, workspace or node code changed.

**Decided while building**

- **Which commands are batches.** `Session::command` runs every command but `new`,
  `open`, `save`, `quit`, `undo` and `redo` inside one batch, views and Play included:
  a batch that records nothing is no step (ticket 02), so they cost nothing and a later
  command cannot forget to be one. `new` and `open` replace the workspace, and with it
  the journal, so they are no batch.
- **The label is the line as typed,** without the spaces around it: `undid track remove
  Bass`. The workspace fixes a batch's label at `beginBatch`, before the reply exists,
  and the typed line is also what a script replays.
- **Nothing to undo is not an error.** `nothing to undo` and `nothing to redo` are plain
  lines and `failed()` stays false, so a script running `undo` once too often goes on
  with exit status 0.
- **`seek` is not a step.** The playhead is not saved (docs/daw.md, "Save, Open"), so
  `seek` sets the timer's position directly, outside the journal, and undo leaves the
  playhead where it is. Play and bounce move it the same way, as before.
- **No-op edits record nothing.** A tempo set to the tempo it has and a clip moved to the
  start it has skip `changeSetting`, as annotation writes of the same value already did,
  so they make no empty step and drop nothing that could be redone.
- **`track sound` replaces the soundfont node.** Reloading the node in place could only
  be undone by reading the old file again, which the spec rules out for a removed track
  and which fails once the file is gone or changed. So the command takes the old node
  out (the journal keeps it alive, loaded) and adds a new one on its wires with its voice
  limit; undo puts the old object back. The node's id inside the instrument changes,
  which no view shows. Annotations on the old soundfont node leave with it; the DAW
  writes none there. One existing test held a reference to the node across
  `track sound`; it now reads the node again after the command (the only change to an
  existing assertion).
- **The halfway failure is real, not staged.** `track sound` reads its file only after
  the old node is out, without the trial load it did before, so a file that does not
  parse or lacks the preset fails halfway and the rollback puts the old node back. The
  proof test drives exactly that; the old checks-first trial is gone.
- **Mix inputs** grow by `addPorts` around `MixNode::configure` and shrink by
  `removePort`, so undo and redo put the same port ids back.
- **A rollback that is refused** (only an edit made around the journal could cause it)
  commits the batch instead, so the session keeps working and the change can be undone.
- **`undo` and `redo` while playing** answer `stop before editing`, like every edit;
  ticket 09 lifts that.

**Checks**

- Red then green: the undo tests and the `help` line ran failing first (`unknown command:
  undo`) before the session code. A deliberate breakage afterwards (the rollback replaced
  by a commit) failed the halfway test and the existing `track sound` refusal test.
- Full Windows suite, `scripts/build_windows.ps1`: see the PR for Debug and Release
  results.
- `python scripts/check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check`: clean.
