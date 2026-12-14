# 03: Time signatures

**What to build:** songs in 3/4, 6/8 or 7/8 from the command line, with bars that follow
them everywhere. See the [spec](../spec.md): "Tempo and time signature", "Commands" and
"View data and text views".

**Musician.** `signature 9 3/4` makes bar 9 the start of a waltz, and `signature` lists
every change. The bars in every view, and every position I type, follow the signatures,
and nothing on the timeline moves when I change one.

**Blocked by:** 01 (Controls), for the older-project fixture, which must be in before
this ticket changes the timer's codec.

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] The timer holds the time signatures as a list. Each change starts a bar, at a beat,
      with a numerator from 1 to 64 and a denominator of 1, 2, 4, 8, 16 or 32. The first
      is at bar 1 and can be changed but not removed. A new project, and one saved before
      this work, is in 4/4.
- [x] A bar is numerator × 4 / denominator beats, since a beat stays a quarter note: a bar
      of 6/8 is 3 beats, of 7/8 3.5.
- [x] `signature` lists the changes; `signature <position> <numerator>/<denominator>`
      sets one from a bar; `signature move <position> <position>` moves a change to
      another bar; `signature remove <position>` removes one. A change is set or moved
      only to a bar line of the signatures before it. Each command is one batch, refuses
      what it cannot do and changes nothing then, and is no step of undo when it changes
      nothing.
- [x] A change keeps its beat when an earlier one changes, and still starts a bar there,
      so the bar before it may come out short. No clip, note, loop range or saved position
      moves.
- [x] Typed positions read their bars through the list, and every view that prints a
      position prints it through the list, with its layout otherwise unchanged. ADR-0006's
      one function that assumes four beats to a bar reads the list, and so does every
      place that counts bars, such as a new clip's length in bars. How a beat inside a
      short or odd bar is typed and printed is this ticket's to decide and document.
- [x] The view data carries the list on the transport, and `view` prints it as new
      records.
- [x] Nothing heard depends on a signature: the bounce is unchanged by one, and so is the
      saved graph apart from the timer's list.
- [x] A signature is a value change: set between two blocks while playing, never
      recompiling.
- [x] The timer's codec gains a version holding the list. `modular.timer/1` still opens,
      in 4/4, and malformed content is refused.
- [x] `help` lists the commands.

**Proof**

- [x] Session tests: each command, each refusal changing nothing, undo and redo; typed
      positions and printed bars through changes to 3/4, 6/8 and 7/8; a change keeping its
      beat when an earlier one changes; no clip, note or loop range moving; the bounce and
      the saved graph, but for the list, unchanged; save and reopen; a change while
      playing building no Engine.
- [x] The older-project fixture (01) opens in 4/4 and bounces the bytes it did.
- [x] Node tests: the timer codec's round trip, every malformed-content refusal and `/1`
      opening.
- [x] The fresh-process comparison of `view` covers the time signatures.
- [x] `docs/daw.md`, `docs/graph-persistence.md` and ADR-0006's consequences on bars
      follow.

**Shared files.** The position parser and printer change here, while 04 and 06 add new
callers of them: whichever merges second converts the other's calls. The timeline nodes'
header, where 04 changes the clip and 08 the loop node. The session's dispatch and
`help`, the view data and the text views.

## Decided here (app and node policy)

- **A position's beat is the bar's own** **(user, 6/8 question)**: the beat after the
  colon counts the note the signature's denominator names, since a quarter note does
  not fit every signature. A quarter note in 4/4 and 3/4, an eighth in 6/8 and 7/8, a
  half note in 2/2: `9:4` is the fourth eighth of a bar of 6/8, `9:4.5` halfway through
  it, and a bar of 6/8 runs from `9:1` to below `9:7`. The timeline's beat stays a
  quarter note, and so do note lengths and the tempo; nothing saved changes. A short bar
  counts its own beats too, in the list and in the message for a beat past its bar's
  end, `position: bar 10 holds beats from 1 to below 7: 10:7` in 6/8; every other
  malformed position keeps the old message. Positions print to a thousandth of the
  bar's own beat, or of a beat where the bar's own beat is longer (2/2, x/1), so no
  position prints coarser than before and every 32nd note prints exactly, `9:1.0625`
  in 2/2. The first cut
  counted quarter notes in every bar, `9:2.5` for the fourth eighth of 6/8; the user
  ruled against it, and a follow-up changed it (see the delivery record).
