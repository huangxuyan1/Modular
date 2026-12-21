# 25: A slider reads its value to the steps it is dragged in, and a depth takes its unit

**What to build:** a modulator's slider writes the value it shows as precisely as the
steps a drag of it sends, so its digits stop running on as a lane plays, while the value
the project holds and what typing takes stay exact; and a slider takes a number typed with
the unit it reads with, `-6 dB` in a volume's depth, as the faders have since
[ticket 24](24-faders-press-and-typing.md). See the [spec](../spec.md): "The window" and
"Modulators".

**Musician.** A volume LFO's depth follows a lane that bends from -3 to -9 dB. As the song
plays its slider reads `depth -4.7 dB`, `depth -4.8 dB`, not `depth -4.73958 dB`. I
double-click it, type `-6 dB` and press Enter, and the lane is overridden at -6 dB.

**Blocked by:** 24 (The faders move once dragged, and take a value typed), merged.

**Status:** done

**Suggested model:** Opus.

**Given** on 2026-12-18 by the session that runs the automation hand-over, under the
user's go-ahead of that day, written as they left on a flight: "feel free to do what you
feel like is the right thing. asking the user will have no response. it is fine to make
mistakes as i will be reviewing things you've done once im back". Scope as given: round
the number a slider shows while a lane or a modulator moves it, at a precision that suits
each control (decibels to a tenth, a pan in whole steps, 0 to 127 in whole numbers, a rate
to two decimals were the examples), in every slider and fader that follows a lane, the
modulator rows and the mixer strip, and ticket 23's Device tab once it lands; only the
text shown changes. And let a modulator's depth slider take the control's unit.

**Behaviour**

- [x] A slider nobody drags reads its value to the decimals a drag of it sends, without
      rounding the value to the drag's steps: a volume's depth to a tenth of a decibel, a
      pan's depth to a hundredth, a depth on a 0 to 127 control or a pitch bend in whole
      numbers, a rate or a follower's time to three significant figures; its ends as
      they are. So a pitch bend's depth of 8192 still reads `depth 8192`.
      *`sliderReading()` (`apps/daw_gui/ModulatorEdits.h`); `sliderWord()`, the word a
      drag's line holds, is now `sliderReading()` of `sliderValue()`, and writes what it
      did.*
- [x] So does the value its lane gives at the playhead while the song plays, and a number
      typed while its line waits.
      *`ModulatorsView::slider()` reads all three through `sliderReading()`.*
- [x] The field a double click opens holds the value the project holds, to six
      significant figures, as before, and what is typed goes out as typed.
      *`projectWord()`, as the faders' `openedText()`.*
- [x] A number typed into a slider may end with the unit the slider reads with, in either
      case, with spaces before it or none: `-6 dB` in a volume's depth, `20 ms` in an
      attack. The line holds the number alone. A fader and a slider drop a unit through
      one function.
      *`withoutUnit()` (`apps/daw_gui/Numbers.h`), which `typedWord()` now calls for a
      volume fader.*
- [x] The faders, which read to a tenth of a decibel and whole steps of a pan already, at
      rest and while a lane plays, are unchanged.
- [x] Ticket 23's Device tab. *PR 125 landed first; `origin/main` was merged in with
      ticket 21 (PR 126) on 2026-12-21, and the conflict in `ModulatorsView.cpp` resolved
      by making this ticket's three changes in the shared `drawSlider()`: the text through
      `sliderReading()`, the field opened with `projectWord(showing)`, and the typed word
      through `withoutUnit(typed, units)`. A control there reads whole numbers, `volume
      64` for 63.7, as do a pitch bend's depth, so ticket 23's test of a depth typed as
      4096.5 now checks it reads a whole number and opens as `4096.5`.*

**Proof**

- [x] Tests seen failing first, against stand-ins giving the old answers (the reading as
      `projectWord()`, the word as typed): in `tests/test_daw_gui_modulators.cpp`, "a
      slider reads its value to the decimals its drag sends, not rounded to its steps"
      (11 checks failed); in `tests/test_daw_gui_faders.cpp`, "a number typed with the
      unit it is read in is the number alone" (8 failed); in
      `tests/test_daw_gui_window.cpp`, "a modulator's slider reads the value the project
      holds..." (`depth -6.04 dB` and `depth -4.73958 dB` were read) and "a double click
      on a modulator's slider opens it for typing..." (`-6 dB`, `-4.5DB` and `20 ms` were
      each the session's `error:`). The stand-ins were never committed: the tests and the
      code went into one commit, so the history shows no red step.
- [x] Every word a drag sends reads as its line writes it (the same test, over three
      scales).
- [x] `docs/daw-gui.md`, "Modulators": what a slider reads, what its field opens with and
      what it takes typed, and the test lists.
- [x] Test data is made up.

## Decided here (app policy)

Nobody could be asked; each choice and its reason, for the user's review.

- **One rule from the slider's own steps, not a table per control.** A slider reads as
  precisely as a drag of it sends, since its steps were already chosen to suit its
  control: a tenth of a decibel, a hundredth of a pan, whole numbers for 0 to 127. So
  what it reads and what it sends agree, and the Device tab's sliders, whose steps are
  whole numbers for a span of 100 or more, get the same rule through the same code. It
  is not rounded to the step itself, which would undo ticket 19: a pitch bend's depth
  steps by 100, and 8192 must read `8192`.
