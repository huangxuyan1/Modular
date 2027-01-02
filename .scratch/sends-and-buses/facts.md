# What Modular has today for sends and buses

Type: facts, for the sends-and-buses grilling
Date: 2026-12-18

Read from `main` at `ab4d9b3` (automation 19) and from draft PR 119
(`planning/plugin-hosting` at `25b892a`). File references are to `main` unless they
name PR 119. Nothing here is a decision. The survey of eight DAWs is
[research.md](research.md); the questions are [questions.md](questions.md).

## 1. The mixer as built

**The project's shape** (`docs/daw.md`, "The project's shape"; `apps/daw/Project.h`):

```
top level:   transport ─┬─► Bass ─┬─► mix ──► main output
                        └─► Keys ─┘
             each track's solo out ──► solo node ──► each track's any solo in

inside Bass: transport in ─┬─► clip ─┬─► merge ─┬─► instrument ──► strip ──► audio out
                           └─► clip ─┘          └─► controller node ──► (their chains)
```

- A new project holds the transport supernode, one stereo **mix node** with one free
  input and the **main output**, wired mix to output (`newProject`,
  `apps/daw/Project.cpp:113`).
- `insertTrack` wires each new track's audio output into a free input of that one mix
  node, adding an input when none is free (`apps/daw/Project.cpp:252`). Every track
  reaches the main output through it. There is no other destination.
- The mix node is plain summation with no scaling, "since level is a gain's job", and a
  variable number of inputs in its own order, so the sum does not depend on block size
  (`nodes/include/modular/nodes/BasicNodes.h:142`).
- Everything is stereo: a track's audio output is `audio<2>`, as are the mix node and the
  main output. A wire needs exactly equal port types, so a mono output cannot feed a
  stereo input without a node between them (`kernel/src/Graph.cpp:175`).

**The track strip** (`apps/daw/Mixer.h:17`, `docs/daw.md` "The mixer"):

```
instrument ──► volume gain ──► pan ──► gate gain ──► level meter ──► audio out
                   ▲            ▲          ▲
            volume source   pan source   mute-solo gate ◄── mute source
                                           ▲       ▲
                  solo source ─────────────┘       └──── any solo in
                       └──► solo out
```

- Small nodes on value wires: a `GainNode` for volume, a `PanNode`, a second `GainNode`
  fed by a `MuteSoloGateNode`, and a `LevelMeterNode`
  (`nodes/include/modular/nodes/MixerNodes.h`). Nothing annotates a strip: it is found
  by that chain of wires, read upstream from the track's audio output (`stripOf`).
- **Pan is a balance**, not a pan law: left of centre the right channel falls linearly to
  silence and the left passes untouched; the centre passes both bit for bit
  (`MixerNodes.h:29`).
- **Mute is a gain after pan.** The gate writes 1 or 0 into the gate gain, whose 5 ms
  ramp turns a mute into a fade (`MixerNodes.h:89`; `ValueRamp.h`, `kSeconds = 0.005`).
- **Solo is in the graph.** Each strip's solo source feeds a value output on the track's
  face, `solo`, wired into one input of the top-level **solo node** (an `AnySetNode`),
  whose output comes back into every track's `any solo` input. A strip sounds when it
  is not muted and either nothing is soloed or it is
  (`MuteSoloGateNode::process`, `MixerNodes.h:108`). So soloing one track silences every
  other strip, whatever it is.
- **Meters.** Each strip's meter keeps the largest sample magnitude of the last block,
  read between blocks; the song's level is read from the main output's last block
  (`LevelMeters`, `Mixer.h:119`).
- **A track without a strip** (made before strips) plays as it did. The first mixer
  command gives every such track a strip, if its stereo output is fed by exactly one wire
  (`ensureStrips`, `apps/daw/Mixer.cpp:241`).

**The song's strip.** There is none in the graph: the mix node feeds the main output
directly, and the main output has no gain. In `daw_gui` the Mixer pane draws the tracks'
strips side by side and then a strip named **Song** with "the name, the meter and the
readout only" (`apps/daw_gui/Faders.h:113`; `docs/daw-gui.md`, "The mixer"). No song
volume exists to automate.

