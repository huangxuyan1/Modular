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

**Status:** done

**Behaviour**

- [x] Backspace does everything Delete does: the notes selected in the piano roll
      while it shows, else the selected clip or clips, else the selected track, under
      the same conditions as Delete (not while anything is typed, a form is open or a
      drag is under way).
- [x] In the piano roll, a right-click on a note removes that note at once (FL
      Studio). A right-drag removes every note the pointer passes over, previewed as it
      goes, sent as one `note remove` line on release (one undo step); Escape during it
      cancels and sends nothing. A right-click on empty grid does nothing.
- [x] Several clips: Ctrl+click adds a clip to the selection or takes it out; a box
      drawn from empty lane space selects the clips it touches. Double-click on empty
      lane space still makes a new clip. Delete or Backspace removes every selected
      clip in one undo step, through one command line that removes several clips
      (ADR-0009: the window changes the project only by command text; ADR-0010: one
      command is one undo step).
- [x] The Edit menu gains **Delete** (shortcut shown as Delete), greyed when nothing is
      selected.
- [x] A clip's right-click **Remove** while several are selected: decided and recorded
      here (below).
- Out of scope: moving, duplicating or splitting several clips at once; the known "a
  refused note move loses the selection" issue.

**Proof**

- [x] Window tests on the null-backend harness (`tests/test_daw_gui_window.cpp`,
      `tests/test_daw_gui_piano_roll.cpp`): Backspace for notes, clips and a track;
      right-click and right-drag on notes, with Escape; Ctrl+click and box selection;
      Delete of several clips as one line, and one `undo` bringing them all back.
- [x] Session tests for the several-clip remove command, its refusals and its undo.
- [x] `docs/daw-gui.md` (gesture tables, Removing) and `docs/daw.md` (the command)
      follow.

## Evidence

**Built.** `clip remove` takes one `<track> <clip>` pair or several
(`clip remove <track> <clip> [<track> <clip>]...`) and removes them in its one batch,
so one `undo` brings them all back; its reply is a `removed clip ...` line for each.
In the window, a new plain C++ module, `Selection.h`, holds the arrangement's
selection (a track alone, or clips in the order selected, the last one current),
the box drawn from empty lane space and the line Delete sends for them. `Window`
keeps it instead of its one track and clip: Delete and Backspace share one path,
`deleteSelected()`, which the Edit menu's new **Delete** also calls. In the piano
roll, `NoteErase` (`PianoRoll.h`) is the right button's drag: the grid's invisible
button now answers both buttons, and the one that pressed it chooses the drag.

**Checked.**
- `daw_tests`: "clip remove takes several clips, on one track or several, as one step
  of undo": three clips over two tracks named by name and number, then by id; the
  views, saved bytes and bounce from before and after across `undo` and `redo`;
  refusals (a clip short of its track, one not there, one named twice by number and
  id) changing nothing, with their error lines. The existing `clip remove` tests pass
  unchanged.
- `daw_gui_core_tests`: the selection with Ctrl clicks, a right-click inside and
  outside it, its pruning, the box (touching, one row, scrolled, replacing and adding,
  adding nothing, click and cancel), and the several-clip line run in a real session
  and undone; the right-click and right drag (`NoteErase`) on
  notes, their ends, empty grid, one fast move, notes passed twice, notes off the
  grid, and Escape.
- `daw_gui_window_tests`: Backspace for a clip and a track, not while a line is typed;
  Ctrl clicks and a box selecting several clips, removed by Delete and by Backspace in
  one line each, each taken back by one Ctrl+Z; Escape on a box; a Ctrl box adding; a
  double click on an empty lane still making a clip; a clip's **Remove** inside and
  outside the selection; the Edit menu's **Delete** greyed, then removing clips and a
  track; Backspace and the Edit menu's **Delete** removing notes; a right-click on a
  note and on empty grid; a right drag over two of four notes, previewed, Space and
  Delete doing nothing meanwhile; and Escape cancelling a right drag.

