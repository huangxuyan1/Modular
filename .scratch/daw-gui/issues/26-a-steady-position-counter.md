# 26: A steady position counter

**What to build:** a bar counter in the transport bar that can be read while the song
plays, and a Tempo box beside it that stays put. See the [spec](../spec.md): "The loop
and the transport". A finding from the user's second session with the window, on
2026-12-09: while the song played, the counter ("Bar 2:2.739") changed to a thousandth
of a beat every frame and flashed too fast to read, and on each whole beat its text got
shorter ("2:3") and then long again, pushing the Tempo box back and forth.

**Musician.** While the song plays I can read the bar counter, and nothing beside it
moves.

**Blocked by:** none.

**Status:** ready-for-agent

**Behaviour** (decided by the hub; the user may revise)

- [ ] While playing, the counter shows the beat floored to the sixteenth, always with
      two decimals, in the window's own `bar:beat` notation: `2:2.75`, then `2:3.00`.
      It changes four times a beat.
- [ ] Stopped, it shows the exact place, to a thousandth, as before.
- [ ] The counter sits in a fixed-width slot, sized for bar 999 in its longest form,
      so the Tempo box never moves, playing or stopped. The window's font is the
      system UI font, not a monospace one, so the slot does not rely on the digits'
      widths.
- [ ] The console's replies and `status` are unchanged; only the window's counter
      changes.

**Proof**

- [ ] Plain C++ tests for the counter's text: the floor to a sixteenth, two decimals,
      a value just under a bar line (as `formatPosition` guards 3.9999), and bars of
      one, two and three digits.
- [ ] A window test on the null-backend harness: the Tempo box's position is the same
      across a whole beat while playing, and from playing to stopped.
- [ ] `docs/daw-gui.md` follows.

## Decided here (app policy)

- **Rounded, then floored.** While playing, the beat is first rounded to a thousandth,
  as the stopped text and the console's `formatPosition` do, and then floored to the
  sixteenth. So the counter is always the stopped text at the same beat, floored: at
  3.9999 it reads `2:1.00`, as the stopped counter and the console read `2:1`, and
  never `1:4.75` there, nor `1:5.00`. At 3.9994 (`1:4.999` stopped) it reads `1:4.75`.
- **The slot.** It is as wide as `Bar 999:4.999`, the longest text up to bar 999
  (stopped, to a thousandth), with every digit the font's widest, measured each frame,
  so it does not rely on the digits sharing a width. The Tempo label is placed at the
  slot's end, a fixed offset from where the counter begins, never after the text.
  Past bar 999 the slot widens to the text rather than writing over the Tempo label.
- **Where it lives.** `counterText` is plain C++ beside `positionText` in
  `Arrangement`; the slot is the toolkit's measure, in `Window::drawTransport`.
