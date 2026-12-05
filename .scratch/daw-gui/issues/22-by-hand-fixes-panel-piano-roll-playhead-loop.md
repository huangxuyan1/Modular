# 22: By-hand fixes: the bottom pane, the piano roll, the playhead and the loop

**What to build:** what the user found on their first try of the window by hand. See
the [spec](../spec.md): Gestures, "Notes and clips" and "The loop and the transport".

**Musician.** I drag the line above the bottom pane to make the piano roll, mixer and
console taller or shorter, and fold the pane away when I want the arrangement and
bring it back. The piano roll has buttons to zoom time and keys in and out, and each
octave's C is named on the keyboard however small the keys are. I press on the ruler
and the playhead is there; I drag and it follows. Dragging on the ruler never touches
the loop: the loop has a start handle and an end handle, each dragged on its own, and
only the **Loop** button switches it on or off.

**Blocked by:** 16 (The piano roll), 18 (The loop in the window), 19 (Close the claim).

**Status:** done

**Behaviour**

- [x] The bottom pane has a splitter along its top edge: dragging it makes the pane
      taller or shorter, within limits that leave the arrangement and the pane usable.
      A button folds the pane to its tab row and brings it back; dragging the
      splitter of a folded pane opens it. Window layout only: it sends no command.
- [x] The piano roll's bar has zoom buttons for time and for the keys, and **Fit**,
      which shows the clip whole again. The wheel shortcuts stay (Ctrl for time, Alt
      for keys) and the buttons' tooltips name them. At the time zoom's limit a 1/32
      grid step is wide enough to draw and drag a note.
- [x] The keyboard names every octave's C with its octave (`C4` is key 60, middle C,
      as `keyName` and the docs already name it), at every key zoom: when a key's row
      is shorter than a line of text, the name stands over the C and the keys above
      it, right-aligned where the white keys show.
- [x] A press on the ruler puts the playhead at the start of the beat under the
      pointer and dragging moves it along, beat by beat; letting go sends one
      `seek`. The playhead has a head on the ruler, and the whole ruler is its grip,
      except the loop's handles. Escape sends nothing.
- [x] Dragging across the ruler never creates, sets or switches the loop. The loop has
      a start handle and an end handle in a strip along the ruler's top; each is
      dragged on its own, snapped to the grid, never past the other, and letting go
      sends one `loop <start> <end>`, which keeps the loop on or off. Only **Loop** in
      the transport bar switches it. With the loop off, the range and its handles are
      drawn dimmed and still move. A project whose transport is a bare timer shows
      the handles at the range a new loop gets, bar 1 to bar 5.

**Proof**

- [x] Plain C++ tests: the frame with a pane dragged taller, shorter, past its limits
      and folded; zoom by button and the time zoom's limit against a 1/32 step; a
      label for each C on the keyboard at the fewest, start and most pixels per key,
      none overlapping; a ruler press and drag yielding one `seek` at the beat let go
      at; each loop handle yielding one `loop <start> <end>` with no switch word,
      snapped, kept apart, and nothing for a press that moved nothing; a press near a
      handle in the loop strip taking it, and the same press below the strip taking
      the playhead.
- [x] Window tests on the null backend: the splitter dragged and the pane folded and
      opened, with no line sent; the zoom buttons changing the piano roll's zoom; a
      ruler drag sending one `seek` and no `loop`; both handles dragged and **Loop**
      switching the loop. Ticket 19's replay test sets the loop by its handles and
      stays byte-identical.
- [x] `docs/daw-gui.md` follows; the drag-to-loop gesture of ticket 18 is gone from the
      code, the tests and the docs.

## Decided here (app policy)

- **The loop command.** `loop <start> <end>` already sets the range and keeps the
  switch (`docs/daw.md`, `tests/test_daw_transport.cpp`), so `daw_cli` needs nothing
  new; a handle sends that form.
- **Hit rule.** The ruler is two strips: a loop strip along its top, about two fifths
  of it, and below it the strip with the bar numbers. A press in the loop strip within
  8 pixels of a handle takes the nearer handle; every other press on the ruler, in
  either strip, takes the playhead. So the playhead is never out of reach, and a
  handle is taken only on purpose.
