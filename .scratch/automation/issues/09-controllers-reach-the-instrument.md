# 09: Controllers reach the instrument

**What to build:** a clip's pedal and controllers heard by the soundfont, through the
same wire a lane takes. See the [spec](../spec.md): "Modulators" (the controller node),
"The soundfont's controls", "Controls" and "Commands".

**Musician.** A piano clip's sustain pedal holds its notes as a piano does, and its pitch
bend, mod wheel and expression are heard. `controls Keys` lists `instrument.sustain` and
the rest, each with its controller modulation. `mod add Keys pan controller cc1` lets the
mod wheel move the pan.

**Blocked by:** 04 (A clip's controllers by command), 05 (The soundfont node hears its
controls), 07 (Modulators).

**Status:** ready-for-agent

**Suggested model:** Opus.

**The controller node**

- [x] One per track, taking the MIDI its clips send (the merge's output, which also feeds
      the instrument) and its transport input. It follows the controllers it is asked to,
      each on a value output of its own: any of `cc0` to `cc127`, `pitch-bend` and
      `pressure`. It follows a controller on every channel alike, and the latest message
      wins.
- [x] Each message is a step on its own frame. A controller's signal is its value less its
      resting value, as a share of its span (127, or 8192 for pitch bend), so it runs
      within -1 and 1; `cc64` is followed as a switch, 0 below 64 and 1 from 64.
- [x] At each anchor that starts it following, every controller goes back to rest before
      the clips' messages on that frame, so a passage never inherits what an earlier play
      left; the clips' chase (04) then sets what came before.
- [x] Each modulation it feeds has a depth, a control like any modulator's. Where the
      depth multiplies, in the node or beside it, is this ticket's to decide and document.
- [x] A codec saves what it follows, never its outputs, and refuses malformed content.

**The instrument's controls**

- [x] The soundfont instrument a track is built with shows seven controls as value inputs
      on its face, wired inside to the node's control inputs (05). The track holds the
      controller node beside its transport input. The Instrument role still checks only
      MIDI in and audio out.
- [x] The control table gains them: `instrument.sustain` (a flag, resting `off`),
      `instrument.mod-wheel` (0 to 127, resting 0), `instrument.volume` (resting 100),
      `instrument.pan` (resting 64), `instrument.expression` (resting 127),
      `instrument.pitch-bend` (-8192 to 8191, resting 0) and `instrument.pressure` (0 to
      127, resting 0). A track whose instrument has no control inputs lists only its
      strip's controls and its modulators'.
- [x] `track add` and `track sound` build a soundfont track whose seven instrument
      controls each carry a controller modulation, at the depth that passes the clip's
      controller through exactly: `cc64` to `instrument.sustain` at depth 1, and `cc1`,
      `cc7`, `cc10`, `cc11`, `pitch-bend` and `pressure` to the matching control at their
      span. With each control at rest, the instrument hears the clip's controllers as MIDI
      means them.
- [x] `mod add <track> <control> controller <controller>` maps a clip's controller onto
      any control, such as `cc1` onto a track's pan, at depth 0 like the other
      modulators, numbered and removed as they are.
- [x] Old soundfont tracks keep ignoring controllers until `track sound` runs on them, as
      the level stage arrived.
