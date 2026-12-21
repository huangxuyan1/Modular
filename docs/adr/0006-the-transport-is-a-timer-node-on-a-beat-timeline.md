# The transport is a timer node that sends anchors, on a timeline measured in beats

A project's transport is one primitive **timer node** in the authored graph. It holds the
timeline position in beats and the project's tempo. An app tells it to play, stop, move the
position or change the tempo. It sends events down one wire per track, and nothing in
between:

```
play from   the timeline jumped: release held notes, look for notes from beat B
tempo       the speed changed, the timeline did not jump: keep held notes and your place
stop        release held notes
```

Each is an **anchor**: "at this frame the timeline is at beat B and moves at tempo T". A clip
follows the last anchor and works out each note's frame directly from its beat:

```
due frame = F + round((b − B) × frames per beat)
```

A **beat** is one quarter note, always. A clip keeps its start and its notes in beats. Nothing
saved holds a bar number or a time in seconds.

The walking skeleton asked how a clip knows when to play, when the kernel's stream time never
jumps and the kernel knows no transport.

## Considered Options

**How the transport reaches a clip.**

- **A start trigger, a stop trigger and a position value on three wires.** Rejected. This was
  the sketch in the foundations doc. A value is latched per block, so a clip could not start
  or seek on an exact sample, and the result would change with block size.
- **A node that sends the position continuously.** Rejected. The user's objection: it "will
  add a lot more communication". Every clip would also have to detect jumps by comparing
  positions.
- **Anchors on one wire.** Chosen. An event carries a sample offset, so a jump lands on its
  frame. Between anchors a clip needs nothing: stream time advances and the arithmetic above
  does the rest. Nothing is accumulated block by block, so timing does not depend on block
  size.

**What the timeline is measured in.**

- **Seconds, with a MIDI file's tempo applied once at import.** Rejected. It was proposed to
  keep the first version small. The user's objection: a clip placed at bar 9 starts 15
  seconds in at tempo 128 and must start 30 seconds in at tempo 64, as in other DAWs. A clip
  that stores seconds cannot do that without being rewritten.
- **Beats, with one project tempo.** Chosen. A clip never knows a tempo. Changing the tempo
  edits one number on the timer and no clip.

**Where the tempo lives.**

- **A separate tempo node wired into the timer.** Rejected. The node that holds a position in
  beats cannot advance it without the speed. A later list of tempo changes, "at beat 64 go to
  90", must know the position, so a separate node would need a wire back from the timer. That
  is a cycle, and a cycle's delay would cost sample accuracy.
- **A setting of the timer node.** Chosen. A tempo driven by another node's signal can arrive
  later as an event input, since a wired node can gain a port (ADR-0004).

**Whether the timer also loops.** Rejected for now. The user: "putting too much into a single
node would defeat the purpose of modular". Loop is a later node, grouped with the timer into
a transport supernode. Tracks see the same single wire either way.

## Consequences

- The kernel is unchanged. "Tempo" and "beat" are spelled in the nodes layer and above. The
  timer knows musical time, so it does not sit with the medium-neutral nodes.
- The timer's position is where the user is, so it survives Stop and a rebuilt Engine and is
  not saved. Its tempo is authored and is saved.
- A track has one transport input, not several. ADR-0005 and the foundations doc are
  corrected to say so.
- **Tempo changes inside a song are not locked out.** A later tempo list is the timer sending
  a *tempo* anchor at each change. The skeleton already sends that anchor when the tempo
  changes during playback, so no clip changes then. Gradual ramps and a carried sub-frame
  remainder were not designed here; the anchor then used 24 of the event payload's 32
  bytes.
  The automation claim built the tempo list as tempo steps
  ([ADR-0012](0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md)),
  each an ordinary *tempo* anchor: every point on its own beat's frame, a ramp on a
  grid of about a millisecond. They are sent by the loop node, not the timer, since the
  loop node knows the beat heard after a wrap (automation spec, S1); the timer keeps the
  tempo set by hand. Still no node that follows the beat changes.
- **Time signatures are not locked out.** A bar exists only in views and in what a user
  types, worked out from beats. One function assumed four beats to a bar until the time
  signatures came (automation ticket 03): it now reads the timer's list of changes
  (`apps/daw/Bars.h`), and so does every place that counts bars. A change keeps its beat
  when an earlier one changes, so the bar before it may come out short; no clip, anchor
  or saved position changes, and nothing the timer sends reads the list. A metronome
  would read it too. The beat stays a quarter note on the timeline; only a position
  typed or printed as a bar and a beat counts, after the colon, the bar's own beat, the
  note its signature's denominator names, so `9:4` in 6/8 is the fourth eighth.
- A MIDI file's notes are imported at their beat positions and its own tempo is ignored. The
  existing MIDI file node keeps playing a file at the file's own tempo.
- **The loop is a node after the timer** (DAW GUI ticket 06). The user's sketch had a loop
  node send a jump back to the timer, which is a cycle. Placed after the timer it makes
  none, but the timer counts straight on past a wrap, so its position is then not what is
  heard: the loop node gives the beat heard, and Stop sets the timer to it.
- **An anchor says the time too** (automation ticket 21). An LFO whose length is a number
  of milliseconds must start, at Play, a seek or a wrap, where the song played from beat 0
  would have it, through a tempo lane too, and only the timer and the loop node know that
  time. So the anchor gained a fourth field, the timeline's time in seconds: on a
  *play-from* where its beat falls from beat 0 at the tempos played, and on any other
  anchor that time counted on by frames. It fills the payload's 32 bytes; a further
  field needs a wider event or a payload of its own. The beat stays the timeline's
  measure: a clip, a lane and an LFO in beats never read the time, and nothing saved
  holds it.