**Decided here:**
- The several-clip command is `clip remove` itself, taking pairs, rather than a new
  command: one clip reads and replies as before. Every clip is found before any goes,
  so a number names the clip the arrangement printed before the command, and a clip
  named twice is refused rather than removed once.
- A clip's right-click **Remove** while several are selected (the hub's
  recommendation): a clip right-clicked inside the selection keeps it, and **Remove**
  takes every selected clip; a clip outside it is selected alone, and **Remove** takes
  it alone. The menu's other items act on the clip right-clicked. The item keeps the
  label **Remove** whatever it takes.
- Ctrl with a click toggles the clip on release, so a Ctrl drag stays a copy; a copy
  dragged selects its source alone, as a press without Ctrl always did. Ctrl with a
  press on empty space keeps the selection, and a box drawn with Ctrl held adds to it,
  a track selected alone giving way to the first clip it adds; a box adding nothing
  changes nothing. Without Ctrl a box replaces the selection.
- The clip selected last is the current one: the piano roll shows it, and **Split at
  playhead**, **Duplicate** and their keys act on it. Moving, trimming, copying and
  splitting stay one clip at a time (out of scope).
- In the piano roll, a right press on empty grid starts the drag too, as in FL Studio,
  so notes passed after it are taken; a right-click on empty grid still sends nothing.
  The note right-clicked goes on the button's release, with the drag's one line. A
  move is followed as a segment, so a fast drag takes every note it crosses, and only
  notes the grid shows are taken.
- The Edit menu's **Delete** comes after **Duplicate**, its shortcut shown as Delete,
  and is greyed while no note is selected in the piano roll showing and no clip or
  track is selected.

**Known limits:** two quick Ctrl clicks on one spot of a clip are a double click,
which renames it, as a double click without Ctrl does (`docs/daw-gui.md` says so). The
look of the box and of the notes taken by the right button (a red outline) has been
seen by no one: the user checks it by hand.

## Review

`/code-review` on the Standards and Spec axes over `git diff origin/main...HEAD`, run
before the review fixes (commits 0a553a0 to 46ac4f0).

**Standards.** Two documented-standard breaches, both fixed: `docs/daw-gui.md`'s
Layers table and prose did not name `Selection`, and `docs/daw.md`'s Verification
did not name the several-clip `clip remove` test. Judgement calls fixed: the
single-clip `clipRemoveLine` and `removeLine` in `Gestures` were left used only by
tests and are gone; `ArrangementSelection::track()` read like a getter and is now
`trackAlone()`; the right-click rule ("keep the selection the clip is in, else select
it alone") moved from `Window` into `ArrangementSelection::rightClick()`, with a core
test; and a Ctrl box touching nothing no longer drops a track selected alone (it
changes nothing), with a core test. Judgement calls left as they are: `inside()` and a
view lookup are repeated per file, as the house pattern already does
(`Arrangement.cpp`, `LoopRegion.cpp`, `PianoRoll.cpp`); an area cut to a frame is
written out in `clipsIn` and `NoteErase::move` rather than shared through `Layout.h`;
`clipRemove` in the session pairs ids in a `std::pair`; and the Ctrl click's
toggle-on-release stays in `Window`, since it depends on whether the copy drag
started, and the window tests cover it. The names `Pick`, `Window::Selection` (an
alias of it) and `ArrangementSelection` stay.

**Spec.** No requirement missing or wrong. Raised and answered: the right-click on a
note sends its removal on the button's release, not its press, so a right drag that
starts on a note stays one line (recorded above, asked in the PR); Backspace while a
form is open or during a drag shares Delete's guard and is not tested apart; one
sentence in `docs/daw-gui.md` ("clicking anywhere else ... selects nothing") did not
allow for Ctrl and now does. Behaviour beyond the ticket, all recorded above: Ctrl
with a box, the box's live preview, the refusal of a clip named twice, notes off the
grid not taken, and the Edit menu's **Delete** greyed while a line runs, as every item
there is.
