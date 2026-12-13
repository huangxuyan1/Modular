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

**Status:** done

**Suggested model:** Fable. It replaces "evaluated once, at note-on" in the hardest DSP
code of this effort, held to the FluidSynth acceptance test.

**Behaviour**

- [x] **Inputs on request.** The node gains seven value inputs when its builder asks for
      them: sustain, mod wheel (CC1), volume (CC7), pan (CC10), expression (CC11), pitch
      bend and channel pressure. A node without them, as `midi_cli`, the graph editor, the
      web render and older projects make it, plays exactly as today.
- [x] A node with the inputs ignores controllers in its MIDI: a controller reaches it only
      through its inputs, the way a lane takes.
- [x] **Sustain** follows §9.2: while it is on, a flag set from 0.5, a note-off is held
      and the note keeps sounding; when it goes off, every held note-off runs on that
      frame.
- [x] **The other six** are the sources of every modulator, default or the file's own,
      that reads them, in the units the spec's control table gives (0 to 127, and -8192 to
      8191 for pitch bend); a value past the range is held at its end. Every other
      controller source stays held at its power-on value, as today.
- [x] When one of the six steps, each sounding voice works out again, from the step's
      frame, the generators those modulators feed, so a bend or a swell is heard on notes
      already sounding. A note-on or note-off on a step's frame sees the new value.
- [x] With every input held at its resting value (General MIDI's power-on values, the
      ones the node holds today), the node renders as a node without inputs.
- [x] The soundfont node's codecs, whole-file and linked, gain a version recording the
      inputs. Each `/1` still opens, as a node without them, and malformed content is
      refused.

**Proof**

- [x] Node tests by samples: the pedal holding notes and releasing them on its frame;
      each of the six heard on a sounding voice from a step on an odd frame; a note-on on
      a step's frame; controllers in the MIDI ignored by a node with inputs; inputs at
      rest rendering as a node without them; each identical at several block sizes.
- [x] A node without control inputs renders what it renders today, its FluidSynth
      acceptance test included; the soundfont, `midi_cli`, graph editor and web render
      tests are unchanged.
- [x] Each codec's round trip, every malformed-content refusal and `/1` opening.
- [x] Test data is made up: the helpers make every soundfont and MIDI content.
- [x] `docs/node-io.md` and `docs/graph-persistence.md` follow, and the soundfont node's
      spec notes that "evaluated once, at note-on" and "the sustain pedal is not followed"
      hold only for a node without control inputs.

## Evidence

Tests are in `tests/test_soundfont.cpp` (the section after "process allocates nothing",
and the last golden clip) and `tests/test_authoring.cpp`; names below are test cases.

- **Inputs on request:** "a soundfont node has its seven control inputs only when its
  builder asks". No file under `apps/` changed, so every client still builds the node
  without them.
- **Controllers in the MIDI ignored:** "controllers in the MIDI move nothing on a node
  with control inputs".
- **Sustain:** "a note-off while the pedal is on is held until the frame the pedal goes
  off", "a note-off on the frame the pedal goes on is held and one on the frame it goes
  off is not", "the pedal holds only the note-offs that arrive while it is on", "the
  pedal is on from one half, as a flag on a value wire is", and "under the pedal each
  held note-off ends its own note when the pedal goes off, whatever the pool has taken",
  which compares a busy clip under three pedals, with pools of 4 and 10 voices, bit for
  bit against a node without inputs given the clip section 9.2 makes of it.
- **The six as sources:** "volume and expression attenuate by 40 log10(value / 127) dB
  and pan places a voice, in MIDI's units", "pitch bend bends a sounding voice ...",
  "the mod wheel and channel pressure deepen a sounding voice's vibrato ...", "a file's
  own modulator that reads a control follows it on a sounding voice", "a file's
  modulator from a control to the cutoff moves a sounding voice's filter", "a value past
  a control's range is held at its end and a non-number is its resting value", and "the
  pedal is no modulator source: CC64 stays at its power-on value".
