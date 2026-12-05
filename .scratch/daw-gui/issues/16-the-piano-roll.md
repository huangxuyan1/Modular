# 16: The piano roll

**What to build:** writing notes by mouse. See the [spec](../spec.md): Gestures and "Notes and clips".

**Musician.** I select a clip and see its notes on a grid of keys and beats. I draw a
note, drag it in time and pitch, drag its end, set its velocity, select several and move
or delete them together. Notes snap to a grid I choose. Clicking the keyboard at the
side plays that key. Clips in the arrangement show their notes in miniature.

**Blocked by:** 10 (Arrangement gestures at parity), 12 (Note commands and the notes
                view).

**Status:** done

**Behaviour**

- [x] The piano roll pane shows the selected clip's notes from the view data, on song
      bars, with the clip's window marked. It scrolls and zooms on both axes.
- [x] Draw by click or drag; move; resize by the end; delete; set velocity; multi-select
      with a box or a modifier. A drag previews and sends one note command on drop, naming
      notes by their current numbers.
- [x] A snap setting with an off position. It is GUI state.
- [x] The keyboard at the side sends the audition command for the selected track.
- [x] The count of the clip's other messages is shown; they cannot be edited here.
- [x] Arrangement clips draw their notes in miniature.

**Proof**

- [x] Geometry and gesture tests in plain C++: keys and beats to pixels and back; a note
      drag yields one move with the snapped time and the key under the pointer; a box
      selection then drag yields one command naming every selected note.
- [x] Window tests with the test engine: write a four-note phrase in an empty clip and
      compare the `notes` view with the expected phrase; move, resize, delete, velocity;
      undo after each.
      **Done without the test engine,** which is not approved: `daw_gui_window_tests`
      on Dear ImGui's null backend, as tickets 04, 08, 10 and 17. Once ticket 15
      (PR 82) merged into this branch, move, resize, velocity and delete are each
      undone right after by Ctrl+Z; the phrase's four notes are undone together at
      the end by typed `undo` lines.
- [x] The `daw_gui` doc follows.

## Delivery record

**Built.** Plain C++ (`modular_daw_gui_core`): `PianoRoll` holds the key axis (key 127
at the top, scroll and zoom), the frame (ruler, keyboard, grid), `showClip`, note
geometry and hit tests (a note, its end within 6 pixels in its right half, the grid, the
keyboard), the snap choices (Off, 1/32, 1/16, 1/8, Beat, Bar; 1/16 to start), key names,
every note line and `audition`, `NoteSelection` (notes kept by start, key and channel,
since numbers change with every edit) and `NoteDrag` (draw, move, resize, Ctrl box,
Ctrl toggle), and `miniatureNotes`. Toolkit side: `PianoRollView` draws the bar (clip
name, snap, velocity, other messages), the grid with the window shaded, the notes and
previews, the keyboard and the playhead. `Window` owns it (a member, an accessor, the
tab, the Delete and Space rules and one line clearing the note selection on an
arrangement click) and draws the miniatures in its clips. The build check allows
`modular::daw::NoteView`, a view data record.

**Decided here** (app policy):
- Plain press on empty grid draws; Ctrl with a click toggles a note, Ctrl with a drag
  on empty grid draws a box that adds to the selection. A drawn note is selected.
- A move names the lowest-numbered selected note's new place; nothing moves before the
  content's start or past keys 0 and 127. One note resizes to an absolute length,
  several by `+`/`-` the same change, none shorter than a grid step (an eighth of a
  beat with the snap off) unless it already was.
- Delete removes selected notes while the piano roll shows; a click in the arrangement
  clears the note selection so Delete goes to the clip.
- Velocity is a typed field for the selected notes, clamped to 1 to 127.
- A note drag counts as a press (`Window::pressed`, from ticket 15), so Space, Delete,
  Ctrl+Z, Ctrl+Y, Ctrl+E and Ctrl+D wait for its release.
- The keyboard sends `audition` once per press, never per drag frame. Wheel: keys;
  Shift: time; Ctrl: zoom time; Alt: zoom keys.

**Red and green.** The plain C++ tests were written before `PianoRoll.cpp` existed and
went green on its first build; a mutation that dropped the snap from a note move failed
ten assertions in the core tests and six in the window tests.

**Audition in tests.** With the tests' small soundfont and a stepped silent device, a
key press costs no felt time (the whole keyboard test case runs in about a quarter of a
second, like its neighbours); a real large soundfont is not measured.

**Checks.** `scripts/build_windows.ps1` in Debug and Release, `check_docs.py`,
`check_line_length.py origin/main HEAD`, `check_public_content.py origin/main HEAD`,
`git diff --check`. **Nobody has looked at the window or clicked it**: the layout,
colours, miniatures and the feel of a drag are unchecked by eye.

## Review

**2026-12-05, `/code-review`** over `git diff origin/main...HEAD`, two axes.

*Standards.* No hard violations: layering, ADR-0009 and the threading rule hold. Fixed:
Delete with notes selected while a line runs now keeps the selection instead of
dropping it; the Delete rule in `Window::keys` no longer acts inside a condition;
`bar()` renamed `drawTopBar()`. Declined (judgement calls): `topLeft`/`bottomRight`,
a text helper, `inside` and the ruler's label loop repeat file-local helpers of
`Window`, `MixerView` and `Arrangement` (sharing them would widen this ticket's edits,
as ticket 17 also judged); `NoteDrag`'s per-kind preview accessors (one small class,
read by one drawing function); notes found by `number - 1`, which the view data
guarantees; a drawn note selected as channel 1, which is what `note add` writes.

*Spec.* No blocking findings. Fixed: the keyboard no longer lights or sends while a
line runs; a window test now turns the wheel over the piano roll on both axes. Kept as
policy, documented: velocity clamped to 1 to 127; the playhead, C names, faint unheard
notes, shading before the content, Escape and the arrangement click clearing the note
selection. *Open:* a move the session refuses leaves no note selected (the selection
followed the move); the phrase test undoes its four notes together at the end.
