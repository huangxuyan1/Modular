# 22: The LFO's settings and its curve on the control's row

**What to build:** the window's side of ticket 21: an LFO set where its control is
drawn, with the movement it makes shown along the song.

**Musician.** I add an LFO to the pan and see the pan's line turn into a wave. I change
the length, the wave or the phase and the curve follows as I do.

**Blocked by:** 21 (An LFO's length and phase), 20 (A double click adds a point).

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "adding an LFO style modulation could be like on
the line, it has like some editable parameters, and after you edit the parameters, it
actually shows the curve of how things are moving. That'll be very interesting to see."
The answers below were put to them as questions, and they answered "agree".

**Agreed with the user**

- [x] A control with an LFO has a row in the timeline whether or not it has a lane. The
      row draws the value the control would have without the LFO, its lane's line or its
      hand-set value, and over it the value the LFO makes of it.
      *`shownLanes()`, `LanesView::drawControlRow()`, `ModulatorsView::drawCurves()`.*
- [x] The LFO's settings are with that row: beats or time, the length, the wave, the
      depth and the phase. While one is dragged the curve follows it.
      *In the LFO's own row under it (decided below); `ModulatorsView::previewed()`.*
- [x] An envelope follower depends on the sound, so it cannot be drawn ahead. It keeps
      the shaded range it has now. *`modulationRange()` is unchanged; the curve leaves
      followers out.*

**Also**

- [x] The curve is worked out from the view data alone, as a lane's line is, and is the
      value heard when the song plays from bar 1. *`lfoCurve()`, with `lfoSignalAt()`
      and `secondsAt()` from the view data.*
- [x] Each setting is one command line, so the console's log still replays; the claim's
      replay test sets each. *`mod length`, `mod phase`, `mod wave`, `set`; the claim's
      test drags the length in beats and in ms, the phase, and chooses Time.*

**For this ticket to decide and report** (window policy)

- How the settings are laid out beside the row, and what stays of a modulator's own row.
- How a wave faster than the pixels can show is drawn, and several LFOs on one control.

**Proof**

- [x] Plain C++ tests of the curve against the node's documented formula, window tests
      of each gesture, and the replay test grown. *`tests/test_daw_gui_lfo_curve.cpp`,
      the length, phase and preview cases in `tests/test_daw_gui_modulators.cpp`, four
      window tests and the claim's replay in `tests/test_daw_gui_window.cpp`.*
- [x] `docs/daw-gui.md` follows: Modulators, "An LFO's curve" and the build check.

**Decided by this ticket** (2026-12-18, with the user away; each is theirs to overturn)

- **The control's row.** Every control with an LFO has a row in the timeline, a lane's
  row tall, where its lane would be, with a lane or without (`shownLanes()` lists it
  beside the lanes). Without a lane its header names the control and says `no lane`;
  wherever no lane's line plays, without a lane or with one a hand overrides, the row
  draws the hand-set value as a flat line in the lanes' colour, under the curve. The
  right button on a row without a lane opens the control's menu, which adds a lane. A
  press on it does nothing else: it has no points, and a double click there sends
  nothing. *Why:* the row is the place the curve needs, and a lane added later takes the
  same row, so nothing moves. A follower or a controller alone gives a control no row.
- **The settings sit in the LFO's own row, which stays.** The modulator's row, under
  its control's row, keeps its header and holds every setting in one line from the
  start of the timeline: depth, rate, wave, then the unit (a list of **Beats** and
  **Time**), the length and the phase. *Why:* the control's row is the curve's, and
  controls laid over it would hide it; the header beside it is twelve lines wide, too
  narrow for six controls; and with several LFOs on one control each needs its own
  place. The modulator's row lies right under the curve it shapes. *Cost:* the row is
  about 49 control heights long, so a window narrower than that cuts its last controls
  off at the right; nothing scrolls them back into view.
- **The length's slider.** In beats it steps through the 24 musician's lengths, shortest
  first (1/8t to 16.), on a logarithmic scale, so dragged right a sway gets slower; in
  time it runs from 10 to 60000 ms on a logarithmic scale by three significant figures,
  as the follower's times do. It reads as `mod length` writes it: `length 1/2.`,
  `length 2`, `length 350ms`, so what it reads is what may be typed. A double click
  types any word `mod length` takes, and in time a plain number is milliseconds (`350`
  sends `350ms`). *Why:* one slider, built on the window's sliders, with their drag and
  typing rules, gives the length a drag the curve can follow; a list of 24 would not.
  The window keeps its own copy of the list, as it keeps the waves' and General MIDI's
  resting values (the build check keeps it from the DAW's); a core test runs each word
  through a session.
- **Beats or time.** Choosing the other unit sends one `mod length`, keeping the length
  as long at the tempo where the playhead stands, the hand-set tempo or the tempo lane's
  there: to three figures in ms, or the listed length nearest on the slider's
  logarithmic spacing in beats. 120 beats a minute stands in where the song has no
  tempo. *Why:* the musician hears the same speed after the switch, and then moves it.
- **The phase** is a slider from 0 to 360 by whole degrees, `phase 90 degrees`, its
  word as the replies say it. Its right button, the length's and the unit's open the
  modulator's menu, as a follower's times do: they are settings, not controls.
- **The curve** is worked out from the view data alone (`apps/daw_gui/LfoCurve.h`): the
  control's value without its LFOs, its lane's while the lane plays and its hand-set
  value otherwise, plus each LFO's depth times its signal, held to the control's range.
  The signal is the node's own formula, `LfoNode::signalAt`, given to the window as a
  view-data function, `lfoSignalAt()`, beside `laneValueAt()`; `secondsAt()`, which the
  view data had, gives the seconds from bar 1 for an LFO in time. The build check
  allows both. A place in the wave is the sum from beat 0 of the speed times the beats
  or seconds that pass, stepped at each column's edge, each point of a rate's lane, and
  where a rate moves smoothly (a curved segment, an LFO on it) every 1/64 beat, by the
  speed in the middle of each step: exact for a rate that never moves, and in beats for
  straight and held segments; to within the steps otherwise, as for an LFO in time on a
  straight rate segment while the tempo lane moves. *Why:* the ticket asks for the value
  heard when the song plays from bar 1, and with a rate that moves that is the sum, not
  the beat times the rate there, which Play at a later bar starts from (ticket 21's
  limits).
- **What the curve leaves out.** Followers and controller modulations, on the control
  and on its LFOs' depths and rates: one hears the sound, the other the clips' MIDI,
  which the controller node follows with chases and channels the window does not copy.
  Their rows and the shaded range on the faders and sliders stay as they are. LFOs on
  an LFO's depth or rate are in the curve, to 16 deep, as the range band counts them.
- **Several LFOs on one control** make one curve, their sum, the value the control
  takes; each has its own row of settings under the control's row.
- **A wave faster than the pixels.** The curve is worked out at each pixel column's
  edge and drawn as a line through them, through the top or the foot a wave turns at
  inside a column. A column a wave crosses more than an eighth of its cycle in is drawn
  instead as a fainter band from the least to the most the curve reaches in it, the
  whole swing once a column holds a cycle. *Why:* a line through samples of a fast wave
  draws a false slow one; the band says how far it swings, and zoomed in it turns back
  into a line.
- **The curve follows the hand.** It is drawn from the view data as the lines sent will
  leave it: a slider dragged or typed into, a wave or a unit chosen, and a point of a
  lane dragged, the tempo lane's included. `NumberField` now keeps a typed word that is
  no number, such as `1/2.`, so the length shows what was typed until it is read back.
- **The curve's scale** is the row's, the lane's line's; a curve beyond it, as a depth's
  own may be, is held at the row's edge.

## Delivery record

**2026-12-18 — built**, on branch `claude/auto-22-lfo-curve`, cut from PR 126's branch
(`claude/auto-21-lfo-length-f1bb35` at `2d1c764`), with the user away; the hub session
picked the ticket under their go-ahead. PR 126's head `0e992b2`, which commits the
older-LFO fixture's bounce that `.gitignore` had kept out, was merged in with a merge
commit.

- *Red, then green.* With `lfoCurve()` and `hasLfo()` a stub, the curve's core tests and
  the control row's failed; they pass with the curve.
- *Checks*, on Windows with `scripts/build_windows.ps1` (Debug, every target built):
  at `2889bee`, 39 of 39 tests, the two desktop ones included. After the review fixes,
  at `2236cde`, 39 of 39 again; `daw_gui_core_tests` holds 197 cases, 8025 checks,
  and `daw_gui_window_tests` 107 cases. Also `check_docs.py`, `check_line_length.py`,
  `check_public_content.py` and `git diff --check`.
- *Not run here:* the `web` build, which CI runs. Emscripten's clang (`em++
  -fsyntax-only`, emsdk on this machine) takes the changed core sources and their tests
  without an error.
- *By hand.* Nobody has looked at the curve in the window; the window tests draw it on
  Dear ImGui's null backend and read back what was drawn.

**2026-12-21 — the Device tab merged in.** PR 125 (automation 23) reached `main`, and
PR 126's branch took it (`4964eb7`); that branch was merged into this one. The Device
tab had taken the modulators' slider out as `drawSlider()`; it now also takes the
project's word and what a typed word becomes, which an LFO's length needs, and the
Device tab's sliders pass neither. The claim's replay test checks both tickets' parts of
the view. Full suite at `1917039`: 39 of 39; `daw_gui_core_tests` 207 cases, 8268
checks; `daw_gui_window_tests` 115 cases.

## Review

**2026-12-18, `/code-review`** over `origin/claude/auto-21-lfo-length-f1bb35...HEAD`,
this ticket's changes, Standards and Spec in parallel sub-agents.

*Standards.* Fixed: the build check's section of `docs/daw-gui.md` named the two new
view-data functions; `applyWord` let a preview through that the session refuses (a
phase of 400, a value out of the control's range); the preview copied the whole track,
clips and notes, every frame, and now copies its controls; a vertex drawn twice; a
length typed in the other unit was drawn on the old unit's scale; a copied `times()`,
depth limit and whole turn, now shared from `ModulatorEdits.h`; the row header and the
row's control looked up twice in `LanesView`; unclear names in the curve's code (`Sum`,
`Wave`, `Place`, `typed`). Declined: the window's own copies of the length list and
`plainDecimal` (the build check keeps the DAW's out of reach, as with the waves; a
session test checks every listed word); `slider()`'s eleven parameters (ticket 25,
in another session, is changing the same function); the switches on
`SliderTarget::Kind`; the cost of summing from bar 1 each frame (left open, below).

*Spec.* Fixed: a peak inside a slow column was cut short though the decision said it
was reached, and is now a vertex of the line; the hand-set value was not drawn under
the curve while a hand overrides the lane; the "exact" claim for an LFO in time on a
straight rate segment while the tempo lane moves; a stale comment; window tests added
for a typed depth and a dragged length followed before their lines run, a press and a
double click on a row without a lane, and the hand-set line. Recorded: a unit chosen and
the tempo lane dragged are followed by the code and covered by the core tests of
`applyWord`, not by a window test.

**Open**

- The curve is summed from bar 1 on every frame, to the right edge of the view, in steps
  of 1/64 beat where a rate moves smoothly; an LFO in time over a tempo lane walks the
  tempo's steps too. A long song scrolled far right may cost frames; nobody has
  measured it.
- The LFO's row of settings is about 49 control heights long and a narrow window cuts
  its right end off.
