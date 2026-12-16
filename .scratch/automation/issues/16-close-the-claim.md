# 16: Close the claim

**What to build:** the claim's close, with the window still driving the DAW through
command text alone. See the [spec](../spec.md): the claim, "The window" (the replay
test) and Testing Decisions, "By hand".

**Project owner.** One window session with every new gesture replays from its console
log through `daw_cli --script` to the same project and bounce. The roadmap records the
claim as proved, and I try lanes, modulators, controllers and tempo in the window myself.

**Blocked by:** 10 (Lanes in the window), 11 (Time signatures in the window),
12 (The controller lane under the piano roll), 13 (The tempo lane in the window),
14 (Modulators in the window), 15 (The claim's demo).

**Status:** ready-for-human

**Suggested model:** Opus.

**The replay test**

- [x] The window's replay test grows to draw a lane, override and re-enable it, add a
      modulator, set a tempo point and a time signature, and draw a pedal block. Its
      console log still replays through `daw_cli --script` to the window's project file
      and bounce, byte for byte.
- [x] The fresh-process comparison of `view` runs on that project.

**Records**

- [x] The docs describe what was built: `docs/project-foundations.md`, `docs/daw.md`,
      `docs/daw-gui.md`, `docs/node-io.md`, `docs/graph-persistence.md`, ADR-0006's
      consequences and the `AGENTS.md` pointers to the roadmap and the current GUI.
- [ ] `docs/roadmap.md` records the claim under Proven with its close: the demo, its run
      against the block-latched kernel failing (15), `Node` and `valueAt`'s signature
      unchanged, and the purity check. Nothing else in the roadmap changes. The claim
      closes on the user's word. *Held for the user:* it waits for the tries below; the
      text is drafted under [The roadmap's close, drafted](#the-roadmaps-close-drafted).
- [x] The kernel purity check and the window's one-way-in build check pass.

**By hand (the user)**

- [ ] The user tries lanes, overrides, modulators, a clip's pedal, the tempo lane and time
      signatures in the window on Windows, and judges how they look, feel and sound. What
      they find is recorded here; anything to fix becomes its own ticket. *Open:* the
      first findings are below (2026-12-16); the rest of the script and its questions
      are still the user's.
- [x] This ticket carries a short by-hand script for those tries, as the DAW window's
      close did: build and start, then a step per feature saying what to look and listen
      for.

**By-hand script.** About half an hour. Each step says what to do, then what to look and
listen for. Note anything that looks wrong, feels slow or sounds wrong, with the
console's lines around it (the **Console** tab). Play and stop with Space, start again
from bar 1 with a click on the ruler there, and take any gesture back with Ctrl+Z.

1. *Build and start.* Close any `daw_gui` still open. From the repository root in
   PowerShell:
   `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build_windows.ps1 -Configuration Release -ExcludeDesktop`,
   then `build\windows\Release\daw_gui.exe`. Maximise the window: the rows below need
   the height.
2. *Two tracks.* **Add track**, a piano soundfont, name `Keys`, preset `0:0`, OK. Drag a
   piano `.mid` that uses the sustain pedal from Explorer onto its lane at bar 1. **Add
   track** again, a held sound, name `Strings` (`0:48` in a General MIDI font).
   Double-click its lane at bar 1, click the new clip, open **Piano roll** and drag one
   note along the four bars. Right-click a track's header: the instrument's controls are
   listed there, each with **Add lane**. (Changed by ticket 20: they had seven rows under
   every track.)
3. *A volume lane.* Right-click `Strings`'s volume fader, **Add lane**: a row named
   `volume` opens under the track, its line flat at the fader's level. Drag its point at
   bar 1 halfway down and double-click near the top of the row at bar 3; one click there
   adds nothing (ticket 20). Play from bar 1: a smooth fade-in over two bars, no steps
   or clicks, the fader moving with it. Right-click the line between the points,
   **Curve**, and drag the ring in its middle up, then down: the rise comes early, then
   late. **Hold**: quiet, then a jump exactly on bar 3. Set it back to **Curve**.
   Double-click a third point in, then right-click it: it goes. While a point is dragged
   no number stands beside it; its value is in the console's line after it is let go. Do
   you miss it?
4. *Override.* While it plays, drag `Strings`'s volume fader: you hear your hand, the
   lane turns grey and says `overridden`. Stop and play again: still overridden. Click
   **Re-enable** under the lane's name: the lane plays again. Right-click the **M**,
   **Add lane**: in this lane the top is muted and the foot is not. Double-click a point
   at the top, and one at the foot a beat later: that beat is silent, with the **M**
   lit. Drag the volume fader and click the **M**, so both lanes are grey, then
   **Re-enable all** in the transport bar: both play.
5. *An LFO.* Right-click `Strings`'s pan fader, **Add LFO**: a row `pan.mod1 LFO` with
   `depth 0`, `rate 1 per beat` and `Sine`, and nothing heard changes. While it plays,
   drag the depth to about 0.5: the sound sways from side to side once a beat, and a
   faint band on the pan fader shows how far. Drag the rate to 0.25: once in four beats.
   Choose **Square**: it jumps between the sides. Right-click the depth, **Add lane**:
   in its row, drag the point at bar 1 to the middle, which is 0, and double-click a
   higher one at bar 5. The sway grows from nothing, and the depth's slider follows. How
   do the rows, the sliders and the band look and feel?
6. *An envelope follower.* Right-click `Keys`'s volume fader, **Add envelope follower**.
   Drag its depth to about -12 dB while it plays: loud chords are pushed down. Drag its
   release to about 1000 ms: the level comes back slower. Right-click the row's name,
   **Remove**: as before.
7. *A clip's pedal.* Click the clip on `Keys` and open **Piano roll**. A clip with a
   pedal opens the lane at the foot by itself, the presses drawn as blocks; otherwise
   click the arrow beside **Controller**. Play: notes let go under a block ring on until
   it ends. Drag a block's right end further, and drag on empty strip to draw a new one:
   each is one line, and you hear it. Right-click a block: it goes. Choose
   `cc11 expression` from the list and double-click a few falling values: the part gets
   softer. Choose `pitch-bend` and double-click above the middle line under a held
   chord, then on the middle line after it: the pitch jumps up and comes back.
   Right-click `Keys`'s pan fader, **Add controller**, `cc1 mod wheel`, and drag the new
   row's depth to about 1. Choose `cc1 mod wheel` in the lane and double-click a few
   rising values: the piano moves to the right with them, and wavers, as a mod wheel
   makes it.
8. *The tempo lane.* First look for a way to draw the tempo without reading on. It is
   the right button on the **Tempo** field, then **Add lane**. Was it easy enough to
   find? The lane `tempo` opens under `Signature` and the tracks move down. Double-click
   a point at bar 3, at the line's height, and one at bar 5, and drag that one down: the
   song slows over those two bars. Right-click the line between them, **Curve**, and
   bend it. Play over it: the notes slow smoothly, with no click, and the **Tempo**
   field shows the lane's tempo as it moves. Is that what you want it to show? Drag a
   point to the lane's top or foot and let go: the span beside its name (`160 bpm`,
   `80 bpm` in a song at 120) changes and the line shrinks to fit it. Is that fine?
   Switch **Loop** on, its handles still at bars 1 and 5: every pass slows alike.
   **Loop** off. Type a tempo in the field and press Enter: the lane turns grey and says
   `overridden`, and the song plays at your tempo. **Re-enable** plays the lane; type
   again and try **Re-enable all**.
9. *Time signatures.* Right-click the `Signature` lane in bar 2, **6/8**. The bars get
   shorter and renumber, the counter's middle number counts six eighths, and no clip,
   note or point moves: play, and it sounds the same. Turn the wheel with Ctrl over the
   arrangement until faint lines stand on the eighths, then double-click points on
   `Strings`'s volume lane inside a 6/8 bar: they land on eighths (`... volume 2:4 ...`
   in the console). Double-click the `Signature` lane a few bars on and type `3/4`; drag
   that change a bar later. Click the clip on `Keys` again, choose `cc64 sustain` in the
   **Piano roll** and draw a pedal block across the change: the strip's bar lines, the
   piano roll's ruler and the arrangement's agree. Right-click a change, **Remove**.