- [x] An envelope follower is refused on the instrument's controls and on the depths and
      rates of their modulators, saying why and changing nothing (07's rule).
- [x] The view data, `controls` and `view` list the instrument's controls and controller
      modulations as they list the others.

**Proof**

- [x] Session tests: a clip's pedal holding notes; each of the six other controllers
      heard; a passage reached by a seek and by a loop's wrap hearing the pedal and
      controllers set before it, as when played through; `cc1` onto pan; a controller
      modulation removed leaving its control at the hand-set value; the follower refused
      on `instrument.sustain` and on its modulator's depth; refusals, undo and redo; save
      and reopen. All at several block sizes, odd and prime among them.
- [x] The older-project fixture's soundfont track (01) bounces the bytes it did, ignoring
      its clip's pedal until `track sound`, then hearing it.
- [x] Node tests: the controller node's signals, its `cc64` switch, its reset at an anchor
      before the clips' messages on that frame, the latest message winning across
      channels; its codec.
- [x] `midi_cli`, the graph editor and the web render still make soundfont nodes without
      control inputs and sound as today.
- [x] Test data is made up: the helpers make every soundfont and MIDI content.
- [x] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

**Shared files.** The soundfont instrument's template and `track add` and `track sound`.
The control table, where 06 and 07 have added lanes and modulators. The `mod add`
command (07), the session's `help`, the view data and codec registration.

## Decided here (app and node policy)

- **Where the depth multiplies: beside the node.** The controller node writes each
  followed controller's signal on an output of its own; a controller modulation is a
  **product** (`ProductNode`, a new value node) of that output and its depth source,
  feeding the control's sum. So one controller feeds any number of modulations, each at
  its own depth, from one output, and the existing ownership walk of `mod remove` takes
  a modulation off whole. The product works in double and writes +0 for a zero, like a
  modulator at depth 0. A signal of a whole value as a share of its span, times that
  span, comes back to the value exactly: checked for every value 0 to 127 against each
  resting value and every pitch bend, and tested bit for bit against the same value set
  by hand.
- **One controller node per track.** The first controller modulation makes it, fed by
  the track's MIDI merge and transport input; `track add` makes it with the seven
  defaults. Its outputs are exactly the controllers its modulations read: a modulation
  removed unfollows a controller no other reads, and the node goes with the last. It
  keeps every controller's value, followed or not, so a controller followed while the
  song plays starts where the music has it.
- **Resting values** for all 130 controllers: General MIDI's power-on values, `cc7` 100,
  `cc10` 64, `cc11` 127, the pitch bend's centre, every other 0. A message that is no
  well-formed control change, pitch bend or channel pressure moves nothing. The node
  takes messages whether or not it follows the transport: a stop leaves the values.
- **Names.** The node spells controllers (`ControllerNode::nameOf`/`controllerNamed`);
  the clip commands' `controllerName`/`controllerNamed` (ticket 04) now use them, so the
  spelling lives in one place.
- **The instrument's face.** Seven value inputs named as the soundfont node's ports,
  `sustain` to `pressure`, after the MIDI input; in the track a value source at each
  resting value feeds them. A control finds its input by that port name on the one
  supernode the track's MIDI merges feed, by wires, not by the Instrument role's
  annotation (the spec: "never by an annotation"), so a project stripped of annotations
  lists them as before. The control table gains a trailing field, `listedWhenAbsent`,
  false for the instrument rows, so a track without control inputs lists only its
  strip's controls and its modulators'.
- **`mod add <track> <control> controller <controller>`** takes six words; the reply is
  `added controller cc1 as pan.mod2 to Keys`. `mod wave` on one is refused: `... is a
  controller, which has no wave`. A controller modulation's only control is its depth.
- **`track sound`** always builds a node with control inputs. On an instrument made
  before them it adds the face, the resting sources and the seven default modulations
  in the command's one step; on one that has them it carries their wires over and
  leaves whatever was done to them. An instrument of another shape, given no level
  stage, still gains the face: the new node must have its volume and expression wired.
- **The audition** (`renderKey`) builds its private track with `makeTrack`, so it has
  the controls too; at rest they render what a node without inputs renders.
- **Tests of 04, 06 and 07 changed with the table.** Ticket 04's "today's soundfont node
  ignores controllers" became "a new soundfont track hears its clips' controllers"; an
  older track ignoring them is tested on the older-project fixture. Ticket 06's
  table-wide lane test takes each control's far end from its resting value (expression
  rests at its high end). Ticket 07's "every control the views list takes a modulator"
  now gives each control its LFO in a song of its own, on a pitched tone with every
  controller set in the clip: in one accumulating song a square on `instrument.sustain`
  and then one on its controller's depth make the same on/off pattern, so the second
  bounce equals the first. A new soundfont track holds 122 more ids, so tests that
  print clip ids inside a track moved by that much.