- **Sounding voices from the step's frame:** the cases above step on frames such as
  2003 and 2503, multiples of no block size used, and compare the first differing
  frame; "a note-on on a step's frame sees each control's new value"; and "a stage of
  an envelope takes its time when it begins: one begun keeps it", which also holds a
  note-off on a step's frame and the pedal after the controllers.
- **At rest:** "a node whose control inputs rest renders as a node without them", bit
  for bit on a busy clip at two rates and two pools and on the three golden clips.
- **Block sizes:** "output is bit-identical at any block size while the pedal and the
  controllers move" (1, 7, 64, 509 and 4096 frames); the same sizes for inputs at
  rest, a note-on on a step's frame and controllers in the MIDI; the pedal cases at
  theirs.
- **No allocation:** "process allocates nothing while its controls move".
- **Codecs:** "a soundfont node with control inputs saves as version 2 of either codec
  and reopens with them", "version 1 of either soundfont codec opens as a node without
  control inputs and saves as version 1 again", "a soundfont record whose ports do not
  fit its version fails open and keeps the current graph" and "a soundfont node with
  control inputs saves only with its own ports". The two tables of malformed records,
  "corrupt saved soundfont content fails open without replacing the current graph" and
  "malformed soundfont link settings fail open and keep the current graph", run for
  version 1 and for version 2. The older-project fixture from ticket 01 still saves
  its own bytes.
- **A node without inputs is unchanged:** the three golden clips' values and every
  earlier soundfont, `midi_cli`, graph editor and web render test pass with no edit to
  an expected value. `mapped()` now works in doubles; every step is exact for a whole
  controller value, which the unchanged golden bits confirm at three rates.
- **Falsifying diffs**, each applied, built, run and reverted: the pedal ignored (4
  cases fail), controls taken after a frame's MIDI (3), a level set with no glide (1),
  controls read once a block (11), every stage retimed (1), the specification's pan
  amount (1), sounding voices not worked out again (6), a voice tied to its zone's
  index alone (1).
- **Checks:** the full Windows suite, `scripts/build_windows.ps1`, on the branch with
  `origin/main` at `90621a5` merged in: every target and all 31 CTest entries pass, the `desktop` ones included. `check_docs`,
  `check_line_length`, `check_public_content`, `git diff --check` and the
  `soundfont_portable_maths` source check pass.
- **A fourth golden clip** pins the control paths' bits at three rates, native and
  WebAssembly: "a clip under the pedal and moving controllers renders its golden bits at
  three rates".

**Not run: the FluidSynth acceptance harness.** It is a throwaway prototype under
`.scratch/soundfont-node/prototypes/07-fluidsynth-acceptance/`, in no build, and needs
an external player and a licensed soundfont this session does not have. It compares a
node without control inputs, whose rendered bits the golden clips show unchanged; that
is the evidence for "its FluidSynth acceptance test included".

## Decided here

Node policy the spec leaves open, for the user to confirm or reverse:

- **A level or a place glides.** On a sounding voice a new gain (attenuation) or pan is
  reached in a straight line over 5 ms from the step's frame, the mixer gain's ramp, so
  a step in the volume does not click. Pitch, filter and LFO changes are taken on the
  step's frame. The spec says "from the step's frame", which the glide's first frame is.
- **A stage takes its time when it begins.** A controller that moves an envelope's time
  or level changes the stages not yet begun; a release under way keeps its rate.
- **Pan's default amount is 500, not the specification's 1000**, FluidSynth's reading:
  0 is the left, 64 the centre, 127 just short of the right. With 1000, pan 32 would
  already be hard left. Nothing changes at 64, so no existing render moves.
- **Pitch bend's range** is the specification's default: 12700 cents scaled by a
  sensitivity of 2 semitones, 198.4 cents at full travel. The sensitivity is no control.
