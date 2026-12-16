# Spec: Automation and modulation as one mechanism

Status: ready-for-agent
Date: 2026-12-12

This spec covers the DAW's next claim, automation with modulation, and the window views
that follow its command lines. Its claim, accepted by the user as written (Q17):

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

The demo also runs against a kernel that ignores `valueAt`'s offset again, and must fail
there.

It builds on these records and does not reopen them, except where
[Changes to earlier decisions](#changes-to-earlier-decisions) says so:

- [The grilling log](grilling.md), the authority for every answer below, and
  [the survey of other DAWs](research.md) behind it;
- [ADR-0012](../../docs/adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md)
  (value wires carry steps; lines are drawn above the kernel), new with this claim;
- [The DAW's window](../daw-gui/spec.md) and
  [the walking skeleton](../walking-skeleton/spec.md), with
  [the DAW doc](../../docs/daw.md) and [the window doc](../../docs/daw-gui.md);
- [ADR-0005](../../docs/adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
  (app data on nodes, annotations never change what is heard),
  [ADR-0006](../../docs/adr/0006-the-transport-is-a-timer-node-on-a-beat-timeline.md)
  (the timer, anchors and the beat timeline),
  [ADR-0009](../../docs/adr/0009-a-gui-changes-the-project-through-command-text-only.md)
  (the window changes the project through command text only),
  [ADR-0010](../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md) (the journal) and
  [ADR-0011](../../docs/adr/0011-a-recompile-carries-running-nodes-over.md) (a recompile
  carries running nodes over);
- [Research 01, §3.2](../roadmap/research/01-plugin-host-obligations.md) (sample-accurate
  automation against block-latched values) and the
  [soundfont node's spec](../soundfont-node/spec.md).

The user answered twenty-two questions in a grilling from 2026-12-09 to 2026-12-12 and
confirmed shared understanding on 2026-12-12. Decisions marked **(user, Qn)** are theirs.
Decisions marked **(policy)** are node and app policy the user delegated to the grilling
session, which decided and reported them. Decisions marked **(spec)** are details this
spec had to fix itself;
[Decided while writing this spec](#decided-while-writing-this-spec) lists them for the
user. Two questions this spec met were put to the user, who answered them on 2026-12-12
("S1 (a), S2 agree"); decisions marked **(user, S1)** and **(user, S2)** are those
answers.

Every example name below is made up. No song, soundfont or file of the user's appears in
this spec, its tickets or its tests: the repository is public.

## Problem Statement

A song written in the DAW today cannot change over time. A track's volume is one number
for the whole song: no fade-in, no swell into the chorus, no pan that moves. The tempo is
one number and every bar has four beats, so a song that slows at its end, or a waltz,
cannot be written. A piano part imported with its sustain pedal keeps the pedal in the
clip, but the soundfont ignores it, so the part plays dry and choppy; the mod wheel,
pitch bend and expression in a clip are kept and never heard either. And nothing moves by
itself: no LFO on a pan, no level that ducks with the music.

Other DAWs answer these with several separate features: automation lanes, modulators,
MIDI controllers mapped to parameters, tempo and signature tracks, each with its own rules
for which wins (the survey, [research.md](research.md)). Modular's bet is that the graph
needs none of those as features of its own. Every control already takes its number down a
value wire (the DAW's window put the mixer on value wires so that automation could later
feed them). But a value on a wire is still held for a whole block, so a change inside a
song would land up to a block late, and a bounce would depend on the block size, which the
kernel contract forbids.

## Solution

Every control a DAW user sees, a track's volume, pan and mute, an instrument's sustain
pedal and the rest, an LFO's rate, is one value input fed by one wire. Automation and
modulation are small nodes on that wire. A **lane** is a node that plays the points the
user drew; an **LFO**, an **envelope follower** and the **controller node**, which reads
the controllers in a track's clips, are modulators added on top. Each reaches the control
as **steps**: "from this frame on, the value is this". The kernel learns to carry steps
inside a block, so every change is heard on its own frame and a song bounces to the same
bytes at every block size.

The user draws two points on a lane under a track and hears a fade. They drop an LFO on a
pan from the control's menu and hear it sway in time with the beat. A piano part's sustain
pedal is heard, and its pedal can be drawn under the piano roll. They draw a tempo curve
and a 3/4 bar under the ruler. They grab the fader during a fade and the lane gives way to
their hand until they re-enable it. Everything is saved in the graph and comes back on
reopen.

As before, each feature lands in `daw_cli` first, with commands and text views, and the
window follows those command lines (ADR-0009). The claim is proved through `daw_cli`
alone.

## User Stories

### Lanes

1. As a musician, I want to open a lane for any control of a track from that control, so
   that I can automate whatever I see.
2. As a musician, I want a new lane to start at the control's current value, so that
   opening it changes nothing I hear.
3. As a musician, I want to click on a lane to add a point and drag a point to move it in
   time and value, so that I draw automation as in other DAWs.
4. As a musician, I want a straight line between two points to sound as a smooth ramp, so
   that a fade is a fade and not a staircase.
5. As a musician, I want to make a segment held, straight or curved, and bend a curve with
   a tension, so that I can shape a swell or a sudden cut.
6. As a musician, I want to delete points, so that I can undo a shape I drew.
7. As a musician, I want a lane's points kept in beats, so that a tempo change moves the
   automation with the music.
8. As a musician, I want a lane to belong to its track and run the whole song, so that it
   stays put when I move clips.
9. As a musician, I want every lane a track has shown under it when I open the project,
   so that no automation hides from me.
10. As a musician, I want to fold a track's lanes away, so that the arrangement stays
    readable.
11. As a musician, I want to remove a lane and have the control keep the value I set by
    hand, so that removing automation leaves a sensible mix.
12. As a musician, I want a mute lane and a sustain lane to be on or off, never halfway,
    so that a switch stays a switch.
13. As a musician, I want a volume lane drawn in decibels, so that a straight line is the
    fade I expect.
14. As a musician, I want an automation step to be heard on the exact sample its beat
    falls on, so that a cut lands on the beat.
15. As a musician, I want editing a lane's points while the song plays to be heard at
    once, with no gap, so that I can shape automation by ear.

### Overriding a lane by hand

16. As a musician, I want to grab a fader that has a lane and move it, so that I can try
    a level without deleting my automation.
17. As a musician, I want that lane to stay off once I have moved the control, until I
    re-enable it, so that my hand is not fought by the lane.
18. As a musician, I want to see which lanes are overridden, so that I know why a fader
    is not moving.
19. As a musician, I want to re-enable one lane, or every overridden lane at once, so that
    I can go back to the automation.
20. As a musician, I want an override saved with the project and undone like any edit, so
    that what I hear after reopening is what I heard before.
21. As a musician, I want Play not to re-enable my lanes by itself, so that the song does
    not change behind my back.

### Modulators

22. As a musician, I want to add an LFO to any control from its menu, so that the control
    moves by itself.
23. As a musician, I want the LFO to follow the beat, at a rate in beats, so that the
    movement stays in time when the tempo changes.
24. As a musician, I want to choose the LFO's wave, so that a sway, a ramp or a chop are
    all possible.
25. As a musician, I want the LFO to be at the same place every time a passage plays,
    from Play, a seek or a loop, so that a loop sounds the same each time round.
26. As a musician, I want to add an envelope follower to a control, so that the music
    itself moves it, such as a level that rises with the playing.
27. As a musician, I want a modulator's depth typed in the control's own units, decibels
    for volume and -1 to 1 for pan, so that I know how far it moves.
28. As a musician, I want a modulator to move the control around where the control is,
    whether that comes from my hand or from a lane, so that automation and modulation
    work together.
29. As a musician, I want a new modulator to change nothing until I give it depth, so
    that adding one is safe.
30. As a musician, I want a modulator's depth and an LFO's rate to be controls
    themselves, with their own lanes and modulators, so that a wobble can speed up into
    the chorus.
31. As a musician, I want to see a control's modulation range around it, so that I can
    tell how far it will move.
32. As a musician, I want to remove a modulator, so that the control is still again.
33. As a musician, I want a modulator's wiring saved and its output never saved, so that
    the project holds what I made and not what it plays.

### Controllers in clips

34. As a musician, I want the sustain pedal in a clip to hold notes as a piano does, so
    that an imported piano part sounds as it was played.
35. As a musician, I want the mod wheel, volume, pan, expression, pitch bend and channel
    pressure in a clip heard by the soundfont, so that a performance keeps its
    expression.
36. As a musician, I want to list a clip's controllers, so that I can see what it holds.
37. As a musician, I want to add, move and remove a clip's controller messages, so that I
    can fix a pedal or draw a bend without another program.
38. As a musician, I want a controller lane under the piano roll that shows one controller
    of the clip at a time, chosen from a list, so that I can edit it beside the notes.
39. As a musician, I want the pedal drawn as on and off blocks and the other controllers
    as values over time, so that each reads naturally.
40. As a musician, I want to draw a pedal press as one block, so that one gesture is one
    edit.
41. As a musician, I want a controller in a clip to move a control just as a lane on that
    control would, so that there is one way a value reaches an instrument.
42. As a musician, I want a passage reached by a seek or a loop to hear the pedal and the
    controllers set before it, so that the middle of a song sounds as it does when played
    through.
43. As a musician, I want a soundfont track made before this work to sound exactly as it
    did until I choose its sound again, so that no old song changes.
44. As a musician, I want to map a clip's controller onto any control, such as the mod
    wheel onto a track's pan, so that my controllers can drive the mix.

### Tempo and time signature

45. As a musician, I want a tempo lane under the ruler where I draw tempo points, held,
    straight or curved, so that a song can speed up or slow down.
46. As a musician, I want a tempo ramp to sound smooth and keep every note on its beat,
    so that a ritardando is musical.
47. As a musician, I want typing a tempo to override the tempo lane until I re-enable it,
    as a fader overrides its lane, so that tempo works like every other control.
48. As a musician, I want a time-signature lane under the ruler where I set 3/4, 6/8 or
    7/8 from a bar, so that a song is not always in 4/4.
49. As a musician, I want bars on the ruler, the counter and every view to follow the
    time signatures, so that bar 9 is where the music says.
50. As a musician, I want to type positions as bars and beats through the time
    signatures, so that commands mean what the ruler shows.
51. As a musician, I want a time-signature change never to move a clip, a note or a
    lane's point, so that changing the bar count is safe.
52. As a musician, I want clip times in seconds to follow the tempo lane, so that the
    arrangement tells the truth.
53. As a musician, I want a loop over a tempo change to play every pass at the tempo the
    lane gives there, so that the loop sounds as the song does.

### The window

54. As a musician, I want a control's menu to open a lane, add an LFO, an envelope
    follower or a controller, so that everything starts from what I am looking at.
55. As a musician, I want faders and knobs to move with their lanes while the song plays,
    so that I see what I hear.
56. As a musician, I want each gesture on a lane to be one command line in the console,
    so that the console log still replays my session.
57. As a musician, I want undo to take back a point drawn, a lane added or a modulator
    added, one gesture at a time, so that experimenting is safe.
58. As a musician, I want lanes, modulators, controllers, tempo points and time signatures
    saved, so that the song comes back whole.

### The command line and scripts

59. As a script author, I want every control of a track listed with its name, value, lane
    and modulators, so that a script can find them without the window.
60. As a script author, I want one command that sets any control by hand, so that
    instrument controls and modulator controls are set like volume.
61. As a script author, I want lanes, points, modulators, controllers, tempo points and
    time signatures as commands, so that a whole automated song can be written in a
    script.
62. As a script author, I want controls named by stable words, so that a script keeps
    working when lanes and modulators come and go.
63. As a script author, I want each new view in `view`'s stable form, so that a saved and
    reopened project can be compared byte for byte.
64. As a `daw_cli` user, I want `track volume`, `track pan`, `track mute` and `tempo` to
    keep working as written, so that my scripts survive.

### The claim itself

65. As the project owner, I want the kernel to carry steps on value wires with no media
    word and no change to `Node` or to `valueAt`'s signature, so that the experiment's
    premise holds.
66. As the project owner, I want a song with every kind of automation to bounce the same
    bytes at every block size, so that block size stays dispatch, not behaviour.
67. As the project owner, I want that demo to fail against a kernel that latches values
    per block, so that it does not pass by construction.
68. As the project owner, I want every control the views list to take a lane and a
    modulator through the same commands, checked by one test, so that "every control"
    is falsifiable.
69. As the project owner, I want lanes, modulators, overrides and time signatures to live
    in the graph and survive save and reopen, so that the graph stays the one source of
    truth.
70. As the project owner, I want a lane's point edits never to recompile, so that
    automation is a value change.
71. As the project owner, I want a hosted plugin to receive a step in the way its standard
    means a step, so that this mechanism serves plugin parameters later.

### What stays as it is

72. As a musician, I want a project saved before this work to open, play and bounce the
    bytes it did, so that no song is stranded.
73. As a user of the Windows graph editor, `midi_cli` or the web render, I want the
    soundfont node and the mixer nodes to sound as they do today, so that this work costs
    me nothing there.
74. As a user on another system, I want every new command to work without Windows, so that
    the DAW system stays portable.

## Implementation Decisions

### Layers

- **Kernel.** Value wires carry steps; `valueAt(offset)` honours its offset. `Node` and
  `valueAt`'s signature are unchanged; the value slot and the Engine's value wiring
  change. No media word enters it. **(user, Q7, Q11, Q17; ADR-0012)**
- **Workspace.** Unchanged. The journal, edit calls and annotations already cover every
  edit here.
- **Nodes.** New small primitives: a lane, a select (the override), a sum, a decibels-to-
  gain node, an LFO, an envelope follower and the controller node, each with a codec. The
  value readers of today (the gain, the pan node, the mute-solo gate, the any-set node)
  read steps. The clip chases controllers. The soundfont node can take control inputs and
  follows them. The transport's nodes play the tempo lane and hold the time signatures.
  **(user, Q6, Q9, Q13, Q14; policy; spec)**
- **DAW library.** The control table, the wiring of a control's chain, the commands, the
  views and the view data. The words control, lane, override, modulation, modulator and
  controller are spelled here and above, never below. **(user, Q5)**
- **`daw_cli`.** Gains every new command, because it is the same session.
- **`daw_gui`.** Each claim carries its own views in the same effort, as tickets after its
  command lines. **(user, Q4)**

### The rule: proved by the command line, drawn after it

- The claim is proved through `daw_cli` and text views. Every feature lands as commands
  and text views, with tests, before its window view is built. **(user, Q4)**
- The window changes the project only by command lines and draws only the session's view
  data, as ADR-0009 says. Each new window ticket follows the command lines of its slice.
  **(user, Q4)**

### Value steps in the kernel

- A value wire carries, for each block, the value it holds from the block's first frame
  and any **steps** inside the block, each at its frame. A step means "from this frame on,
  the value is these bytes". The bytes stay opaque and nothing in the kernel
  interpolates. **(user, Q7, Q11; ADR-0012)**
- `valueAt(offset)` returns the value in force at that frame. Its signature does not
  change and `Node` does not change. **(user, Q17)**
- A node that drives a value wire still writes it every block (ADR-0011), and writes its
  steps beside that, in frame order. A writer that writes only its value, as every node
  does today, makes a block with no steps, read exactly as today. **(ADR-0012)**
- Steps belong to the block they are written in. The next block holds the last step's
  value from its first frame until its writer writes. Several steps on one frame: the last
  written holds. A step out of frame order is an assertion, as process paths do not throw.
  **(spec)**
- A reader may need the block's steps without asking every frame, for instance to work in
  runs between them. How it finds them is for the kernel ticket; `valueAt` keeps its
  signature. **(spec)**
- An unconnected value input still reads zero. Every control stays wired (see
  [The wire into a control](#the-wire-into-a-control)), so map ticket 13 is not met.
  **(policy)**
- Storage an Engine owns starts empty in the next one, as ADR-0011 says; every writer
  writes each block, so nothing depends on a step surviving a recompile.
- Writes may still allocate, the realtime probe's open finding. **(ADR-0012)**
- **Readers.** Every node that reads a control reads the steps, from their frames: the
  gain and the pan node start their 5 ms ramp on a step's frame; the mute-solo gate and
  the any-set node write their output's steps on the frames their inputs step. A node
  that reads only `valueAt(0)` stays block-latched, and no node that reads a control may.
  **(ADR-0012; spec)**

### Controls

- A **control** is a value input that the DAW lets a user automate or modulate. It is fed
  by one wire, and automation and modulation reach it as small nodes on that wire. The
  kernel and the workspace see a value input. **(user, Q5, Q6)**
- **Every control is automatable** and modulatable, present or later (sends, a plugin's
  parameters). **(user, Q18)**
- **One table declares them.** The DAW declares each control once: its name, how its
  input is found (by wires and port names, never by an annotation), its units, its range,
  its resting value, whether it is a flag, and the unit node it needs, if any. Lanes,
  modulators, `set`, the views and the window work from the table alone; nothing else in
  the DAW knows a control by kind. That is what makes the Q21 test possible. **(user, Q21;
  spec)**
- **The controls of this spec**, tested first: **(user, Q18; spec for units and names)**

  | Control | Name in commands | Units and range | Resting value |
  | --- | --- | --- | --- |
  | A track's volume | `volume` | decibels, `-inf` to 6 | 0 |
  | A track's pan | `pan` | -1, full left, to 1 | 0 |
  | A track's mute | `mute` | a flag, `off` or `on` | `off` |
  | The soundfont's sustain pedal | `instrument.sustain` | a flag | `off` |
  | The soundfont's mod wheel (CC1) | `instrument.mod-wheel` | 0 to 127 | 0 |
  | The soundfont's volume (CC7) | `instrument.volume` | 0 to 127 | 100 |
  | The soundfont's pan (CC10) | `instrument.pan` | 0 to 127 | 64 |
  | The soundfont's expression (CC11) | `instrument.expression` | 0 to 127 | 127 |
  | The soundfont's pitch bend | `instrument.pitch-bend` | -8192 to 8191 | 0 |
  | The soundfont's channel pressure | `instrument.pressure` | 0 to 127 | 0 |
  | A modulator's depth | `<control>.mod<n>.depth` | the modulated control's units | 0 |
  | An LFO's rate | `<control>.mod<n>.rate` | cycles per beat, 1/64 to 16 | 1 |

  The instrument's resting values are General MIDI's power-on values, the ones the
  soundfont node holds today. A modulator is numbered among its control's modulators, as
  notes are in a clip, so `pan.mod1.rate` is the rate of the first modulator on pan. A
  depth may be any finite number; what the sum makes of it is held to the control's range
  (below). A track whose instrument has no control inputs, as an older soundfont track's,
  lists only its strip's controls and its modulators'.
- **Not controls.** Solo, which the DAW keeps out of automation as a listening switch;
  the mechanism would take it, and the table can add it later. The instrument's level
  stage, which no view shows. The tempo and the time signature, which are lanes in the
  DAW's words but no value input (Q3′). **(spec)**
- **Values past the range** are held at the range's end by the node that reads them: the
  pan node already does; the decibels-to-gain node holds +6 dB; the soundfont node holds
  its controls; the LFO holds its rate. A flag is set from 0.5, as the mixer's are.
  **(spec)**
- **A control the DAW cannot read**, because another tool rewired it into a shape the
  table does not know, is listed with its value as unknown, and every lane, modulator and
  `set` command on it is refused with the reason, changing nothing, as a mixer command on
  a track without a strip is today. **(spec)**

### The wire into a control

```
hand-set value ──► select ──► sum ──► [unit node] ──► control input
lane ────────────────▲         ▲  ▲
                    modulator ─┘  └─ modulator
```

- **Combining.** A lane replaces the control's base value; modulation adds on top.
  **(user, Q8)**
- **The chain.** The control's value source stays where it is when a lane is added. A
  **select** node between the value source and the lane chooses one of them; a **sum**
  node after it adds each modulator's output; a unit node, where the table names one,
  turns the result into what the input reads. **(policy, override in the graph; spec for
  the sum and the unit node)**
- A control with no lane and no modulator is wired as today, value source to input. The
  first lane or modulator on it is a structural edit that builds the whole chain in one
  batch with its own node: a select whose switch picks the hand-set value until a lane is
  wired to it, and a sum with the base as its one input. So a control is never left
  unwired. Removing the last lane or modulator leaves the chain; a select on the hand-set
  value and a sum of one input pass the value bit for bit. **(policy; spec)**
- **Volume in decibels.** Volume's unit node turns decibels into the factor the volume
  gain multiplies by. Building volume's chain sets its value source, which holds a factor
  today, to the same level in decibels in the same batch; nothing heard changes.
  **(policy, the DAW does any conversion; spec)**
- **No cycle.** A modulator may modulate another modulator's depth or rate, never one
  whose wire leads back to itself. An envelope follower hears the track's instrument, so
  it is refused on any control whose wire leads into the instrument: the instrument's own
  controls and the depths and rates of their modulators. Each refusal says why and
  changes nothing. **(policy, the follower before the strip; spec)**

### Lanes

- A **lane** is one automation as the user draws it: points along the timeline and the
  shape of each segment, for one control of a track. **(user, Q5, Q11)**
- **A lane belongs to its track** and runs the whole timeline. Clip lanes are later.
  **(user, Q12)**
- **Points are in beats.** A segment is straight, held, or one curve with a tension, as
  in Bitwig and REAPER. A point holds the shape of the segment that leaves it, straight by
  default. A tension runs from -1 to 1, 0 being the straight line; the curve's formula is
  the lanes ticket's to choose and document in `docs/node-io.md`. **(policy; spec)**
- A lane holds at least one point. Before its first point it holds the first point's
  value; after its last, the last one's. **(spec)**
- **A flag control's lane** has points that are `on` or `off` and only held segments; a
  straight or curved segment is refused for it. **(spec)**
- **A volume lane** is drawn in decibels: a ramp is straight in decibels. A point may be
  `-inf`; inside a segment `-inf` counts as -96 dB, and the point itself is silence.
  **(spec)**
- **In the graph** a lane is one node in its track, following the track's transport
  input as clips do, so the loop, a seek and a tempo change reach it with no extra
  wiring. It holds the points as its setting and writes steps on its value output.
  **(policy)**
- **Steps.** Every point's value is a step on its own beat's frame. Between two points a
  straight or curved segment adds a step at each frame of a grid fixed in stream time,
  about every millisecond (the sample rate's frames in a millisecond, rounded), counted
  from the frame of the last anchor that started the node following (Play, a seek, a
  loop's wrap). A held segment adds none. So a play and a bounce from the same start step
  alike, every pass of a loop steps alike, and the steps never depend on how frames are
  cut into blocks. **(user, Q11; policy, the grid; spec, its phase)**
- **Editing points is a value change** and never recompiles: the lane is set between two
  blocks and finds its value again at its next block. **(policy; claim)**
- **A new lane** has one point at bar 1 holding the control's hand-set value, and its
  select switches to it, so adding a lane changes nothing heard. Removing a lane switches
  the select back to the hand-set value. **(spec)**
- A saved project holds the points drawn, never the steps. **(ADR-0012)**
- A hosted plugin will receive a step as a CLAP parameter event, or as two VST3 points at
  one offset (the old value, then the new). No plugin is hosted in this spec; the rule is
  recorded for the plugin claim. **(ADR-0012)**

### Override

- A control moved by hand **overrides** its lane: the lane is off until re-enabled, as in
  Live and Bitwig. **(user, Q8)**
- The select node's switch is the override: a node setting, saved, undone like any edit.
  Moving the control sets the value source and the switch in one batch, a value change.
  `track volume`, `track pan`, `track mute` and `set` all do so. **(policy)**
- Re-enabling is a command, for one lane or for all of them. Play does not re-enable.
  **(policy)**
- `tempo <bpm>` with a tempo lane present overrides that lane, as a hand-moved control
  does. **(policy)**
- Annotations never change what is heard (ADR-0005), so a project with every annotation
  stripped bounces the same bytes, overrides included.

### Modulators

- **Three modulators ship**: the controller node, an LFO that follows the beat, and an
  envelope follower on a track's own audio. **(user, Q14)**
- **Per-voice modulation and MPE are out**, not locked out. **(user, Q10)**
- **One modulator modulates one control.** It is added from that control and sits in its
  track, wired into the control's sum. Sharing one modulator among several controls is
  not in this spec. **(spec)**
- **Depth.** A modulator's output is its signal times its **depth**, a control of its own,
  typed in the modulated control's units (decibels for volume, -1 to 1 for pan). The DAW
  does any conversion. A new modulator's depth is 0, so adding one changes nothing heard;
  the controller modulations a soundfont track is built with start at full depth (see
  below). **(policy; user, Q18; spec)**
- **Signals.** An LFO's signal runs from -1 to 1, a follower's from 0 to 1, and a
  controller's from -1 to 1 as described under the controller node. **(spec)**
- **Saved and not saved.** How a modulator is wired, its depth, rate and settings are
  saved; its output never is. **(CONTEXT, Modulation)**

**The LFO.** **(user, Q14; policy; spec)**

- It follows the track's transport input. Its phase is the beat times its rate: at an
  anchor that starts it following, it takes the beat it is given, and it moves on from
  there at the rate it reads, so a rate that steps changes the speed without a jump in
  the wave. A passage played from the same beat, by Play, a seek or a loop's wrap, moves
  alike every time.
- Its waves are sine, triangle, square, rising saw and falling saw, sine by default. The
  wave is a setting; its rate and depth are controls.
- It writes a step at each frame of the lanes' grid, and while stopped it holds its last
  value.

**The envelope follower.** **(user, Q14; policy; spec)**

- It hears its track's instrument output, before the strip, so a follower on the track's
  volume never hears its own result. Following another track (a sidechain) waits for sends
  and buses. **(policy)**
- Its signal is the envelope of the largest sample magnitude across channels, rising with
  an attack and falling with a release, 10 ms and 150 ms by default, as settings; full
  scale is 1. It writes a step at each frame of the lanes' grid. It follows the transport
  input too, and starts at rest at each anchor that starts it following, so a bounce does
  not depend on what was played before it.

**The controller node.** **(user, Q9; spec)**

- One per track, taking the MIDI its clips send (the merge's output, which also feeds the
  instrument) and its transport input. It follows the controllers it is asked to, each on
  a value output of its own: any of `cc0` to `cc127`, `pitch-bend` and `pressure`
  (channel pressure). It follows a controller on every channel alike, as the soundfont
  node plays every channel alike, and the latest message wins.
- Each message is a step on its own frame. A controller's signal is its value less its
  resting value, as a share of its span (127, or 8192 for pitch bend), so it runs within
  -1 and 1; `cc64` is followed as a switch, 0 below 64 and 1 from 64, as SoundFont §9.2
  reads the pedal.
- At each anchor that starts it following, every controller goes back to rest before the
  clips' messages on that frame, so a passage never inherits what an earlier play left.
- **Default wiring.** `track add` and `track sound` build a soundfont track whose seven
  instrument controls each carry a controller modulation, at the depth that makes it pass
  the clip's controller through exactly: `cc64` to `instrument.sustain` at depth 1, and
  `cc1`, `cc7`, `cc10`, `cc11`, `pitch-bend` and `pressure` to the matching control at
  their span. With the control at its resting value, the instrument then hears the clip's
  controllers as MIDI means them. **(user, Q9; spec)**
- A controller can modulate any control, such as `cc1` onto a track's pan, from the
  control's menu like the other modulators. **(user, Q9; spec)**

### Controllers in clips

- **Controllers stay MIDI in clips.** The clip node keeps them as the messages they are;
  no lane is made of them. **(user, Q9)**
- **A clip's controllers are edited by command**: list, add, move and remove. A controller
  is named as the controller node names it; its messages are numbered in the clip by
  beat, as notes are, and named by those numbers. New messages are on channel 1; a moved
  one keeps its channel. Values are 0 to 127, and -8192 to 8191 for pitch bend. One add
  may carry several messages, so a pedal block, its press and its release, is one step of
  undo. A refusal changes nothing; a command that changes nothing is no step of undo.
  **(user, Q19; spec)**
- The notes view and the piano roll keep counting every message that is not a note as an
  other message, controllers included, so their layouts do not change. **(spec)**
- **A clip chases its controllers.** At an anchor that starts it playing from a beat
  (Play, a seek, a loop's wrap), the clip sends, on the anchor's frame and before its
  notes, the last message of each controller and channel its content sets before that
  beat. Where two clips of a track chase one controller, the merge's input order decides,
  as for any tie. **(spec)** A controller is a value, so the content before the window
  counts too, and a clip played into from before its window sends the same chase on
  reaching the window's start: a clip trimmed at its start, or the second half of a
  split, keeps the controller values set before its window in force at its start. A
  window that has ended sends nothing. **(user, held-pedal question)** A bounce from beat
  0 sends nothing more than today for a clip with nothing set before its window; a split
  or start-trimmed clip sends, at its window's start, the controller values in force
  there. A soundfont node without control inputs ignores controllers in its MIDI, so no
  project made before this work changes. **(spec; user, held-pedal question)**

### The soundfont's controls

- The controller node turns the clip's controllers into control values: CC64 into a new
  sustain input on the soundfont node (SoundFont §9.2), and mod wheel, volume, pan,
  expression, pitch bend and channel pressure into its default modulators' sources
  (§8.4). **(user, Q9)**
- **Inputs on request.** The soundfont node gains its seven control inputs when its
  builder asks for them. A node without them, as `midi_cli`, the graph editor, the web
  render and an older project make it, plays exactly as today. A node with them ignores
  controllers in its MIDI: a controller reaches it only through its inputs, the way a
  lane takes. **(policy, old tracks; claim; spec)**
- **Sustain** follows §9.2: while it is on, a note-off is held and the note keeps
  sounding; when it goes off, every held note-off runs on that frame. **(user, Q9)**
- **The other six** are the sources of every modulator, default or the file's own, that
  reads them; every other controller source stays held at its power-on value, as today.
  When one of them steps, each sounding voice works out the generators those modulators
  feed again, from the step's frame, so a bend or a swell is heard on notes already
  sounding. A note-on or note-off on a step's frame sees the new value. This replaces
  "evaluated once, at note-on" for nodes with control inputs; a node without them keeps
  it. **(user, Q9, Q17; spec)**
- **On the instrument's face.** The soundfont instrument shows the seven controls as value
  inputs on its face, wired inside to the node; the track holds its lanes, its modulators
  and the controller node, beside the transport input. The Instrument role checks only
  MIDI in and audio out, so the new inputs break no role. **(policy)**
- **Old soundfont tracks** keep ignoring controllers until `track sound` runs on them, as
  the level stage arrived. **(policy)**

### Tempo and time signature

- **Tempo and time signature belong to this claim**, as lanes in the DAW's words, with
  their own tickets. In the graph the timer holds their points (ADR-0006's tempo list),
  not a value wire, because a lane needs the beat and the tempo makes the beat.
  Modulating the tempo stays out. **(user, Q3′)** The user's answer to S1 moves the tempo
  points to the loop node, beside the timer in the transport, for a reason the grilling
  did not meet; the time signatures stay on the timer.
- **Tempo curves are steps too.** The app draws a tempo line or curve and the loop node
  plays it as tempo steps, each one today's tempo anchor: every point on its own beat's
  frame, a ramp on the lanes' grid. No slope on the anchor and no change to the nodes
  that follow the beat. **(user, Q13, S1; ADR-0012)**
- **Where the tempo points sit.** The timer counts straight on past the loop's end and
  never learns the loop (DAW GUI Q7), so a timer holding the tempo points would read
  them, after the first wrap, at its own count rather than at the beat heard. The tempo
  points therefore sit in the **loop node**, which knows the beat heard: it plays the
  tempo lane into the anchors it sends, and the timer keeps the hand-set tempo and the
  time signatures. With no tempo lane and the loop off, the loop node passes every anchor
  unchanged, as today. This keeps Q3′'s reason, that the node which makes the beat holds
  the tempo. **(user, S1)**
- A tempo point holds beats per minute, 1 to 1000, and a segment shape, as a lane's
  point does. `tempo <bpm>` sets the hand-set tempo and overrides a tempo lane until it
  is re-enabled. **(policy; spec)**
- A project whose transport is a bare timer gets the transport supernode at its first
  tempo-lane command, in that batch, as at its first `loop`. **(user, S1; spec)**
- **Time signatures** are a list on the timer: each change starts a bar, at a beat, with
  a numerator from 1 to 64 and a denominator of 1, 2, 4, 8, 16 or 32. The first is at bar
  1 and can be changed but not removed; a new project, and one saved before this work,
  is in 4/4. A change is set or moved to a bar line of the signatures before it.
  **(user, Q3′; policy; spec for the limits)**
- **A bar is numerator × 4 / denominator beats**, since a beat stays a quarter note: a bar
  of 6/8 is 3 beats, of 7/8 3.5. Typed bar positions read through the list, and no clip,
  note or point moves when a signature changes. **(policy)**
- **A position's beat is the bar's own**: in `9:4` the beat after the colon counts the
  note the signature's denominator names, an eighth in 6/8 and 7/8 and a half note in
  2/2, so a bar of 6/8 runs from `9:1` to below `9:7`. Note lengths and the tempo stay
  in beats, quarter notes. **(user, ticket 03's 6/8 question)**
- **A change keeps its beat** when an earlier one changes, and still starts a bar there,
  so the bar before it may come out short. Nothing moves on the timeline. **(spec)**
- Nothing heard depends on a time signature: no node of this spec follows bars. The LFO
  follows beats. **(spec)**
- **Seconds follow the tempo lane.** The views' seconds and the bounce's length are worked
  out by the same steps the transport plays. **(spec)**

### Commands

Each command below is one batch of the journal, refuses what it cannot do and changes
nothing then, and is no step of undo when it changes nothing. `<control>` is a name from
the table; `<lane>` is `<track> <control>` or `tempo`; points, controller messages and
modulators are named by numbers, one or several, as notes are. The spellings are this
spec's choice, so the slices running side by side agree. **(user, Q4, Q19; spec)**

| Command | What it does |
| --- | --- |
| `controls <track>` | Lists the track's controls: name, hand-set value, lane (none, on or overridden, with its count of points) and modulators |
| `set <track> <control> <value>` | Moves the control by hand, overriding its lane |
| `lane add <lane>` | Adds a lane starting at the control's value, or the tempo's |
| `lane remove <lane>` | Removes the lane; the control keeps its hand-set value |
| `lane enable <lane>`, `lane enable all` | Re-enables an overridden lane, or all of them |
| `points <lane>` | Lists the lane's points by number |
| `point add <lane> <position> <value> [straight\|hold\|curve [tension]]` | Adds a point |
| `point move <lane> <points> <position> [value]` | Moves the points together, as `note move` does |
| `point shape <lane> <points> straight\|hold\|curve [tension]` | Sets the segments leaving the points |
| `point remove <lane> <points>` | Removes the points; the last one stays |
| `mod add <track> <control> lfo\|follower\|controller <controller>` | Adds a modulator at depth 0 |
| `mod remove <track> <control> <modulators>` | Removes modulators |
| `mod wave <track> <control> <modulator> <wave>` | Sets an LFO's wave |
| `mod attack <track> <control> <modulator> <milliseconds>`, `mod release ...` | Sets a follower's attack or release (ticket 17, asked for by the user 2026-12-13) |
| `controllers <track> <clip> [controller]` | Lists the clip's controller messages by number |
| `controller add <track> <clip> <controller> <position> <value> [<position> <value>]...` | Adds messages |
| `controller move <track> <clip> <controller> <messages> <position> [value]` | Moves messages together |
| `controller remove <track> <clip> <controller> <messages>` | Removes messages |
| `signature [<position> <numerator>/<denominator>]` | Lists the time signatures, or sets one from a bar |
| `signature move <position> <position>` | Moves a change to another bar |
| `signature remove <position>` | Removes a change |

`track volume`, `track pan`, `track mute`, `tempo` and every other command keep working as
written. A depth or a rate is set with `set`, as any control is. `help` lists the new
commands. **(spec)**

### View data and text views

- The view data gains, per track, its controls: name, units, hand-set value, the lane's
  points and shapes and whether it is overridden, and each modulator with its kind, its
  settings and its own controls; per clip, its controller messages, each with its number,
  controller, beat, value and channel; and on the transport, the tempo lane's points and
  whether it is overridden, and the time signatures. **(spec)**
- `controls`, `points`, `controllers` and `signature` print it. `view` prints it in its
  stable form as new records and pairs; the form only grows. The fixed layouts of
  `tracks`, `arrangement`, `mixer` and `notes` keep their shape, their bars now read
  through the time signatures and their seconds through the tempo lane. `mixer` prints
  hand-set values. **(spec)**
- Nothing is read from the running graph for these views: a control's place while
  playing is worked out from the lane's points and the playhead (below). **(spec)**

### Saving and older projects

- **Saving.** The new nodes save through their own codecs. The timer's codec gains a
  version for its time signatures, the loop node's one for the tempo lane and its
  override, the soundfont node's codecs one for their control inputs, and each `/1` still
  opens. The container's format version does not change. **(policy; user, S1; spec for
  which codecs)**
- **A project saved before lanes** opens and plays as it did. Its value sources stay until
  a lane is added beside one. **(policy)**
- Every new codec refuses malformed content, as the existing ones do, and every node of
  this spec is found by type and wires, so no annotation changes what is heard.

### Editing while playing

- Adding or removing a lane or a modulator is a structural edit: the next Engine carries
  the running nodes over (ADR-0011). Points, overrides, depths, rates, waves, controller
  messages, tempo points and time signatures are value changes, set between two blocks
  and never recompiled. **(policy; spec)**
- A lane, an LFO or the transport edited while playing finds its value again at its next
  block. A clip whose controllers are edited does as for its notes: it finds its place
  again, and does not chase. **(spec)**

### The window

Each window ticket follows its slice's command lines and is drawn from the view data
alone (ADR-0009). **(user, Q4, Q16, Q20)**

- **Lanes under each track**, opened from a control. Every lane a track has is shown under
  it, so a lane is shown exactly when it exists; folding a track's lanes is where the user
  is looking and is not saved. **(user, Q16; spec)**
- **Points** drawn by a click (a double click since ticket 20) and dragged, each
  segment's shape chosen from a point's menu and a curve's tension dragged, removed by
  Delete or a right-click, as notes are.
  **(user, Q16; spec for the gestures)**
- **Tempo and time-signature lanes under the ruler.** The ruler, the counter and the
  piano roll's ruler draw bars through the time signatures; the window's own bar
  arithmetic reads the list from the view data, since the build check keeps the DAW's
  formatting out of reach. **(user, Q16; spec)**
- **Controls that move with their lanes and show their modulation range.** While a lane is
  on, its fader or knob shows the lane's value at the playhead, worked out from the points
  in the view data, with the modulation range drawn around it from the depths. An
  overridden lane is drawn dimmed, with a way to re-enable it, and **Re-enable all**
  sends `lane enable all`. **(user, Q16; spec)**
- **Modulators added from a control's menu**: lane, LFO, envelope follower or controller.
  A modulator's depth, rate and wave sit in a row under its control's lane. **(user, Q16;
  spec)**
- **A controller lane under the piano roll** shows one of the clip's controllers at a
  time, chosen from a list: the pedal as on and off blocks, the others as values over
  time. Each point added, dragged or deleted sends one Q19 command; a pedal block drawn by
  a drag is one `controller add` of its press and release. The user wants other ways to
  present controllers in the end; this is the one for now. **(user, Q20; spec)**
- **Gestures**, each ending in one command line, as the window's others do:

  | Gesture | Line sent |
  | --- | --- |
  | A control's menu: add a lane, an LFO, a follower or a controller | `lane add` or `mod add` |
  | A click on a lane, or the tempo lane (a double click: ticket 20, asked for by the user 2026-12-16) | `point add` |
  | A point dragged and let go | `point move` |
  | A shape chosen, or a curve's tension dragged and let go | `point shape` |
  | Delete with points selected, or a right-click on a point | `point remove` |
  | A fader or knob dragged, on a lane's control or a modulator's | `gesture <key> set ...`, or the mixer's own lines |
  | A lane's re-enable, or **Re-enable all** | `lane enable` |
  | A signature set at a bar, dragged to another or removed | `signature`, `signature move` or `signature remove` |
  | A controller point or pedal block drawn, dragged or removed | `controller add`, `move` or `remove` |

- **The claim of ADR-0009 keeps holding**: the window's replay test grows to draw a lane,
  add a modulator, set a tempo point and a time signature and draw a pedal block, and its
  console log still replays through `daw_cli --script` to the window's project file and
  bounce. **(spec)**
- The build check's list of allowed view-data records grows by the new records, and by
  nothing else. **(spec)**

### Changes to earlier decisions

- **`valueAt` honours its offset.** The kernel contract's "today's value is block-latched"
  becomes "a value wire carries steps"; ADR-0012 records why.
- **The mixer's smoothing** starts at a step's frame, not at a block's first frame. A
  render with no step inside a block is unchanged bit for bit.
- **The soundfont node** can take control inputs; with them it follows the sustain pedal
  and works out controller modulators again on sounding voices. The soundfont spec's
  "evaluated once, at note-on" and "the sustain pedal is not followed" hold for a node
  without them.
- **A clip chases its controllers** at an anchor that starts it playing from a beat, and
  on reaching its window's start, from its whole content (user, held-pedal question).
- **A bar is no longer always four beats.** ADR-0006's one function that assumes four
  beats to a bar reads the time signatures, and so do the window's ruler and counter.
- **The loop node plays the tempo lane** (user, S1). Its "every anchor passes through
  unchanged" while off holds only without a tempo lane. Q3′ and Q13 put the tempo points
  on the timer and the grilling's policy on saving gave the timer's codec the tempo list;
  the timer keeps the time signatures and the hand-set tempo.
- **`track volume`, `track pan` and `track mute` override a lane**, and `mixer` prints the
  hand-set value.

### Decided while writing this spec

Reported to the user. None departs from the grilling log; the one change to its letter,
the tempo points' place, is the user's answer to S1 below.

- The kernel's step rules: steps belong to their block, the last on a frame holds, a
  reader may find steps without asking each frame.
- The control table, the names and units of the controls, their resting values, solo not
  being a control, and how a value past a range is held.
- The chain: a select, a sum and a unit node, built whole by the first lane or modulator;
  volume automated in decibels through a unit node.
- A lane's first point, a flag control's lanes, volume lanes at `-inf`, the curve's
  tension range, and the grid's phase counted from the anchor a node starts from.
- One modulator per control, depth 0 when added, each kind's signal; the LFO's waves,
  rate and phase; the follower's attack and release and its refusal on instrument
  controls; the controller node's signal, its reset, and the default wiring of a soundfont
  track's seven controls.
- A clip chasing its controllers.
- Which soundfont modulators follow the controls, and voices working them out again at a
  step.
- The time signatures' limits, a change keeping its beat, and seconds through the tempo
  lane.
- The command spellings and the new views.
- Lanes shown exactly when they exist, the window's gestures, and the replay test growing.

Asked of the user while writing this spec and answered on 2026-12-12, in their words
"S1 (a), S2 agree":

- **S1. Where the tempo points sit.** The user chose (a): in the loop node, which knows
  the beat heard. Not chosen: (b) the timer taking over the loop, which would reverse the
  split ADR-0006 and DAW GUI Q7 chose, and (c) leaving a tempo lane read at the timer's
  count, which plays a loop over a tempo change at the wrong tempo after its first pass.
- **S2. The testing seams** below: the user agreed them as listed. Every one exists
  today, and none is new.

## Testing Decisions

A good test here checks what a caller can observe: the text a command prints, saved
bytes, a bounce's samples, the lines a gesture sends. It does not look at a node's private
fields, at how a chain is built or at toolkit state. Frame offsets are odd or prime,
renders are compared at several block sizes and each render builds a fresh graph. **Test
data is made up**: test helpers generate every soundfont, MIDI content and song the tests
use, the falsifier's song included; no real song, soundfont or file name appears in a
test, a fixture or an example.

The seams, highest first. All of them exist today, so this spec adds none.
**(user, S2)**

**1. The DAW session, by command text** (prior art: the DAW session, mixer, transport,
project-file and rules tests, which drive the session with command text, compare views
character by character and bounces byte by byte, and step the play loop by hand with a
device of their own).

- Each new command's effect on the views, the saved file and the bounce, each refusal
  changing nothing, and undo and redo of each.
- Lanes: a point's step heard from its beat's frame, worked out by the test from the
  tempo, not by the code under test; a straight segment stepping on the grid; held and
  curved segments; adding a lane at a control's value, and a modulator at depth 0, each
  changing no sample.
- Override: moving a control overrides its lane, re-enabling plays it again, Play does not
  re-enable, and an override survives save and reopen.
- Modulators: an LFO's wave on its beats at several tempos, the same through a loop's
  passes; a follower on volume; depth in decibels and in pan units; a follower refused on
  an instrument control.
- Controllers: a clip's pedal holding notes; each of the six other controllers heard;
  chasing after a seek and at a loop's wrap; and the same controller as a clip's messages
  and as a lane, its modulation removed, bouncing the same bytes.
- Tempo and time signature: a tempo ramp landing each note where the steps put it, at
  several block sizes; `tempo` overriding the lane; a loop over a tempo change playing
  each pass alike; signatures changing typed positions and printed bars and moving no
  clip, note or point, with the saved graph and the bounce unchanged.
- Editing while playing: a point edit builds no Engine; a lane or modulator added builds
  one, and untouched tracks play on sample for sample.
- Older projects: a fixture written by today's Save, committed before any codec changes,
  opens, bounces the bytes it did, gains a chain at its first lane and saves its own bytes
  again after `undo`. A soundfont track in it ignores controllers until `track sound`.
- The existing tests keep passing, with layouts unchanged.

**2. The claim's demo** (on seam 1, and the real `daw_cli --script` as the existing script
tests run it).

- A test helper writes the falsifier's song as a script of command lines with a made-up
  soundfont: a volume lane, a tempo curve, a pan LFO, a clip with a sustain pedal and an
  envelope follower. It bounces the same bytes at four or more block sizes, odd and prime
  among them, and its hold points are heard on their beats' frames.
- **Every control (Q21).** The test gives a track one modulator of each kind, reads the
  list of controls the views print, and puts a lane and a modulator on each control in
  that list through the same commands; each bounce changes from the one before it and is
  the same at several block sizes. A control added to the table later is covered with no
  change to the test.
- The same song with every annotation stripped bounces the same bytes.
- **Against a block-latched kernel.** A kernel change that makes `valueAt` ignore its
  offset again is kept as a diff beside this spec. The closing ticket runs the demo
  against it once, sees it fail, and records that in the roadmap's close, as the identity
  claim did. It is not part of every build.
- The closing ticket also records that `Node` and `valueAt`'s signature are unchanged and
  that the purity check passes.

**3. The serialized view data in a fresh process** (prior art: the `daw_cli` tests that
print `view`, save, open in a second program and compare). A script uses every feature of
this spec, saves and prints `view`; a fresh program opens the file and prints it again,
byte for byte, but the playhead.

**4. The kernel's value slot** (prior art: the kernel tests with their helper nodes). A
writer's steps at odd frames read by `valueAt` at every frame; values held across blocks;
several steps on one frame; steps through supernode boundaries and fan-out; a writer that
writes only its value reading as today, bit for bit; a new Engine starting empty; an
unconnected input reading zero; and a render with steps the same at several block sizes.

**5. The new and changed nodes** (prior art: the node, timeline-node, mixer-node and
soundfont tests). The lane's steps and grid; the select, the sum and the unit node passing
values bit for bit; the LFO and the follower; the controller node's signals and reset; the
clip's chase; the soundfont node's sustain and its controllers on sounding voices, and a
node without control inputs rendering what it renders today, its FluidSynth acceptance
test included; the gain and pan ramps from a step's frame; the transport's tempo lane and
time signatures; and for each codec a round trip, every malformed-content refusal and an
older version opening.

**6. The window's geometry and gestures** (prior art: the plain C++ window tests). Given
view data, window state and pointer and key events, the lines sent and the preview shown:
a point drag sending one `point move` on release, a pedal block one `controller add`, the
lane's value at the playhead, bars through the time signatures.

**7. The real window, in process** (prior art: the window tests on Dear ImGui's null
backend). Each new gesture, checked by the console's lines and the view data afterwards,
and the claim's replay test grown to cover them.

**8. The build check and the purity check** (prior art: `daw_gui_sources`,
`daw_gui_check` and `kernel_purity`). The window still reaches only the session and the
view data; the kernel and the workspace still hold no DAW word.

**By hand.** The user tries the window, as with the DAW's window, and judges how lanes,
modulators, controllers and tempo look, feel and sound; findings become tickets. The
claim itself is proved by the demo (Q4).

## Out of Scope

- Recording automation: Touch, Latch and Write join the recording claim. **(user, Q15)**
- Per-voice modulation and MPE. **(user, Q10)**
- Clip lanes: automation that moves with a clip. **(user, Q12)**
- Modulating the tempo. **(user, Q3′)**
- Audio-rate modulation, which stays on audio wires. **(user, Q7)**
- Following another track's audio (a sidechain), which waits for sends and buses.
  **(policy)**
- Sends and a plugin's parameters as controls: the mechanism serves them when they come.
  **(user, Q18)**
- Other ways to present a clip's controllers than the lane under the piano roll.
  **(user, Q20)**
- Sharing one modulator among controls, relative automation (trim), converting a clip's
  controllers to a lane and back, and automating solo.
- Controllers other than the seven on the soundfont node, such as sostenuto, soft pedal,
  reverb and chorus sends, polyphonic pressure and program changes.
- A metronome, and anything else that follows bars.
- Allocation in value writes, a callback-driven backend and the milestone's latency bar.
- Hosting a plugin. The rule for sending it a step is recorded, not built.

## Further Notes

- **How the work splits.** The user wants tickets that can run in parallel. For
  `/to-tickets`:
  - **The kernel's value steps first**: the value slot, the Engine's value wiring and the
    nodes that read controls today (the gain, the pan node, the mute-solo gate and the
    any-set node), with the kernel tests and the falsifying diff. Everything heard rests
    on it.
  - **Then four command-line slices, side by side**: lanes (the lane node, the chain with
    its select, sum and unit node, overrides, `controls`, `set` and the lane and point
    commands); modulators (the LFO and the follower, `mod`); controllers (the controller
    commands on clips, the controller node, the clip's chase, the soundfont node's control
    inputs and the default wiring); and tempo and time signature (the tempo lane in the
    transport, the signatures, bars and seconds through them).
  - The lanes, modulators and controllers slices all build on the control table and the
    chain. A short controls ticket holding them, with `controls` and `set`, needs no steps
    and can run beside the kernel ticket, so that the three slices meet nothing in each
    other's files. Tempo and signatures need no value steps either: tempo steps are
    anchors, which are events. `/to-tickets` decides whether they start beside the kernel.
  - **Then the window tickets**, each after its slice: lanes under tracks with points and
    overrides; modulators from a control's menu with controls moving with their lanes;
    the tempo and time-signature lanes under the ruler with bars through the list; and the
    controller lane under the piano roll.
  - **Last, the claim's demo and close**: the falsifier's song, the Q21 test, the run
    against the block-latched diff, and the roadmap's close.
- **Glossary and decision records.** They travel with this spec's planning PR, when the
  user asks for it: `CONTEXT.md` gains control, automation, lane, override, modulation,
  modulator and controller (DAW words the kernel and the workspace never learn, Q5), and
  ADR-0012 records value steps and lines drawn above the kernel.
- **The roadmap.** The same planning PR moves the walking skeleton to Proven on the user's
  window tries, with its ticket 12's "stop before editing" step struck as superseded by
  ADR-0011; puts this claim under Next claim; and takes tempo and time signature out of
  the tail. **(user, Q2; grilling log, Delivery)**
- **Docs that follow.** The foundations doc (the kernel contract's value line), the DAW
  doc (controls, lanes, modulators, controllers, tempo and signatures, their commands and
  views), the window doc, the node I/O doc (the new nodes, the clip's chase, the soundfont
  node's controls), the persistence doc (the new codecs and versions) and ADR-0006's
  consequences on bars.
- **Why a controller cannot take another way in.** A soundfont node with control inputs
  ignores controllers in its MIDI, so a clip's pedal reaches it only through the
  controller node, the sum and the input a lane feeds. The demo's equivalence test, a
  clip's pedal and a sustain lane bouncing the same bytes, checks it.
- **Made-up test data.** The repository is public, so specs, tickets, tests, fixtures and
  examples name only made-up songs and files, described by their kind.
