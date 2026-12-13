# 07: Modulators: the LFO and the envelope follower

**What to build:** controls that move by themselves, in time with the beat or with the
track's own playing. See the [spec](../spec.md): "Modulators", "Controls" and
"Commands".

**Musician.** `mod add Keys pan lfo` adds an LFO to Keys' pan at depth 0.
`set Keys pan.mod1.depth 0.5` makes it sway half way to each side once a beat,
`set Keys pan.mod1.rate 0.25` slows it to once every four beats, and
`mod wave Keys pan 1 square` chops it. `mod add Keys volume follower` with a depth in
decibels makes Keys swell with its own playing.

**Blocked by:** 01 (Controls), 02 (Value steps in the kernel).

**Status:** done

**Suggested model:** Opus.

**The nodes**

- [x] **The LFO** follows the track's transport input (01's helper). Its phase is the
      beat times its rate: at an anchor that starts it following, it takes the beat it is
      given and moves on from there at the rate it reads, so a rate that steps changes the
      speed without a jump in the wave. A passage played from the same beat, by Play, a
      seek or a loop's wrap, moves alike every time.
- [x] Its waves are sine, triangle, square, rising saw and falling saw, sine by default;
      the wave is a setting. Its rate, in cycles per beat from 1/64 to 16 and held at
      those ends, and its depth are value inputs. Its signal runs from -1 to 1 and its
      output is the signal times its depth. It writes a step at each frame of the grid
      (01), and while stopped it holds its last value.
- [x] **The envelope follower** hears an audio input. Its signal is the envelope of the
      largest sample magnitude across channels, rising with an attack and falling with a
      release, 10 ms and 150 ms by default, as settings; full scale is 1. Its output is
      its signal, 0 to 1, times its depth, a step at each frame of the grid. It follows
      the transport input too, and starts at rest at each anchor that starts it
      following, so a bounce does not depend on what was played before it.
- [x] Each has a codec saving its settings, never its output, and refusing malformed
      content.

**Modulators in the DAW**

- [x] `mod add <track> <control> lfo|follower` adds a modulator to the control, building
      its chain (01) in the same batch if it has none: a structural edit. The node sits
      in the track and its output feeds the control's sum. A new modulator's depth is 0,
      so nothing heard changes. One modulator modulates one control.
- [x] A modulator is numbered among its control's modulators, as notes are in a clip; how
      the numbers run is this ticket's to document. Its depth and an LFO's rate are
      controls of their own, named `<control>.mod<n>.depth` and `<control>.mod<n>.rate`,
      listed by `controls` and taking `set`, lanes and modulators through the same
      commands as any control.
- [x] A depth is typed in the modulated control's units, decibels for volume and -1 to 1
      for pan, and may be any finite number; the DAW does any conversion. What the sum
      makes of it is held to the control's range by the node that reads it.
- [x] `mod remove <track> <control> <modulators>` removes modulators, with anything on
      their own controls. `mod wave <track> <control> <modulator> <wave>` sets an LFO's
      wave; the five waves' spellings are this ticket's.
- [x] The follower hears its track's instrument output, before the strip, so a follower
      on the track's volume never hears its own result. It is refused, saying why and
      changing nothing, on any control whose wire leads into the instrument: the
      instrument's own controls and the depths and rates of their modulators. Ticket 09
      adds the first such controls and tests the refusal.
- [x] `controls` lists each control's modulators with their kind and settings. The view
      data gains each modulator with its kind, its settings and its own controls; `view`
      prints them as new records.
- [x] Depths, rates and waves are value changes, never recompiling. Adding or removing a
      modulator is structural, and the next Engine carries the running nodes over.
- [x] Each command is one batch, refuses what it cannot do and changes nothing then, and
      is no step of undo when it changes nothing. `help` lists them.

**Proof**

- [x] Session tests: an LFO's wave on its beats at several tempos, the frames worked out
      by the test; the same through a loop's passes; a rate stepping without a jump; a
      follower on volume; depth in decibels on volume and in pan units on pan; a
      modulator on another modulator's depth and on an LFO's rate; a new modulator
      changing no sample; refusals, undo and redo; save and reopen. All at several block
      sizes, odd and prime among them.
- [x] Editing while playing: a depth, rate or wave change builds no Engine; a modulator
      added builds one, and untouched tracks play on sample for sample.
- [x] Node tests: the LFO's waves, phase and rate; the follower's attack, release and rest
      at an anchor; each codec.
- [x] The fresh-process comparison of `view` covers modulators.
- [x] Test data is made up.
- [x] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

**Shared files.** 01's control table and the `controls` listing, which 06 extends beside
this ticket with lanes: keep the modulators' part of each to its own functions. The
session's dispatch and `help`, the view data, the text views and codec registration.

## Decided here (app and node policy)

