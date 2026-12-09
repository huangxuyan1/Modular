# 29: No snap back after a drag

**What to build:** when a drag is let go, what it moved stays where it was let go. It
never shows at its old place for a frame while the drag's line runs. See the
[spec](../spec.md), "`daw_gui`" (its gestures). This was found in the user's hand check on
2026-12-09, in a Release build with a two-hand piano song: "Once I drag the playhead,
after I release it for about one frame, the playhead snaps back to where it was and
then snaps to where I want it to be."

**Musician.** I let go of the playhead, a loop handle, a clip or a note, and it stays
where I put it.

**Blocked by:** none.

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] Every drag whose preview went away on release before its line had run keeps
      that preview until the window shows the view data that line produced. This
      covers the ruler's playhead `seek`, the loop handles' `loop <start> <end>`, the
      clip drags in the arrangement (move, trim, Ctrl-copy), and the note drags in the
      piano roll (draw, move, resize, the right-drag erase). Each was checked, and
      every one of them snapped back; all are fixed (see "Facts found"). Nothing in the
      list was already fine. The header drag never snapped back, and the fader did,
      though the brief had it as fine.
- [x] If the line fails, the view's own state shows once the line has run.
- [x] Both rules also hold while the song plays. For the playhead this needed a change
      in the DAW's play loop (see "Decided here").
- [x] The transport counter and the piano roll's playhead follow the playhead while
      it is dragged on the ruler, and while its `seek` is pending.
- [x] The faders' rule is reused rather than a second one invented: while the
      console is busy, the value sent stays shown. The faders turned out not to keep
      to it fully, so they now do too (see "Facts found").

**Proof**

- [x] Window tests on the null-backend harness, with the console's worker holding a
      line pending. For each gesture: release, then draw frames while the line is
      pending and check that the drawn place is the new one on every frame. Then let
      the line land and check that nothing moves. A failing line, and a seek while
      playing, are included.
- [x] `docs/daw-gui.md` follows.

## Facts found before the work

- **Why every drag snapped back.** `Console::update()` reads the session again only
  once a line has run, and the window calls it at the start of each frame. Each
  gesture class (`RulerPress`, `Drag`, `ClipEdit`, `NoteDrag`, `NoteErase`) cleared its
  preview in `release()`, and the window drew the arrangement and the piano roll
  after handling the release. So the release frame itself always drew from the view
  data read before the line, and so did every frame until the line had run and been
  read: at least one frame, more for a slow line. The window tests saw it for every
  gesture in scope, in the release frame and in each frame while the line was held.
- **The header drag** (`track move`) never snapped back. Its preview is a landing line,
  and the rows do not move while it is dragged. By the same rule, the line now stays
  until the rows change.
- **The faders did not fully keep their own rule.** `FaderDrag` ended the drag when its
  last line was *taken*, not when that line had run. A fader flicked and let go, or
  let go while an earlier line ran, showed the value from before its last line until
  that line had run. With the console's worker held, the new window test saw `0.0 dB`
  instead of the value clicked. The brief named the faders as fine and as the pattern
  to follow, so they are fixed with the same rule.
- **A seek while playing snapped back after it had run, too.** While playing, the view
  data's position is the beat heard (`Playback::heard()`): the beat made, less what the
  device still queues. That is eight blocks of 512 frames on Windows, about 85 ms. A
  seek did not touch those queued blocks, so for about 85 ms after the `seek` had run,
  `status` and the view data still gave the beat from before the seek. In the window
  that meant five frames or so of the old place at 60 fps, even with the preview held
  until the line had run. The session test saw it: `status` right after `seek 2` read
  `bar 1:1.125`, and a Stop soon after a seek stopped at the old place.
- **Found, not in this ticket:** controls whose shown state is read from the view data
  flicker back for a frame after their line is sent, as the drags did, though nothing
  is dragged. These are the **Loop** check box, a tempo or a velocity typed and ended
  with Enter, and a name renamed in place. The velocity field also reads 0 for the
  time a note move is pending, since the selection has already moved with the notes.
  Each is a candidate for a ticket of its own.

