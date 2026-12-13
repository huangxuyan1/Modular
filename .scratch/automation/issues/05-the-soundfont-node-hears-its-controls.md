# 05: The soundfont node hears its controls

**What to build:** a soundfont node that follows a sustain pedal and six controllers on
value inputs, on notes already sounding. Node layer only. See the [spec](../spec.md):
"The soundfont's controls" and "Changes to earlier decisions"; SoundFont 2.04 §8.4 and
§9.2.

**App author.** I build a soundfont node with its control inputs and wire a value into
its sustain input: a note-off while it is on keeps the note sounding until it goes off.
A step on its pitch-bend input bends the notes already sounding from that frame. A node
built without the inputs plays exactly as today.

**Blocked by:** 02 (Value steps in the kernel).

**Status:** ready-for-agent

**Suggested model:** Fable. It replaces "evaluated once, at note-on" in the hardest DSP
code of this effort, held to the FluidSynth acceptance test.

**Behaviour**

- [ ] **Inputs on request.** The node gains seven value inputs when its builder asks for
      them: sustain, mod wheel (CC1), volume (CC7), pan (CC10), expression (CC11), pitch
      bend and channel pressure. A node without them, as `midi_cli`, the graph editor, the
      web render and older projects make it, plays exactly as today.
- [ ] A node with the inputs ignores controllers in its MIDI: a controller reaches it only
      through its inputs, the way a lane takes.
- [ ] **Sustain** follows §9.2: while it is on, a flag set from 0.5, a note-off is held
      and the note keeps sounding; when it goes off, every held note-off runs on that
      frame.
- [ ] **The other six** are the sources of every modulator, default or the file's own,
      that reads them, in the units the spec's control table gives (0 to 127, and -8192 to
      8191 for pitch bend); a value past the range is held at its end. Every other
      controller source stays held at its power-on value, as today.
- [ ] When one of the six steps, each sounding voice works out again, from the step's
      frame, the generators those modulators feed, so a bend or a swell is heard on notes
      already sounding. A note-on or note-off on a step's frame sees the new value.
- [ ] With every input held at its resting value (General MIDI's power-on values, the
      ones the node holds today), the node renders as a node without inputs.
- [ ] The soundfont node's codecs, whole-file and linked, gain a version recording the
      inputs. Each `/1` still opens, as a node without them, and malformed content is
      refused.

**Proof**

- [ ] Node tests by samples: the pedal holding notes and releasing them on its frame;
      each of the six heard on a sounding voice from a step on an odd frame; a note-on on
      a step's frame; controllers in the MIDI ignored by a node with inputs; inputs at
      rest rendering as a node without them; each identical at several block sizes.
- [ ] A node without control inputs renders what it renders today, its FluidSynth
      acceptance test included; the soundfont, `midi_cli`, graph editor and web render
      tests are unchanged.
- [ ] Each codec's round trip, every malformed-content refusal and `/1` opening.
- [ ] Test data is made up: the helpers make every soundfont and MIDI content.
- [ ] `docs/node-io.md` and `docs/graph-persistence.md` follow, and the soundfont node's
      spec notes that "evaluated once, at note-on" and "the sustain pedal is not followed"
      hold only for a node without control inputs.

**Shared files.** Codec registration, with the other slices that add codecs. The
soundfont node's own files otherwise, which no other ticket touches; 09 builds the DAW's
instrument around it.
