# 01: Controls: the table, the chain, `controls` and `set`

**What to build:** every control a track has, declared once and reached by name from the
command line, and the chain that lanes and modulators join later. See the
[spec](../spec.md): "Controls", "The wire into a control", "Commands" and "Saving and
older projects".

**Script author.** `controls Keys` lists Keys' volume, pan and mute with their hand-set
values, and `set Keys volume -6` pulls Keys down as `track volume Keys -6` does. Nothing
I hear changes when a control gains its chain.

**Blocked by:** None (can start immediately). Runs beside 02 and 04. Ticket 02 delivers
after this one and makes this ticket's three chain nodes carry steps.

**Status:** done

**Suggested model:** Opus.

**The table**

- [x] The DAW declares each control once: its name in commands, how its input is found
      (by wires and port names, never by an annotation), its units, its range, its
      resting value, whether it is a flag, and the unit node it needs, if any. This
      ticket declares a track's `volume` (decibels, `-inf` to 6, resting at 0, through a
      decibels-to-gain node), `pan` (-1 to 1, resting at 0) and `mute` (a flag, resting
      `off`). Tickets 07 and 09 add rows. Nothing else in the DAW knows a control by kind.
- [x] `controls <track>` lists the track's controls: name, hand-set value, lane (`none`
      until ticket 06) and modulators (none until ticket 07). A track made before strips
      lists its strip's controls at the defaults, as the mixer view does.
- [x] `set <track> <control> <value>` moves the control by hand. It takes what the
      control's range allows, as `track volume` takes up to +6 dB, and a flag as `on` or
      `off`; it refuses the rest. On a track without a strip it adds one, as the mixer
      commands do.
- [x] Moving a control sets its value source and, where it has a chain, the select's
      switch to the hand-set value, in one batch: a value change, never a recompile.
      `track volume`, `track pan` and `track mute` go the same way and keep working as
      written. A `gesture` of `set` lines is one step of undo.
- [x] A control the DAW cannot read, because another tool rewired it into a shape the
      table does not know, is listed with its value as unknown. `set` on it is refused
      with the reason and changes nothing, as a mixer command on a track without a strip
      is today.
- [x] The view data gains each track's controls: name, units and hand-set value. `view`
      prints them as new records; the form only grows. The layouts of `tracks`,
      `arrangement`, `mixer` and `notes` keep their shape, and `mixer` prints hand-set
      values.
- [x] `help` lists `controls` and `set`.

**The chain**

- [x] Three new node-layer primitives, each with a codec: a select passing one of two
      value inputs, chosen by a switch that is a node setting; a sum adding any number of
      value inputs, with variable arity as the any-set node has; and a decibels-to-gain
      node, which holds +6 dB at most and gives 0 for `-inf`. A select on the hand-set
      value and a sum of one input pass the value bit for bit. Here they read and write
      values as every node does today; ticket 02 makes them carry steps.
- [x] One library call builds a control's chain in one batch: value source, select, sum,
      the unit node where the table names one, then the input. The select picks the
      hand-set value and the sum has the base as its one input. Building volume's chain
      sets its value source, which holds a factor today, to the same level in decibels.
      Tickets 06, 07 and 09 call it; no command calls it yet.
- [x] `controls`, `set`, the mixer commands and the views read a control the same with a
      chain as without one. The chain is found by node types and wires, so stripping
      every annotation changes nothing.

**Shared ground for the slices after this one**

- [x] One node-layer helper for value nodes that follow a transport input as clips do:
      the beat at any frame of a block, and the frame of the last anchor that started the
      node following (Play, a seek, a loop's wrap). It also gives the grid: the frames in
      a block at every millisecond's worth of frames (the sample rate's frames in a
      millisecond, rounded), counted from that anchor's frame. The lane (06), the LFO and
      the follower (07), the tempo lane (08) and the controller node (09) use it, so they
      step alike and meet nothing in each other's files.
