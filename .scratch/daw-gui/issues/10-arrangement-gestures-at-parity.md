# 10: Arrangement gestures at parity

**What to build:** every command-line edit of the walking skeleton, by mouse. See the [spec](../spec.md):
Gestures.

**Musician.** I add a track by choosing a soundfont and a preset. I drop a MIDI file on
a track at a bar. I drag a clip along its track, rename and remove clips and tracks,
drag a header to reorder, and change a track's soundfont. The status line counts the
project's problems and opens their list.

**Blocked by:** 08 (Transport bar, arrangement and File menu).

**Status:** ready-for-agent

**Behaviour**

- [ ] "Add track" asks for a soundfont file and a preset and sends `track add`.
- [ ] Dropping a MIDI file on a track sends `clip import` at the bar under the pointer,
      snapped to the grid.
- [ ] Dragging a clip shows a preview of the window's own and sends one `clip move` on
      drop. Esc cancels the drag and sends nothing.
- [ ] Rename by editing the name in place; remove with Delete or a menu; drag a header to
      reorder; change the soundfont and preset from the header. Each sends its one
      command, naming tracks and clips by id.
- [ ] A track whose soundfont is missing is marked in its header.
- [ ] The status line shows the count of violations and warnings; clicking it lists them.
- [ ] A node the DAW does not recognize appears as a plain "other" row.
- [ ] A command the session refuses shows its `error:` line in the console and the status
      line, and the window shows the project unchanged.

**Proof**

- [ ] Gesture tests in plain C++: a press, drag and release on a clip yield exactly one
      `clip move` with the snapped position; a drag cancelled yields none; a header drag
      yields one `track move`.
- [ ] Window tests with the test engine: each gesture, checked by the console's line and
      the view data afterwards; a project with a violation and a missing soundfont shows
      both.
- [ ] The `daw_gui` doc lists the gestures.