**Volume and pan are controls on value wires** (automation ticket 01; `apps/daw/Controls.h`,
`docs/daw.md` "Controls"):

- A **control** is a value input the DAW lets a user move by hand, give a lane and
  modulate. One compile-time table declares each kind once: its name in commands, how
  its input is found (by node types, wires and ports, never an annotation), units, range,
  resting value, whether it is a flag, and its unit node (`ControlKind`,
  `Controls.h:52`). The rows today: `volume`, `pan`, `mute`, and the soundfont's seven
  `instrument.*` controls.
- Moved by hand only, a value source (`ConstFloatNode`) feeds the input. A lane or a
  modulator puts a **chain** between them: `select ──► sum ──► [unit node]`. Volume's unit
  node turns decibels into a factor, held at +6 dB, so the sum adds **decibels**
  (`docs/daw.md`, "Controls", "Modulators").
- **Per-instance controls already exist.** A modulator's depth and an LFO's rate are
  controls named after the control they modulate, `pan.mod1.depth`, found through their
  modulator and not in the code's table (`docs/daw.md`, "Controls", the note under the
  table). That is the pattern a per-send level would follow; a fixed table row cannot
  name "the send to return B".
- **Where a control can be.** A control is found "in the track" (`ControlInput.path`
  starts at the track, `Controls.h:45`; `controlOf(project, track, kind)`). A lane is a
  line node "in the graph the control's chain is in, the track's own", fed from that
  graph's one transport input, and `addLane` refuses a graph without exactly one
  (`apps/daw/Lanes.h:14`, `:80`–`:87`). An LFO and a follower take the same transport input
  (`transportInOf`, `apps/daw/Modulators.cpp:119`, `:315`). The top level has no
  transport input boundary, only the transport supernode's output, so **a control at the
  top level cannot take a lane or a modulator today**.
- A hand-set change is a **value change**: no node, wire or port changes, so no
  recompile; while playing it is heard from the next block through the 5 ms ramp. Adding
  a lane or a modulator is a **structural edit**, and the next Engine carries the running
  nodes over (ADR-0011; `docs/daw.md`, "Editing while playing").
- **Solo is not a control**: "the DAW keeps it out of automation as a listening switch"
  (`docs/daw.md:633`).
- The automation spec already reserves sends: "Sends and a plugin's parameters as
  controls: the mechanism serves them when they come" (Q18), and "Following another
  track's audio (a sidechain), which waits for sends and buses"
  (`.scratch/automation/spec.md:929`, `:931`, `:514`).