- [x] The older-project fixture: a project saved by `daw_cli` built at the commit this
      effort starts from, before any ticket of it merged, with the bounce it made. Its
      script, with a soundfont and MIDI content the test helpers make, has a soundfont
      track with a clip holding controller messages (a sustain pedal and a mod wheel), a
      second track, mixer values set, a loop on and a tempo set. Commit it with what it
      needs to open. Tickets 03, 05, 06, 08 and 09 test against it.

**Proof**

- [x] Session tests: `controls` on a new track and on a track made before strips; `set`
      and the mixer commands by samples, with a chain and without; each refusal changing
      nothing; undo and redo; a `gesture` of `set` lines as one undo.
- [x] A chain built through the library call on every control of the table leaves the
      bounce identical at several block sizes, odd and prime among them, survives save and
      reopen, and is still found with every annotation stripped. `undo` takes it back.
- [x] Node tests for the select, the sum and the decibels-to-gain node: values by
      samples, each codec's round trip and every malformed-content refusal.
- [x] Node tests for the helper: the beat at odd frames after Play, a seek and a loop's
      wrap; the grid's frames the same however frames are cut into blocks.
- [x] The fixture opens here and bounces the bytes it bounced when saved.
- [x] Test data is made up: the helpers make every soundfont, MIDI content and song.
- [x] `docs/daw.md` (controls, `controls`, `set`), `docs/node-io.md` (the three nodes,
      the helper) and `docs/graph-persistence.md` (their codecs) follow.

**Shared files.** The session's command dispatch and `help`, the view data and the text
views, with 03 and 04 beside it: put the commands in a file of their own and add only
the dispatch and help lines. Codec registration, with every slice that adds a node. The
mixer's commands, which 06 changes again for overrides.

## Decided here (app and node policy)

- **Where things live.** The three nodes are in a new header, `ValueNodes.h`, so the
  mixer nodes' header, which ticket 02 changes, is not touched; their codecs are
  `valueCodecs()`, outside `primitiveCodecs()` for the soundfont codec's reason (the
  graph editor has no presentation for them). The helper is `TransportFollower.h`. In
  the DAW, the table and the chain are `Controls.h`, the commands `ControlCommands.h`;
  the session passes them its track lookup, so its own lookups stay where they are.
- **The select.** Ports `first` and `second`, output `out`; the switch is
  `SelectNode::Pick::First` or `Second`, saved as `0` or `1`. It passes the picked
  input's bytes as they are, so minus zero and a non-number keep their bits.
- **The sum.** It starts from its first input and adds the others in input order, so
  one input passes bit for bit (`0 + x` would turn minus zero into zero).
- **Decibels to gain.** `10^(dB / 20)` in double, written as a float; above +6 dB held
  at +6 dB; minus infinity and a non-number give 0. Its `gainOf` is public, and the DAW
  sets an unchained volume's factor with it, so a volume is heard the same through the
  chain or without it.
- **A volume is a float number of decibels.** `track volume` and `set` now write the
  factor of the typed level rounded to a float, `gainOf(float(dB))`, where before they
  wrote the factor of the typed double. A level that is a float, as every one in the
  tests and the fixture is, gives the same factor as before; another may differ by one
  float rounding of the factor. Saved projects keep their factors.
- **Minus infinity in a value source**, which holds finite values only, is the lowest
  float; any level whose factor is 0 reads back as `-inf`.
- **Reading an unchained volume** turns its factor into a float number of decibels
  whose factor it is exactly. Near 0 dB thousands of floats make one factor, so the
  run of them is found by a binary search over the floats in order, and of the
  decimals that round into it the one with the fewest decimal places wins (a typed
  level is short), then the one nearest the exact level. So `controls`, the mixer and
  `view` print the same numbers with a chain and without one, `view` included at full
  precision, and `view`'s `volume` pair now prints a typed `-4.5` as `-4.5` where it
  printed `20 log10` of the factor before. A factor no
  float number of decibels makes takes the nearest float: only a level that is not a
  float, typed before this ticket, can have one, and only some quieter than -8 dB
  (checked over every thousandth of a decibel from -8.5 to +6). Building its chain then
  changes its factor by at most one float rounding.