- **Where things live.** The two nodes are in a new header, `ModulatorNodes.h`, with
  their codecs in `modulatorCodecs()`, outside `primitiveCodecs()` for the soundfont
  codec's reason. In the DAW, reading, adding and removing modulators is
  `Modulators.h`, the commands `ModulatorCommands.h`; the control table and its chain
  stay in `Controls.h`, which gained a control's full name and lookups by it.
- **When a modulator steps.** On the grid (01's, every millisecond from the anchor that
  started it), as the spec says, and also on every frame one of its value inputs steps,
  so a step of its depth or rate, from a lane or another modulator, is taken on its own
  frame and not up to a millisecond late; and on a block's first frame when a value or
  the wave was changed between blocks. So a square's edge falls on the first grid frame
  at or after its beat, not on the beat's own frame.
- **Its output** is `signal * depth` written without the sign of a zero, so a new
  modulator at depth 0 writes +0 alone and the sum passes the base bit for bit.
- **The waves.** At the start of each cycle a sine, a triangle and a square are at 0, 0
  and 1, rising or holding through the first half; the saws jump there, `rising-saw`
  from -1 up to 1 and `falling-saw` from 1 down to -1. Spelled `sine`, `triangle`,
  `square`, `rising-saw`, `falling-saw`, in the codec and in `mod wave` alike. A
  non-number rate reads as 1.
- **The follower.** Each frame moves the envelope `1 - e^(-1 / frames)` of the way to the
  frame's magnitude, a time of 0 taking it at once; times from 0 to 10000 ms; a louder
  sample than 1 counts as 1, a non-number as silence. It hears the output that feeds the
  strip's volume gain. Its attack and release are settings no command sets yet (put to
  the user).
- **Numbers and names.** A modulator is numbered by the sum's inputs it feeds, which is
  the order added; removing one numbers the later ones one lower. Its controls are
  `<control>.mod<n>.depth` and `.rate`, listed depth first after the control they
  modulate. A depth's units are the modulated control's (`dB`, nothing for a pan, a
  plain number for a flag, `per beat` for a rate's); a rate prints `per beat`.
- **What a modulator is.** A node of a modulator kind feeding one of the sum's inputs
  beside the base and nothing else; any other feeder makes the control one the DAW
  cannot read. `mod remove` deletes the modulator and every node that feeds only what
  goes, never a boundary or a supernode, and the sum inputs; the chain stays.
- **The follower's refusal** is a rule on the wires: a control whose input is the
  instrument's, or inside it, or whose input's node reaches the instrument downstream
  in the track. No control of this ticket's table does; ticket 09 adds them.
- **Replies and refusals.** `added lfo pan.mod1 to Keys`, `removed pan.mod1 from Keys`
  (or `removed 2 modulators of pan from Keys`), `Keys pan.mod1 wave square`; `set` on a
  depth or rate replies as on any control. Refusals: `mod: a modulator is lfo or
  follower`, `mod: Keys pan has no modulator 2`, `mod: Keys volume.mod1 is a follower,
  which has no wave`, `<control>: must be a number a float holds`, `<control>: must be from
  0.015625 to 16`, and `control: Keys has no control named ...` as `set` says it. A
  range's ends in a refusal are now printed exactly (`0.015625`), which leaves the
  table's ends as they printed.
- **Lanes on a modulator's controls**, after ticket 06 merged: the lane commands (`lane`,
  `points`, `point`) find a control by its full name (`controlNamed`), and the lane
  library's calls (`addLane`, `removeLane`, `enableLane`, `laneControl`,
  `setLanePoints`) take the control's name rather than its row, so `lane add Keys
  pan.mod1.depth` works as `lane add Keys volume` does. A depth's lane floor is its
  range's low end, the lowest float, which a depth's points never reach. A modulator
  removed takes the lanes on its controls with it, and `lane enable all` reaches them.
- **Tests.** Two new executables, `modulator_node_tests` and `daw_modulators_tests`, and
  `daw_cli_tests`' fresh-process `view` comparison gained modulators.

## Delivery record

**Built.** Branch `claude/auto-07-modulators-b1b6ff`, from `origin/main` at `d6715b9`
(tickets 01 and 02).

- *Nodes* (`ModulatorNodes.h`, `modulatorCodecs()` in `PrimitivePersistence`), with
  `modulator_node_tests`.
- *The DAW* (`Modulators.h/.cpp`, `ModulatorCommands.h/.cpp`; `Controls` gained a
  control's full name, `controlAt`, `controlNamed` and Control-based `setControl` and
  `buildChain`; `set` looks a control up by its full name; `ViewData`, `Views`,
  `Session` dispatch and help and `ProjectFile` codecs by added lines), with
  `daw_modulators_tests` and modulators in `daw_cli_tests`' fresh-process `view`.
- *Docs.* `docs/daw.md` (Controls, Modulators, the command table, the view data,
  editing while playing), `docs/node-io.md` (Modulator nodes),
  `docs/graph-persistence.md` (Modulator representation), `docs/windows.md` (the test
  list).

**Merged with tickets 03, 04 and 06** (`origin/main` at `3f3b596`), keeping both sides
in every shared line: a control's lane and its modulators side by side in `Control`,
`ControlView`, the `controls` line (`lane ..., modulators ...`) and `view`'s records
(the lane, then the modulators), the help, the dispatch, the codecs and the docs. Then
the lane commands learned a control's full name (above), with a session test.

**Red and green.** The tests were written beside the code, not each before it, and went
red on their first builds for test-side reasons: a sample frame off the grid, a reference
into a temporary view, track ids looked up after stripping the annotations that name
tracks, and a first loop pass compared bit for bit with later ones (the pan node's 5 ms
ramps restart from where the last pass left them, so only passes after the first are
identical; the first converges within a fraction of a second). Two mutations checked the
two behaviours the brief singles out: a follower wired after the strip turned the
follower test red; an LFO that kept its phase at a later anchor turned nothing red,
because at a steady rate the phase is the beat times the rate either way, so a node test
and the loop test now step the rate before the anchor, and both go red under that
mutation and green without it.

**Checks.** `scripts/build_windows.ps1` (Debug, every target, the desktop tests
included): 31 of 31 at `07619bf`, before the review fixes, and 31 of 31 again on
the commit that holds them. After merging 03, 04 and 06 and teaching the lanes full
names: 34 of 35. The one failure is `graph_editor_app`, a desktop test that drives the
Windows graph editor by clicks on its window; it failed the same way built at plain
`origin/main` (`3f3b596`) and at `d6715b9`, where it had passed twice earlier the same
day, so it is this machine's desktop, not the code; hosted CI leaves desktop tests out.
After merging ticket 05 (`origin/main` at `98b55ba`, no conflict): 34 of 35 again, the
same `graph_editor_app` failure and nothing else.
`python scripts/check_docs.py`, `git diff --check`, `python
scripts/check_public_content.py` and `python scripts/check_line_length.py origin/main
HEAD`. Not run here: the `web` build (no Emscripten on this machine), which CI's `web`
job runs, and Release. The window draws nothing new, so there is no by-hand check.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD` at `07619bf`, Standards
and Spec in parallel sub-agents. Neither found a behaviour bug.

