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

- [ ] One per track, taking the MIDI its clips send (the merge's output, which also feeds
      the instrument) and its transport input. It follows the controllers it is asked to,
      each on a value output of its own: any of `cc0` to `cc127`, `pitch-bend` and
      `pressure`. It follows a controller on every channel alike, and the latest message
      wins.
- [ ] Each message is a step on its own frame. A controller's signal is its value less its
      resting value, as a share of its span (127, or 8192 for pitch bend), so it runs
      within -1 and 1; `cc64` is followed as a switch, 0 below 64 and 1 from 64.
- [ ] At each anchor that starts it following, every controller goes back to rest before
      the clips' messages on that frame, so a passage never inherits what an earlier play
      left; the clips' chase (04) then sets what came before.
- [ ] Each modulation it feeds has a depth, a control like any modulator's. Where the
      depth multiplies, in the node or beside it, is this ticket's to decide and document.
- [ ] A codec saves what it follows, never its outputs, and refuses malformed content.

**The instrument's controls**

- [ ] The soundfont instrument a track is built with shows seven controls as value inputs
      on its face, wired inside to the node's control inputs (05). The track holds the
      controller node beside its transport input. The Instrument role still checks only
      MIDI in and audio out.
- [ ] The control table gains them: `instrument.sustain` (a flag, resting `off`),
      `instrument.mod-wheel` (0 to 127, resting 0), `instrument.volume` (resting 100),
      `instrument.pan` (resting 64), `instrument.expression` (resting 127),
      `instrument.pitch-bend` (-8192 to 8191, resting 0) and `instrument.pressure` (0 to
      127, resting 0). A track whose instrument has no control inputs lists only its
      strip's controls and its modulators'.
- [ ] `track add` and `track sound` build a soundfont track whose seven instrument
      controls each carry a controller modulation, at the depth that passes the clip's
      controller through exactly: `cc64` to `instrument.sustain` at depth 1, and `cc1`,
      `cc7`, `cc10`, `cc11`, `pitch-bend` and `pressure` to the matching control at their
      span. With each control at rest, the instrument hears the clip's controllers as MIDI
      means them.
- [ ] `mod add <track> <control> controller <controller>` maps a clip's controller onto
      any control, such as `cc1` onto a track's pan, at depth 0 like the other
      modulators, numbered and removed as they are.
- [ ] Old soundfont tracks keep ignoring controllers until `track sound` runs on them, as
      the level stage arrived.
- [ ] An envelope follower is refused on the instrument's controls and on the depths and
      rates of their modulators, saying why and changing nothing (07's rule).
- [ ] The view data, `controls` and `view` list the instrument's controls and controller
      modulations as they list the others.

**Proof**

- [ ] Session tests: a clip's pedal holding notes; each of the six other controllers
      heard; a passage reached by a seek and by a loop's wrap hearing the pedal and
      controllers set before it, as when played through; `cc1` onto pan; a controller
      modulation removed leaving its control at the hand-set value; the follower refused
      on `instrument.sustain` and on its modulator's depth; refusals, undo and redo; save
      and reopen. All at several block sizes, odd and prime among them.
- [ ] The older-project fixture's soundfont track (01) bounces the bytes it did, ignoring
      its clip's pedal until `track sound`, then hearing it.
- [ ] Node tests: the controller node's signals, its `cc64` switch, its reset at an anchor
      before the clips' messages on that frame, the latest message winning across
      channels; its codec.
- [ ] `midi_cli`, the graph editor and the web render still make soundfont nodes without
      control inputs and sound as today.
- [ ] Test data is made up: the helpers make every soundfont and MIDI content.
- [ ] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

**Shared files.** The soundfont instrument's template and `track add` and `track sound`.
The control table, where 06 and 07 have added lanes and modulators. The `mod add`
command (07), the session's `help`, the view data and codec registration.
