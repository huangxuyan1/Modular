# 15: Clip editing and undo in the window

**What to build:** the arrangement's remaining clip gestures, and undo by button and key. See the
[spec](../spec.md): Gestures.

**Musician.** I double-click empty space to make an empty clip, drag a clip's edge to
trim it, split it at the playhead, and copy it to another bar. Ctrl+Z takes back
whatever I just did and Ctrl+Y brings it back.

**Blocked by:** 10 (Arrangement gestures at parity), 11 (Clip window and clip commands).

**Status:** done

**Behaviour**

- [x] Double-click on empty track space sends `clip new` at the snapped bar.
      At the grid cell under the pointer: a bar zoomed out, a beat once beat lines
      show, as a dropped file lands (ticket 10's grid).
- [x] Dragging a clip's left or right edge previews the trim and sends one `clip trim` on
      drop.
- [x] Split at the playhead or at a clicked bar; copy by a modified drag or a menu; each
      sends its one command.
- [x] A clip is drawn at its window, not its whole content.
- [x] Undo and redo buttons in the transport bar, Edit menu entries, and Ctrl+Z and Ctrl+Y
      send `undo` and `redo`. The buttons are greyed when there is nothing to undo or
      redo.

**Proof**

- [x] Gesture tests in plain C++: an edge drag yields one `clip trim` with the snapped
      edge; a copy drag yields one `clip copy`.
- [x] Window tests with the test engine: each gesture by the console's line and the view
      data; Ctrl+Z after each restores the view data from before it.
      With the null-backend window test, as tickets 08 and 10: the test engine is not
      approved. "The view data" is compared as the session's `view` printing, its one
      stable form.
- [x] The `daw_gui` doc follows.

## Evidence

**Built.** Plain C++ (`modular_daw_gui_core`): `ClipEdits` holds the lines for
`clip new`, `clip trim`, `clip split` and `clip copy`, the double click's new clip,
the clip edge under the pointer, the split and duplicate lines, and `ClipEdit`, the
trim and copy drags with their previews. The console also reads whether undo and redo
have a step, from two new read-only session members, `Session::canUndo()` and
`canRedo()` (the one change outside `apps/daw_gui/`). Toolkit side: a new
`WindowEdits.cpp` holds the Edit menu, the Undo and Redo buttons, their keys and the
clip menu's split and duplicate items; `Window.cpp` only routes presses and draws the
previews. Tests in a new `tests/test_daw_gui_clip_edits.cpp` (in
`daw_gui_core_tests`) and appended to `tests/test_daw_gui_window.cpp`. Docs:
`docs/daw-gui.md`.

**Decided here** (app policy):
- An edge is the 5 pixels inside a clip's side, or a third of a clip narrower than 15
  pixels. The edge moves by the beats moved and snaps to the nearest grid line. The
  start edge stays from the first grid line at or after where the content begins and
  before the end. The end edge stays after the start and may pass the content's end,
  as `clip trim` allows. An edge off the grid never snaps against the pointer's way.
- Copy is Ctrl held at the press, on the clip or its edges. The copy can go to the
  track under the pointer. **Duplicate** copies the clip to where it ends.
- Clip menu: **Split at playhead**, **Split here** (the grid line nearest the right
  click) and **Duplicate**, each greyed when it could not apply. The Edit menu holds
  Undo, Redo, Split at playhead and Duplicate.
- Keys: Ctrl+Z, Ctrl+Y, Ctrl+E (split at playhead), Ctrl+D (duplicate). They follow the
  Space rule: not while typing, but an empty prompt does not count. Nor during a drag
  or with a form open. With nothing to undo or redo, they send nothing, as the buttons
  do.

**Red and green.** The plain C++ tests were written before `ClipEdits.cpp`. On the first
run one failed for a dangling reference in the test, which was fixed. The window tests
were written after the window code. On their first run three failed: Ctrl in the
harness was never seen; a disabled menu item cannot be clicked (that check now uses
Ctrl+E); and Ctrl+Z sent `undo` with nothing to undo, which was fixed in the code.
The review's end-edge finding got a failing core test first.

**After merging tickets 17, 12 and 18.** A press on the ruler, which now drags a
loop, counts as a press for the keys. A window test shows Ctrl+Z taking back a whole
fader drag in one step and Ctrl+Y bringing it back.

**Checks.** `scripts/build_windows.ps1` in Debug and Release, `check_docs.py`,
`check_line_length.py origin/main HEAD`, `check_public_content.py origin/main HEAD` and
`git diff --check`. **Nobody has looked at the window**: how the trim and copy
previews, the resize cursor, the menus and the greyed buttons look, and how the
gestures feel, has not been checked by eye.

## Review

**2026-12-05, `/code-review`** over `git diff origin/main...HEAD` at `ed70914`, two
axes.

*Standards.* No layer breach: toolkit calls are only in `Window.cpp` and
`WindowEdits.cpp`, every edit goes through `send()` and the play thread is untouched.
Fixed: three lines over 90 columns. Fixed: the build check's doc now lists
`canUndo()` and `canRedo()`. Fixed: an end edge off the grid could grow a clip when
dragged left; it now has a test. Fixed: `Window::dragging()` was renamed `pressed()`,
and the `Selection clip` parameters were renamed `target`. Declined as judgement calls:
- `ClipEdit` repeats `Drag`'s threshold fields. Merging them would rewrite ticket 10's
  `Drag` while sibling tickets edit the same files.
- The Edit menu and the clip menu build similar items.
- The keys use `IsKeyChordPressed` guarded by `typing()`, the Space rule, not
  `Shortcut` routing.
- The start edge's `<` and the end edge's `<=` follow `hitTest`'s half-open clip.

*Spec.* Nothing missing for the ticket. Noted and kept:
- New clips and "Split here" snap to the grid, which is a beat when zoomed in, not
  always a bar. This follows ticket 10's grid for drops and moves.
- The replay test through `daw_cli --script` (spec seam 7) does not yet include these
  gestures. The ticket does not ask for it.

Small additions, recorded above:
- Ctrl+E and Ctrl+D.
- Split and Duplicate in the Edit menu.
- The resize cursor.
- `Session::canUndo()` and `canRedo()`.

"A clip is drawn at its window" was already true of `clipArea`. A window test now shows
it: a trimmed clip's box ends at its new edge, and past it is the lane.
