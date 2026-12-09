# 27: The counter reads bar.beat.sixteenth

**What to build:** the transport bar's counter reads three whole numbers, bar, beat and
sixteenth, joined by dots, `2.2.4`, as Ableton shows it. See the [spec](../spec.md):
"The loop and the transport". A finding from the user's hand check of ticket 26 on
2026-12-09: the steady counter (`Bar 2:2.75` while playing, `Bar 2:2.739` stopped)
works, but they prefer `2.2.4` to `Bar 2:2.75`.

**Musician.** The counter reads bar, beat and sixteenth as my other DAW does, playing
or stopped, and nothing beside it moves.

**Blocked by:** none.

**Status:** ready-for-agent

**Behaviour** (decided by the hub; the user may revise)

- [ ] The counter shows three whole numbers, all counted from 1, bar, beat and
      sixteenth, joined by dots: `2.2.4`. No word `Bar`.
- [ ] The same format while playing and when stopped.
- [ ] The sixteenth is the one the place is in, rounded down: `2:2.75` shows `2.2.4`,
      a stopped place of `2:2.333` shows `2.2.2`, and `1:1` shows `1.1.1`.
- [ ] The beats per bar are read where the counter reads them today: `kBeatsPerBar`
      in `apps/daw_gui/Arrangement.h`. The project is always 4/4 (the DAW's own
      `kBeatsPerBar`, `apps/daw/Project.h`, is 4 too), so a bar has 16 sixteenths.
- [ ] The counter keeps its fixed-width slot, now sized by its widest text in the
      font's widest digit, so the Tempo box never moves; the slot is no wider than
      that text needs.
- [ ] A tooltip on the counter names its parts: bar, beat, sixteenth.
- [ ] Only the counter changes. The command text positions (`formatPosition` in
      `apps/daw/Project.cpp`, `positionText` in `apps/daw_gui/Arrangement.cpp`,
      `bar:beat` like `2:1`) stay as they are, and so do the console's replies and
      `status`.

**Proof**

- [ ] Plain C++ tests for the counter's text: places on, just before and just after
      each sixteenth, the first and last sixteenth of a bar, and a large bar number.
- [ ] A window test on the null-backend harness: the slot's width does not change
      across a whole bar played, nor stopped at bars of more digits, and is the width
      of its widest text; the tooltip shows on the counter.
- [ ] `docs/daw-gui.md`'s transport bar section follows.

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
