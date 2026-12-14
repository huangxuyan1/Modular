# 13: The tempo lane in the window

**What to build:** a tempo curve drawn with the mouse. See the [spec](../spec.md): "The
window", its gestures, and "Tempo and time signature".

**Musician.** Under the ruler I click tempo points and drag a slowing into the last bars.
When I type a tempo, the lane is dimmed until I re-enable it.

**Blocked by:** 08 (The tempo lane), 10 (Lanes in the window), 11 (Time signatures in the
window).

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] A tempo lane under the ruler, beside the time-signature lane (11), shown exactly
      when the tempo lane exists. Where the window offers to add it is this ticket's to
      choose; the line sent is `lane add tempo`, and the lane's menu removes it
      (`lane remove tempo`).
- [x] Its points use 10's drawing and gestures: `point add`, `point move`, `point shape`
      and `point remove` on `tempo`.
- [x] Typing a tempo while the lane is on sends `tempo`, which overrides it. The lane is
      then drawn dimmed with a way to re-enable it (`lane enable tempo`), and
      **Re-enable all** includes it.
- [x] Every gesture ends in one command line, and undo takes back one gesture at a time.
- [x] The build check's list of allowed view-data records grows by the tempo lane's
      records and by nothing else.

**Proof**

- [x] Plain C++ gesture tests: the lines each tempo gesture sends.
- [x] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a typed tempo overriding the lane and its
      re-enable.
- [x] The build check and the purity check pass.
- [x] `docs/daw-gui.md` follows.

**Shared files.** The ruler (11) and the point drawing (10). Ticket 14 may run beside it
in the track rows and the controls.

## Delivery record

**Built.** Branch `claude/auto-13-window-tempo-lane-f1cf0d`, from `origin/main` at
`dcfd26d` (tickets 01 to 12 and 17 merged).

- *The tempo lane's plain part* (`apps/daw_gui/TempoEdits.h/.cpp`, in
  `modular_daw_gui_core`): `tempoLaneKey()` (no track, `tempo`, so every line reads
  `... tempo ...` through ticket 10's line functions); `tempoItems()`, the tempo's menu;
  `tempoScale()`, the lane's height; `shownTempoLane()`, the `ShownLane` under the
  signature lane on the song's bars; `shownTempo()`, what the Tempo field shows.
- *Where it lies* (`Arrangement`): `ArrangementFrame::tempoLane` and `tempoName`, a
  lane's row tall under the signature lane while the song has a tempo lane and of no
  height otherwise (`place(..., tempoLane)`), the tracks starting below it;
  `Hit::Kind::TempoLane` and `TempoHeader`.
- *Drawing and gestures* (`LanesView`, a few added conditions in `Window.cpp`): the
  tempo lane is drawn by the code that draws a track's lane row (`drawLane`,
  `drawReenable`), with its name, `tempo`, its tempos' span and, while overridden,
  `overridden` and **Re-enable** beside it. A hit on `TempoLane` or `TempoHeader` counts
  as a lane's (`automation` in `Window::pointer`), and `LanesView::press` and
  `rightClick` find the tempo lane for it, so point add, move, shape, tension, Delete
  and right-click removal are the lanes' own code. `##control menu` serves the tempo's
  key with `tempoItems()`, which shares `laneItems()` with a control's menu.
- *The build check's list* is unchanged: the tempo lane's records are `LaneView` and
  `LanePointView` on `TransportView::tempoLane`, which ticket 10 allowed with
  `laneValueAt`. The window shows no seconds, so `secondsAt`, which ticket 08's note
  expected here, is not needed and not allowed.
- *Docs.* `docs/daw-gui.md`: the Tempo field, a new "The tempo lane" section with its
  gestures table, the layers and verification.

**Decided here (report to the user).**
- **Where the lane is offered.** The right button on the transport bar's Tempo field
  opens the tempo's menu (**Add lane**; with a lane **Re-enable lane** and **Remove
  lane**), as a fader's right button opens its control's menu; the lane's name and its
  empty space open the same menu. A tooltip on the field says so.
- **The Tempo field follows the lane.** While the lane plays, the field shows the lane's
  tempo where the playhead shows (`laneValueAt`), as the spec's "controls that move
  with their lanes" asks of faders; overridden, it shows the tempo typed.
- **The lane's height** spans its points, from below the slowest to above the fastest by
  half their spread and at least 40 bpm, out to tens, within 1 to 1000; a point takes
  whole tempos. The span is fitted again after each line, so a point dragged to the top
  can go further on the next drag. Its top and foot are written beside the lane
  (`170 bpm`, `80 bpm`), since the span moves.
- **Its height** is a lane row's (3.4 lines), and the tracks move down by it.

**Red and green.** The plain tests (`tests/test_daw_gui_tempo.cpp`) and the window
tests were written before the code they call and failed to compile without it; they
went green with it. As a check that the window tests bite, the press on the tempo lane
was disabled for one build: two of the four window tests failed, and it was put back.

## Review

**2026-12-14, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No hard breach. Taken: the tempo lane's drawing and its Re-enable, which
copied `LanesView`'s lane header and button, are now that code (`LanesView::drawLane`,
`drawReenable`, `drawTempo`), so `WindowTempo.cpp`, its third `label()` and second
`kOverriddenColour` are gone; the tempo's hit goes through `LanesView`'s own
`press`/`rightClick` (`shownAt`), so `Window::pointer` only widens its `automation`
conditions (and the `tempo` local beside `tempo_` is gone); `tempoItems()` and
`controlItems()` share `laneItems()`; the ruler no longer fills the tempo lane; a test
local's trailing underscore and a test helper returning a reference into a cache.
Declined: the tempo branch of `LanesView::menuItems` keeps its own loop, since ticket
14 appends modulator items after the control's loop there and the tempo takes none;
`place()`'s `tempoLane` flag stays a defaulted parameter, which leaves its twenty
existing callers as they are.

*Spec.* No blocking finding. The build-check box holds with no new name (the tempo
lane's records were allowed; `secondsAt` would be growth by something else). Taken: the
lane's height followed the hand-set tempo too, so a typed tempo moved every point up or
down; it now follows the points alone. The point move's beat and the menu's curve are
now checked in the view data, not only by their lines. The doc's greyed **Add lane**
could never show (the Tempo field is greyed without a tempo) and the field's tooltip
showed while greyed: the doc says so and the tooltip shows only with a tempo. Kept and
reported: the Tempo field following the lane (the spec's controls that move with
their lanes); the fitted height and its labels; adding the lane by the field's right
button alone, for the user to try by hand.