- **A length in bars** (`clip new`'s, `arrangement`'s) is counted as the ruler counts
  bars from the clip's start: a bar and the share of it, a short bar counting as one.
  Inside whole bars of one signature it is exactly the beats over the bar's beats, as in
  4/4 before. A clip's `content from` reads through the list as if the content began at
  bar 1.
- **The list on the timer** is checked by the node: the first change at beat 0, the
  beats in order and one to a beat, each a whole 32nd note (every bar line is) below
  2^50 so that bars count exactly in doubles, numerators 1 to 64, denominators 1 to 32
  in powers of two. A change need not be on a bar line of the one before it, since a
  change keeps its beat when an earlier one changes; the commands alone hold the
  bar-line rule when a change is set or moved.
- **Saving.** `modular.timer/2` holds the tempo as version 1 does and the list as
  content. A timer in 4/4 alone still saves `modular.timer/1`, so a project in 4/4, the
  older-project fixture among them, saves the bytes it did, and "the saved graph
  unchanged apart from the timer's list" holds byte for byte.
- **The commands.** `signature move` reads its second position through the list without
  the change it moves, so the change then starts the bar typed; moving onto a bar
  another change starts is refused, as is moving or removing the first. Setting a
  change where one starts changes it. Every form prints the list, as `loop` does; a
  change after a short bar says `bar 13: 6/8, after a short bar of 2 beats`. The code is
  in `SignatureCommand.h`, the bars in `Bars.h`.
- **The view data** gains `SignatureView` (bar, beat, numerator, denominator) on the
  transport, printed as `signature` records right after the transport's line; the
  build check allows the name for ticket 11.
- **Signatures.** `parsePosition` and `formatPosition` take the bars as a second
  argument and moved to `Bars.h`, which `Project.h` includes; `notesView` takes them
  too; `kBeatsPerBar` is gone. A caller in a branch cut before this one fails to compile
  until it passes `barsOf(project)` or `barsOf(view)`, so none reads 4/4 silently.

## Delivery record

**Built.** Branch `claude/auto-03-time-signatures-a9217a`, from `origin/main` at
`d6715b9` (tickets 01 and 02 merged).

- *Nodes.* `TimeSignature`, `isTimeSignature`, `checkTimeSignatures` and the timer's
  list in `TimelineNodes.h`; `modular.timer/2` beside `/1` in `timelineCodecs()`.
- *The DAW.* `Bars.h/.cpp` (the bars, `barsOf`, `parsePosition` and `formatPosition`,
  moved from `Project.h`); `SignatureCommand.h/.cpp`; every position in `Session.cpp`,
  `LoopCommand.cpp` and `Views.cpp` read through the bars; `SignatureView` in the view
  data and `signature` records in `view`; `addTransport` and `upgradeTransport` carry
  the list; the build check allows `SignatureView`.
- *Docs.* `docs/daw.md` (Units, the command table, Time signatures, the views, the view
  data, editing while playing, verification), `docs/graph-persistence.md` and
  `docs/node-io.md` (the timer's list and its codec), ADR-0006's consequence on bars,
  `docs/daw-gui.md` (the window still counts 4/4 until ticket 11), `docs/windows.md`,
  and `CONTEXT.md` (**Bar** follows the signature; **Time signature** added).

*Merged with ticket 04.* `origin/main` at `5de4338` (automation 04, a clip's
controllers) merged into the branch: its controller commands and the `controllers` view
now type and print positions through the bars (`controllersView` takes them), with a
session test that a signature moves no controller message.

*Follow-up: a position's beat is the bar's own.* On the user's answer to the 6/8
question, branch `claude/signature-beat-unit`, from `origin/main` at `a52a02f`
(tickets 01 to 07 merged). `Bars` gains `ownBeat` and `ownLength`; `parsePosition`,
`formatPosition` and a new `formatOwnBeats` count the beat in the bar through them, so
every caller (clips, notes, controllers, lanes and points, the loop, `seek`, `status`)
follows without a change of its own; the signature list counts a short bar in its own
beats. `daw_signatures_tests` gains 6/8, 7/8 and 2/2 positions and refusals, a round
trip of every 32nd note, a whole note's 32nd and a short bar of 2/2 printed exactly,
and changes to 6/8, 2/2 and 7/8 that print `notes`, `points`, `controllers`, `status`,
`loop` and `arrangement` again while `view` stays the same; its older expectations in
6/8 and 7/8 count eighths. `docs/daw.md` (Units, Time signatures, verification),
`docs/daw-gui.md`, ADR-0006's consequence, the spec and `CONTEXT.md` (**Beat**, **Time
signature**) follow. Checks: `scripts/build_windows.ps1` (Debug, every target), 34 of
35, all but `graph_editor_app`: that desktop test of the graph editor, which links no
DAW code and none of whose sources this branch touches, clicks at x = 1150 for a node,
and on this machine's display of the day, 1470 × 923, the click finds no node, so the
selection stays on the one before. CI leaves desktop tests out. `check_docs.py`,
`check_line_length.py`, `check_public_content.py` and `git diff --check` are clean, and
the doc's `signature` example prints as shown. Not run here: the `web` build.

