# 06: Lanes and overrides

**What to build:** automation lanes from the command line, and a hand on a control that
overrides its lane. See the [spec](../spec.md): "Lanes", "Override", "Commands" and
"Editing while playing".

**Musician.** `lane add Keys volume` opens a volume lane at the fader's level, and
`point add Keys volume 5 -12` fades Keys from there down to -12 dB at bar 5.
`track volume Keys -3` overrides the lane until `lane enable Keys volume`, and
`controls Keys` shows which lanes are overridden.

**Blocked by:** 01 (Controls), 02 (Value steps in the kernel).

**Status:** ready-for-agent

**Suggested model:** Opus.

**The lane node**

- [ ] A lane is one node in its track, following the track's transport input as clips do
      (01's helper), so the loop, a seek and a tempo change reach it with no extra wiring.
      It holds the points as its setting and writes steps on its value output.
- [ ] Points are in beats, each with a value and the shape of the segment that leaves it:
      straight by default, held, or one curve with a tension from -1 to 1, 0 being the
      straight line. The curve's formula is this ticket's to choose and document in
      `docs/node-io.md`. The tempo lane (08) plays the same shapes and the window (10, 14)
      draws them, so write them to be shared.
- [ ] A lane holds at least one point. Before its first point it holds the first point's
      value; after its last, the last one's.
- [ ] Every point's value is a step on its own beat's frame. Between two points a straight
      or curved segment adds a step at each frame of the grid (01), counted from the
      anchor that started the node following; a held segment adds none. A play and a
      bounce from the same start step alike, as does every pass of a loop, whatever the
      block size.
- [ ] Editing points is a value change and never recompiles: the lane is set between two
      blocks and finds its value again at its next block.
- [ ] A codec saves the points and their shapes, never the steps, and refuses malformed
      content.

**Lanes in the DAW**

- [ ] `lane add <track> <control>` adds a lane, building the control's chain (01) in the
      same batch if it has none: a structural edit. A new lane has one point at bar 1
      holding the control's hand-set value, and its select switches to it, so nothing
      heard changes. `lane remove <track> <control>` switches the select back to the
      hand-set value; removing the last lane leaves the chain.
- [ ] `points <lane>` lists the lane's points by number. `point add <lane> <position>
      <value> [straight|hold|curve [tension]]` adds one; `point move <lane> <points>
      <position> [value]` moves them together, as `note move` does; `point shape <lane>
      <points> straight|hold|curve [tension]` sets the segments leaving them;
      `point remove <lane> <points>` removes them, and the last one stays. Here `<lane>`
      is `<track> <control>`; 08 adds `tempo`.
- [ ] A flag control's lane has points that are `on` or `off` and only held segments; a
      straight or curved segment is refused for it. A volume lane is drawn in decibels,
      so a ramp is straight in decibels; a point may be `-inf`, which counts as -96 dB
      inside a segment and is silence at the point itself.
- [ ] Every control the table lists takes a lane the same way; nothing knows a control by
      kind beyond the table.
- [ ] Each command is one batch, refuses what it cannot do and changes nothing then, and
      is no step of undo when it changes nothing. `help` lists them.

**Override**

- [ ] Moving a control by hand (`set`, `track volume`, `track pan`, `track mute`) sets
      its value source and the select's switch in one batch, a value change, and so
      overrides its lane: the lane is off until re-enabled. Play does not re-enable.
- [ ] `lane enable <track> <control>` re-enables one lane; `lane enable all` re-enables
      every overridden lane (08 adds the tempo lane to it).
- [ ] An override is saved and undone like any edit. With every annotation stripped the
      bounce is the same, overrides included.

**Views**

- [ ] `controls` shows each control's lane: none, on or overridden, with its count of
      points. The view data gains each lane's points, their shapes and whether it is
      overridden; `view` prints them as new records. `mixer` prints hand-set values.

**Proof**

- [ ] Session tests: a point's step heard from its beat's frame, the frame worked out by
      the test from the tempo, not by the code under test; a straight segment stepping on
      the grid; held and curved segments; flag lanes and volume lanes, `-inf` included;
      adding a lane changing no sample; each command's refusals, undo and redo; save and
      reopen. All at several block sizes, odd and prime among them.
- [ ] Override: moving a control overrides its lane, re-enabling plays it again, Play
      does not re-enable, and an override survives save and reopen.
- [ ] Editing while playing: a point edit builds no Engine; a lane added builds one, and
      untouched tracks play on sample for sample.
- [ ] The older-project fixture (01) gains a chain at its first lane, bounces the same
      bytes until a point changes, and saves its own bytes again after `undo`.
- [ ] Node tests: the lane's steps on the grid, each shape and the codec.
- [ ] The fresh-process comparison of `view` covers lanes and overrides.
- [ ] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

**Shared files.** 01's control table and the `controls` listing, which 07 extends beside
this ticket with modulators: keep the lane's part of each to its own functions. The
mixer's commands (the override). The position parser's callers (03). The session's
dispatch and `help`, the view data, the text views and codec registration.
