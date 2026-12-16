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
- [ ] The kernel purity check and the window's one-way-in build check pass.

**By hand (the user)**

- [ ] The user tries lanes, overrides, modulators, a clip's pedal, the tempo lane and time
      signatures in the window on Windows, and judges how they look, feel and sound. What
      they find is recorded here; anything to fix becomes its own ticket.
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
   note along the four bars. Under each track stand seven thin rows, from
   `instrument.sustain.mod1 cc64 sustain` on: they carry the clips' pedal and
   controllers to the instrument. The arrow at the end of a track's name folds them:
   fold `Keys`. Should a new track start with them folded?
3. *A volume lane.* Right-click `Strings`'s volume fader, **Add lane**: a row named
   `volume` opens under the track, its line flat at the fader's level. Drag its point at
   bar 1 halfway down and click near the top of the row at bar 3. Play from bar 1: a
   smooth fade-in over two bars, no steps or clicks, the fader moving with it.
   Right-click the line between the points, **Curve**, and drag the ring in its middle
   up, then down: the rise comes early, then late. **Hold**: quiet, then a jump exactly
   on bar 3. Set it back to **Curve**. Click a third point in, then right-click it: it
   goes. While a point is dragged no number stands beside it; its value is in the
   console's line after it is let go. Do you miss it?
4. *Override.* While it plays, drag `Strings`'s volume fader: you hear your hand, the
   lane turns grey and says `overridden`. Stop and play again: still overridden. Click
   **Re-enable** under the lane's name: the lane plays again. Right-click the **M**, **Add
   lane**: in this lane the top is muted and the foot is not. Click a point at the top,
   and one at the foot a beat later: that beat is silent, with the **M** lit. Drag the
   volume fader and click the **M**, so both lanes are grey, then **Re-enable all** in
   the transport bar: both play.
5. *An LFO.* Right-click `Strings`'s pan fader, **Add LFO**: a row `pan.mod1 LFO` with
   `depth 0`, `rate 1 per beat` and `Sine`, and nothing heard changes. While it plays,
   drag the depth to about 0.5: the sound sways from side to side once a beat, and a
   faint band on the pan fader shows how far. Drag the rate to 0.25: once in four beats.
   Choose **Square**: it jumps between the sides. Right-click the depth, **Add lane**:
   in its row, drag the point at bar 1 to the middle, which is 0, and click a higher one
   at bar 5. The sway grows from nothing, and the depth's slider follows. How do the
   rows, the sliders and the band look and feel?
6. *An envelope follower.* Show `Keys`'s rows again by its arrow. Right-click its volume
   fader, **Add envelope follower**. Drag its depth to about -12 dB while it plays: loud
   chords are pushed down. Drag its release to about 1000 ms: the level comes back
   slower. Right-click the row's name, **Remove**: as before.
7. *A clip's pedal.* Click the clip on `Keys` and open **Piano roll**. A clip with a
   pedal opens the lane at the foot by itself, the presses drawn as blocks; otherwise
   click the arrow beside **Controller**. Play: notes let go under a block ring on until
   it ends. Drag a block's right end further, and drag on empty strip to draw a new one:
   each is one line, and you hear it. Right-click a block: it goes. Choose
   `cc11 expression` from the list and click a few falling values: the part gets softer.
   Choose `pitch-bend` and click above the middle line under a held chord, then on the
   middle line after it: the pitch jumps up and comes back. Right-click `Keys`'s pan
   fader, **Add controller**, `cc1 mod wheel`, and drag the new row's depth to about 1.
   Choose `cc1 mod wheel` in the lane and click a few rising values: the piano moves to
   the right with them, and wavers, as a mod wheel makes it.
8. *The tempo lane.* First look for a way to draw the tempo without reading on. It is
   the right button on the **Tempo** field, then **Add lane**. Was it easy enough to
   find? The lane `tempo` opens under `Signature` and the tracks move down. Click a point
   at bar 3, at the line's height, and one at bar 5, and drag that one down: the song
   slows over those two bars. Right-click the line between them, **Curve**, and bend it.
   Play over it: the notes slow smoothly, with no click, and the **Tempo** field shows
   the lane's tempo as it moves. Is that what you want it to show? Drag a point to the
   lane's top or foot and let go: the span beside its name (`160 bpm`, `80 bpm` in a
   song at 120) changes and the line shrinks to fit it. Is that fine? Switch **Loop** on,
   its handles still at bars 1 and 5: every pass slows alike. **Loop** off. Type a tempo
   in the field and press Enter: the lane turns grey and says `overridden`, and the song
   plays at your tempo. **Re-enable** plays the lane; type again and try **Re-enable
   all**.
9. *Time signatures.* Right-click the `Signature` lane in bar 2, **6/8**. The bars get
   shorter and renumber, the counter's middle number counts six eighths, and no clip,
   note or point moves: play, and it sounds the same. Turn the wheel with Ctrl over the
   arrangement until faint lines stand on the eighths, then click points on `Strings`'s
   volume lane inside a 6/8 bar: they land on eighths (`... volume 2:4 ...` in the
   console). Double-click the `Signature` lane a few bars on and type `3/4`; drag that
   change a bar later. Click the clip on `Keys` again, choose `cc64 sustain` in the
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

The questions inside the steps, together: should a new track's seven rows start folded
(2); is a value missed beside a dragged point (3); how do a modulator's row, sliders and
band look and feel (5); is the right button on **Tempo** easy enough to find, is it fine
that the **Tempo** field shows the lane's tempo while it plays, and is it fine that the
tempo lane's height fits itself to its points (8). Replaying the console's log needs no
try: the tests do it on every build.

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