**The instrument's level stage** sits inside the instrument, after the soundfont node, so
a track's fader at 0 dB means the preset's normal level (`docs/daw.md`, "The instrument's
level").

**In the window** (`docs/daw-gui.md`, "The mixer"): four controls per track, at the foot
of its header and again as a channel strip in the Mixer pane (M, S, a pan fader, a
standing volume fader beside a meter, a readout); the strips scroll sideways. A fader
drag is one gesture of `track volume` lines. Automation ticket 23, in progress on
2026-12-18, adds a **Device tab** that draws the selected track's chain left to right:
instrument, then fader; plugins join it later (automation's ticket notes; PR 119, R6
Q21).

## 2. How a track is found

- A track is a **top-level supernode** that declares `daw.role = track` and has the
  Track role's shape: **exactly one transport event input and exactly one audio output**,
  of any width. Other ports are not checked (`hasTrackShape`,
  `apps/daw/Project.cpp:108`; `apps/daw/Project.h:135`).
- `tracks()` asks the graph each time and sorts by each track's own `daw.order`
  annotation (`apps/daw/Project.cpp:336`). No track list is kept anywhere (milestone half
  (b), `docs/roadmap.md`).
- **The rules** (`apps/daw/Rules.cpp`; `docs/daw.md`, "Rules and problems") only report,
  never refuse or repair (ADR-0005):
  1. Track shape, as above (`trackShape`, `Rules.cpp:82`). A supernode declaring Track
     without the shape is not a track.
  2. Instrument shape: one MIDI input, one audio output, at any depth.
  3. One transport and one main output at the top level.
  4. Every clip is in the arrangement and can be heard: each track's transport input
     reaches the timer upstream, and its audio output **reaches the main output
     downstream**, through any number of nodes (`reaches`, `Rules.cpp:51`;
     `clipsHeard`, `:170`).
- "Rules 1 and 2 check no other port, so a strip's value ports and an instrument's
  control inputs break no role" (`docs/daw.md`, "Rules and problems").
- A track's instrument is optional to the views: view data describes it as "no
  instrument" when there is none (`apps/daw/ViewData.h:135`). `track add` always builds a
  soundfont instrument; nothing builds a track without one.

## 3. What the kernel's compile does with a cycle

- **Refused at compile, not at authoring.** `Engine` compiles in its constructor:
  flatten, then Kahn's topological sort over the resolved sources; if any node is left
  over it throws `engine: graph has a cycle (cycles need delay compensation; not in v1)`
  (`kernel/src/Engine.cpp:199`, `:222`; `kernel/include/modular/Engine.h:13`).
  Flattening catches a loop made only of pass-through supernodes with the same message
  (`kernel/src/Flatten.cpp:105`).
- `Graph::connect` checks the ports exist, their types are equal, and the input has no
  wire yet. It does not look for cycles (`kernel/src/Graph.cpp:162`). The graph editor
  deliberately adds no second cycle validator (`docs/graph-editor.md`, step 4).
- A **recompile** refused for a cycle leaves the running Engine holding its nodes, and
  releases and prepares nothing (`Engine.h:52`; test "a recompile refused for a cycle
  releases nothing and prepares nothing", `tests/test_kernel.cpp:2151`).
- **In the DAW**, `Playback::follow` throws for a cycle while playing; the edit is taken
  back with its batch and the song plays on. "No command of today can cause it"
  (`apps/daw/Playback.h:184`; `docs/daw.md`, "Editing while playing"). Stopped, nothing
  checks: a project holding a cycle would save, and Play and bounce would stop with the
  compile's error.
- **The DAW already refuses one cycle up front.** A follower hears the instrument, so it
  is refused on any control whose wire leads into that instrument:
  `error: mod: a follower hears Keys's instrument, which instrument.pan feeds`
  (`leadsIntoInstrument`, `apps/daw/Modulators.cpp:273`, `:306`). It is a reachability
  walk in app code, before the kernel would throw.
- **Why cycles are avoided elsewhere.** ADR-0006 rejected a separate tempo node because
  wiring the timer back into it "is a cycle, and a cycle's delay would cost sample
  accuracy", and put the loop node after the timer for the same reason.
- **Latency.** `Node::latencySamples()` exists and returns 0; "the engine will use this
  for delay compensation (not implemented in v1)" (`kernel/include/modular/Node.h:119`).
  A supernode is flattened away, so its latency is 0 and "per-path latency emerges as
  sums along the paths the compiler can see" (`Supernode.h:70`; ADR-0001).
- **Foundations.** "The kernel owns latency/delay compensation: nodes report latency, and
  cycle breaking and compensation are the same mechanism", and a compiled per-sample
  supernode domain "remains a possible future escape hatch for sub-block feedback"
  (`docs/project-foundations.md:63`, `:68`). "Per-sink latency compensation policy"
  remains open (`:150`).

## 4. What the roadmap and the map say about PDC and cycles

- **The milestone's task** needs "a mixer with sends and buses", at a scale of at least
  16 tracks, 8 plugin instances and 5 minutes at 48 kHz with a 256-sample buffer
  (`docs/roadmap.md:20`).
- **The tail** lists "PDC and cycles (moderate)" among the candidates, and ticket 01's
  oracle "lowered one bar": "PDC plus recompile-on-demand stays moderate provided the
  recompile-request path is kept out of `Node`" (`docs/roadmap.md:372`, `:382`). Rate
  adds a constraint: `latencySamples()` "cannot state a fraction of a base frame, so PDC
  can align an oversampled section only if its total latency is whole" (`:399`).
- **Order.** Ticket 05 ordered the DAW claims "live editing, automation, sends and buses,
  plugin hosting, undo" (`:409`). Since then the user moved plugin hosting ahead of sends
  and buses (2026-12-14, PR 119). The tail on `main` now reads: "plugin hosting, audio
  tracks and recording, sends and buses, and the callback-driven backend" (`:444`). PR
  119's roadmap edit keeps that order and adds "surviving missing plugins" after audio
  tracks.
- **The map's cost classes** name this work directly: "moderate — compile-time delay
  insertion — kernel-internal, no interface change"; "expensive — `latencySamples()` on
  every node" (`.scratch/roadmap/map.md:55`).
- **Not yet specified, in the map:** "PDC and cycles, implementation shape. Settled in
  principle (engine owns compensation; cycle-breaking and PDC are one mechanism),
  unimplemented." Rate adds no new kind of delay (`map.md:213`). The per-sample subgraph
  domain, "the escape hatch for sub-block feedback", is "catastrophic-class if it turns
  out to be needed early" (`map.md:224`).
- **Event paths.** ADR-0002 says PDC on event paths is what closes its fixed-payload
  window: once an event delay line exists, changing the payload shape "acquires a
  genuinely hard part" (ADR-0002, "When this reopens").

## 5. What the plugin plan (draft PR 119) says

All provisional until the user merges PR 119
(`.scratch/plugin-hosting/grilling.md` on that branch).

- **Effect chains.** "An ordered effect chain per track, between its instrument and its
  mixer strip, and one for the song before the main output" (R1 Q2). The draft glossary
  defines **Effect** (a DAW role: audio in, audio out) and **Effect chain**, and lists
  *bus* under the chain's "Avoid" words (PR 119, `CONTEXT.md`).
- **The effect role**: one audio in, one audio out, before the fader; a bypass that is a
  control (R2 Q4).
- **Delay compensation is in that claim.** "Automatic delay compensation" (R1 Q4), which
  "lines up audio, events and values at every node; the playhead shows what is heard"
  (R2 Q8). The draft glossary: "The delays a compile adds so that every path into a join
  arrives together". Its kernel change is "delays added at compile", with a tail length
  beside the latency and an "offline" field in `PrepareInfo`. The draft roadmap says
  this claim takes "PDC (not cycles)": **cycles stay open for sends and buses**.
- **A bounce drops the compensation delay**, so bar 1 is at the file's first frame (N25).
- **Side-chains are out.** "A side-chain input on an effect is fed silence until buses
  exist" (N20); "an instrument plugin's extra output buses, and any MIDI a plugin sends,
  are left unused until buses exist" (N11). The claim's **Out** list names side-chains,
  extra outputs and MIDI from plugins.
- **One plugin node class** hosts every format, "its ports built from the plugin's
  buses" (N4). So a plugin with a side-chain bus would show an extra audio input port.
- **Widths.** The node asks the plugin for the track's width; a plugin that refuses gets
  mono input as the average of both sides, and its mono output goes to both (N10).
- **Where plugins live in the window:** the Device tab draws the chain as instrument,
  effects in order, then fader; the mixer strip keeps a short list of its effects' names;
  the song's effects work the same way from the song's strip (R6 Q21). So the song gets a
  strip with effects, but the plan does not give it a fader.
- **Scale.** The claim's demo puts "a delaying effect on another track and an effect on
  the whole song" and asserts it "lines up exactly despite the delay".

## 6. Sends and buses in today's graph, with no kernel change

What each piece would be, built from today's nodes, and where it breaks. "Breaks" means
a rule, a finder or a command assumption in `apps/daw`, not the kernel: every piece below
compiles today if it has no cycle.

**A post-fader send, wired at the top level.** A track's one audio output already fans
out without limit. Wire it to the mix node as today and also to a top-level `GainNode`
(the send level) feeding a **return**: a supernode with an audio input, its own strip,
and its output into a mix input. All existing nodes; no kernel change.
- *Breaks:* the send's gain is at the top level, outside any track, so it is not a
  control: the control finder looks inside a track, and a lane needs a transport input
  boundary in the control's graph (section 1). Also nothing names the return: as a
  Track it would list in the arrangement as a track with no clips and "no instrument";
  `track add` cannot make one.

**A send whose gain lives inside the sending track.** The gain sits inside the track,
after the strip's meter (post-fader) or before its volume gain (pre-fader), and leaves
through a **second audio output** on the track's face.
- *Breaks rule 1.* A track must have exactly one audio output (`Rules.cpp:90`;
  `hasTrackShape`), so the first send would turn the track into a non-track: it would
  drop out of `tracks()`, the arrangement and the mixer. The strip finder also reads
  upstream "from the track's audio output", which would then be ambiguous. The rule needs
  to tell the track's main output from its send outputs (by name, by an annotation on the
  port, or by a subtype), or the send must leave the track some other way.
- *Works:* as a control its level is in the track's graph, has the track's transport
  input for a lane and modulators, and can use volume's row shape (decibels, a
  decibels-to-gain unit node, ramped by the gain).