## Decided here (app policy)

- **One rule for every drag.** Each gesture class has a third state besides idle and
  held: *pending*, let go with its line sent. `release()` with a line leaves the
  gesture pending, with its preview; with no line it ends as before. `settle()` ends a
  pending gesture. `Window::draw()` calls it on every gesture once `Console::busy()`
  is false after `update()`, which is when the project has been read after every line
  sent. If a line fails, the session's view data is read the same way and shows the
  project unchanged. A pending gesture is not moved, sent again or cancelled by
  Escape: its line is already on its way. If the window could not send the line
  (`send()` refuses while another line runs), it settles at once rather than show a
  place that will never come.
- **Drawn as the line will leave it.** From the release, a pending clip move or trim
  is drawn whole where it went, without the outline at its old place. A pending copy
  is drawn as a clip not selected, which is how it lands, and the source is selected
  alone. A pending loop range is drawn in the colour of the loop's switch rather than
  the drag's blue. Erased notes are not drawn at all, and moved or resized notes are
  drawn without their outlines. So the frame in which the line has been read shows
  nothing new. A note drawn by a click, which showed no preview before, shows at once
  on release.
- **The playhead shown** is one place, `Window::playhead()`: the ruler's while it is
  held or its seek is pending, else the view data's. The arrangement, the counter and
  the piano roll all draw it.
- **The faders** keep the same rule: a drag that sent a line holds its value until
  `settle()` after its last line, and one that sent nothing ends at release, as
  before.
- **The beat heard after a seek while playing** (in the DAW, `apps/daw`). `seek` while
  playing now calls `Playback::restartHeard()`, which makes the beat heard start again
  at the next block, the first made from the beat sought, as `start()` already does
  with the first block of a Play. Until the device plays that block, `status` and the views
  give the beat sought, and a Stop stops there. Nothing heard changes: the blocks the
  device queued before the seek still play out. The other way would be to drop them at
  a seek, as Stop does since ticket 24. The sound would then jump at once, at the cost
  of a cut that may click. That is the user's or the hub's choice. It changes nothing
  in the window.
- **The test hold.** `Console::hold(bool)`, for tests, keeps the worker from starting
  a line, so a window test can draw frames while a line is pending, as behind a slow
  command. A frame's drawing is read from Dear ImGui's draw lists: filled rectangles
  in a clip's, a note's or the loop band's colour, and the playhead's points. The
  pinned Dear ImGui anti-aliases a rectangle with a fractional edge, so its solid part
  lies half a pixel inside each side. The tests compare frames with each other, and
  the band's place to within that half pixel.
- **A pending preview waits for the console to be idle,** not for its own line alone.
  A line typed at the console prompt while a drag is pending keeps the preview up
  until that line has run too. A line is read back only once nothing else runs, so
  this is the earliest point at which the view data shows the drag's line.

## Delivery record

**Built.** Branch `claude/brave-allen-5fc821`, from `origin/main` at `7391190`.

- *The gestures* (plain C++). `RulerPress`, `Drag`, `ClipEdit`, `NoteDrag` and
  `NoteErase` each gain `pending()`, `pressed()` and `settle()`. `release()` with a line
  leaves the gesture pending. `move()`, `release()` and Escape's `cancel()` leave a
  pending gesture as it is. `NoteDrag::takes(note)` names the notes a move or resize
  acts on, by their numbers at the press, since after the release the selection has
  already moved with them. `FaderDrag` keeps its drag until `settle()` once it has sent
  a line.
- *The window* (`Window`, `WindowEdits`, `MixerView`, `PianoRollView`). `draw()`
  settles every gesture when `Console::busy()` is false after `update()`. `send()`
  returns whether it sent, so a gesture whose line was refused settles at once.
  `playhead()` feeds the arrangement, the counter and the piano roll. Pending
  previews are drawn as the line will leave them.
