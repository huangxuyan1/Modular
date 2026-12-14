# 11: Time signatures in the window

**What to build:** a waltz set with the mouse, and bars in the window that follow the
time signatures. See the [spec](../spec.md): "The window" and its gestures, and "Tempo
and time signature".

**Musician.** Under the ruler I set 3/4 at bar 9, drag it to bar 13, or remove it. The
ruler, the counter and the piano roll's ruler count bars as the signatures say, and
nothing on the timeline moves.

**Blocked by:** 03 (Time signatures).

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] A time-signature lane under the ruler draws the changes from the view data. Setting
      one at a bar sends `signature`; dragging one to another bar and letting go sends
      `signature move`; removing one sends `signature remove`. A drag lands only on the
      bar lines the command takes.
- [x] The ruler, the counter and the piano roll's ruler draw bars through the list. The
      window's own bar arithmetic reads the list from the view data, since the build
      check keeps the DAW's formatting out of reach.
- [x] Clips, notes, the loop range and the playhead stay where they are on the timeline
      when a signature changes.
- [x] Every gesture ends in one command line, and undo takes back one gesture at a time.
- [x] The build check's list of allowed view-data records grows by the signature records
      and by nothing else.

**Proof**

- [x] Plain C++ tests: bars and the counter's reading through changes to 3/4, 6/8 and 7/8
      at given positions; the lines a set, a drag and a removal send.
- [x] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; the ruler and the counter after a change.
- [x] The build check and the purity check pass.
- [x] `docs/daw-gui.md` follows.

**Shared files.** The ruler, which 13 adds the tempo lane under. The piano roll, where 12
adds its controller lane beside this ticket's ruler change. The window's wiring of its
views and the build check's record list, with 10 and 12.

## Delivery record

**Built.** Branch `claude/auto-11-window-signatures-343634`, from `origin/main` at
`a52a02f` (tickets 01 to 07 merged), with ticket 03's follow-up (PR 107, a position
counts the bar's own beat) merged through `origin/main` before delivery.

- *The song's bars* (`apps/daw_gui/Signatures.h/.cpp`, plain C++): `Bars` from the view
  data's signature list, counting each change's bar as the DAW does; positions and the
  counter in each bar's own beat, rounded and written as the DAW writes a position;
  `Grid` (off, notes, a bar's own beats where wide enough, bar lines) for every snap;
  `gridLines` and `numberedBars` for both rulers.
- *The signature lane* (`SignatureLane.h/.cpp`, plain C++; `WindowSignatures.cpp`,
  drawing): one line under the ruler; its menu sets a signature at a bar or removes a
  change, a double click or **Other...** types one, and a change dragged lands on the
  bar lines of the bars without it that `signature move` takes.
- *Every caller* of the old 4/4 calls converted: the arrangement's drags, drop, new
  clip, trim, copy, split, duplicate, the ruler's seek and loop handles, the piano
  roll's snap (Beat and Bar on the song's bars, a note's length from each bar's start),
  its grid and ruler, the counter and its slot. `kBeatsPerBar` is gone.
- *The build check's list* is unchanged: `SignatureView` was already allowed (ticket
  03), and the window names nothing else new. `docs/daw-gui.md` lists it (and
  `ControlView`, which the check already allowed).
- *Docs.* `docs/daw-gui.md`: the counter, the ruler, the grid, a new "The signature
  lane" section, the piano roll's snap and lines, layers, the build check, the claim's
  replay test and verification.

**Decided here (report to the user).**
- The counter's third field is the sixteenth inside the bar's own beat: two in an
  eighth, eight in a half note, one in a beat shorter than a sixteenth (x/32). **The
  user's ruling, 2026-12-14** ("keep all seven", relayed by the main session): kept.
