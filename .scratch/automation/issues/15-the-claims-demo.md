# 15: The claim's demo

**What to build:** the falsifier test the claim stands on. See the [spec](../spec.md):
the claim, and Testing Decisions 2 and 3.

**Project owner.** One script writes a song with every kind of automation. It bounces the
same bytes at every block size I try, each held point heard on its beat's frame, and
every control the views list takes a lane and a modulator through the same commands.
Against a kernel that latches values per block, it fails.

**Blocked by:** 03 (Time signatures), 06 (Lanes and overrides), 07 (Modulators),
08 (The tempo lane), 09 (Controllers reach the instrument). Runs beside the window
tickets.

**Status:** done

**Suggested model:** Opus.

**The falsifier's song**

- [x] A test helper writes the falsifier's song as a script of command lines, with a
      soundfont and MIDI content the helpers make: a volume lane, a tempo curve, a pan
      LFO, a clip with a sustain pedal and an envelope follower. Run through the real
      `daw_cli --script`, it bounces the same bytes at four or more block sizes, odd and
      prime among them, and its held points are heard on their beats' frames, worked out
      by the test from the tempo lane. *(`daw_cli` bounces in its 512-frame blocks; the
      same script run by `runScript` in fresh sessions bounces at 17, 64, 97, 509 and
      4093. See "Decided here".)*
- [x] The same song with every annotation stripped bounces the same bytes.
- [x] A clip's pedal, and the same pedal drawn as a sustain lane with the clip's
      controller modulation removed, bounce the same bytes: a controller reaches the
      instrument by no way a lane cannot take. *(Moved here at ticketing, since it needs
      both 06 and 09.)*

**Every control (Q21)**

- [x] The test gives a track one modulator of each kind, reads the list of controls that
      `controls` prints, and puts a lane and a modulator on each control in that list
      through the same commands. Each bounce changes from the one before it and is the
      same at several block sizes. A control added to the table later is covered with no
      change to the test.

**Saved and reopened**

- [x] A script uses every feature of the spec (lanes, overrides, modulators, controllers
      in clips, the tempo lane and time signatures), saves, and prints `view`. A fresh
      program opens the file and prints it again, byte for byte but the playhead, and
      the reopened project bounces the same bytes.

**Against a block-latched kernel**

- [x] The demo runs once against the diff ticket 02 kept beside the spec, which makes
      `valueAt` ignore its offset again, and fails there. The run, and how it failed, are
      recorded in this ticket for the close (16). It is not part of every build.
- [x] `Node` and `valueAt`'s signature are unchanged from before this effort, and the
      kernel purity check passes.

**Proof**

- [x] The tests above pass in the full suite, in Debug and Release.
- [x] Test data is made up: no real song, soundfont or file name appears in a test, a
      fixture or a script.

## Decided here (test design)

- **The tests.** `tests/test_daw_automation_demo.cpp`, target `daw_automation_demo_tests`,
  built on every platform; natively it also runs the real `daw_cli`, as `daw_cli_tests`
  does, so the saved-and-reopened case and the program's own bounce are native only
  (`docs/web.md` names them). No app, node or kernel code changed. Each render compiles
  the graph into a new Engine (`renderSong`); the block-size sweep also builds a new
  session for each size.
- **Block sizes through `daw_cli`.** The program has no block-size option and this
  ticket adds no app code. So the real `daw_cli --script` bounces the song once, in its
  512-frame blocks, and the same script runs through `runScript`, what `daw_cli --script`
  runs, in a fresh session at 17, 64, 97, 509 and 4093 frames: every WAV is the
  program's bytes.
- **The song.** Keys plays a scale, a note a beat, under a pedal pressed twice in its
  MIDI part; its volume lane ramps down, then steps at three held points, one to -inf;
  a triangle LFO sways its pan. Bass is ducked by a follower on its volume, with
  `mod attack` and `mod release` set. The tempo lane curves from 160 to 120 by beat 6,
  ramps straight up to 180 by beat 9 and holds there.