- **Always, not only while a lane or a modulator moves it.** A reading that changed its
  decimals as Play starts would itself jump; the faders read rounded at rest since
  ticket 24; and the exact value is one double click away, in the field. This reverses
  ticket 19's story, "a volume's depth I typed as -6.04 reads `depth -6.04 dB`": it now
  reads `depth -6 dB`, without the trailing `.0` the faders' `-6.0 dB` has, since a
  slider has never written trailing zeros. A modulator moving a slider's control shows
  as the band around it; the slider reads the value the lane or the hand set.
- **A rate to three significant figures, not two decimals.** A rate runs from 1/64 to 16
  on a logarithmic scale: two decimals would read 1/64 as `0.02` and 1/32 as `0.03`,
  and its drag already sends three figures. A follower's attack and release read the
  same way, a whole number of milliseconds whole (`1234`, where a drag would send
  `1230`).
- **A pan's depth reads a number, `depth 0.25`.** The example "pan as whole L/R steps"
  is the pan fader's, which reads `L50` already; a depth is an amount either way, not a
  side.
- **A number typed reads rounded while its line waits,** as a fader's does, rather than
  as it was typed: one rule for whatever the slider shows.
- **Every slider takes its number typed with the unit it reads with,** not only a depth:
  `20 ms` in an attack and `0.5 per length` in a rate too, from the units the view data
  gives. A pan's depth, which reads no unit, refuses `0.5 dB`.
- **The Tempo field is left as it is.** It follows the tempo lane, but it is a text field
  the toolkit types into in place, whose text is also what opens for typing; rounding
  what it shows would round what typing starts from, against "what typing accepts
  stays at full precision". It reads six significant figures (`%g`), so a bent tempo
  lane's last digits still run on. Open: giving it the faders' treatment, a reading
  rounded and a field that opens exact, is a change to the transport bar of its own.

## Checks (2026-12-18)

- Full suite on the code after the review's fixes, `scripts/build_windows.ps1` (Debug),
  `graph_editor_app` and `graph_editor_gesture` included: 39 of 39 pass. Afterwards one
  test line was wrapped at 90 columns, and `daw_gui_core_tests` ran again: 183 cases,
  6921 assertions, all pass.
- `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check` pass.
- Nobody has tried it in the running program.

## Checks after merging `main` (2026-12-21)

- With tickets 23 and 21 merged in: `daw_gui_core_tests` 193 cases, 7164 assertions;
  the Device tab's window tests and this ticket's three, 11 cases, 825 assertions; the
  full suite, `scripts/build_windows.ps1` (Debug), desktop tests included, 39 of 39.
  All pass. `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check` pass. The merge's resolution was not reviewed again.

## Merged with ticket 22 (2026-12-21)

Ticket 22 (PR 131, an LFO's curve and its settings) landed first. `origin/main` was
merged in with a plain merge commit; the conflicts were in `ModulatorEdits`,
`ModulatorsView` and the docs.

- `drawSlider()` takes from ticket 22 the value's own text, `word`, and what a typed
  word becomes, `typedWord`. Resolved so that a slider given its own text, which only
  an LFO's length is, reads and opens with that text and shows a word typed as typed,
  as ticket 22 had it; every other slider reads through `sliderReading()`, a number
  typed too, opens with `projectWord()`, and, given no `typedWord`, takes its number
  with its unit through `withoutUnit()`. The modulators' depth, rate, phase, attack and
  release now pass no text of their own, so a phase reads in whole degrees (`phase 46
  degrees` for 45.7) and takes `90 degrees`.
- `sliderWord()` keeps ticket 22's stops (a length's words) and writes any other value
  through `sliderReading()` of the held value, as before.
- A length in time also takes its unit typed after it, `250 ms` as well as `250ms` and
  `250`, all sent as `250ms`; seen failing first (`250 ms` was the session's `usage:`
  error). Its reading is ticket 22's, unchanged: `length 1/2.`, `length 350ms`.
- Checks: `daw_gui_core_tests` 209 cases, 8591 assertions; the window's modulator, LFO,
  Device tab, fader and slider cases, 29 cases, 2958 assertions, the LFO settings case
  three times more; the full suite, `scripts/build_windows.ps1` (Debug), desktop tests
  included, 39 of 39. All pass, as do `check_docs.py`, `check_line_length.py`,
  `check_public_content.py` and `git diff --check`. This resolution was not reviewed
  again.

## Review (2026-12-18)

`/code-review` on the Standards and Spec axes, pinned to `origin/main...HEAD` at `dac8050`.
The fixes were checked by tests and not reviewed again.

- **Standards.** No breach of a documented standard. Fixed: `shownWord`, beside
  `sliderWord` and `projectWord`, did not say how it differs, now `sliderReading`, placed
  after `sliderWord`; `typedWord()` lowered a volume's text it no longer read; two
  paragraphs of the docs' test lists left unwrapped. Declined: `sliderReading()` in
  `Numbers`, which the layers table gives the numbers a slider shows, since it needs
  `SliderScale` as `sliderWord()` does; the slider's typed-word lambda beside the
  faders', which calls another function; a type for a unit, a string before this ticket;
  the unit's test in the faders' file, where `Numbers`' other tests are.
- **Spec.** Nothing missing in the two items. Recorded above, with reasons, as it asked:
  the Tempo field left as it is, the Device tab left open for whichever lands second,
  rounding at rest as well as while a lane plays, a number typed read rounded while its
  line waits, and a rate to three figures. Fixed: the docs said a slider reads the number
  typed while its line waits, without saying it is rounded. Not checkable from the
  branch: the red step, since the tests and the code share a commit.