- **On one frame** the controllers come first, then the pedal, then the MIDI.
- **Values:** past the range, held at its end; not whole, read as it is; a non-number,
  the resting value. An unwired input reads zero as every value input does, which for
  volume and expression is silence, so a builder wires them (ticket 09 does).
- **A note the pedal holds counts as held** when a full pool takes notes.
- **Codec versions by ports:** a node saves as `/1` without control inputs and `/2`
  with, so an older project saves the same bytes again.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD` at `e2ed014`, Standards
and Spec in parallel sub-agents, each reading only.

*Standards.* No hard violation: the process path neither throws nor allocates, the
controls are acted on by value so a block's first frame with nothing changed does
nothing, and the kernel is untouched. One latent bug, fixed, and smells. Fixed:
- **A voice kept only its zone's index.** After `setPreset` or a load on a node that
  runs on (ADR-0011), a controller step would work a sounding voice out again from
  whatever zone of the new preset had that index. A voice now keeps the choice of
  preset it began under and plays on as the controllers last left it. Test: "a voice
  begun under one preset is not worked out again from the zones of a preset chosen
  since", which fails under the old guard.
- A comment in `apps/daw/ProjectFile.cpp` called `/1` "the one codec
  soundFontCodecs() holds". It now says the versions save a node's content alike.
- A voice's gain, its two pan gains and their flag are one `Mix`, moved and advanced
  together; the flag's rule is written once.
- The glide's length comes from `ValueRamp::framesAt`, which the ramp's own `prepare`
  now uses, so the two cannot drift.
- The pedal-first offset lives in `controllerOf` alone: names, the six controllers
  and their ranges are separate tables, the pedal is read by name, and a
  `static_assert` ties `kControlCount` to the enum.
- `kWheelCentre` is a `double`, `Voice::zone` a `std::size_t`, the constructor no
  longer writes state that `prepare()` builds, and a test uses `goldenPool`.

Declined, as judgement calls:
- `Glide` beside `ValueRamp`: the ramp works in `float` with rules for values that are
  not finite; a voice's gain is a `double`, and narrowing it would change the bits of
  every node without inputs.
- `shape(…, bool sounding)` is long and branches on its flag. One derivation for the
  note-on and for a controller's step is what makes a moved voice end up as a struck
  one; two functions would repeat the arithmetic the rendered bits depend on.
- `followTo` writes its own loop over `nextStep`, where `ValueRuns.h` has one: it has
  to interleave the steps with the MIDI on each frame.
- The nested enums `Controls` and `Control` differ by a letter. They are distinct
  types, so the compiler tells them apart, and each reads well where it is used.
- Adding a control means edits to the enum, two tables, `followed()`, the tests and
  the docs. Seven fixed controls do not earn a registry.

*Spec.* No ticket line broken; every Behaviour and Proof line was traced to a test,
and a node without control inputs was read against `origin/main` with no differing
path found. It suspected the preset bug above. Proof gaps it named, closed:
- Block sizes were tried once each for a note-on on a step's frame, controllers in the
  MIDI and inputs at rest. Each now runs at 1, 7, 64, 509 and 4096 frames.
- A file's own modulator was tried for three of the six controllers. It is tried for
  all six.
- Version 2 repeated three of version 1's malformed-settings refusals. Both tables of
  malformed records now run for both versions.
- The doc said an unwired volume is silence. It is 96 dB down.

It reported, for the user, the decisions under "Decided here", and two more:
- **Pitch bend is not quite two semitones:** 198.44 cents down and 198.41 up, the
  specification's default modulator with a sensitivity of 2 of 128.
- **A fourth golden clip** is not in the ticket's Proof; it follows the docs' rule that
  a new maths path gets golden values.
- **"Its FluidSynth acceptance test included"** is proved by no test: see "Not run".

**Shared files.** Codec registration, with the other slices that add codecs. The
soundfont node's own files otherwise, which no other ticket touches; 09 builds the DAW's
instrument around it.
