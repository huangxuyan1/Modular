# 01: Structured view data and ids

**What to build:** one reading of the project that every view comes from, and ids a command can use. See
the [spec](../spec.md): "Structured view data" and "Ids in commands".

**Script author.** `tracks` and `arrangement` print each track's and clip's id. Any
command that names a track or a clip also accepts `#<id>`, which never shifts when other
tracks or clips are added, renamed or removed. A new command prints the whole reading in
one stable serialized form.

**Project owner.** The text views are a printing of one structured reading of the graph,
its annotations and the transport's status. Nothing is read from anywhere else.

**Blocked by:** None (can start immediately).

**Status:** done

**Behaviour**

- [x] One function of the project returns the structured view data: the tempo, the
      transport status, each track (id, number, name, instrument description), each clip
      (id, number, name, start, length), one entry per node the DAW does not recognize,
      and the violations and node warnings.
- [x] `tracks`, `arrangement`, `status` and `problems` print from that data. Their layouts
      change only by the ids, once.
- [x] Every command that takes a track or a clip accepts `#<id>` beside a name or a
      number. An id that names nothing is an error that changes nothing.
- [x] A command prints the serialized view data. Its form is stable text: the same project
      prints the same bytes.
- [x] The data is built so later tickets can add fields (mixer values, loop range, notes)
      without changing its users.

**Proof**

- [x] Session tests: ids survive a rename, a move and the removal of another track or
      clip; each command accepts an id.
- [x] The existing session, project-file and rules tests pass with their layouts updated
      for the ids.
- [x] A test runs the real `daw_cli` twice: a script builds a song, prints the serialized
      view data and saves; a second process opens the file and prints it again; the two
      printings are identical byte for byte.
- [x] The same commands on a new project mint the same ids in two separate runs.
- [x] `docs/daw.md` shows the new layouts, the id form and the new command.

## Record

**2026-12-04.** Built on `claude/gui-01-view-data-and-ids-0bb81a`.

- *View data.* New `apps/daw/ViewData.{h,cpp}`: `struct ViewData` (tempo; a
  `TransportView` with playing and position; `TrackView`s with id, number, name,
  instrument and their `ClipView`s with id, number, name, start and length in beats;
  `OtherView`s; `ProblemView`s) and `readView(project, playing, projectFile)`.
  `Session::view()` returns it for the session's project, so a window needs only
  `Session.h` and `ViewData.h`. Each struct has defaults and is filled by member, so a
  later ticket adds a field without touching its readers.
- *Printing.* `Views.h` prints `tracks`, `arrangement`, `status` and `problems` from the
  data, and `problemLines` (after each change, before play and bounce) too. `Rules.h`
  now returns structured problems (`problemsOf`) in place of text; nothing outside the
  session used the old text functions.
- *Serialized form.* `serializeView` and the `view` command, which also runs while
  playing. A record per line, a keyword then key/value pairs; numbers by `std::to_chars`
  shortest round trip; text quoted with `"`, `\` and line feeds escaped.
- *Docs.* `docs/daw.md` (ids, the layouts, a View data section, `view` in the table and
  in the commands that run while playing, verification); `CONTEXT.md` gains **View
  data**.

**Decided here** (app policy the spec left to this ticket):

- *Layout.* The id follows the number: `1. #8 Bass: ...`, `   1. #10 riff: ...`.
  `other:` lines keep their `node 7` form: they already printed an id, and no command
  takes such a node.
- *A clip's id* is its node id inside its track's graph, as the graph mints it, so a
  clip and a track, or clips of two tracks, may share one. A clip command names its
  track too, so this is never ambiguous; a window must send the clip's own track.
- *Id form.* Only `#` followed by digits is an id. An id naming no track, or no clip of
  that track, is `error: track: no track #99` or `error: clip: Bass has no clip #99`.
  Any other word starting with `#` is a name (`#1-bass`).
- *Names of the id form are refused* by `track add`, `track rename` and `clip import`
  (also a file stem used as the name): `error: track: #7 is an id, not a name`. This
  makes an id always mean an id. It is a new refusal; a name of that form in a file
  saved before still opens and is reached by its number. **Question for the user** in
  the PR.
- *Status* keeps its layout and its error without a timer.
- *The serialized form* prints no header and no version; it is for comparing two
  printings, and the GUI reads the struct.

**Red and green.** The session tests for ids, the view data and `view` were written
first and failed to compile against the old session (`Session::view` missing); after
the code they passed, and the existing layout tests then failed only by the ids and
were updated once. The `daw_cli` fresh-process test was written after the `view`
command existed, so it was never seen red. The review's `#bass` case was added as a
test with its fix.

**Checks.** See the PR for the head SHA: `scripts/build_windows.ps1` in Debug and in
Release, `python scripts/check_docs.py`, `check_line_length.py`,
`check_public_content.py` and `git diff --check`.

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `a731ef9`, on its
two axes.

*Standards.* Fixed: five lines over 90 columns; `pick` read every word starting with
`#` as an id while names refused only `#` and digits, so a name like `#1-bass` was
accepted and then unreachable (both axes found it; `pick` now uses the id form, with a
test); the id text was built in two files and the problem kind's word in two
(`idText` and `kindWord` in `ViewData.h` now); `Session::view()` sits after the
constructors. Declined: `problemsOf` returning raw text and the reader adding the
track prefix (the prefix is the rules' wording and printing it is all any reader
does); renaming `TrackView` and its kin to `...Data` (the glossary's **View data**
entry covers them); `#7` in `other:` lines (see above).

*Spec.* Nothing missing. Noted: the refusal of id-form names is not asked for by the
spec (question above); `ProblemView::track` and `OtherView::kind` are extra fields for
later panes; clip ids can match across tracks (decided above). The fresh-process test
uses the existing song script; tickets that add features should widen it, as seam 2
asks for "a song using every feature" by ticket 19.
