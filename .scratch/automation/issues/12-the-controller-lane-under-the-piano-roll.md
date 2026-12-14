# 12: The controller lane under the piano roll

**What to build:** a clip's controllers edited beside its notes. See the
[spec](../spec.md): "The window", its gestures, and "Controllers in clips".

**Musician.** Under the piano roll I pick the sustain pedal from a list and see its
presses as blocks: I drag out a new press, move one, or delete one. I pick pitch bend and
draw a bend as points.

**Blocked by:** 04 (A clip's controllers by command).

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] A lane under the piano roll shows one of the clip's controllers at a time, chosen
      from a list. What the list offers beyond the controllers the clip holds is this
      ticket's to decide and record.
- [x] The pedal (`cc64`) is drawn as on and off blocks, and the other controllers as
      values over time, from the view data.
- [x] Each point added, dragged and let go, or deleted sends one command: `controller
      add`, `controller move` or `controller remove`. A pedal block drawn by a drag is one
      `controller add` of its press and its release.
- [x] Every gesture ends in one command line, and undo takes back one gesture at a time.
      The user wants other ways to present controllers in the end; this lane is the one
      for now.
- [x] The build check's list of allowed view-data records grows by the controller records
      and by nothing else.

**Proof**

- [x] Plain C++ gesture tests: a pedal block's drag sends one `controller add` with its
      press and release; a point dragged sends one `controller move` on release; a
      deletion sends one `controller remove`.
- [x] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards.
- [x] The build check and the purity check pass.
- [x] `docs/daw-gui.md` follows.

**Shared files.** The piano roll, where 11 changes its ruler beside this ticket. The
window's wiring of its views and the build check's record list, with 10 and 11.

## Decided here

Window policy this ticket owned, reported to the user.

