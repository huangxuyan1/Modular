# 11: Clip window and clip commands

**What to build:** clip editing from the command line. See the [spec](../spec.md): "Notes and clips".

**Musician.** `clip new` gives me an empty clip to write in. `clip copy` repeats a clip
at another bar or on another track. `clip split` cuts one in two. `clip trim` moves an
edge without losing the notes outside it, so trimming back brings them home.
`clip rename` names it.

**Blocked by:** 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** done

**Behaviour**

- [x] The clip node gains a content offset beside its start and length, and plays only the
      window: a note that starts before the window is not sounded, and a note still held
      at the window's end is released there. Its codec saves the offset and still opens
      clips saved without one.
- [x] An imported clip's window is its whole file, so existing projects bounce the same
      bytes.
- [x] `clip new` (four bars by default), `clip rename`, `clip copy` (same or another
      track), `clip split` (a copy and two trims) and `clip trim` (either edge). Exact
      spellings are this ticket's, in the style of the existing commands.
- [x] A copy is independent of its source.
- [x] The view data and the arrangement text view show each clip's window. Each command is
      one undoable batch.
- [x] `help` lists the new commands.

**Proof**

- [x] Node tests: the window silences what lies outside it and releases held notes at its
      end, at several block sizes; a clip saved before the offset existed opens and plays
      the same.
- [x] Session tests: each command's effect on the views, the saved file and the bounce;
      split bounces the same as the unsplit clip except for a note crossing the split,
      which ends there; trim and trim back bounces the original bytes; each refusal
      changes nothing; undo and redo of each.
- [x] Existing projects' bounces are byte-identical.
- [x] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

## Delivery record (2026-12-04)

Built in `nodes/` (`ClipNode` in `TimelineNodes.h`, its codec in
`PrimitivePersistence.cpp`) and `apps/daw/` (`Project`, `Edits`, `Session`, `ViewData`,
`Views`); tested in `tests/test_nodes.cpp`, `tests/test_timeline_persistence.cpp` and
`tests/test_daw_session.cpp`; documented in [daw.md](../../../docs/daw.md#clip-editing),
[node-io.md](../../../docs/node-io.md#clipnode),
[graph-persistence.md](../../../docs/graph-persistence.md#timeline-representation) and
`CONTEXT.md` (**Clip window**). No kernel or workspace code changed.

**Decided while building**

- **Spellings.** `clip new <track> <position> [bars] [name]` (4 bars and the name `clip`
  by default; bars may have a fraction, more than 0 and up to 1000000),
  `clip rename <track> <clip> <name>`, `clip copy <track> <clip> <position> [to track]`,
  `clip split <track> <clip> <position>`, `clip trim <track> <clip> start|end <position>`.
  The name comes last, as in `clip import`.
- **The window's end.** Messages at exactly the end beat are sent, except a note-on;
  then every held note is released on the end's frame. So an imported file's own final
  note-offs and a pedal-up at its end are sent as before, and a split sends a note-on at
  the split beat only from the second half.
- **Codec.** Save writes `modular.clip/2` (`start length offset count`, then the
  entries). `modular.clip/1` stays in `timelineCodecs()` as an open-only codec (its
  `matches` is false) and opens with no offset; the next Save writes version 2.
- **Trim keeps the content still.** The content's place on the timeline,
  start − offset, is held fixed: a start-edge trim sets start, offset and length from it,
  and the start edge may not go before it (the offset never goes below zero). The end
  edge may go past the content's last message; the window then plays silence.
- **Split** is a copy at the clip's own start with the start edge trimmed to the split,
  and the clip's end trimmed to it, all in one batch. Both halves and a copy keep the
  source's name.
- **No-op edits record nothing.** A trim to where an edge is, like `clip move` to its
  start, skips `changeSetting`.
- **View data.** `ClipView::offset`; `view` always prints ` offset X` after `length` (the
  form only grows); the arrangement adds `, content from B:b` only when the offset is
  not zero, so existing arrangement text is unchanged.
- **Where the code went.** Window edits are appended to `Edits.*`, `addClip` beside
  `importClip` in `Project.*` (both through one `placeClip`), the commands beside the
  other clip commands in `Session.cpp`; the new session tests are one section at the end
  of `tests/test_daw_session.cpp`, to keep the sibling tickets' merges small.

**Checks**

- Red then green: the node window tests failed to compile (no `offset`/`setWindow`)
  before the node code; the codec tests failed before `modular.clip/2`; the session tests
  failed (8 test cases) before the commands. Mutation checks afterwards: removing the
  release at the window's end fails the split test's crossing note; letting a note-on
  at the end through is caught by the node test and is not audible in a bounce with
  the test font.
- **Byte identity, across builds.** A temporary, uncommitted test bounced three
  imported-clip projects (the session tests' song; it moved and at tempo 97; and a file
  with two overlapping notes of one key, notes ending at the file's end and overlapping
  clips on one track) with a build of `origin/main` (`a440f19`) and with this branch:
  the three WAV files are identical (SHA-256). The committed proof is the `/1` test (a
  clip saved before the offset opens and plays the same events) and the node test that
  a window past a clip's last message changes nothing heard.
- Full Windows suite, `scripts/build_windows.ps1`: Debug 25 of 25, Release 25 of 25,
  the `desktop` tests included (run before the last commit, which changes one comment).
- `python scripts/check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check`: clean.

**Review** (`/code-review` over `git diff origin/main...HEAD`, two separate reviewers)

- Standards: no hard violation; the window's setter checks everything before changing
  anything, as a setting step must; no throw on the process path; the codec is versioned
  per node. Fixed: the comment on `kMostBars`. Left as judgement calls: `clip split` and
  `clip trim` check the edges in `Session.cpp` for their messages, which quote the typed
  position, and the edits check them again; `barsText` repeats the arrangement's
  bar/bars wording; `(start, length, offset)` travels as three numbers, as start and
  length did before; recomputing a window from start − offset can drift by a rounding
  step for beats such as 0.1 that are not exact in binary (exact for the beats and
  fractions the tests and typical positions use).
- Spec: every Behaviour and Proof item met; raised the cross-build byte check as not
  committed (recorded above), the start edge stopping at the content's beginning (a
  policy choice above) and the small additions (`clip new`'s name and fractional bars,
  no-op trims, the glossary entry).

**Left open**

- **A note-on with no note-off** in an imported file used to sound on until Stop; it is
  now released at the file's end, the clip's window end. Such projects do not bounce the
  same bytes. Files whose notes are paired, which every test file and the byte check
  use, are unchanged. This follows the spec ("a note still held at the window's end is
  released there"; ticket 12: "one with no note-off ends at the content's end") but
  narrows "existing projects bounce the same bytes".
- **Content end** for ticket 12: the node keeps no content length apart from its window,
  so "the content's end" is ticket 12's to define (for example the later of the last
  message and the window's end).
- **Edits while playing** (ticket 09): after `setWindow` a running clip must find its
  cursor and window end again from its last anchor.
