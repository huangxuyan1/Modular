# 20: A double click adds a point, and the instrument's own controllers have no row

**What to build:** two changes the user asked for after trying the automation claim by
hand ([ticket 16](16-close-the-claim.md), the tries of 2026-12-16). They change gestures
of tickets 10, 12 and 13, and what [ticket 14](14-modulators-in-the-window.md) shows.

**Musician.** I click around in a lane without leaving points behind, and double-click
where I want one. A new track takes one row of the timeline, not eight.

**Blocked by:** 16 (Close the claim), whose replay test this changes.

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "adding a dot should be a double click"; and of
the rows, "you could hide all the like adjustable parameters there ... instead of like
presenting them all in the timeline, which is going to make it like looking bad". The
scope below was put to them, and they answered "agree".

**Behaviour**

- [x] A double click on an empty part of a lane adds a point there, on a control's lane
      and the tempo lane alike. The second press, held, carries the point until it is let
      go. Snapping, Alt and the value's steps stay as they are.
- [x] One click there adds nothing, drags nothing and leaves no point selected.
- [x] The same for values in the controller lane, such as a pitch bend. The pedal's blocks
      and the piano roll's notes are drawn as before.
- [x] The seven controller modulations a soundfont track is built with have no row in the
      timeline. Every modulator the user adds has one, on the instrument's controls too.
- [x] The instrument's controls and their depths stay in the track's header menu, which
      adds their lanes. A track with no row to fold has no arrow, and a fold ends with the
      last row it hides, so what is added next shows.

**Proof**

- [x] The plain C++ tests and the window tests cover each, one click sending nothing
      among them. The claim's replay test adds its points by double clicks and still
      replays to the same project file and bounce.
- [x] `docs/daw-gui.md` follows, and so does the by-hand script of ticket 16.

## Decided here (window policy, reported to the user)

- **Which modulation came with the instrument.** The window knows it by what it is, since
  the graph keeps no mark of it: the first modulation of an instrument control by the
  controller MIDI gives that control, `cc64` on `instrument.sustain`. The window keeps its
  own short list of the seven pairs, as it does the controllers' resting values, because
  the build check keeps the DAW's table out of its reach. A second modulation by the same
  controller is the user's and has a row.
- **Known edges**, all reached only at the prompt. Someone who removes the built-in
  modulation and adds it again gets it back without a row, at depth 0. Someone who has
  added a second one by the same controller and removes the first sees their own lose its
  row. `controls` lists both, and the header's menu gives their depths a lane.
- **Given up until the device view.** The built-in modulations' depth sliders and their
  **Remove** were in those rows, so the window no longer moves or removes them; `set` and
  `mod remove` in the console do. The user's device view is to bring them back.

## Delivery record

**2026-12-16 — built.** Branch `claude/auto-20-lane-double-click`, stacked on ticket 16's
branch (PR 118), whose replay test it changes. Window code, tests and docs only.

- *Red, then green.* One click adding nothing on a lane and in the controller lane, and a
  new track with no modulator row, failed first in `daw_gui_core_tests`. After the change
  nine window tests failed, each adding points by one click or counting the seven rows;
  they now use the new gesture. A fold left behind when its track's last row went was
  found by the review, and has its own test, red first.
- *Checks*, on Windows with `scripts/build_windows.ps1`: Release, full suite, final
  code, 39 of 39 passed, `graph_editor_app` included. Debug, `daw_gui_core_tests`,
  `daw_gui_window_tests`, `kernel_purity`, `purity_check`, `daw_gui_sources` and
  `daw_gui_check` passed, the targets this change reaches. Also `check_docs.py`,
  `check_line_length.py`, `check_public_content.py` and `git diff   --check`. Not run
  here: the `web` build, which CI runs.
- *By hand.* Nobody has tried it yet; the user asked for both and will.

## Review

**2026-12-16, `/code-review`** over the branch's diff from ticket 16's head, Standards and
Spec in parallel sub-agents.

*Standards.* Fixed: a test helper placed under another's comment; a test name, a comment in
`ModulatorsView.h` and a sentence of the window doc that still spoke of every modulator;
the spec's two lines on a click, now marked as changed; a name that meant two things in
`rowsOf`; and why the window keeps its own list of the seven pairs. The tickets for the
LFO and the device view, first written on this branch, left it, since a ticket's PR
carries no planning; ticket 16 keeps what was agreed. Declined: an options type for the
drags' booleans, which rewrites some sixty calls in tests that this ticket leaves alone.

*Spec.* Fixed: the fold that outlived its arrow. Recorded: the wider edges and what the
window gave up, above. Tests added for one click on the tempo lane, the missing arrow, and
the second press held and dragged in the window.
