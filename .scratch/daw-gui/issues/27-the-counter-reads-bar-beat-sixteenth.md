# 27: The counter reads bar.beat.sixteenth

**What to build:** the transport bar's counter reads three whole numbers, bar, beat and
sixteenth, joined by dots, `2.2.4`, as Ableton shows it. See the [spec](../spec.md):
"The loop and the transport". A finding from the user's hand check of ticket 26 on
2026-12-09: the steady counter (`Bar 2:2.75` while playing, `Bar 2:2.739` stopped)
works, but they prefer `2.2.4` to `Bar 2:2.75`.

**Musician.** The counter reads bar, beat and sixteenth as my other DAW does, playing
or stopped, and nothing beside it moves.

**Blocked by:** none.

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] The counter shows three whole numbers, all counted from 1, bar, beat and
      sixteenth, joined by dots: `2.2.4`. No word `Bar`.
- [x] The same format while playing and when stopped.
- [x] The sixteenth is the one the place is in, rounded down: `2:2.75` shows `2.2.4`,
      a stopped place of `2:2.333` shows `2.2.2`, and `1:1` shows `1.1.1`.
- [x] The beats per bar are read where the counter reads them today: `kBeatsPerBar`
      in `apps/daw_gui/Arrangement.h`. The project is always 4/4 (the DAW's own
      `kBeatsPerBar`, `apps/daw/Project.h`, is 4 too), so a bar has 16 sixteenths.
- [x] The counter keeps its fixed-width slot, now sized by its widest text in the
      font's widest digit, so the Tempo box never moves; the slot is no wider than
      that text needs.
- [x] A tooltip on the counter names its parts: bar, beat, sixteenth.
- [x] Only the counter changes. The command text positions (`formatPosition` in
      `apps/daw/Project.cpp`, `positionText` in `apps/daw_gui/Arrangement.cpp`,
      `bar:beat` like `2:1`) stay as they are, and so do the console's replies and
      `status`.

**Proof**

- [x] Plain C++ tests for the counter's text: places on, just before and just after
      each sixteenth, the first and last sixteenth of a bar, and a large bar number.
- [x] A window test on the null-backend harness: the slot's width does not change
      across a whole bar played, nor stopped at bars of more digits, and is the width
      of its widest text; the tooltip shows on the counter.
- [x] `docs/daw-gui.md`'s transport bar section follows.

## Decided here (app policy)

- **Rounded to a thousandth, then floored.** Ticket 26's rounding stays: the place is
  first rounded to a thousandth, as `positionText` and the console's `formatPosition`
  round it, and then floored to the sixteenth. So the counter never contradicts the
  console at a bar line: at 3.9999, where the console names `2:1`, it reads `2.1.1`,
  never `1.4.4`; at 3.9994 (`1:4.999`) it reads `1.4.4`. A place less than half a
  thousandth below a sixteenth reads as that sixteenth, about a quarter of a
  millisecond early at 120 beats per minute. "Just before" a sixteenth in the tests is
  a thousandth before it.
- **The slot.** It is as wide as `999.4.4`, the longest text up to bar 999, with every
  digit the font's widest, measured each frame. The beat and the sixteenth are always
  one digit (1 to 4), so only the bar's digits can lengthen the text. Past bar 999 (33
  minutes in at 120 beats per minute) the slot widens to the text rather than writing
  over the Tempo label, as ticket 26 decided; sizing it for the most bars a position
  may name (1,000,000) would leave a wide gap after `1.1.1` for every song.
- **No place.** A project with no single transport has no position: the counter reads
  `-`, as before but without `Bar`.
- **The tooltip** reads `Bar . Beat . Sixteenth`, the parts in the counter's order.
- **One text.** `counterText(beat)` loses ticket 26's `playing` flag: playing and
  stopped read the same way.

## Delivery record

**Built.** Branch `claude/infallible-curran-a7d1a7`, from `origin/main` at `f2f35be`.

- *The text* (`Arrangement`, plain C++). `counterText(beat)`: the beat's thousandths
  (`thousandthsOf`, the rounding `positionText` uses) divided down to sixteenths and
  written as bar, beat and sixteenth, each from 1, joined by dots. Ticket 26's
  `playing` flag is gone. `kLongestCounter` is `"999.4.4"`.
- *The slot and the tooltip* (`Window::drawTransport`). The counter is drawn without
  `Bar `, in a slot as wide as `kLongestCounter` with every digit the font's widest;
  `SetItemTooltip` follows the counter's text.
- *`daw_cli` and the session.* Nothing: `formatPosition`, `positionText`, the
  replies and `status` are untouched.
- *Docs.* `docs/daw-gui.md`: the transport bar, and both test lists.

**Red and green.** The tests were written first against a stub `counterText(beat)`
that returned `positionText`: the unit test failed 32 assertions, and the window
tests failed 13 in 5 cases: in the new counter test, the text at the start, the
slot's width, the sixteen steps of a played bar, the Tempo field's place at bar 999,
`999.4.4`, `1000.1.1` and the tooltip; and in the four tests that read the counter,
`1.1.1` on opening and for a scripted song, `3.2.1` after a ruler seek and `1.1.`
after the loop's wrap. With the code, both pass, and so does every other test.

**Checks.** `scripts/build_windows.ps1` Debug and Release, all tests, 27 of 27 each,
after the review fixes; `check_docs.py`, `git diff --check`, `check_public_content.py` and
`check_line_length.py origin/main HEAD`. **Nobody has looked at the real window**: the
slot was measured on the null backend's monospace font (ProggyClean), where every
digit is 7 pixels wide. With the system UI font the widest-digit rule should hold the
Tempo box still too; that, the gap left after `1.1.1` (two digits' width) and the
tooltip are for the user's hand check.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No breaches of a documented standard: `counterText` stays toolkit-free in
`Arrangement`, the slot's measure and the tooltip stay in `Window`, and nothing new
is sent (ADR-0009). Fixed: the docs' "bars of one to seven digits" overclaimed, so
the unit test now has bars of five and six digits too; the slot's comment said the
Tempo field stays put whatever the counter reads, and now says up to bar 999; the
window tests' `barText` is now `counterOf`, since the text has no `Bar`; the window
test names the counter's start once. Declined: `edge`'s `dx, dy` as one `ImVec2`
(the toolkit's vector has no `+` without its math operators, and the two numbers read
plainly at each call); the literal `"999.4.4"` in `counterSlotWidth`'s comment and in
the window test (the comment shows the reader the text, and the test measures its
own literal rather than lean on the constant it checks).

*Spec.* No missing requirement and no unasked-for behaviour. Fixed: the docs now say
the counter reads `-` without a single transport. Noted, and recorded under "Decided
here": rounding to a thousandth before the floor departs from a literal "rounded
down" by under half a thousandth; the slot is bounded at bar 999, so past it the
Tempo box moves a digit, where the hub's brief asked for the widest possible text so
that it never moves. The window test measures the slot on a monospace font only, so
the widest-digit rule is not exercised there, as in ticket 26; `-` is untested, as
`Bar -` was.
