# Grilling log: the next claim, automation and modulation

Working notes for the grilling begun 2026-12-09. Not a spec: `/to-spec` writes that once
the frontier is empty and the user confirms shared understanding. The survey behind the
rounds is `research.md` beside this file.

## Settled by the user

- **Q1. The next claim** is automation with modulation in the same mechanism. The user
  asked for a survey of how DAWs handle both before choosing an approach (`research.md`).
- **Q2. The walking skeleton closes.** Ticket 12 counts as done on the user's window tries;
  its "stop before editing" step is struck as superseded by ADR-0011. Recorded in the
  planning PR that puts the next claim in the slot.
- **Q3′. Tempo and time signature belong to the automation claim**, as lanes in the DAW's
  words, with their own tickets. In the graph the timer holds their points (ADR-0006's
  tempo list), not a value wire, because a lane needs the beat and the tempo makes the
  beat. Modulating the tempo stays out. (S1 below moves the tempo points to the loop
  node; the time signatures stay on the timer.)
- **Q4. Each DAW claim carries its own `daw_gui` views** in the same effort, as tickets
  after its command lines (ADR-0009). The claim is proved through `daw_cli` and text views.
- **Q5. DAW words** enter `CONTEXT.md`: control, automation (widened by Q3′ to tempo and
  time signature), modulation, controller; later lane, override and modulator. The user:
  they are app-specific; the kernel and the workspace never learn them.
- **Q6. Every control is one value input fed by one wire**, with automation and
  modulation as small nodes on that wire. Each DAW behaviour in the survey is a wiring
  of a few such nodes.
- **Q7. Value wires become sample-accurate**: each change lands on its frame inside a
  block. Audio-rate modulation stays on audio wires. Kernel change, suspected moderate
  (research 01 §3.2). ADR-0012.
- **Q8. Combining.** A lane replaces the control's base value; modulation adds on top. A
  control moved by hand **overrides** its lane: the lane is off until re-enabled, as in
  Live and Bitwig. (The user overruled "refuse".)
- **Q9. Controllers stay MIDI in clips.** A controller node turns chosen ones into control
  values: CC64 into a new sustain input on the soundfont node (SoundFont §9.2), and mod
  wheel, volume, pan, expression, pitch bend and channel pressure into its default
  modulators' sources (§8.4).
- **Q10. Per-voice modulation and MPE are out**, not locked out.
- **Q11. Steps inside the graph, lines in the app.** A change on a value wire is a step held
  from its frame; the kernel keeps the bytes opaque. The user draws two dots and the app
  turns the line between them into steps. ADR-0012.
- **Q12. A lane belongs to its track** and runs the whole timeline. Clip lanes are later.
- **Q13. Tempo curves are steps too.** The app draws a tempo line or curve; the timer plays
  it as tempo steps, each one today's tempo anchor. No slope on the anchor, and no change
  to the nodes that follow the beat. ADR-0012. (By S1 below, the loop node plays them.)
- **Q14. Three modulators ship**: the controller node, an LFO that follows the beat, and an
  envelope follower on a track's own audio.
- **Q15. Recording automation** (Touch, Latch, Write) is out; it joins the recording claim.
- **Q16. The window** gets lanes under each track opened from a control, point drawing and
  dragging with segment shapes, tempo and time-signature lanes under the ruler, controls
  that move with their lanes and show their modulation range, and modulators added from a
  control's menu.

- **Q17. The claim**, accepted as written:

  > **Claim.** Automation and modulation are one mechanism in the graph: a lane, a
  > controller in a clip, an LFO and a track's own audio all reach a control as steps on
  > its value wire, each on its own frame, so a song with automation bounces to the same
  > bytes at every block size.
  >
  > **Falsified by:** a song with a volume lane, a tempo curve, a pan LFO, a clip with a
  > sustain pedal and an envelope follower that bounces differently at two block sizes,
  > or a step heard on a frame other than the one its beat maps to; a controller that
  > reaches an instrument by a way a lane cannot also take; a lane, modulator, override or
  > time signature held anywhere but the graph, or lost or changed by save and reopen; a
  > time-signature change that moves a clip, a note or a saved position; an edit to a
  > lane's points that recompiles; a DAW word in the kernel or the workspace; a change to
  > `Node` or to `valueAt`'s signature; a control that needs code of its own, beyond
  > being declared a control, to take a lane or a modulator (Q21: a test puts a lane and
  > a modulator on every control the views list, through the same commands).
  >
  > **Class.** Moderate.

  The demo also runs against a kernel that ignores the offset again, and must fail there.
