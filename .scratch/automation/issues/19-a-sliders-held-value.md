# 19: A modulator's slider reads the value the project holds, and takes one typed

**What to build:** a modulator's slider that nobody drags shows the value the project
holds, not that value rounded to the slider's own steps, and a double click opens it to
type an exact number. See the [spec](../spec.md): "The window" and "Modulators".

**Musician.** Under a new soundfont track, the pitch bend's row reads `depth 8192`, the
number `controls` prints. A volume's depth I typed as -6.04 reads `depth -6.04 dB`. When
I have dragged the bend's depth away, I double-click its slider, type 8192 and press
Enter, and it is whole again.

**Blocked by:** 14 (Modulators in the window).

**Status:** done

**Suggested model:** Opus.

**Found by** ticket 16 while dry-running its by-hand script; it changed tests and docs
only and left the bug. Given on 2026-12-16, with this scope, to a session of its own by
the session that runs the automation tickets.

**Typing asked for by the user** on 2026-12-16, relayed by the session that runs the
automation tickets. Asked how a slider should get back to an exact value like 8192, with
Ctrl+click to type the number suggested, they answered: "usually its like double click".
It is built here because it answers this ticket's own open question.

**Cause.** `ModulatorsView::slider()` writes its text with `sliderWord()`, which rounds
to the slider's step first. That is right for the line a drag sends, and wrong for a
value the project already holds. A pitch bend's depth steps by 100, so 8192 read 8200.

**Behaviour**

- [x] A slider nobody drags reads the value the project holds, its lane's value at the
      playhead while the lane plays, written readably: a new soundfont track's pitch bend
      reads `depth 8192`.
      *`projectWord()` (`apps/daw_gui/ModulatorEdits.h`) writes it.*
- [x] While dragged it reads the value it sends, as before.
      *`SliderDrag::shows()`: while it has sent a value or has one to send.*
- [x] The lines a drag sends do not change.
      *`sliderValue()`, `sliderWord()` and `SliderDrag` send what they did; every test of
      them passes unchanged. With the press below, a move of less than 6 pixels no longer
      sends one.*
- [x] A double click on a depth, a rate, an attack or a release opens it for typing, and
      the number goes out exactly as typed, in one line the session takes or refuses.
      Escape sends nothing.
      *`ModulatorsView::typing()`, as a name and a signature are typed in place.*
- [x] Neither click of a double click changes the value: a press moves a slider only once
      the pointer has been dragged.
      *The toolkit's read-only flag on the slider until the pointer has gone as far as a
      double click's two clicks may lie apart, 6 pixels.*

**Proof**

- [x] A test of the text in `tests/test_daw_gui_modulators.cpp`, and one in
      `tests/test_daw_gui_window.cpp` that a pitch bend's row reads the depth the project
      holds, each seen failing first.
      *On the old code the window test read `depth 8200`. The text's tests ran first
      against stand-ins giving the old answers: `8200 == 8192`. Tests: "a slider nobody
      drags reads the value the project holds, not its own steps", "a pressed slider
      shows its drag's value only once it moves to one to send"; window: "a modulator's
      slider reads the value the project holds, and the value it sends while it is
      dragged". The window test first read a new soundfont track's own row. Ticket 20
      takes those built-in rows out of the timeline, so it now reads a modulator added to
      the pitch bend at 8190, which rounds to 8200 as 8192 does. That a new soundfont
      track's depth reads `8192` is the first of these tests, in a real session.*
- [x] Window tests, seen failing first: "a press on a modulator's slider moves nothing
      until the pointer is dragged", "a double click on a modulator's slider opens it for
      typing: the number goes out as typed, in one line".
- [x] `docs/daw-gui.md`, "Modulators", says what is shown, how a press and a drag behave
      and how a number is typed.
- [x] Test data is made up.

**Out of scope:** the faders in the headers and the mixer, a track's volume and pan. The
user is being asked whether they want the same there.

## Decided here (app policy)

