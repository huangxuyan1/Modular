# 07: DAW commands on the journal, `undo` and `redo`

**What to build:** every DAW command as one atomic batch, and undo in `daw_cli`. See the
[spec](../spec.md): "The journal".

**Musician.** `undo` takes back my last command, whatever it was, and prints what it
undid. `redo` brings it back. `track remove Bass` then `undo` gives Bass back with its
clips, name, place and sound, and its soundfont is not read from disk again.

**Blocked by:** 01 (Structured view data and ids), 02 (The workspace journal).

**Status:** ready-for-agent

**Behaviour**

- [ ] The DAW's templates and edits go through the workspace's edit calls. Each command
      that changes the project is one batch.
- [ ] A command that fails leaves the project as it was by rolling its batch back.
- [ ] `undo` and `redo` are commands. Each prints one line naming what it undid or redid,
      or says there is nothing to undo or redo.
- [ ] New and Open clear the journal.
- [ ] Undoing back to the saved state reads as saved: the unsaved-changes notice does not
      fire.
- [ ] The violations and warnings print after `undo` and `redo` as after any change.
- [ ] `help` lists both commands.

**Proof**

- [ ] Session tests: after each existing command, `undo` gives back the views, the saved
      bytes and the bounce from before it, and `redo` those from after it.
- [ ] A removed track returns with the same ids; its soundfont loader is not called again.
- [ ] A command made to fail halfway leaves the saved bytes unchanged.
- [ ] Every existing session, project-file, rules and program test passes.
- [ ] `docs/daw.md` describes `undo`, `redo` and what a failed command leaves.