- **The units and the records.** Units print as `dB` for volume, nothing for pan and
  `flag` for mute. `controls` prints `name: value, lane none, modulators none`, or
  `name: unknown` for a control the DAW cannot read; `view` prints
  `control name "volume" units "dB" value -6` under its track's record, a flag's value
  `on` or `off` and an unreadable one `none`. The build check allows `ControlView`.
- **The strip** is now found by its gains, pan node, gate, meter and solo source; what
  feeds the volume, pan and mute inputs is no part of its shape. A strip whose control
  input is rewired is still a strip, so `ensureStrips` never adds a second one beside
  it, and that control reads as unknown. The mixer view shows an unknown control at its
  resting value; `controls` says unknown.
- **Refusals.** A control the DAW cannot read: `control: Keys volume is wired in a way
  the DAW cannot read`. A control the table does not have: `control: Keys has no control
  named solo`. Values say what they take, as `track volume` and `track pan` do. A track
  without a strip that cannot take one keeps `track: it has no mixer strip`.
- **`buildChain`** refuses a control whose value source feeds more than its input when
  the chain needs a unit node, since the source's units change. Building a chain that is
  there changes nothing.
- **The follower.** A place anchor starts it only when it follows nothing, as a clip;
  a stop holds the beat it names; before any anchor the grid counts from frame 0; the
  grid's spacing is the sample rate's frames in a millisecond rounded, at least 1.
  `walk` runs a block's stretches between anchors and says which began at a start.
- **The fixture** is a folder, `tests/fixtures/before-automation/`, holding the project,
  the soundfont it links, the MIDI file and the script that made it, and its bounce, so
  it opens and is checked standing alone; `.gitignore` lets its one WAV in, and
  `.gitattributes` keeps every file byte-exact. Its song is short (1.5 s) to keep the
  bounce small (285 KB).
- **Tests.** Two new executables, `value_node_tests` (the nodes, their codecs, the
  follower) and `daw_controls_tests` (the commands, the chain, the fixture), so the
  session tests other tickets change are touched only where `view`'s full text grew.
  Under Node, `daw_controls_tests` links the raw file system to read the fixture.

## Delivery record

**Built.** Branch `claude/auto-01-controls-998691`, from `origin/main` at `662646b`.

- *The fixture first*, in its own commit before any codec change: `daw_cli` built at
  `662646b` ran `script.txt` in a folder where a throwaway test case had written the
  tone font and a MIDI file of four notes under a sustain pedal and a mod wheel
  (`MidiTestFiles.h`), and saved the project and its bounce. Opened here, it bounces
  the same bytes and saves the same bytes again.
- *Nodes* (`ValueNodes.h`, `TransportFollower.h`, `valueCodecs()` in
  `PrimitivePersistence`).