**A pre-fader send's tap point.** The strip runs volume, pan, gate, meter. A tap before
the volume gain is also before the mute gate, so a pre-fader send would keep sounding
while the track is muted or another is soloed, unless the send passes through the gate
too. Which one is right is a policy question the survey answers per DAW.

**A group or bus that tracks feed.** A track's output wired into a bus's mix input
instead of the song's mix. Rule 4 still passes, since "reaches the main output" is
transitive. `insertTrack` and `track remove` only know the song's mix node
(`Project.cpp:258`), so routing commands would have to move a track's wire between mix
nodes and free the inputs they leave.

**A return or bus as a supernode.** It needs no instrument. It needs a transport input
only for lanes, LFOs and followers on its own controls, which suggests it keeps one. Its
audio input breaks no rule, since rule 1 counts outputs. Without a new role, `tracks()`
lists it as a track; with a new role, every finder, view and rule learns it.

**Solo and returns.** A return with a strip joins the solo node like any track, so
soloing a source track silences the return and its reverb with it. DAWs answer this with
solo-safe returns or implied solo; today's gate has neither.

**A VCA, from the parts at hand.** Volume's chain sums decibels before its unit node, so
one value fanned out into several tracks' volume sums offsets each fader by the same
decibels, as a VCA does. Value inputs on a track's face break no rule. But "a chain
whose sum is fed by anything but its base and its modulators" is a shape the DAW cannot
read today (`docs/daw.md`, "Controls"), so the control would list as `unknown` until the
DAW learns that shape.

