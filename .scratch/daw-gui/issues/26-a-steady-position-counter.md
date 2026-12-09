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