- **How a held value is written:** to six significant figures, as many as a float always
  keeps, so a depth typed as -6.04 and held as a float reads `-6.04`; no finer than a
  millionth, so a lane passing 0 reads `0`; a whole number in full. The window's other
  number text, to a thousandth, would write a rate of 1/64, the least there is, as 0.016.
- **A slider pressed and not moved** reads the project's value too. Its drag starts from
  the nearest step, 8200, which it has not sent, so showing it would flash a value the
  project does not hold.
- **A press no longer jumps the slider to the pointer.** It did, and sent a line, so the
  first click of a double click would have changed the value. Now the slider waits for
  the pointer to move 6 pixels, and then goes to it as before. The window's other drags
  wait for 4, but the toolkit takes two clicks up to 6 apart as a double click, so a
  shaky first click could still have moved it. The faders still jump on a press, so the
  two differ until the user has said whether the faders change too.
- **Any character can be typed.** The signature's field leaves out what is no digit or
  slash. Doing that to a number would send another one: `0,5` would become 05. So the
  whole text goes out, and the session refuses it.
- **A click elsewhere sends what was typed,** as it does for a name and a signature. Only
  Escape drops it, or the slider leaving the view. The number the slider read, typed
  again, is sent too, since the project may hold one that only reads so.
- **The sliders are drawn before the headers' faders.** A press on a fader ends the
  typing and sent the fader's own line first, and the number typed was lost. Now the
  number goes out and the fader waits for another press, as it does when a press on it
  ends a rename.
- **A depth's slider runs no further than half of a float's range,** as far as the
  toolkit draws one. A depth of 2e38, typed here or at the prompt, stopped a Debug build.
- **A drag still steps by 100** over a pitch bend's depth. Typing reaches any value, so
  the other ways back to 8192 that this ticket had listed, a finer step, a catch at the
  value pressed and a reset, are dropped.

## Checks (2026-12-16)

- Full suite on the last code commit, `scripts/build_windows.ps1` (Debug),
  `graph_editor_app` and `graph_editor_gesture` included: 39 of 39 pass, from a clean
  build. With `main` merged in after that (ticket 20, which changes only the window, its
  tests and its docs), everything was built again and the four `daw_gui` tests pass.
- The new window tests fail on the code before them: the held value on the old display
  code, the press and the typing on a slider that jumped, the number lost to a fader's
  press on the old drawing order, and the crashes of a typed `%s%s` and of 2e38 as they
  were found.
- `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check` pass.
- Not looked at in the running program by eye: the window tests draw the real window's
  code on the toolkit's null backend and read the text and shapes it drew.

## Review (2026-12-16)

`/code-review` on the Standards and Spec axes, pinned to `origin/main...HEAD`.

- **Standards.** Fixed: a line of 91 columns; "never sends" of the 8200, untrue once the
  drag has moved away and back; `shows()`'s comment and the docs' sentence, untrue of a
  drag moved away and back before anything was sent; the name `heldWord`, where "held"
  beside it means clamped, now `projectWord`; the sliders' inset written twice in the
  window tests, now `runInset()`.
- **Spec.** Nothing missing or wrong in the code. Fixed: this ticket said a step of 1
  would not bring a drag back to 8192; a drag by the grab does come back.
- **The typing, reviewed again on both axes.** Spec, fixed: a number typed and ended by a
  press on a header's fader was lost; the number the slider read, typed again, was not
  sent; a first click that shook 4 to 6 pixels moved the slider; a depth near a float's
  largest stopped a Debug build; spaces around a number. Standards, fixed: a comment
  that left out the line that runs, the docs' list of what shows what it sent, the
  grab's place worked out twice in the tests and `pause()`'s frame time. Declined: one
  shared helper for the three fields typed in place, a name's, a signature's and a
  slider's. It would change the first two, which this ticket does not touch.
- **Found beside it, left alone:** `docs/daw-gui.md` repeats part of the lanes' sentence
  after the modulators' tests, which ticket 16 has mended since.
