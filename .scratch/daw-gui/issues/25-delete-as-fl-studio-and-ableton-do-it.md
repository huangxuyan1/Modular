# 25: Delete as FL Studio and Ableton do it

**What to build:** notes, clips and tracks are deleted the way the user's other DAWs
taught them: Backspace as well as Delete (Ableton), a right-click on a note (FL
Studio), and several clips selected and deleted together. See the [spec](../spec.md):
"Notes and clips". A finding from the user's second by-hand try, 2026-12-09: they
pressed Backspace and right-clicked a note, and neither did anything; Delete works,
and right-click **Remove** works on clips and track headers.

**Musician.** I delete notes, clips and tracks the way my other DAWs taught me:
Backspace, or a right-click on a note, and several clips at once.

**Blocked by:** none.

**Status:** ready-for-agent

**Behaviour**

- [ ] Backspace does everything Delete does: the notes selected in the piano roll
      while it shows, else the selected clip or clips, else the selected track, under
      the same conditions as Delete (not while anything is typed, a form is open or a
      drag is under way).
- [ ] In the piano roll, a right-click on a note removes that note at once (FL
      Studio). A right-drag removes every note the pointer passes over, previewed as it
      goes, sent as one `note remove` line on release (one undo step); Escape during it
      cancels and sends nothing. A right-click on empty grid does nothing.
- [ ] Several clips: Ctrl+click adds a clip to the selection or takes it out; a box
      drawn from empty lane space selects the clips it touches. Double-click on empty
      lane space still makes a new clip. Delete or Backspace removes every selected
      clip in one undo step, through one command line that removes several clips
      (ADR-0009: the window changes the project only by command text; ADR-0010: one
      command is one undo step).
- [ ] The Edit menu gains **Delete** (shortcut shown as Delete), greyed when nothing is
      selected.
- [ ] A clip's right-click **Remove** while several are selected: decided and recorded
      here.
- Out of scope: moving, duplicating or splitting several clips at once; the known "a
  refused note move loses the selection" issue.

**Proof**

- [ ] Window tests on the null-backend harness (`tests/test_daw_gui_window.cpp`,
      `tests/test_daw_gui_piano_roll.cpp`): Backspace for notes, clips and a track;
      right-click and right-drag on notes, with Escape; Ctrl+click and box selection;
      Delete of several clips as one line, and one `undo` bringing them all back.
- [ ] Session tests for the several-clip remove command, its refusals and its undo.
- [ ] `docs/daw-gui.md` (gesture tables, Removing) and `docs/daw.md` (the command)
      follow.
