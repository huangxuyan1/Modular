# 24: The faders move once dragged, and take a value typed

**What to build:** the volume and pan faders, in a track's header and in its mixer
strip, take the pointer as a modulator's slider has since
[ticket 19](19-a-sliders-held-value.md): a press alone moves nothing, and a double click
opens one to type an exact value. See the [spec](../spec.md): "The window".

**Musician.** I click a volume fader and it stays where it was. I double-click it, type
-6.5 and press Enter, and the track is at -6.5 dB. I double-click a pan that reads `R25`,
type `L25`, and it is as far on the other side. I type `-inf` and the track is silent.

**Blocked by:** 19 (A modulator's slider reads the value the project holds).

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-17, relayed by the session that runs the automation
tickets. Told that the faders "still jump when you click them and can't be typed into",
and asked whether they should work the same way as the sliders, they answered: "Yes, same
way".

**Behaviour**

- [x] A press alone moves no fader and sends nothing. Once the pointer has been dragged 6
      pixels the fader goes to it, or, pressed by its grab, moves with it.
      *`pointerDragged()` and `sliderFlags()` (`apps/daw_gui/NumberField.h`), which the
      sliders use too.*
- [x] A double click opens a fader for typing, in a header and in a strip, the standing
      volume fader included. Enter or a click elsewhere sends what was typed, in one line
      and one step of undo; Escape, an empty field and one left as it opened send nothing;
      what is no value, or out of range, is the session's `error:` and changes nothing;
      typed over a lane that plays, it overrides the lane.
      *`NumberField`, the sliders' own field, moved out of `ModulatorsView` so both use
      one.*
- [x] A value typed off a drag's steps reaches the project as it was typed, and the field
      opens with the value the project holds.
      *`typedWord()` and `openedText()` (`apps/daw_gui/Faders.h`).*
- [x] The right button's lane menu, the override, the range band, the faint look of a
      silenced track and one undo a drag are as they were, and so is what a fader reads.

**Proof**

- [x] Tests seen failing first: in `tests/test_daw_gui_faders.cpp`, "a fader opens for
      typing with the value the project holds, as it reads it", "what is typed into a
      fader goes out as typed, a pan as it reads, as a number" and "a pressed fader shows
      its drag's value only once it moves to one to send"; in
      `tests/test_daw_gui_window.cpp`, "a press on a fader moves nothing until the
      pointer is dragged", "a double click on a fader opens it for typing: the value typed
      goes out in one line", "a press that ends the typing in a fader or a slider sends
      what was typed and moves nothing, wherever it lands", "a click on Play that ends the
      typing in a fader or a slider sends what was typed and plays" and "a strip scrolled
      out of sight takes what was being typed in its fader along".
      *The window tests ran on the faders as they were: a press sent two lines and moved
      a volume from -6.04 to -46.5, and nothing opened. The core ones ran against
      stand-ins giving the old answers.*
- [x] "a fader let go shows the value sent while its line runs" drags where it clicked.
- [x] The replay of every kind of gesture through `daw_cli --script` types a pan, `L12.5`,
      into a strip's fader; the project file, the bounce and the view data still match.
- [x] `docs/daw-gui.md`: the mixer's gesture table, drag and values, the modulators'
      "unlike a fader's", the layers and the test lists.
- [x] Test data is made up.

## Decided here (app policy)

Points the brief left open. The user has not seen them.

- **Silence** is typed as it reads, `-inf`, in either case. A fader at silence opens with
  `-inf`, and left alone or entered as it is, it sends nothing.
- **A pan opens and is typed as it reads:** `L50.4`, `R25`, `C`, in either case, with or
  without a space, a fraction allowed. The line holds the number the command takes,
  `track pan #7 -0.504`, so the console's log replays through `daw_cli --script`
  (ADR-0009). The command's own number, -1 to 1, is taken too. A number alone past it,
  such as `50`, is not guessed to mean a side: the session refuses it. `L150` goes out as
  -1.5 and is refused.
- **What a fader reads is unchanged,** a tenth of a decibel and a hundredth of a pan, so
  one at -6.04 reads `-6.0 dB` and opens with `-6.04`. One below its floor, such as -75,
  reads `-inf dB` as before and opens with `-75`.
- **A volume may be typed with its unit** (asked for by the user, below): `-3 dB`, `-3dB`
  or `-inf dB`, in either case, with spaces before the unit or none. The line holds the
  number alone, `track volume #7 -3`. What is left is sent as it would be typed alone,
  and a unit alone is sent as typed, for the session to refuse. A depth's slider still
  refuses `-6 dB`: the user was asked about the faders only.
- **A press that ends the typing moves nothing, between any two.** Ticket 19 had this by
  drawing the sliders before the headers, which cannot hold both ways nor reach the
  strips. Now a press outside the field ends the typing before anything in the
  arrangement or the panes is drawn, so its line goes out first and the press waits for
  it like any other. With nothing typed there is no line, and the press is the fader's
  own. The transport bar is drawn before that, so a click on **Play** that ends the
  typing still plays, on its release: its buttons are greyed while a line runs.
- **The standing fader's field lies across its strip,** over the top of the meter: the
  fader alone is about five characters wide.
- **The value typed shows in the header and in the strip** until its line has run, as the
  value let go does.
- **A strip scrolled out of sight sideways** drops what was being typed in it, as a row
  scrolled away does.
- **A silenced track's field is faint,** as its faders are.

## Checks (2026-12-17)

- Full suite on the last code commit, `scripts/build_windows.ps1` (Debug),
  `graph_editor_app` and `graph_editor_gesture` included: 39 of 39 pass, from a clean
  build. Only this file changed afterwards.
- Two guards broken on purpose, each then failing its test: the typing ended before the
  faders are drawn ("a press that ends the typing..."), and a field out of sight dropped
  ("a strip scrolled out of sight...").
- `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check` pass.
- The four fields, open, were looked at in pictures rasterized from the shapes the
  window's own code drew on the toolkit's null backend. Nobody has tried it in the
  running program.

## Review (2026-12-17)

`/code-review` on the Standards and Spec axes, pinned to `origin/main...HEAD`. The fixes
were checked by tests and not reviewed again.

- **Spec.** Fixed: a click on **Play** that ended the typing sent the number and was then
  lost, in a modulator's slider too, where it had worked, since the typing ended before
  the transport bar was drawn; a depth typed as `-inf` read so until it was refused.
  Nothing else missing or wrong. For the user to judge: a header reads `-6.0 dB`, and that
  typed back with its unit is refused. The user's answer is below.
- **Standards.** Fixed: two lines of 91 columns; comments that gave a drag's rounding as
  every line's, and one that described nothing the class does; a test's reach overstated
  in the docs; `control` for a toolkit item's id, which is no Control; `command` for a
  line's head; the standing fader's field worked out in the drawing code, now laid out
  with the strip in `Faders`; `FaderDrag::take()` picking its line by hand. Declined: one
  class for `FaderDrag` and `SliderDrag`, which were two before this ticket and differ in
  how they round and what they write, and so one copy of the five lines that hand a press
  to either; a type for a line's head, which is also what tells one fader from another.

## The unit, typed (2026-12-18)

Asked by the session that runs the automation hand-over, "Should I have `-3 dB` accepted
and then merge PR 122 once it's up to date and green, or do you want to try it first?",
the user answered "Yes". A volume typed with its unit now goes out as its number; every
value the field took before means what it did, and a pan is as it was.

- Tests seen failing first: in `tests/test_daw_gui_faders.cpp`, "a volume typed with its
  unit, as a header reads it, goes out as its number" (9 checks failed); in
  `tests/test_daw_gui_window.cpp`, "a double click on a fader opens it for typing...",
  where `-4.5 dB`, `-INF db` and `-3dB` were each the session's `error:`.
- `typedWord()` (`apps/daw_gui/Faders.h`) drops the unit; `docs/daw-gui.md`'s "A value
  typed" and its test lists say so.
- Full suite, `scripts/build_windows.ps1` (Debug, built on the last one): 39 of 39 pass.
  `daw_gui_core_tests`: 181 cases, 6598 assertions. `check_docs.py`,
  `check_line_length.py`, `check_public_content.py` and `git diff --check` pass. Not
  reviewed again, and not tried in the running program.