**Red and green.** The node, codec and session tests were written first and failed to
compile against the old code; the node and codec tests then went green with the nodes
layer, and the session tests with the DAW layer. Three session cases went red on the
first green build for test-side reasons (a `view` compared with and without its
signature records, and a playhead the test itself had moved). Two existing tests
changed: `view`'s full text in `daw_tests` gained the `signature` record, and `2:5`
there now gets the message that says how many beats bar 2 holds.

**Checks.** `scripts/build_windows.ps1` (Debug, every target, the desktop tests
included), 30 of 30; `check_docs.py`, `git diff --check`, `check_line_length.py
origin/main HEAD` and `check_public_content.py`. The doc's `signature` example was run
through `daw_cli` and prints as shown. Not run here: the `web` build (no Emscripten on
this machine), which CI's `web` job runs, with `daw_signatures_tests` linking Node's raw
file system as `daw_controls_tests` does. The window draws nothing new, so there is no
by-hand check.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* One breach: the parser of `3/4` was named `parseMeter`, a word the glossary
now avoids for a time signature and the DAW already uses for level meters; it is
`parseSignature`. Fixed judgement calls: "eighths" counting 32nd notes is now
`thirtySeconds`; the set form calls `barLine` as the move does; the numerator and
denominator rule is one `isTimeSignature` that the node and the command share;
`kMostBeats` is `kMostBars × TimeSignature{}.barBeats()`; a broken line in `noteAdd`;
a missing `<cmath>` in the test. Declined: reading the version 2 timer's tempo through
`setting()` on a copy of its SETTINGS alone, now commented, rather than changing the
helper every codec in that shared file uses.

*Spec.* One partial proof: undo and redo were shown for set and move only; the test now
undoes and redoes a removal and a change to an existing change. Noted and kept: the build
check's `SignatureView` (ticket 11's item, harmless early); the new message for a beat past
its bar's end, in 4/4 too; `kMostBeats` stays a cap on a note's length, 4/4's longest
clip, not a count of bars. The window still counts 4/4 until ticket 11, as
`docs/daw-gui.md` says.

**2026-12-13, `/code-review` of the follow-up** over `git diff origin/main...HEAD`,
Standards and Spec in parallel sub-agents.

*Standards.* No breach. Fixed: positions first printed to a thousandth of the bar's own
beat, coarser than before in 2/2 and x/1, so a 32nd note in 2/2 no longer read back
and a beat just before a short bar's end could print a thousandth off; they now print
to a thousandth of the own beat or of a beat, whichever is finer, and every bar line
and 32nd note is a whole step. The bar's length in own beats was worked out in three
places and is `Bars::ownLength`; `beatUnit` is `ownBeat`, after the docs' wording; the
parser's own-beat number is `inBar`; the round-trip test reads its range from the
bars; the verification paragraph names the new cases. Kept: `points` added to the docs'
"Bars everywhere" list, which ticket 06 had left out.

*Spec.* Every caller goes through the two functions and nothing in `apps/daw` does its
own bar:beat arithmetic. Fixed: the reprint test now covers `controllers`, `points` and
`status` too, and the delivery record has this follow-up's entry. Kept as asked or
harmless: the ADR-0006 sentence and the `docs/daw-gui.md` sentence. The places where a
position counts the bar's own beat beside lengths in quarter notes are open questions
for the user.
