# 11: Clip window and clip commands

**What to build:** clip editing from the command line. See the [spec](../spec.md): "Notes and clips".

**Musician.** `clip new` gives me an empty clip to write in. `clip copy` repeats a clip
at another bar or on another track. `clip split` cuts one in two. `clip trim` moves an
edge without losing the notes outside it, so trimming back brings them home.
`clip rename` names it.

**Blocked by:** 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** ready-for-agent

**Behaviour**

- [ ] The clip node gains a content offset beside its start and length, and plays only the
      window: a note that starts before the window is not sounded, and a note still held
      at the window's end is released there. Its codec saves the offset and still opens
      clips saved without one.
- [ ] An imported clip's window is its whole file, so existing projects bounce the same
      bytes.
- [ ] `clip new` (four bars by default), `clip rename`, `clip copy` (same or another
      track), `clip split` (a copy and two trims) and `clip trim` (either edge). Exact
      spellings are this ticket's, in the style of the existing commands.
- [ ] A copy is independent of its source.
- [ ] The view data and the arrangement text view show each clip's window. Each command is
      one undoable batch.
- [ ] `help` lists the new commands.

**Proof**

- [ ] Node tests: the window silences what lies outside it and releases held notes at its
      end, at several block sizes; a clip saved before the offset existed opens and plays
      the same.
- [ ] Session tests: each command's effect on the views, the saved file and the bounce;
      split bounces the same as the unsplit clip except for a note crossing the split,
      which ends there; trim and trim back bounces the original bytes; each refusal
      changes nothing; undo and redo of each.
- [ ] Existing projects' bounces are byte-identical.
- [ ] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.
