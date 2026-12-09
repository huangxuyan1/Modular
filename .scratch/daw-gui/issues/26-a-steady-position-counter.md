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

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] While playing, the counter shows the beat floored to the sixteenth, always with
      two decimals, in the window's own `bar:beat` notation: `2:2.75`, then `2:3.00`.
      It changes four times a beat.
- [x] Stopped, it shows the exact place, to a thousandth, as before.
- [x] The counter sits in a fixed-width slot, sized for bar 999 in its longest form,
      so the Tempo box never moves, playing or stopped. The window's font is the
      system UI font, not a monospace one, so the slot does not rely on the digits'
      widths.
- [x] The console's replies and `status` are unchanged; only the window's counter
      changes.

**Proof**

- [x] Plain C++ tests for the counter's text: the floor to a sixteenth, two decimals,
      a value just under a bar line (as `formatPosition` guards 3.9999), and bars of
      one, two and three digits.
- [x] A window test on the null-backend harness: the Tempo box's position is the same
      across a whole beat while playing, and from playing to stopped.
- [x] `docs/daw-gui.md` follows.

## Decided here (app policy)

- **Rounded, then floored.** While playing, the beat is first rounded to a thousandth,
  as the stopped text and the console's `formatPosition` do, and then floored to the
  sixteenth. So the counter is always the stopped text at the same beat, floored: at
  3.9999 it reads `2:1.00`, as the stopped counter and the console read `2:1`, and
  never `1:4.75` there, nor `1:5.00`. At 3.9994 (`1:4.999` stopped) it reads `1:4.75`.
  Strictly this is not a pure floor: a beat less than half a thousandth below a
  sixteenth (5.7496) reads as that sixteenth (`2:2.75`), about a quarter of a
  millisecond early at 120 beats per minute.
- **The slot.** It is as wide as `Bar 999:4.999`, the longest text up to bar 999
  (stopped, to a thousandth), with every digit the font's widest, measured each frame,
  so it does not rely on the digits sharing a width. The Tempo label is placed at the
  slot's end, a fixed offset from where the counter begins, never after the text.
  Past bar 999 the slot widens to the text rather than writing over the Tempo label.
- **Where it lives.** `counterText` is plain C++ beside `positionText` in
  `Arrangement`; the slot is the toolkit's measure, in `Window::drawTransport`.

## Delivery record

**Built.** Branch `claude/upbeat-curie-6ff92e`, from `origin/main` at `5dbab1f`.

- *The text* (`Arrangement`, plain C++). `counterText(beat, playing)`: stopped, it is
  `positionText`; playing, the beat's thousandths (the rounding both now share,
  `thousandthsOf`) divided down to sixteenths and written `bar:beat` with the beat's
  two decimals. `kLongestCounter`, `"999:4.999"`, is the longest text up to bar 999.
- *The slot* (`Window::drawTransport`). The counter is drawn, then the Tempo label is
  placed with `SameLine` at the counter's start plus the slot's width:
  `kLongestCounter` behind `Bar `, every digit replaced by the font's widest digit,
  measured with `CalcTextSize`. A longer text widens the slot to fit.
- *`daw_cli` and the session.* Nothing: `formatPosition`, the replies and `status`
  are untouched.
- *Docs.* `docs/daw-gui.md`: the transport bar, and both test lists.

**Red and green.** The tests were written first against a stub `counterText` that
returned `positionText`: the unit test failed its 12 playing checks, and the window
test failed 49 assertions (the Tempo field's left edge moved on each of 47 playing
frames and after Stop, and the counters read at a thousandth). With the code, both
pass, and so does every other window test, whose `barText` now draws the counter's
text.

**Checks.** `scripts/build_windows.ps1` Debug and Release (all tests),
`check_docs.py`, `git diff --check`, `check_public_content.py`,
`check_line_length.py origin/main HEAD`. **Nobody has looked at the real window**: the
counter's slot was measured on the null backend's monospace font (ProggyClean), where
every digit is 7 pixels wide. With the system UI font, the widest-digit rule should
hold it still too, but that, and whether the gap left after a short text such as
`Bar 1:1` looks right, is for the user's hand check.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No breaches of a documented standard: `counterText` stays toolkit-free in
`Arrangement`, the slot's measure stays in `Window`, nothing new is sent (ADR-0009).
Judgement calls fixed: the rounding `positionText` and `counterText` both made is one
`thousandthsOf`; the slot's text comes from `kLongestCounter`, which a unit test ties to
the stopped text at bar 999, rather than a second copy of the format in `Window`; the
sixteenth's numbers are named (`kSixteenthsPerBeat`, `kThousandthsPerSixteenth`,
`kSixteenthDecimals`); the harness's `find` and the new `hovers` share one hover check;
the window test's first check now also proves the stopped text has no decimals.
Declined: `counterText`'s `playing` flag (it mirrors the view data's flag and keeps
`barText` one call); the `Bar ` prefix written by both the window and the test's
`barText` (the test reads back what the window draws). Noted: `SameLine`'s offset adds
any group offset that `GetCursorPosX` leaves out; the transport bar has no group.

*Spec.* No missing, wrong or unasked-for behaviour. Recorded above: the rounding before
the floor is not a pure floor by up to half a thousandth. Noted: the slot past bar 999
widens, so the Tempo field moves there, which the ticket's "sized for bar 999" allows;
the window test runs on a monospace font only.