- **Seek on release.** The playhead drawn follows the press and the drag at once, and
  one `seek` is sent when the button is let go, as every other gesture sends one line
  on release. The console's log, and a script replayed from it, gets one line per
  gesture rather than one per beat crossed.
- **Middle C** stays `C4`, key 60, as the piano roll, `keyName` and `docs/daw-gui.md`
  already name it.

## Delivery record

**Built.** Branch `claude/gui-22-by-hand-fixes-c73bf7`, from `origin/main` at `daf5ac2`,
with PR 85 (ticket 20) merged in later, no rebase.

- *Ruler and loop* (`LoopRegion`, plain C++). `RulerPress` replaces ticket 18's
  `RulerDrag`: a press takes the playhead or, in the loop strip within 8 pixels, the
  nearer handle. `shownLoop` gives the view data's loop, or bar 1 to bar 5 off for a
  bare timer. `loopRangeLine` lost its `on`. `ArrangementFrame` gains `loopStrip`, the
  top 0.4 of a ruler now 2 lines tall (was 1.3), so the bar numbers and the playhead's
  head keep a line below it. `Window` draws the band and two flag handles in the strip,
  the playhead with a head, and the playhead at the press's beat while it is held.
- *Bottom pane* (`Layout`, plain C++). `BottomPane` (height, folded), `dragSplitter`,
  and `Layout::splitter`; at least 4 lines each for the pane and the arrangement.
  `Window` draws the splitter in the pane's top padding and an arrow button before the
  tabs; a tab clicked or the splitter dragged opens a folded pane.
- *Piano roll* (`PianoRoll`, plain C++). `zoomRollTime`, `zoomRollKeys`
  (`kZoomButtonFactor` 1.5, around the grid's middle) and `octaveLabels`. The bar gains
  **Time** -/+, **Keys** -/+ with tooltips naming the wheel keys, and **Fit**. The
  keyboard is white behind the black keys, so a C's name over the key above is on white.
  The time zoom's limit was already 400 pixels a beat, a 1/32 note 50 pixels wide: no
  change needed.
- *`daw_cli`.* Nothing new: `loop <start> <end>` already kept the switch.
- *Docs.* `docs/daw-gui.md` (window, ruler, handles, gestures table, piano roll, tests,
  layers), `docs/daw.md` (`loop`), spec story 52, a note on ticket 18, ticket 19's
  by-hand step 7.

**Red and green.** The plain C++ tests were written before the code but first run
after it, green. A mutation check then broke three things at once (the range line
sending `on`, C names dropped when keys are short, a dragged splitter leaving the pane
folded): 16 assertions in 5 test cases failed, all green again restored. The window
tests failed first on two test races of their own (a gesture sent while the last line
still ran, which the window rightly refuses), fixed by waiting for the console.

**Replay.** Ticket 19's test sets the loop by its end then start handle and switches
it with **Loop**; the replay through `daw_cli --script` still gives the same project
and bounce bytes.

**Checks.** `scripts/build_windows.ps1` Debug and Release (all tests), `check_docs.py`,
`check_line_length.py origin/main HEAD`, `check_public_content.py origin/main HEAD`,
`git diff --check`. **Nobody has looked at the real window or used it by hand**: the
handles' and splitter's look and grip, the label placement and the feel of a playhead
drag are unchecked by eye.

## Review

**2026-12-05, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No hard violations: toolkit calls stay in `Window` and `PianoRollView`,
the plain C++ parts stay toolkit-free, lines go only as command text (ADR-0009).
Fixed: `RulerPress::holdsHandle()` in place of two repeated kind tests; a redundant
include in `Window.h`. Declined (judgement calls): a third file-local `inside` (sharing
it was declined in tickets 16 and 17 too); `BottomPane::height` below zero for "a
third" rather than an optional; `handleAt` reusing `press` rather than a second copy of
the hit rule; `RulerPress`'s two start/end pairs as `LoopRange`s.

*Spec.* No blocking findings. Fixed: a window test now drags a folded pane's splitter
open. Kept, recorded above: a tab clicked opens a folded pane, the taller ruler, the
sideways arrow over a handle, the keyboard's white backing, a click on the ruler sending
`seek` without a move. *Open for the hand check:* the splitter sits in the pane's top
padding, about 8 pixels; whether it is easy enough to grab is for the user to judge.