- **What the list offers.** Every controller the clip holds a message of, and the seven
  the soundfont hears whether the clip holds them or not: `cc1 mod wheel`, `cc7 volume`,
  `cc10 pan`, `cc11 expression`, `cc64 sustain`, `pitch-bend` and `pressure`, in the
  controllers' order, each with its count when it has messages. Nothing else: another
  controller, such as `cc91`, appears only for a clip that holds it, since the soundfont
  hears no other (the spec's Out of Scope). A clip opened anew keeps the controller shown
  when it holds it or holds no controller, and otherwise shows the first it holds.
- **Folded at first, open for a clip with controllers.** The lane starts folded to its
  bar (an arrow, the list and the count). The arrow, a controller chosen from the list,
  or a clip shown that holds controllers opens it; once the user folds it by its arrow,
  it stays folded until they open it. Open, it takes five lines of text from the roll's
  foot, at most two fifths of it; open on every clip at the window's default size, it
  shrank the grid so far that the replay test's third note fell off it. The fold, like
  the controller shown, is where the user is looking and is not saved.
- **Blocks.** A pedal message of 64 or more presses, one below lets go, as the soundfont
  node hears it ("on from one half"). A press with the messages after it up to its
  release, on its channel, is one block; a press never let go is drawn to the window's
  end and has no end to drag. Pedal messages outside blocks are drawn as points. Moving,
  removing or selecting a block acts on all its messages; its edges move its press or its
  release alone, and a block narrower than 18 pixels offers its end alone, as a note
  does. A pedal's items move in time only, and a block drawn, moved or stretched stays
  between the items of its channel on either side, so no gesture splits or merges a
  block unseen.
- **A block's release stays a thousandth of a beat short of the next press**, drawn or
  dragged, because a message added goes after those on its beat (ticket 04), so a release
  on the next press's beat would let that press go. A press may start on the release
  before it, which it then follows, as it should.
- **Heard.** A message inside the window, its end included, or the last of each channel
  before the window (the chase, per the user's ruling on ticket 04: drawn as heard). A
  block is heard when any of its messages but its release is. The rest is faint.
- **Values** are drawn as MIDI holds them: each held until the next message of its
  channel, not ramped.
- **Selection between notes and the lane.** A press in the lane clears the notes'
  selection and a press on the grid the lane's, so Delete and the Edit menu's **Delete**
  act on what was clicked last; folding the lane forgets its selection.
- **The piano roll's bar** still counts every message that is not a note, controllers
  included (the spec: its layout does not change), and now says `, N not editable here`
  only of those that are no controller's.
- **Names.** Everything in the window's library is named `Controller…`, so ticket 10's
  lane types in the same library cannot clash.

## Delivery record

**Built.** Branch `claude/auto-12-controller-lane-67cc91`, from `origin/main` at `a52a02f`
(tickets 01 to 07).

- *Plain C++* (`apps/daw_gui/ControllerLane.h/.cpp`, in `modular_daw_gui_core`): the
  list, the layout under the roll and its fold, values to pixels, the blocks and points
  and which are heard, the hit test, the selection, the drags with their previews and
  the three controller lines, with `tests/test_daw_gui_controller_lane.cpp` (20 cases,
  one of them driving a real session with the lines the drags send).
- *Drawing* (`apps/daw_gui/ControllerLaneView.h/.cpp`, in `modular_daw_gui_window`),
  owned and drawn by `PianoRollView`. Shared files by few lines: `PianoRollView.h/.cpp`
  (the lane laid out under the roll, drawn after the keyboard, asked first by Delete,
  the bar's count), `Window.cpp` (`canDelete`), `CMakeLists.txt` (three
  `target_sources` lines), `scripts/check_daw_gui_sources.cmake` (one name,
  `modular::daw::ControllerView`), `tests/test_daw_gui_window.cpp` (five cases and the
  two count texts) and `docs/daw-gui.md` (The controller lane, Layers, the build check,
  Verification).
- *Proof*: each Proof box above, by the core cases and the five window cases on the
  null backend (each gesture checked by the console's line and the view data after it,
  and Ctrl+Z after each).

**Red and green.** The interface was written first and the code beside the first slice
of tests, not each test before its code; the tests then went red only on their own
mistakes (a run of two numbers written `3-4`, not `3,4`; a snap worked out by hand), and
the two review bugs each got a test that fails without the fix: a block's edges against
another channel's block, and a block drawn up to the next press splitting it in a real
session.

**Checks.** `cmake --build --preset windows` (Debug, every target) and
`ctest --preset windows` at `9a0d151` plus a reflow of long lines: 35 of 35, the
desktop tests included. After the review fixes (`a7b6c47`): `daw_gui_core_tests`
(118 cases), `daw_gui_window_tests` (74 cases, run three times), `daw_gui_sources`,
`daw_gui_check`, `kernel_purity` and `purity_check`. `python scripts/check_docs.py`,
`python scripts/check_line_length.py origin/main HEAD`, `git diff --check` and
`python scripts/check_public_content.py`. Not run here: the `web` build of
`daw_gui_core_tests` (no Emscripten on this machine), which CI's `web` job runs, and
Release. Nobody has looked at the lane in the real window: how it looks and feels waits
for the user's tries.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD` at `9a0d151`, Standards
and Spec in parallel sub-agents.

*Standards.* No breach of ADR-0009 or the layers: the plain part has no toolkit type
and the window names only `ControllerView` beyond the allowed records. Fixed: a bug,
`ControllerDrag`'s neighbours ignored the channel, so a block's start could be pushed
past its own release by another channel's block, and its end pulled back to that
block's press; a block whose press and release share a beat had no width to take; the
accessors of `ControllerDrag` and `ControllerErase` had no comments; `Window::canDelete`
kept a clause the new one made dead; `ControllerLaneView::lane()` read `lane().lane()`
in tests and is now `state()`; the struct `Heard` is `HeardController`. Declined:
`inside`, `thousandth`, `crosses`, `topLeft`, `bottomRight`, `text`, the wheel constants
and the playhead's colour repeat `PianoRoll.cpp` and `PianoRollView.cpp`, where they
sit in anonymous namespaces; sharing them means rewriting lines of files ticket 11
changes beside this one, so it is a follow-up once 10 and 11 land. `heardOf` works the
chase out again from the view data, as ADR-0009 makes the window do; a `heard` field in
the view data would end that, but it changes the DAW library, outside this ticket.
`isPedal` branches in several places for the lane's two drawings; `place` forwards to
`placeRollAndLane` so the roll's view needn't know the lane's frame. The word lane:
the spec and the ticket name it so, and the window doc says it is no lane in the DAW's
sense.

*Spec.* Nothing the spec asks for is missing. Fixed: a block moved onto its neighbour
merged with it unseen; moves now stay between the items of their channel, as drawing
and the edges do. Changed: the lane started folded on every clip, so an imported pedal
was hidden until asked for; a clip that holds controllers now opens it, unless the user
folded it by hand. Kept and recorded (Decided here): the fold itself, dragging a block's
edges (the ticket's "move one" press, done for its release too), the bar's count text,
Ctrl with a click, the right drag and the wheel, all the piano roll's own gestures.
The lane reads bars at four beats and writes positions with the window's
`positionText`, as the grid and the note lines do until ticket 11 changes them.
