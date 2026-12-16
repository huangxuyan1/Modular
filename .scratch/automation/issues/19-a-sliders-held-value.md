# 19: A modulator's slider reads the value the project holds

**What to build:** a modulator's slider that nobody drags shows the value the project
holds, not that value rounded to the slider's own steps. See the [spec](../spec.md):
"The window" and "Modulators".

**Musician.** Under a new soundfont track, the pitch bend's row reads `depth 8192`, the
number `controls` prints. A volume's depth I typed as -6.04 reads `depth -6.04 dB`.

**Blocked by:** 14 (Modulators in the window).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Found by** ticket 16 while dry-running its by-hand script; it changed tests and docs
only and left the bug.

**Cause.** `ModulatorsView::slider()` writes its text with `sliderWord()`, which rounds
to the slider's step first. That is right for the line a drag sends, and wrong for a
value the project already holds. A pitch bend's depth steps by 100, so 8192 read 8200.

**Behaviour**

- [ ] A slider nobody drags reads the value the project holds, its lane's value at the
      playhead while the lane plays, written readably: a new soundfont track's pitch bend
      reads `depth 8192`.
      *`heldWord()` (`apps/daw_gui/ModulatorEdits.h`) writes it.*
- [ ] While dragged it reads the value it sends, as before.
      *`SliderDrag::shows()`: from the first value it has to send until the drag ends.*
- [ ] The lines a drag sends do not change.
      *`sliderValue()`, `sliderWord()` and the drag's lines are as they were; every test
      of them passes unchanged.*

**Proof**

- [ ] A test of the text in `tests/test_daw_gui_modulators.cpp`, and one in
      `tests/test_daw_gui_window.cpp` that a new soundfont track's pitch bend row reads
      `depth 8192`, each seen failing first.
- [ ] `docs/daw-gui.md`, "Modulators", "Values", says what is shown.
- [ ] Test data is made up.

**Out of scope:** whether a drag should be able to land on 8192 again. It is looked at
below and reported, not decided.

## Decided here (app policy)

- **How a held value is written:** to six significant figures, as many as a float always
  keeps, so a depth typed as -6.04 and held as a float reads `-6.04`; no finer than a
  millionth, so a lane passing 0 reads `0`; a whole number in full. The window's other
  number text, to a thousandth, would write a rate of 1/64, the least there is, as 0.016.
- **A slider pressed and not moved** reads the project's value too. Its drag starts from
  the nearest step, 8200, which it never sends, so showing it would flash a value that
  is nowhere.

## Left for the user: a drag cannot land on 8192 again

Once dragged, a pitch bend's depth comes back to 8192 only by Ctrl+Z, one step for the
whole drag, or by typing `set #<track> instrument.pitch-bend.mod1.depth 8192`. The same
goes for any depth typed off its slider's steps.

A finer step alone would not mend it: at the window's plain size the slider's run is
about 180 pixels for 32766 values, some 180 to a pixel, so with a step of 1 the pointer
would pass 8192 by as well, and send numbers such as 8107. What would mend it changes
what a gesture does or sends, so it is a design choice:

- the drag catches on the value it was pressed at, and perhaps on 0, when the pointer
  comes back within a few pixels;
- Ctrl with a click types a value into the slider, sent as one `set` line, which reaches
  any value, not the one before alone;
- a double click puts a depth back to its default, which the view data does not give now.
