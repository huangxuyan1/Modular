# 17: The mixer in the window

**What to build:** mixing by mouse. See the [spec](../spec.md): Gestures and "The mixer".

**Musician.** Every track header has a volume fader, a pan control, a mute button and a
solo button. The mixer pane shows the same as channel strips with level meters. I hear a
fader while I drag it, and one drag is one step of undo.

**Blocked by:** 10 (Arrangement gestures at parity), 13 (Mixer strip and commands).

**Status:** done

**Behaviour**

- [x] Header controls and mixer strips draw the four values from the view data and send
      the four commands.
- [x] A fader or pan drag sends commands while it moves, with one merge key for the
      gesture, so it is heard and undoes as one step.
      Once PR 76 (ticket 09) merged into this branch, a window test drags a strip's
      fader while a stepped session plays and every line is taken.
- [x] Meters draw the levels from the transport status while playing and fall to rest when
      stopped. A meter for the song sits beside the strips.
- [x] A soloed or muted track is visibly marked in its header and its strip.

**Proof**

- [x] Gesture tests in plain C++: a fader drag yields several volume commands sharing one
      merge key and ending at the released value.
- [x] Window tests with the test engine: drag a fader and check the view data and that one
      Ctrl+Z restores the value from before the drag; mute and solo by the view data;
      meters move with a stepped device.
      **Done without the test engine,** which is not approved: `daw_gui_window_tests`
      on Dear ImGui's null backend, as tickets 04, 08 and 10. *Open:* the undo is a
      typed `undo` line, since Ctrl+Z comes with ticket 15; a Ctrl+Z check belongs
      with that ticket once both are merged.
- [x] The `daw_gui` doc follows.

## Delivery record

**Built.** Plain C++ (`modular_daw_gui_core`): `Faders` holds the mixer's lines
(`track volume|pan|mute|solo #<id>`, `gesture <key> <line>`), the values as sent (volume
to 0.1 dB, -60 dB and below as `-inf`, +6 dB at most; pan to 0.01), their texts,
`FaderDrag` (one gesture per drag: a key of its own, `volume-<id>-<n>`, a line whenever
the console can take one and the value moved, the value let go always sent last),
`trackLevel`/`meterFill`/`levelText` for the meters, `heard` for the marks, and the
geometry of a header's controls and a strip. Toolkit side: `MixerView` draws the
controls along each header's foot and the Mixer pane's strips, standing faders beside
meters with dB readouts, and the song's meter after them. `Window` owns it (one member,
an accessor, two calls) and draws the header controls and the rename field in a front
draw-list channel, since the rows were drawn over them before. `Arrangement` rows grow
from 2.4 to 3.4 lines and headers from 10 to 12 to hold the controls.

**Decided here** (app policy):
- A drag's key is the fader, the track's id number and a count of the window's drags.
- A fader press jumps to the pointer (Dear ImGui's slider); a press let go where it
  stood sends nothing; a drag does not start while a line runs; a second press waits
  until the first drag's last line is sent.
- Marks: lit M (amber) and S (green); a track not heard (muted, or another soloed) has
  faint faders and a faint strip name.
- Meters: -60 dB to full scale, red at full scale, readout in dB; the window reads
  levels only from the view data the console reads.

**Red and green.** The plain C++ tests ran first against the layout and failed on the
header controls lying above the row's foot (rows too short); raising the row height
turned them green. The window tests were written after the drawing code; a mutation
that dropped the fader's `move` failed both drag tests.

**Checks.** `scripts/build_windows.ps1` in Debug and Release, `check_docs.py`,
`check_line_length.py origin/main HEAD`, `check_public_content.py origin/main HEAD`,
`git diff --check`. **Nobody has looked at the window**: the controls' layout, colours,
the meters' movement and the feel of a drag are unchecked by eye.

## Review

**2026-12-05, `/code-review`** over `git diff origin/main...HEAD`, two axes.

*Standards.* No hard violations; no cross-thread read. Fixed: an unreachable `inf`
branch and a doubled `+ 0.0`; the key's track number no longer cuts `#` off `idText`.
Declined (judgement calls): `topLeft`/`bottomRight` and a text helper repeat
`Window.cpp`'s file-local ones (sharing them would grow `Window.cpp`'s edit); the
volume-or-pan branches in `FaderDrag` and `MixerView::fader` (two faders, small).

*Spec.* Nothing wrong. Open, recorded above: Ctrl+Z (ticket 15). Hearing a drag while
playing waited on PR 76, which merged before delivery; a test now covers it. Accepted additions: larger rows, faint unheard tracks, meter
readouts, sideways scrolling of strips. The header marks a track by its lit buttons and
faint faders, not its name.
