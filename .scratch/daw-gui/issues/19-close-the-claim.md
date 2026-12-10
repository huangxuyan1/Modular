# 19: Close the claim

**What to build:** the proof that the window drives the DAW system through command text alone and holds
nothing the graph does not. See the [spec](../spec.md): the claim, and Testing Decisions
7 and "By hand, once".

**Project owner.** One automated session of gestures covering every feature is replayed
from its console log by `daw_cli --script`, and the two projects and two bounces are the
same bytes. Then I write a short song in the window myself.

**Blocked by:** 09 (Edits while playing in `daw_cli`), 15 (Clip editing and undo in the
                window), 16 (The piano roll), 17 (The mixer in the window), 18 (The loop
                in the window).

**Status:** done

**The replay test**

- [x] A window test performs a session with the test engine: add two tracks, import a
      clip, make an empty clip and draw notes, move, trim, split and copy clips, set
      volume, pan, mute and solo, set a loop, undo and redo, save and bounce.
      *Deviation:* driven by the null-backend window harness of tickets 08, 10 and 15
      to 18, not the test engine, which is not approved for download.
- [x] The console's lines, fed to `daw_cli --script` on a new project, give a saved
      project file and a bounce identical byte for byte to the window's.
- [x] The fresh-process comparison of the serialized view data runs on that project.
      The playhead is left out of it, since it is not saved (`docs/daw.md`, View data).

**Live edits in the window**

- [x] A window test plays with a stepped device, draws a note and pulls a fader while
      playing, and checks the next blocks' samples against a bounce of the edited song
      from the same place.
- [x] The window never sends `stop` before an edit.

**Records**

- [x] `docs/roadmap.md` records the claim under Proven with its close, and nothing else in
      the roadmap changes. Closed 2026-12-09 on the user's word, after the by-hand tries
      below.
- [x] The `daw_gui` doc, `docs/daw.md`, `docs/project-foundations.md` and the `AGENTS.md`
      pointer to the current GUI describe what was built.
- [x] The purity check and the one-way-in build check pass.

**By hand (the user)**

- [x] The user writes a short song in the window on Windows, with their own soundfonts,
      and judges how it looks, feels and sounds. What they find is recorded here; anything
      to fix becomes its own ticket. *Done as four rounds of tries* (see 2026-12-09
      below), which the user ruled stand for the song.

**By-hand script.** About half an hour. Look and listen for what each step says; note
anything that looks wrong, feels slow or sounds wrong, with the console's lines around it.

1. *Build and start.* From the repository root in PowerShell:
   `powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build_windows.ps1 -Configuration Release -ExcludeDesktop`,
   then `build\windows\Release\daw_gui.exe`. The window opens titled
   `Untitled - daw_gui`, on the console tab. Release plays more smoothly than Debug.
2. *Tracks.* **Add track**, choose one of your soundfonts, name it `Keys`, preset
   `0:0`, OK. Add a second, `Bass`, with a bass preset (`0:33` in a General MIDI
   font). Each header shows the name and `soundfont <file>, preset <p>`; the console
   shows one `track add` line each. Right-click `Bass`, **Sound...**, choose the same
   font with another preset: the header follows.
3. *Import.* Drag a `.mid` file from Explorer onto `Keys`'s lane at bar 1. A clip
   appears with its notes in miniature, and a `clip import` line.
4. *Draw notes.* Double-click `Bass`'s lane at bar 1: an empty four-bar clip. Click it,
   open **Piano roll**: `clip on Bass`. Click and drag on the grid to draw a short bass
   line; press keys on the keyboard to hear them. Drag a note, drag a note's right end,
   Ctrl+click two notes and type a velocity, Ctrl+drag a box and press Delete. Change
   **Snap** to Off and draw one note off the grid. Each gesture is one `note` line.
5. *Clip edits.* Back in the arrangement: drag a clip along its lane; drag a clip's
   right edge in (the notes past it go faint in the piano roll, `not heard`) and back
   out (they return); Ctrl+drag a clip to the other track; right-click, **Split
   here**; select a clip and press Ctrl+D; double-click a clip's name and rename it.
   Each is one `clip` line, and the clip lands where the preview showed.
6. *Mixer.* Drag `Bass`'s volume fader in its header; open **Mixer** and drag
   `Keys`'s pan; click **M** and **S** on each. Faint faders and names mark a track
   that is not heard. A fader drag is several `gesture volume-...` lines.
7. *Loop.* Drag the playhead along the ruler: it follows, and one `seek` goes on
   release; the loop does not change. In the strip along the ruler's top, drag the
   loop's end handle from bar 5 to bar 3: `loop 1:1 3:1`, the range still dim grey.
   **Loop** in the transport bar switches it on (amber, `loop on`) and off and on
   again. (Changed by ticket 22: a drag across the ruler no longer sets the loop.)
8. *Play and edit while playing.* Space (or **Play**). The playhead moves and wraps at
   the loop's end with the sound; the meters move. While it plays: draw and delete a
   note, drag a fader, mute a track, move a clip, drag a loop handle. Each is heard
   from the next moment, the song never stops, and no `stop` line appears. Space stops.
9. *Undo and redo.* Ctrl+Z several times, then Ctrl+Y, also with the **Undo** and
   **Redo** buttons: one fader drag is one step, and each undo shows `undid ...`.
10. *Save and reopen.* Ctrl+S, choose a file: the title loses its `*`. Close the
    window, start `daw_gui <that file>` (or **File**, **Open...**): every track, clip,
    note, fader, mute, solo and the loop are as they were; only the playhead is back at
    bar 1.
11. *Bounce.* **File**, **Bounce...**, choose a `.wav`, and play it in another
    program: it sounds as the song played in the window, with the loop ignored.