10. *Undo, save and reopen.* Ctrl+Z several times, then Ctrl+Y: one gesture at a time,
    and a whole slider drag is one. Drag `Strings`'s volume fader so its lane stays
    overridden. Ctrl+S, choose a file, close the window, and start
    `build\windows\Release\daw_gui.exe <that file>`: the lanes, the overridden one
    still grey, the modulators, the pedal, the tempo lane and the signatures are as you
    left them. Where you were looking (the zoom, the scroll, the folded rows), the
    playhead and the steps of undo start afresh.
11. *Bounce.* **Re-enable all**, so the fade plays again. **File**, **Bounce...**, choose
    a `.wav` and play it in another program: the fade, the sway, the pedal and the
    slowing sound as they did in the window.

The questions inside the steps, together: is a value missed beside a dragged point (3);
how do a modulator's row, sliders and band look and feel (5); is the right button on
**Tempo** easy enough to find, is it fine that the **Tempo** field shows the lane's
tempo while it plays, and is it fine that the tempo lane's height fits itself to its
points (8). Replaying the console's log needs no try: the tests do it on every build.

**2026-12-16 — the user's first findings.** From the window tried on Windows, in the
user's words, with what was agreed when they were put back as questions ("agree"):

- "Adding a dot should be a double click": ticket 20.
- The soundfont's controls should not fill the timeline, "which is going to make it like
  looking bad". They belong to the soundfont as a device in the track's chain, where
  VST3 instruments and effects will join it, and a right-click on one adds its lane. The
  rows go in ticket 20. The chain is to be a ticket of its own: a **Device** tab in the
  bottom pane that draws the selected track's chain from left to right. This takes the
  place of the answer of 2026-12-12 that every modulator a track has is shown, and
  answers the question whether the seven rows should start folded.