*Standards.* No breach of a layer rule: `kernel/` and `workspace/` are untouched,
`process()` neither throws nor allocates, modulators are found by type and wires, and
every edit goes through the workspace's calls. Fixed: the modulator's name
(`pan.mod1`) was built in five places and is now `modulatorName` in `Modulators.h`;
`outOf` took any node that is no LFO for a follower and now checks its kind; the view
record tested an LFO two ways and now tests its kind once; the nodes' `held_`,
`rateHeld_`, `coefficients()` and `nextLook` are now `written_`, `runningRate_`,
`updateShares()` and `nextCandidate`; an unused include, a double blank line and a
message that spelled out `kLongest`. The depth's range check in `parseControlValue`,
the one modulator line in a function ticket 06 shares, is now a named rule,
`takesAnyFinite`. Declined: `parseModulatorNumbers` repeats `Session.cpp`'s note-number
parser, whose messages speak of notes, and `expect` repeats `ControlCommands.cpp`'s;
folding them would rewrite `Session.cpp` lines that tickets 03, 04 and 06 work beside
(a follow-up once they land). `nodeAs` and the highest float repeat per file as in
`Controls.cpp` and `Mixer.cpp`. The kind strings in the view data are the view data's
own words, as `OtherView`'s kind is. `setControl(project, track, control)`
keeps the track its siblings take. `Controls.cpp` calling into `Modulators.h` while
`Modulators.h` includes `Controls.h` is the table listing its modulators' controls,
which the spec asks for.

*Spec.* Fixed: a depth too large for a float, `1e39`, was refused as "must be a finite
number", untrue of it; the refusal now says `must be a number a float holds`. The square
on volume in decibels is now rendered at every block size too, not only the pan part.
Recorded rather than changed: a modulator's controls are declared once, as rows beside
the modulators that hold them in `Modulators.cpp` (`depthKindOf`, `rateKind`), not in
`controlTable()`, whose rows find their inputs in the track; `controlsOf`,
`controlNamed`, `set` and the views read them as any control, which is what the Q21 test
needs. A modulator steps on its inputs' frames as well as the grid (above). A rate set by
hand while playing changes the speed from the next block and keeps the phase, as the
LFO's own rule says a rate that steps does; until the next anchor, the sway then differs
from a bounce of the same passage, as any play from another start may (put to the user).
The 0 to 10000 ms limit on the follower's times and a non-number rate reading as 1 are
node policy, recorded above.

**What stays open.** No command sets a follower's attack or release (put to the user).
The follower's refusal on controls that lead into the instrument is tested through the
library call with a control as ticket 09's will read; 09 adds the first such controls
and tests the refusal through `mod add`.