- *The DAW* (`apps/daw`). `Playback::restartHeard()`, called by `seek` while playing.
- *The console.* `Console::hold(bool)` for tests.
- *Docs.* `docs/daw-gui.md`: the counter, a new "Let go" item among the arrangement's
  gestures, the piano roll's dragging and refusals, the faders, slow commands, layers
  and both test lists. `docs/daw.md`: the beat heard after a seek, and its test.
  `CONTEXT.md`: "preview" in the Audition entry's _Avoid_ line.

**Red and green.** The tests were written first. The gesture API was stubbed:
`pending()` false, `settle()` doing nothing, `takes()` false. Results against the stubs:

- `daw_gui_core_tests`: 5 new cases failed (50 assertions).
- `daw_gui_window_tests`: the 6 new cases failed (503 assertions):
  - the ruler's playhead and its counter and piano roll playhead, stopped and playing;
  - the loop handle;
  - clip move, trim and copy;
  - note draw, move, resize and erase, and the refused move;
  - the fader.

  In each, the release frame and the frames while the line was held drew the old
  place, a copy vanished, or erased notes came back. The existing 53 cases passed.
- `daw_tests`: the new case "after a seek while playing, the playhead is the beat
  sought until it is heard" failed. `status` right after the seek read the old place,
  and a Stop soon after a seek stopped at the old place.

With the code, every test passes. The window tests' note drags and the refused move
also run while playing; the review asked for those, and they were added after.

**Checks.** `scripts/build_windows.ps1` in Debug and Release, all tests, 27 of 27 each.
Also passing: `check_docs.py`, `git diff --check`,
`check_line_length.py origin/main HEAD` and `check_public_content.py`.

**Not checked by hand.** Nobody has looked at the real window. The fix is proved on
the null backend, where a line is held pending as long as a test likes; in the
program a line runs in a few milliseconds. The user's hand check should repeat the
original gesture: drag the playhead, stopped and playing. A loop handle, a clip and
a note can be tried the same way.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No hard breaches: the layers, ADR-0009's source rule, the kernel and
the test seams follow the documented rules. Fixed:
- `CONTEXT.md`'s Audition entry called a preview "a drag shown before its command is
  sent"; it now reads "what a drag shows until its command has run".
- `Playback::sought()`, a mutator named like the query beside it, is now
  `restartHeard()`.
- `drawLoop`'s `dragged` is now `held`.
- A window test named "stopped or playing" covered stopped only; it is renamed, and
  its stray blank line is gone.

Declined, as judgement calls:
- The pending state repeated in five gesture classes. Each class already owned its
  own lifecycle and reset, and a shared base for five small value types would add more
  than it saves.
- The `line && !send(*line)` settle at five call sites, and the two `send()` bodies,
  which were alike before.
- Bools rather than a state enum, as the classes had them.
- `dragging()` staying true while pending. It is documented, and the drawing code reads
  it for the preview.
- `drawTrack`'s `moving` check, which was inline before too.
- `"pending"` in `CONTEXT.md`. It is window state, as "dragging" is, not project
  vocabulary.

*Spec.* Every requirement met, and no test found that would pass on the old code.
Fixed: note drags were proved stopped only, and the failing line ran stopped; a note
move and the refused move now also run while the song plays. Noted:
- The header drag's landing line is checked through the gesture's state, not through
  what is drawn.
- The header drag and the faders go beyond the brief's list, as "Facts found"
  explains.
- `Playback::restartHeard()` changes what `status` and the view data report for the
  ~85 ms after a seek while playing: the beat sought, not the pre-seek beat still
  sounding. The hub or the user should accept that, or choose to drop the queued
  blocks at a seek instead.
- A pending preview waits for the whole console to be idle (see "Decided here").