- **Q18. Every control is automatable.** The mechanism serves any control the DAW shows,
  present or later (sends, a plugin's params). Tested first: a track's volume, pan and
  mute; the soundfont's sustain, mod wheel, volume, pan, expression, pitch bend and
  channel pressure; each modulator's depth and rate; tempo and time signature.
- **Q19. A clip's controllers are edited by command**: list, add, move and remove.

- **Q20. A controller lane under the piano roll** shows one of the clip's controllers at a
  time, chosen from a list (the pedal as on/off blocks, others as values over time), and
  each point added, dragged or deleted sends a Q19 command. The user: not the only way
  they want controllers presented in the end, but the one for now.
- **Q21. "Every control" is falsifiable**: the falsifier above, checked over every control
  the views list.
- **Q22. Shared understanding confirmed** on 2026-12-12. The frontier is empty. The next
  phase is `/to-spec`, which the user starts.

Asked by the `/to-spec` session and answered by the user on 2026-12-12, in their words
"S1 (a), S2 agree" (`spec.md`, Decided while writing this spec):

- **S1. The tempo points sit in the loop node**, which knows the beat heard. The timer
  counts straight on past a loop's end (DAW GUI Q7), so a timer holding them would read
  them at the wrong beat after the first wrap. The timer keeps the hand-set tempo and the
  time signatures. ADR-0012.
- **S2. The testing seams** the spec lists are agreed; all exist today.

## Delivery, when the user asks

One planning PR (`docs/agents/planning-delivery.md`) carries the spec, `docs/roadmap.md`
(the walking skeleton to Proven on the user's window tries, ticket 12's obsolete step
struck; this claim into Next claim; tempo and time signature out of the tail), ADR-0012,
the `CONTEXT.md` terms, `research.md` and this log.

## Decided by policy (reported to the user)

- A lane's points are in beats. A segment is straight, held, or one curve with a tension,
  as in Bitwig and REAPER.
- Editing a lane's points is a value change and never recompiles. The first lane or
  modulator on a control is a structural edit, made in one batch with its wiring, so a
  control is never left unwired and map ticket 13 is not met.
- A project saved before lanes opens and plays as it did. Its value sources stay until a
  lane is added beside one.
- A time-signature change starts a bar. A bar is numerator × 4 / denominator beats, since a
  beat stays a quarter note. Typed bar positions read through the list, and no clip moves
  when a signature changes.
- **Override in the graph.** A control's value source stays when a lane is added. A small
  select node between them chooses the lane or the hand-set value, and its switch is the
  override: a node setting, saved, undone like any edit. Moving the control sets the
  source and the switch in one batch, a value change. Re-enabling is a command, for one
  lane or all of them; Play does not re-enable.
- **Where things sit.** An instrument shows its controls (sustain and the rest) as value
  inputs on its face; the track holds its lanes, its modulators and the controller node,
  beside the transport input. The Instrument role checks only MIDI in and audio out, so
  the new inputs break no role.
- **The grid.** Lanes and the tempo step on a grid fixed in stream time, about every
  millisecond, so the steps do not depend on how frames are cut into blocks.
- **Old soundfont tracks** keep ignoring controllers until `track sound` runs on them, as
  the level stage arrived.
- A modulation's depth is typed in the control's own units (decibels for volume, −1 to 1
  for pan); the DAW does any conversion.
- **The envelope follower** listens to its track's instrument output, before the strip,
  so a follower on a track's volume never hears its own result: no cycle. Following
  another track (a sidechain) waits for sends and buses.
- **Lanes, the LFO and the follower follow the transport wire** as clips do, so the loop,
  a seek and a tempo change reach them with no extra wiring.
- **Saving.** The new nodes save through their own codecs. The timer's codec gains a
  version for its tempo and signature lists, and its `/1` still opens. (By S1, the tempo
  list goes in the loop node's codec instead.) The container's format version does not
  change (`docs/graph-persistence.md`, Versions).
- `tempo <bpm>` with a tempo lane present overrides that lane, as a hand-moved control does.

## Unresolved facts

None blocking.