- An LFO's rate makes no sense as a fraction of a beat. It is to be a length in beats, one
  of 1/8, 1/4, 1/2, 1, 2, 4, 8 and 16, each straight, dotted or triplet, or a time in
  milliseconds, as the user chooses, and its phase can be set. In milliseconds the wave
  is where it would be had the song played from bar 1, so a curve drawn is the one heard.
  A ticket of its own.
- An LFO should be set on the line and show the curve it makes: its control's row draws
  the value it gives over the lane or the hand-set value, with its settings beside it. An
  envelope follower depends on the sound, so it keeps its shaded range. A ticket of its
  own, after the one above.

None of them is an edit outside the command line, a replay that differed or a sound that
was wrong. Not answered yet: the value beside a dragged point, the **Tempo** field's right
button, what the field shows while the lane plays, and the tempo lane's height.

## The roadmap's close, drafted

For the small change that follows the user's word, as the DAW window's close did (PR 97):
**not in force until then**. `docs/roadmap.md` says nothing of it yet, and this ticket
claims nothing from it. Fill in what stands in angle brackets.

**The row under Proven:**

> | Automation and modulation are one mechanism in the graph: a lane, a controller in a
> clip, an LFO and a track's own audio all reach a control as steps on its value wire,
> each on its own frame, so a song with automation bounces to the same bytes at every
> block size | `<date>` | moderate |

**After the walking skeleton's close**, the claim and its falsifiers move up from **Next
claim** as they stand there, with the "in brief" list of what the grilling settled, under
this first line and before this close:

