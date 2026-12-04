# 15: Clip editing and undo in the window

**What to build:** the arrangement's remaining clip gestures, and undo by button and key. See the
[spec](../spec.md): Gestures.

**Musician.** I double-click empty space to make an empty clip, drag a clip's edge to
trim it, split it at the playhead, and copy it to another bar. Ctrl+Z takes back
whatever I just did and Ctrl+Y brings it back.

**Blocked by:** 10 (Arrangement gestures at parity), 11 (Clip window and clip commands).

**Status:** ready-for-agent

**Behaviour**

- [ ] Double-click on empty track space sends `clip new` at the snapped bar.
- [ ] Dragging a clip's left or right edge previews the trim and sends one `clip trim` on
      drop.
- [ ] Split at the playhead or at a clicked bar; copy by a modified drag or a menu; each
      sends its one command.
- [ ] A clip is drawn at its window, not its whole content.
- [ ] Undo and redo buttons in the transport bar, Edit menu entries, and Ctrl+Z and Ctrl+Y
      send `undo` and `redo`. The buttons are greyed when there is nothing to undo or
      redo.

**Proof**

- [ ] Gesture tests in plain C++: an edge drag yields one `clip trim` with the snapped
      edge; a copy drag yields one `clip copy`.
- [ ] Window tests with the test engine: each gesture by the console's line and the view
      data; Ctrl+Z after each restores the view data from before it.
- [ ] The `daw_gui` doc follows.