12. *Problems.* Close, rename the soundfont file on disk, reopen: the header reads
    `! Keys` with the missing file named, and the status line counts a warning; click
    it to list it. **Sound...** with the renamed file repairs it.

13. *Replay.* Start `daw_gui` again on a new project and make a short song as above,
    ending with Ctrl+S to `song.modular` and **Bounce...** to `song.wav`. Click
    **Copy lines** at the console's prompt, paste into a new text file `song.txt` and
    save it. Move `song.modular` and `song.wav` aside, then in PowerShell run
    `build\windows\Release\daw_cli.exe --script song.txt`: it prints no `error:` line,
    and writes `song.modular` and `song.wav` again. Compare each with the one set aside,
    for example `fc.exe /b song.modular <moved copy>`: no differences (ticket 20).

**2026-12-05 — implementation.** Branch `gui-19-close-the-claim`, from `origin/main` at
`c2e1016`. Tests only; no source under `apps/` changed.

- *What.* Two cases at the end of `tests/test_daw_gui_window.cpp`, on a `Studio`: a
  window on a new project whose choosers answer from the test. The first performs the
  gesture session (`docs/daw-gui.md`, The claim) with no typed line, writes the
  console's lines to a file, runs the real `daw_cli --script` on it, and compares the
  saved project and the WAV byte for byte, then runs a fresh `daw_cli` that opens the
  project and prints `view`. The second plays with a device that keeps its samples,
  draws a note and drags a fader between two blocks, and compares what is heard with
  `renderSong` of the song before (up to the edit) and after (from 1024 frames past
  it). `CMakeLists.txt` gives the window tests `daw_cli`'s path and builds it first.
- *Result.* The replay matched byte for byte on the first run: project file and
  bounce. The view comparison differed only in the playhead (`position 9` in the
  window after its seek, `position 0` reopened), which `docs/daw.md` says is not
  saved; the test leaves the stopped playhead out of both. No bug found.
- *Deviation.* The null-backend harness, not the Dear ImGui Test Engine (not approved
  for download). A dropped file goes through `Window::drop()`, as in ticket 10.
- *Red/green.* The behaviour existed; the first run was red on the playhead only, a
  test fact, then green.
- *Checks.* `scripts/build_windows.ps1` Debug and Release, 27 of 27 each, including
  `kernel_purity`, `purity_check`, `daw_gui_sources` and `daw_gui_check`;
  `check_docs.py`, `check_line_length.py origin/main HEAD`,
  `check_public_content.py origin/main HEAD`, `git diff --check`.
- *Not verified.* Nobody has used the real window; the by-hand song above is the
  user's. The roadmap is unchanged.

**2026-12-05 — review.** Over `git diff origin/main...HEAD`, Standards and Spec, done by
the implementing session itself in turn rather than by parallel review agents.

- *Standards.* Test and docs only. The helpers follow the file's own (`Folder`,
  `Toolkit`, the drag with `finish()` between moves); `runCli` copies
  `test_daw_cli.cpp`'s quoting for cmd.exe. The `Studio`'s paths are const so the
  file's `quoted()` wins over `std::quoted`'s reading overload. Lines within 90.
- *Spec.* Every listed gesture is in the session: two tracks, an import, an empty
  clip with notes drawn, move, trim, split, Ctrl copy and Ctrl+D, volume, pan, mute,
  solo, a loop drag and switch, Ctrl+Z, Ctrl+Y and **Undo**, save and bounce. Both
  tests check no `stop` is sent. Gap found, not fixed: user story 67 asks to copy the
  console's lines into a file, and the window offers no way to copy them.

**2026-12-09 — by hand, and the close.** The user tried the window on Windows with their
own soundfonts and MIDI files in four rounds. Every finding became its own ticket, and
the user tried each fix by hand:

- *First round:* Play slow to start and keys slow to sound (21, 23); the bottom pane,
  piano roll zoom, the playhead on the ruler and the loop's handles (22).
- *Second:* Stop let queued audio play on (24); Delete and right-click erase as other
  DAWs do (25); the bar counter flickered and changed width (26).
- *Third:* the counter reads `2.2.4` (27); soundfont instruments were too quiet even at
  +6 dB, so `track add` and `track sound` now place a level stage, a gain node, after
  the soundfont node (28).
- *Fourth:* a drag snapped back for a frame after release (29); Shift+wheel moved the
  whole window (30); Chinese names drew as boxes (31).

None of them was an edit outside the command line or a replay that differed. After the
fourth round the user found nothing more ("I don't see any more issues") and ruled that
their tries stand for the by-hand song. The thirteen-step script above was a guide, not
a checklist: the byte-for-byte replay rests on the tests. Ticket 20 (**Copy lines**)
closed the review's gap on user story 67.

- *Records.* `docs/roadmap.md` gains the claim under Proven, with its close, two findings
  that bear on its wording (the level stage is command text; a gesture's preview is
  where the user is looking) and its class, moderate. Next claim and the tail are
  unchanged: the walking skeleton's claim and its ticket 12 stay the user's.
  `docs/daw-gui.md`'s claim section and the `AGENTS.md` pointers say the claim closed.
- *Checks.* Documentation only: `check_docs.py`, `git diff --check` and
  `check_public_content.py origin/main HEAD`.
- *Review.* Documentation only, so the session reviewed the diff itself on both axes
  rather than with parallel review agents. Standards: wrapped near 90 columns like the
  rest of the roadmap, no code span split across lines. Spec: the claim is quoted as the
  spec states it, each falsifier is matched to its check, and the roadmap gains only the
  Proven row and the close. Fixed: the class read "held at moderate", though no class was
  ever predicted for this claim; ticket 20 was first counted among the user's findings,
  though it came from ticket 19's review.