- Beat lines, and the arrangement's beat grid, follow each bar's own beat once it is
  16 pixels wide; narrower, that bar snaps to bar lines. So at 16 to 31 pixels a
  quarter, a 6/8 bar snaps to its bar lines where a 4/4 bar beside it snaps to
  quarters. **The user's ruling, 2026-12-14** (the same answer): kept; a bar snaps only
  to the lines the ruler draws.
- The piano roll's **Beat** and **Bar** snaps follow the bar's own beat and bar lines;
  **1/32**, **1/16** and **1/8** count from each bar's start, a short bar's last cell
  ending at the change.
- The lane's menu offers 2/4, 3/4, 4/4, 5/4, 6/8, 7/8, 9/8 and 12/8 and **Other...**;
  the signature in force at the bar is ticked and sends nothing. A change dragged near
  its own beat stays there even when that is no bar line of the bars before it (after
  a short bar).
- The counter's slot is as wide as the longest counter in the song's signatures
  (`999.7.4` with a 7/8), so a signature with more digits widens it once.

**Red and green.** The bars module's tests were written first and failed to compile;
green with the module, but for the test that the session reads every position back,
which stayed red in 6/8 until ticket 03's follow-up (the DAW then counted quarters).
The lane's plain tests, then the window tests, likewise; the 6/8 window test went green
only with the follow-up. Existing tests changed: every line function in them takes the
4/4 bars (`kFourFour`), the piano roll's tests take a grid (`snapOf`), the layout tests
make room for the lane, and the claim's replay test sets 3/4 at bar 9 from the lane's
menu and drags it to bar 11.

**Merged after tickets 12 and 10.** `origin/main` was merged in twice more, after
PR 109 (ticket 12, the controller lane) and PR 110 (ticket 10, lanes under the tracks),
and their 4/4 calls converted in the merges:
- *The controller lane*: its add and move lines write positions in the song's bars, its
  drag snaps on the piano roll's snap grid read at the press, and its strip draws bar
  and own-beat lines through `gridLines`.
- *A control's lane*: `ShownLane::grid` is a `Grid` on the song's bars (`gridOf(timeline,
  barsOf(view))`), its point drag snaps with it, and the point lines take the bars.
- New tests for each: their lines in 6/8's eighths, a pedal block drawn on 6/8's
  eighths, and a lane point added in 6/8 snapping to an eighth that the session reads
  back at its beat.

**Checks.** See the PR. `graph_editor_app` (desktop) fails here as it does on plain
`main`: this machine's narrow remote display.

## Review

**2026-12-14, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No documented-standard breach but the doc's build-check list, which now
names `ControlView` too. Taken from the smells: `Grid::barLines()` returning the bars
is now `bars()` and the bar-line grid `Grid::barLines`; `Hit::Kind::SignatureLane`;
`signatureDrag_`; `Bars::signatureOf` in place of three `changes()[changeOf()]`
chains; `landing()`'s search bounded by the number of changes with a comment;
`Bars::isBarLine` and `Grid::kind()` removed as unused. Declined: bundling a beat and
its bars into one type (the DAW's `parsePosition`/`formatPosition` take them apart
too); one more file-local `inside()`, `topLeft()` and `text()`, as every window file
has its own; the typed field repeating the rename field's few lines. Its "blocking
bug", positions in the bar's own beat that the DAW did not read yet, was ticket 03's
follow-up, merged before delivery.

*Spec.* One bug, fixed: a position was written as 1 plus a binary fraction, so
`2:2.118` could leave as `2:2.1180000000000003`, and in 6/8 it rounded more coarsely
than the console; positions are now built from whole steps as the DAW writes them, with
tests. One inconsistency, fixed: the menu sent the signature already in force where no
change started, while the field sent nothing. Two proofs added: **Other...** in the
menu, and that a removal moves nothing on the timeline. Noted and kept: the grids
through the bars (the brief asked that every position a gesture sends go through the
list); the typed field and the menu's presets (setting a signature needs a way to name
one); the counter's slot; and the replay test's signature (the spec's "The window"
grows it).