- **Held points.** A held point follows a held one, so its value is heard from its own
  beat's frame. The test removes each in turn and finds the first frame the bounce
  changes on, at block sizes 97 and 509. It works the frame out with its own copy of the
  spec's tempo-step rule, as the tempo lane's tests do, and its own tempo at a beat from
  the spec's line formula, not `Line.h`'s. The three points fall inside the curve,
  inside the straight ramp and where the tempo holds; each is also checked not to be
  where the first tempo alone would put it.
- **The pedal as a lane.** The test first removes the pedal's controller modulation and
  finds the clip's pedal no longer heard, and its messages then removed changing nothing:
  the pedal has no way in but that wire. Then the sustain lane, drawn at the pedal's
  beats, bounces the clip's bytes.
- **Every control: a stretch of its own (ticket 09's masking).** In one accumulating
  song a square LFO on a flag can hide another, so two bounces come out alike. Here the
  track gets an LFO on volume, a follower on pan and a controller modulation (`cc1`) on
  pan; the names `controls` prints are read (21 today); and the song is cut into
  stretches of a quarter beat, 3000 frames at 240 bpm, each starting 375 frames after a
  quarter beat, on an odd frame: one to start, then two for each control. Control *i*'s lane keeps its hand-set value but in stretch 2*i*+1, where it
  holds a far value: a flag's other state, else the low end of its range, or the high
  end where the hand set it at the low end, read from the view data. Then its LFO, a
  square at 16 a beat, has depth 64 in stretch 2*i*+2 alone, by a lane on its depth. At
  any moment at most one control is away from the plain song, so nothing done before
  can hide or saturate a step, wherever a control sits in the list. The check is
  stronger than "changes": each bounce first differs from the one before it inside its
  own stretch, and is the same at two block sizes, the pair taking turns (97 and 509,
  64 and 4093, 17 and 512). The clip makes every control heard in any stretch: a low note held
  throughout; the mod wheel, volume, pan, expression, pitch bend and pressure set away
  from rest; in each stretch the pedal down for its first half with two notes let go
  under it, and up for its second half with two more. The number of stretches follows
  the list, so a control added to the table later is covered with no change.
- **Saved and reopened.** The falsifier's song, then two time signatures (bounced before
  and after: the same bytes), a lane `track pan` overrides, controller messages written
  into a clip, a controller modulation on a strip's pan, a lane on
  `instrument.pitch-bend` and a `seek`; `save`, `view`, `bounce`. A fresh `daw_cli`
  opens the file, prints `view` and bounces. The texts are compared with the timeline
  position (the ticket's "playhead") left out: it is not saved, so the reopened project
  is at beat 0 where the script left it at bar 2:2.
- **`valueAt`'s signature** is pinned by a `static_assert` beside the kernel's step
  tests (`tests/test_kernel.cpp`): `float (ValueView::*)(std::uint32_t) const` for
  `valueAt<float>`.

## Against the block-latched kernel

**2026-12-14.** `git apply .scratch/automation/block-latched-kernel.diff` on this branch,
a build of `daw_automation_demo_tests` and `daw_cli` against it, the demo run, then
`git apply -R`. The diff applies to `main` at `4565297` unchanged.

Run on the final test file, Release build. 5 of the 6 cases fail, 97 of 641 assertions:

- **The falsifier's song** (5 failures): the WAV the session bounces at each of 17, 64,
  97, 509 and 4093 differs from the one the real `daw_cli` bounces at 512.
- **Held points** (6): each is heard late, on the first block boundary at or after its
  frame. Point 3 was heard at frame 116206 with 97-frame blocks (1198 × 97) and at 116561
  with 509 (229 × 509), where the tempo steps put it at 116160. Point 4: 183427 and
  183749, for 183359. Point 5: 193515 and 193929, for 193489.
- **Stripped** (1): stripped, the song rendered at 97 differs from itself, annotated, at
  509.
- **The pedal as a lane** (2): renders at 97 and 17 differ from the clip's pedal at 509.
  At one block size the two still agree: both reach the instrument by the same value
  wire, which the latched kernel latches alike.
- **Every control** (83): in all 42 steps, on all 21 controls, the two block sizes
  disagree (42). In 41 steps the bounce first differs from the one before long before
  the step's stretch, at frame 51 or 64, the first boundary of the smaller block (41).
- **Saved and reopened** passes: it compares two bounces at 512, one per process, which
  the latched kernel makes alike.

An earlier run, in Debug, on the first version of these tests (before the review below)
failed the same five cases, 94 of 615 assertions.

The diff is part of no build: after `git apply -R`, `git diff -- kernel` is empty.

**`Node` and `valueAt`.** `git diff 662646b HEAD -- kernel/include/modular/Node.h` is
empty: `Node` has not changed since the planning commit before ticket 01. `valueAt` is
`template <class T> T valueAt(std::uint32_t frameOffset) const`, as at `662646b`; what
changed is its body (ticket 02), and the kernel's other changes are in `Buffers.h`,
`Buffers.cpp` and `Engine.cpp`. A `static_assert` in `tests/test_kernel.cpp` now pins
`valueAt<float>` as `float (ValueView::*)(std::uint32_t) const`. `kernel_purity` passes
in the suites below.

## Delivery record

**Built.** Branch `claude/auto-15-claims-demo-27e56a`, from `origin/main` at `4565297`
(tickets 01–10, 12 and 17). Tests and docs only. The demo's cases went green against
the code as merged; the run against the block-latched kernel (above) turned them red.

**Checks**, on Windows with `scripts/build_windows.ps1`:

- Debug, full suite, on the first commit's tree: 39 of 39 passed, `graph_editor_app`
  included (it passed on this run).
- Debug, on the final commit: `kernel_tests`, `daw_automation_demo_tests`,
  `daw_cli_tests` and `kernel_purity`, the tests this branch touches, passed.
- Release, full suite, on the final commit: 39 of 39 passed.
- `daw_automation_demo_tests` takes about 110 s in Debug and 4 s in Release.
- Also run: `python scripts/check_docs.py`, `git diff --check`, `python
  scripts/check_line_length.py origin/main HEAD` and `python
  scripts/check_public_content.py origin/main HEAD`.
- Not run here: the `web` build (no Emscripten on this machine), which CI's `web` job
  runs.

**Open.** Nothing in this ticket. `docs/web.md`'s table of what the web build leaves out
already lacked `daw_cli_tests`, an older gap left alone.

## Review

**2026-12-14, `/code-review`** over `git diff origin/main...HEAD` plus the uncommitted
work, Standards and Spec in parallel sub-agents.

*Standards.* No breach of a hard rule. Fixed:

- The every-control stretches began on multiples of 3000 frames, against the spec's
  "frame offsets are odd or prime"; they now start 375 frames later, on odd frames.
  With two pairs of block sizes the depth steps always fell to the same pair; there are
  now three pairs (adding 17 and 512).
- "Playhead" is a word `CONTEXT.md` avoids: the test and the docs say "timeline
  position".
- The `valueAt` `static_assert` was a kernel check in a DAW test (one layer per test
  file); it moved to `tests/test_kernel.cpp`.
- `docs/web.md`'s table of what the web build leaves out names the native-only cases.
- The program's WAV is required long enough before its samples are read.
- The script's tempo points, held points and pedal positions are written from the
  constants the checks use (`positionOf`, `tempoLaneLines`), not typed twice.
- A helper replaces four copies of the `point add ... hold` line.
- Clearer names: `everyFeature`, `checkHeardFirstIn`, `changed`.

Declined: the per-file copies of `Folder`, `runCli` and `stripAnnotations`, which are
how every DAW test file is written; and branching on `flag` in two small helpers.

*Spec.* Fixed:

- The pedal test removed the clip's messages before the modulation, so it never showed
  the modulation's wire to be the pedal's only way in. It now removes the wire first,
  hears the pedal gone, and then finds removing the messages changes nothing.
- The strip test now checks the project held annotations and holds none after.
- The expected frames took the tempo at a beat from `Line.h`. The test now works it out
  from the spec's formula.
- Block size 17 joins the every-control test.

Recorded, not changed:

- Held points are checked through the session, not the program, as "Decided here" says.
- "Each render builds a fresh graph" is read as a new Engine per render, which
  `renderSong` makes.
- The every-control test compares renders, which is stricter than WAVs.
