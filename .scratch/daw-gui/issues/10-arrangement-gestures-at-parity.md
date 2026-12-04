# 10: Arrangement gestures at parity

**What to build:** every command-line edit of the walking skeleton, by mouse. See the [spec](../spec.md):
Gestures.

**Musician.** I add a track by choosing a soundfont and a preset. I drop a MIDI file on
a track at a bar. I drag a clip along its track, rename and remove clips and tracks,
drag a header to reorder, and change a track's soundfont. The status line counts the
project's problems and opens their list.

**Blocked by:** 08 (Transport bar, arrangement and File menu).

**Status:** done

**Behaviour**

- [x] "Add track" asks for a soundfont file and a preset and sends `track add`.
- [x] Dropping a MIDI file on a track sends `clip import` at the bar under the pointer,
      snapped to the grid.
- [x] Dragging a clip shows a preview of the window's own and sends one `clip move` on
      drop. Esc cancels the drag and sends nothing.
- [x] Rename by editing the name in place; remove with Delete or a menu; drag a header to
      reorder; change the soundfont and preset from the header. Each sends its one
      command, naming tracks and clips by id.
- [x] A track whose soundfont is missing is marked in its header.
- [x] The status line shows the count of violations and warnings; clicking it lists them.
- [x] A node the DAW does not recognize appears as a plain "other" row.
- [x] A command the session refuses shows its `error:` line in the console and the status
      line, and the window shows the project unchanged.

**Proof**

- [x] Gesture tests in plain C++: a press, drag and release on a clip yield exactly one
      `clip move` with the snapped position; a drag cancelled yields none; a header drag
      yields one `track move`.
- [x] Window tests with the test engine: each gesture, checked by the console's line and
      the view data afterwards; a project with a violation and a missing soundfont shows
      both.
      **Done without the test engine,** which is not approved: `daw_gui_window_tests`
      runs the real `Window` on Dear ImGui's null backend, as tickets 04 and 08 do.
      **Open:** the clip rename is checked by its line only. `clip rename` comes with
      ticket 11 (PR 74), not yet on `main`; until it is, the session refuses it, and
      the test's view-data check for it waits for that merge.
- [x] The `daw_gui` doc lists the gestures.

## Delivery record

**Built.** Plain C++ (`modular_daw_gui_core`, every platform): `Gestures` holds the
grid (a beat while the ruler draws beat lines, a bar when zoomed out), snapping, every
arrangement line (`track add|sound|rename|move|remove`, `clip import|move|rename|remove`,
words quoted, tracks and clips named by id), the drop's `clip import` at the grid
cell under the pointer, and `Drag`, the clip and header drags with their previews
and one line on release. `Arrangement` gained `rowAt` and `kBeatLinePixels`.
Toolkit side: `Window` adds the drags and their previews, Escape, double-click
renaming in place, the clip and header right-click menus, Delete, the Add track button
and the Add track / Track sound forms, header marks for problems, the status line's
refused-command `error:` line and its clickable problem list; `drop()` takes files
from `main.cpp`, which handles `WM_DROPFILES` and adds a soundfont chooser
(`FileChoosers::soundFont`). Docs: `docs/daw-gui.md`. Nothing outside `apps/daw_gui/`,
its tests, `CMakeLists.txt` (one source) and the doc changed.

**Decided here** (app policy):
- The grid is what the ruler draws: a beat from 16 pixels a beat, else a bar. A drop
  lands at the grid cell under the pointer (snapped down); a dragged clip's start moves
  by the beats moved and snaps to the nearest grid line, never before bar 1.
- A press becomes a drag after 4 pixels; a drag that ends where it began sends nothing.
- Add track opens the soundfont chooser first, then a form with the name (the file's
  name by default) and the preset (0:0 by default). Sound... does the same for a track,
  with an empty preset meaning "keep"; changing only the preset means choosing the same
  file again, since the window does not parse the instrument text.
- A header with any problem concerning its track is marked `! Name`, with the first
  problem's text in place of the instrument (`(+N more)`); this covers a missing
  soundfont and the track's violations.
- Clicking a header selects its track; Delete removes the selected clip or track.
  Delete and Space do nothing during a drag or while text is typed.
- Several files dropped at once each become a `clip import` at the same place, in one
  batch.
- A quote cannot be typed into a name (no command word can hold one).

**Red and green.** The core gesture tests were written first and failed to compile
(`Gestures.h` absent), then one failed on a wrong expectation in the test (beat 23 is
`6:4`), fixed. The window tests were written before the drawing code's gestures. A
mutation check removed the drag's Escape handling and the Escape test failed. The
review's Delete-during-a-drag and Escape-in-a-form findings got failing tests first.

**Checks.** `scripts/build_windows.ps1` in Debug and Release (25 of 25 each, desktop
tests included), `python scripts/check_docs.py`, `check_line_length.py`,
`check_public_content.py` and `git diff --check`. **Nobody has looked at the window**
or dropped a file from Explorer by hand: how the previews, marks, forms and menus look
is unchecked by eye.

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `0e8860b`, two
axes.

*Standards.* No hard violations. Fixed: Delete during a drag could remove the dragged
clip and Space could start a line that drops the drag's release; both are now ignored
during a drag, with a test. Fixed: Escape in a form field closed the whole form; it
now only leaves the field, with a test. Fixed: the clip-or-track choice of the rename
and remove lines moved into `Gestures` (`renameLine`, `removeLine`), tested; two lines
over 90 columns. Declined (judgement calls): the status line shows the first line of a
refused reply, which is display of the reply, not reading state from it; a rename or
drag finished while a line runs sends nothing, the existing rule for every gesture
(ticket 08); the `(view, data, x, y)` parameters and the names `Found`/`was`.

*Spec.* No wrong implementations. Documented: changing only a preset needs the file
chosen again; `clip rename` waits for ticket 11. Accepted as small additions, recorded
above: several files per drop, Rename in the menus, the form's Choose..., marking any
problem on a track, header selection.