> The eighth claim, automation and modulation, headed the next-claim slot from 2026-12-12
> until it closed. It stays here as it was stated, with what its grilling settled and its
> close:
>
> *Closed `<date>`*, cut as `.scratch/automation/` (spec and eighteen tickets: 17, a
> follower's attack and release, was asked for by the user; 18 cleaned up after 01).
> Each falsifier has a check, and all but the one on `Node` run on every build:
>
> - **The demo.** The falsifier's song, with a volume lane, a tempo curve, a pan LFO, a
>   clip with a sustain pedal and an envelope follower, bounces the same bytes through
>   the real `daw_cli` and at block sizes 17, 64, 97, 509 and 4093. Each held point is
>   heard from the frame its beat maps to, worked out by the test from the tempo lane.
> - **One way in.** The clip's pedal and the same pedal drawn as a sustain lane bounce the
>   same bytes, and with its controller modulation removed the clip's pedal is not heard.
> - **Every control.** A test reads the names `controls` prints, 21 on a track given one
>   modulator of each kind, and puts a lane and an LFO on every one through the same
>   commands; each is heard, the same at two block sizes a step. A control added to the
>   table later is covered with no change to the test.
> - **Held in the graph.** The song stripped of every annotation bounces the same bytes. A
>   project using every feature, an override among them, opens in a fresh `daw_cli`,
>   prints the same view data but the timeline position, and bounces the same bytes.
> - **Signatures and points.** A time-signature change moves no clip, note or point and
>   leaves the bounce alone, and a point edited while playing builds no Engine.
> - **The window.** One session with a gesture of every kind this work added replays from
>   its console log through `daw_cli --script` to the same project file and bounce.
>
> It does not pass by construction. Against a kernel that makes `valueAt` ignore its
> offset again (`.scratch/automation/block-latched-kernel.diff`), five of the demo's six
> cases failed, 97 of 641 assertions: the song bounced differently at every block size,
> each held point was heard late, on a block boundary, and all 21 controls disagreed
> between block sizes. The sixth, the saved project reopened, bounces at one block size
> only, so a latched kernel passes it.
>
> `Node` is unchanged: `git diff` of `Node.h` from the planning commit, `662646b`, is
> empty.
> `valueAt` keeps its signature, which a `static_assert` in the kernel tests now pins.
> The purity check passes over the kernel and the workspace, and nothing under
> `workspace/` changed. The class held at moderate: the kernel's change is the value
> slot and the Engine's value wiring (`Buffers.h`, `Buffers.cpp`, `Engine.cpp`).
>
> The spec left the close to the user: lanes, overrides, modulators, a clip's pedal, the
> tempo lane and time signatures tried by hand in the window. `<What the tries found, and
> the tickets that came of it.>`

`AGENTS.md`'s roadmap pointer and `docs/daw-gui.md`'s note on the tries then say the claim
closed, and this ticket's open items are ticked with what the tries found. Moving the
claim up leaves **Next claim** empty: what stands there next is the user's choice, and no
part of this ticket.

## Delivery record

**2026-12-16 — implementation.** Branch `claude/auto-16-close-the-claim-619e1b`, from
`origin/main` at `f5ec653` (tickets 01 to 15, 17 and 18). Tests and docs only: no source
under `apps/`, `nodes/`, `workspace/` or `kernel/` changed.

- *The replay test.* The claim's session of gestures in `tests/test_daw_gui_window.cpp`
  moved to the end of the file, after the helpers it now uses, and grew by a gesture of
  each kind in the spec's table: a clip's pedal and pitch bend in the controller lane, a
  time signature typed and removed beside the one set and dragged, a volume lane drawn,
  shaped, overridden and re-enabled, a lane added from a header's list of controls, from
  a depth's slider and from a mixer strip, an LFO, a follower and a controller
  modulation, and the tempo lane added, removed, undone, drawn and overridden. One lane
  is left overridden in the song saved, so the fresh process has an override to give
  back. The comparison of `view` runs on that song, which is first checked to hold one
  of each. `docs/daw-gui.md`, The claim, lists the gestures.
- *Result.* The replay gave the same project file and bounce on its first run. No bug in
  the replay was found.
- *Red on purpose.* Three breaks, each built, run and taken back, on the final test. A
  pedal block's line without its release: the checks on the lines sent fail. A follower's
  attack run with another number than the console lists: every line check passes, and the
  replayed project file, the bounce and the view differ. The select node's codec losing
  the override: file and bounce match, and only the fresh process's `view` differs.
- *The script.* Its steps were followed in the window's code and dry-run on the window
  tests' harness in a throwaway test, with a stepped device: the lines sent, the muted
  beat silent, the bar lines at a 3/4 change on both rulers, the override undone, redone
  and back after reopening. How it looks and sounds is the user's.
- *The docs* were checked against the code, and the DAW doc's examples against the built
  `daw_cli`. Wrong or stale and fixed: the window doc's status, transport bar order and
  build-check list and a passage garbled by a merge; the DAW doc's codecs, example ids,
  lists of value changes and structural edits and four test targets it did not name; and
  sentences in the node, persistence and foundations docs and in ADR-0006 that called
  the line node, the timer, the clip or the loop "later", "open" or "not yet built".

**Checks**, on Windows with `scripts/build_windows.ps1`:

- Release, full suite, on the final code: 39 of 39 passed, `graph_editor_app`,
  `kernel_purity`, `purity_check`, `daw_gui_sources` and `daw_gui_check` among them.
- Debug: 39 of 39 on plain `main` at `f5ec653`, then, on this branch's final code,
  `daw_gui_window_tests`, the one target whose source changed, with the purity and the
  window's source checks: 5 of 5 passed.
- Also run: `python scripts/check_docs.py`, `python scripts/check_line_length.py
  origin/main HEAD`, `python scripts/check_public_content.py origin/main HEAD` and `git
  diff --check origin/main`.
- Not run here: the `web` build (no Emscripten on this machine), which CI's `web` job
  runs; the window tests are built on Windows alone.

**Found, left for tickets of their own.**

- A pitch bend's controller modulation reads `depth 8200` in its row while the project
  holds 8192: the slider rounds what it shows to its own step
  (`apps/daw_gui/ModulatorEdits.cpp`). Nothing changes until it is dragged, but a drag
  cannot land on 8192 again.
- A lane's point shows no value while it is dragged, as the controller lane's does. The
  script asks the user whether they miss it.
- `docs/windows.md` and `docs/web.md` do not name every node and DAW test target, and
  `docs/daw.md`'s `device always-on off` example prints `closed` where the program
  answers `open` first. Both are older than this work.

## Review

**2026-12-16, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* Fixed: two lines over 90 columns and a blank line at the test file's end; a
helper called `sway` that also found the follower's row, now `modulatorOn`; overlong and
ragged lines in the docs; "every automation gesture", which was not so, in the DAW doc
and the draft; and a sentence that gave the line node's tests a check they do not make.
Declined: one helper for the save, bounce, replay and `view` ending that this test
shares with the lanes', modulators' and tempo lane's replay tests, which rewrites three
tests this ticket does not touch; and cutting the session into named parts, since it is
one song by design.

*Spec.* Fixed: the script's last step promised a fade that step 3 had turned into a jump
and step 10 had overridden; the session gained a lane on a modulator's depth, a typed
signature, a lane from the header's list and the tempo lane's removal; the script gained
a controller on a pan; step 10 names what is not kept; and the draft says that the check
on `Node` was made once, not on every build. Kept: ADR-0006's bullet on the loop, which
DAW GUI ticket 06 settled, since the ticket asks that its consequences say what was
built; and two small questions in the script beside the ones asked for.
