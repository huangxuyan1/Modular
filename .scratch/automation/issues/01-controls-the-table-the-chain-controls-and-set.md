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

**Status:** ready-for-agent

**Suggested model:** Opus.

**The table**

- [ ] The DAW declares each control once: its name in commands, how its input is found
      (by wires and port names, never by an annotation), its units, its range, its
      resting value, whether it is a flag, and the unit node it needs, if any. This
      ticket declares a track's `volume` (decibels, `-inf` to 6, resting at 0, through a
      decibels-to-gain node), `pan` (-1 to 1, resting at 0) and `mute` (a flag, resting
      `off`). Tickets 07 and 09 add rows. Nothing else in the DAW knows a control by kind.
- [ ] `controls <track>` lists the track's controls: name, hand-set value, lane (`none`
      until ticket 06) and modulators (none until ticket 07). A track made before strips
      lists its strip's controls at the defaults, as the mixer view does.
- [ ] `set <track> <control> <value>` moves the control by hand. It takes what the
      control's range allows, as `track volume` takes up to +6 dB, and a flag as `on` or
      `off`; it refuses the rest. On a track without a strip it adds one, as the mixer
      commands do.
- [ ] Moving a control sets its value source and, where it has a chain, the select's
      switch to the hand-set value, in one batch: a value change, never a recompile.
      `track volume`, `track pan` and `track mute` go the same way and keep working as
      written. A `gesture` of `set` lines is one step of undo.
- [ ] A control the DAW cannot read, because another tool rewired it into a shape the
      table does not know, is listed with its value as unknown. `set` on it is refused
      with the reason and changes nothing, as a mixer command on a track without a strip
      is today.
- [ ] The view data gains each track's controls: name, units and hand-set value. `view`
      prints them as new records; the form only grows. The layouts of `tracks`,
      `arrangement`, `mixer` and `notes` keep their shape, and `mixer` prints hand-set
      values.
- [ ] `help` lists `controls` and `set`.

**The chain**

- [ ] Three new node-layer primitives, each with a codec: a select passing one of two
      value inputs, chosen by a switch that is a node setting; a sum adding any number of
      value inputs, with variable arity as the any-set node has; and a decibels-to-gain
      node, which holds +6 dB at most and gives 0 for `-inf`. A select on the hand-set
      value and a sum of one input pass the value bit for bit. Here they read and write
      values as every node does today; ticket 02 makes them carry steps.
- [ ] One library call builds a control's chain in one batch: value source, select, sum,
      the unit node where the table names one, then the input. The select picks the
      hand-set value and the sum has the base as its one input. Building volume's chain
      sets its value source, which holds a factor today, to the same level in decibels.
      Tickets 06, 07 and 09 call it; no command calls it yet.
- [ ] `controls`, `set`, the mixer commands and the views read a control the same with a
      chain as without one. The chain is found by node types and wires, so stripping
      every annotation changes nothing.

**Shared ground for the slices after this one**

- [ ] One node-layer helper for value nodes that follow a transport input as clips do:
      the beat at any frame of a block, and the frame of the last anchor that started the
      node following (Play, a seek, a loop's wrap). It also gives the grid: the frames in
      a block at every millisecond's worth of frames (the sample rate's frames in a
      millisecond, rounded), counted from that anchor's frame. The lane (06), the LFO and
      the follower (07), the tempo lane (08) and the controller node (09) use it, so they
      step alike and meet nothing in each other's files.
- [ ] The older-project fixture: a project saved by `daw_cli` built at the commit this
      effort starts from, before any ticket of it merged, with the bounce it made. Its
      script, with a soundfont and MIDI content the test helpers make, has a soundfont
      track with a clip holding controller messages (a sustain pedal and a mod wheel), a
      second track, mixer values set, a loop on and a tempo set. Commit it with what it
      needs to open. Tickets 03, 05, 06, 08 and 09 test against it.

**Proof**

- [ ] Session tests: `controls` on a new track and on a track made before strips; `set`
      and the mixer commands by samples, with a chain and without; each refusal changing
      nothing; undo and redo; a `gesture` of `set` lines as one undo.
- [ ] A chain built through the library call on every control of the table leaves the
      bounce identical at several block sizes, odd and prime among them, survives save and
      reopen, and is still found with every annotation stripped. `undo` takes it back.
- [ ] Node tests for the select, the sum and the decibels-to-gain node: values by
      samples, each codec's round trip and every malformed-content refusal.
- [ ] Node tests for the helper: the beat at odd frames after Play, a seek and a loop's
      wrap; the grid's frames the same however frames are cut into blocks.
- [ ] The fixture opens here and bounces the bytes it bounced when saved.
- [ ] Test data is made up: the helpers make every soundfont, MIDI content and song.
- [ ] `docs/daw.md` (controls, `controls`, `set`), `docs/node-io.md` (the three nodes,
      the helper) and `docs/graph-persistence.md` (their codecs) follow.

**Shared files.** The session's command dispatch and `help`, the view data and the text
views, with 03 and 04 beside it: put the commands in a file of their own and add only
the dispatch and help lines. Codec registration, with every slice that adds a node. The
mixer's commands, which 06 changes again for overrides.