**A side-chain today.** No node has a key input. The envelope follower hears its own
track's instrument output (`heardBy`, `Modulators.cpp:139`) through a wire inside the
track. To hear another track it needs that track's audio inside its own graph: an audio
input on the listener's face, fed at the top level from the source's output (post-fader
only) or from a second output on the source (rule 1 again).

**Feedback.** Two returns that send to each other make a cycle. Today the compile
throws; while playing the command is taken back; stopped, the project saves with a cycle
and Play and bounce fail. The DAW has no up-front check except the follower's.
Cycle-breaking at compile (a delay inserted on the back edge) is the map's "one
mechanism" with PDC, and unimplemented.

**Delay across buses.** Nothing reads `latencySamples()` today. Once PR 119's compile
inserts delays so that every path into a join arrives together, a return's latency is
lined up at the song's mix node like any other path, values and events included. A
side-chain input is also a join, so the same rule would line up the key with the main
input, unless the policy says otherwise.

**What the saved project would hold.** A send, a return and a bus built from existing
nodes need no new node kind and no new file format: nodes, wires, value-source settings
and annotations in `MODULAR_GRAPH 3` (`docs/graph-persistence.md`). A send's destination
is its wire's `dstNode`, a stable id. A node with wires cannot be deleted (RESTRICT), so
`track remove` on a return must first take away every send into it, as it takes the
track's input off the solo node today (`soloInputsOf`, `leaveSolo`, `Mixer.h:96`).

**Views.** Every view must be derived from the graph (milestone half (b)), so a routing
view (who sends where, at what level) is read from wires, never stored as a table.

## 7. Open facts this file could not settle

- **Audio tracks come first** on the roadmap and may bring mono tracks, recorded inputs
  and audio clips. A sibling session is surveying audio tracks now; its answers can
  change what a send carries (mono or stereo) and what a track's face holds.
- **PR 119 is a draft.** Its effect chains, its compile-time delays and its side-chain
  ports are the plan, not the code. If it changes before merging, sections 5 and 6
  change with it.
- **How a compile-time delay breaks a cycle** (where the delay goes, how long it is,
  whether it is one block or one sample) is unspecified in every record read.