- *The DAW* (`Controls.h/.cpp`, `ControlCommands.h/.cpp`; `Mixer`, `ViewData`, `Views`,
  `Session` dispatch and help, `ProjectFile` codecs, the build check's allowed names).
- *Docs.* `docs/daw.md` (Controls, the command table, the mixer, the view data),
  `docs/node-io.md` (Value nodes, the transport follower), `docs/graph-persistence.md`
  (Value representation), `docs/windows.md` (the test list),
  `tests/fixtures/README.md`.

**Red and green.** The node tests and the session tests were written beside the code,
not each before it, and run red on their first builds for test-side reasons (a journal
edit outside a batch, an empty loop range, a dangling reference to the view data). The
one existing test that went red was `view`'s full text in `daw_tests`, which now holds
the control records the ticket adds. No behaviour went red and then green on its own.

**Checks.** `scripts/build_windows.ps1` (Debug, every target, the desktop tests
included), 29 of 29, on the branch after the review fixes; `value_node_tests` and
`daw_controls_tests` in Release too; `check_docs.py`, `git diff --check`,
`check_public_content.py` and `check_line_length.py origin/main HEAD`. Not run here: the
`web` build (no Emscripten on this machine), which CI's `web` job runs, with
`daw_controls_tests` linking Node's raw file system to read the fixture. The window
draws nothing new, so there is no by-hand check.

## Review

**2026-12-12, `/code-review`** over `git diff origin/main...HEAD` plus the uncommitted
work, Standards and Spec in parallel sub-agents.

*Standards.* No breach of a documented standard: `nodes/` holds no DAW word, the kernel
and the workspace are untouched, and only authoring paths throw. Fixed: `CONTEXT.md`'s
**Mixer strip** said each strip node is fed from a value source and known by that chain,
and now says volume, pan and mute are controls whose feeders are no part of the strip;
`ViewData.h` and `ProjectFile.cpp` rewrote existing lines, and now only add lines, as the
shared files ask; reading a control walked its wires with a second helper beside
`Wiring.h`'s `feeder<T>`, and now uses `feeder<T>`; "track: it has no mixer strip" was
spelled twice, and is now `kNoStrip` in `Mixer.h`; the mixer's `stripValuesOf` branched
on control names in a loop and its setter dereferenced a lookup unchecked, and both now
look a row up by name and say so if it is missing; `controlOf` only forwarded, and now
reads the control itself; `ControlKind::unit` beside the node id `Control::unit` is now
`unitNode`; `decimal`'s `digits` is `first`; the follower's `Run` is `Stretch`, as its
comment calls it; a stop naming no beat now stops the follower at the beat reached
rather than at its last anchor's beat, with a test; and the value's text, written in
both `Controls.cpp` and `Views.cpp`, is now `controlValueText` in `Views.h` alone.
Declined: the sum repeats the any-set node's arity code, since sharing it would change
the mixer nodes' header, which ticket 02 changes now (a follow-up once both land); the
units text beside `flag`, since the units are what the views print and the flag is
what the logic reads; and the mixer's `gainOf(double)` beside the node's
`gainOf(float)`, since the instrument's level stage may raise a quiet soundfont past
+6 dB, which the node holds.

*Spec.* Fixed: reading an unchained volume searched only 512 floats each way, and near
0 dB one factor is made by thousands, so a typed `-0.001` printed in `view` differently
with a chain and without (`controls` and `mixer`, rounded to thousandths, agreed, and
nothing heard changed); the search now finds the whole run by binary search and takes
the decimal with the fewest places that rounds into it, a first version of which
missed levels whose float lies at the run's edge, caught by the sweep test. The tests
now cover every thousandth from -0.06 to +0.06 dB, and `-0.001` and `0.003` chained
against unchained. Added the proof the review found missing: `set` on a track that
cannot take a strip, refused and changing nothing; a gesture of `set` lines on a
chained control whose switch was on its second input, one undo taking back the switch
and the value; an unknown control shown at its resting value in `mixer`; and the codecs
refusing a select and a decibels-to-gain node saved with too few ports (a saved port's
name is authoritative, as for every codec, so a renamed port is not a refusal). The
`view` example in `ViewData.h` gained the pan record, and `Status` is `done`. Declined:
`parseVolume` and `parsePan` in `Session.cpp` keep the mixer commands' ranges and words
("from -1, full left, to 1, full right") beside the table's, and `Controls.cpp` repeats
`Session.cpp`'s `decimal`, since folding them in would rewrite `Session.cpp` lines
tickets 02 and 04 work beside; a follow-up once they land. Recorded rather than
changed: `track volume` writing the factor of the float level, `view`'s `volume` pair
printing the float level, the follower's `walk`, `frameOf` and starting place anchor,
and `buildChain`'s refusal of a value source that feeds more than its input, all in
"Decided here".
