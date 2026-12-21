# Test fixtures

`one-note.mid` is a 35-byte minimal Standard MIDI File containing one test
note-on (middle C, velocity 100), a running-status note-off at tick 480, and
end-of-track at tick 960. It is format 0 with 480 ticks per quarter note. Its
bytes match the sequence built by `oneNote()` in `tests/test_midi_file.cpp` and
contain no song, artist or other metadata.

The file predates the public-baseline audit; its original authorship cannot be
independently established. It is retained because it consists solely of
standard-format framing and the minimal test events above. The proposed public
tree records this limitation rather than claiming the fixture was newly made.

`graph-version-1.modular` is a 1,070-byte saved graph in container
`MODULAR_GRAPH 1`. It is built from primitive nodes available on every platform:
a manual trigger, a MIDI block, a sine synth, a constant, a mono gain, a stereo
gain and a stereo mixer. Its five wires are a trigger event, a MIDI event, mono
audio, a float value and stereo audio. One further node was added and deleted, so
`NEXT` is above every surviving id. It contains node kinds, ids, port names,
settings, layout coordinates and two MIDI note messages; it has no paths, names
or other personal data. The authoring test "a graph saved by the version 1 writer
opens with its identities port types and wires" checks it against literal values;
every later container version must still open it.

The version-1 Save (`saveGraphFile`) wrote it at commit
`dcc97483c23283cbab9c24030c219798d020fb67`, before any version-2 writer existed,
from a throwaway test case that was not kept. Opening the file and saving it again
with the same code reproduced it byte for byte. It is committed exactly as Save
wrote it, and `.gitattributes` exempts it from line-ending conversion.

`graph-version-2.modular` is a 1,126-byte saved graph in container
`MODULAR_GRAPH 2`, built from primitive nodes available on every platform: start
and stop manual triggers, a MIDI block, a sine synth, a constant, a mono gain and a
two-input mono mixer. Its six wires are two trigger events, a MIDI event, mono
audio, a float value and mono audio into the mixer's second input, so the first
stays unwired. Positions include negative and fractional coordinates. One further node
was added and deleted, so `NEXT` is above every surviving id. It contains node
kinds, ids, port names, settings, layout coordinates and two MIDI note messages; it
has no paths, names or other personal data. The authoring test "a graph saved by
version 2 opens with its nodes ports wires and positions" checks every node, port,
wire and position against literal values; every later container version must still open it.

The version-2 Save (`saveGraphFile`) wrote it at commit
`d5185267d683bc095e39c68f69c2fc3b9e4cf367`, before any version-3 writer existed,
from a throwaway test case that was not kept. Opening the file and saving it again
with the same code reproduced it byte for byte. It is committed exactly as Save
wrote it, and `.gitattributes` exempts it from line-ending conversion.

`graph-version-3.modular` is a 1,481-byte saved graph in container
`MODULAR_GRAPH 3`, as the first version-3 Save wrote it, before that Save could
write supernodes. It is `graph-version-2.modular` opened and saved again, with
two annotations of an unknown app added: one on the gain node, whose value holds
quotes, and one on the mixer's second input port. Its app part therefore holds
the seven positions carried over from version 2 and those two entries. It has no
paths, names or other personal data. The authoring test "a version 3 file saved
before supernodes opens and saves the same bytes" checks it; every later version 3
Save must still open it.

That Save (`saveGraphFile`) wrote it at commit
`cc57b3f6a81d7ebd94eee89e9af7c675a6d6bd9e`, before Save wrote supernodes, from a
throwaway test case that was not kept. It is committed exactly as Save wrote it.

`daw-project-before-transport.modular` is a 4,496-byte DAW project saved by the
walking skeleton's `save` command (`MODULAR_GRAPH 3`), before the DAW grouped its
timer and a loop node into a transport supernode. Its top level holds a bare timer at
128 beats per minute, the mix node, the main output and two tracks, Bass (preset 0:33,
two clips) and Keys (preset 0:0, one clip named chorus), built by the commands of the
session tests' `Song` with the same generated MIDI files. Both soundfonts are linked
as `tone.sf2` beside the project, and the file holds none of its bytes: a test writes
the tone font there before opening it. It holds node kinds, ids, settings, the clips'
notes and the DAW's annotations; it has no paths beyond that relative name, and no
personal data. `daw_transport_tests` checks that it opens, plays and bounces as before
and upgrades to a transport supernode at its first `loop` command; every later DAW must
still open it.

That `save` wrote it at commit `a440f19`, before any transport supernode existed, from
a throwaway test case that was not kept. It is committed exactly as Save wrote it.

`before-automation/` holds a DAW project saved before automation and modulation
(`.scratch/automation/spec.md`), with what made it and what it played:

- `project.modular`, 6,337 bytes, `MODULAR_GRAPH 3`, as `save` wrote it. Its transport
  supernode runs at 200 beats per minute with its loop on, from bar 1 to bar 2. It holds
  two tracks with mixer strips: Piano (preset 0:0, volume -4.5 dB, pan -0.25) with one
  clip named phrase, imported from `phrase.mid`, and Pad (preset 0:33, volume -9 dB, pan
  0.5) with one clip named hum, made by `clip new` and `note add`. Both soundfonts are
  linked as `tone.sf2` beside the project. It holds node kinds, ids, settings, the
  clips' messages and the DAW's annotations; it has no paths beyond that relative name,
  and no personal data.
- `tone.sf2`, 9,384 bytes, is the session tests' tone font, a looping sine on presets
  0:0 and 0:33 (`toneFont()` in `tests/test_daw_session.cpp`).
- `phrase.mid`, 86 bytes, is four notes a beat apart under a sustain pedal (controller
  64) pressed on the first beat and let go on the fourth, and a mod wheel (controller 1)
  at 0, 64 and 127 on the first three beats, written by `MidiTestFiles.h`. The clip
  keeps the five controller messages as its other messages.
- `script.txt` is the script that made the project and the bounce.
- `bounce.wav`, 285,236 bytes, is what `bounce` wrote: 71,298 frames of 16-bit stereo
  at 48,000 frames a second. The soundfont node ignored the controllers then, so the
  pedal is not heard in it.

`daw_cli --script script.txt`, built at commit `662646b`, before any ticket of the
automation effort merged, ran in a folder holding `tone.sf2` and `phrase.mid`, which a
throwaway test case that was not kept wrote with the test helpers. Every file is
committed exactly as it was written, and `.gitattributes` exempts the folder from
line-ending conversion. `daw_controls_tests` checks that the project opens here,
bounces the same bytes and saves them again; the automation tickets test against it,
and every later DAW must still open it.

`before-lfo-length/` holds a DAW project saved before an LFO had a length, a phase or a
choice between beats and time (automation ticket 21), with what made it and what it
played:

- `project.modular`, 12,855 bytes, `MODULAR_GRAPH 3`, as `save` wrote it. Its transport
  runs at 200 beats per minute under a tempo lane from 200 at bar 1, straight down to 160
  at beat 3 and held there. It holds one track, Lead (preset 0:0), with one clip named
  line of three notes, made by `clip new` and `note add`, and four LFOs, each saved as
  `modular.lfo/1`, its wave alone: `pan.mod1`, a sine at depth 0.8 and rate 1;
  `volume.mod1`, a triangle at depth -6 dB and rate 0.25; `pan.mod2`, a square at depth
  0.3 and rate 0.37 with a lane on its rate, held at 0.5 from bar 1 and rising to 2 at
  beat 3; and `pan.mod1.rate.mod1`, a sine on the first LFO's rate at depth 0.5 and rate
  2. Each rate was then in cycles per beat. The soundfont is linked as `tone.sf2` beside
  the project, the same font as `before-automation/tone.sf2`, which a test writes there.
  It holds node kinds, ids, settings, the clip's messages and the DAW's annotations; it
  has no paths beyond that relative name, and no personal data.
- `script.txt` is the script that made the project and the bounce.
- `bounce.wav`, 272,552 bytes, is what `bounce` wrote of that project: the tone font's
  sine playing its three made-up notes under its LFOs, 68,127 frames of 16-bit stereo at
  48,000 frames a second. It holds no recorded or third-party audio.

`daw_cli --script script.txt`, built at commit `ab4d9b3`, before ticket 21's branch
changed any source, ran in a folder holding `tone.sf2`, copied from `before-automation/`.
Running it again wrote the same bytes. Every file is committed exactly as it was written,
`.gitattributes` exempts the folder from line-ending conversion, and `.gitignore` lets
the bounce in beside the ignored `*.wav`.
`daw_modulators_tests` checks that the project opens here, shows each LFO's length,
bounces the same bytes and saves them again; every later DAW must still open it.

`plugin-project.modular` is a 1,337-byte graph saved with a plugin node
(`MODULAR_GRAPH 3`, `modular.plugin/1`). Its plugin is Test Synth, Modular's own fixture
instrument (`tests/fixtures/plugins/TestSynth.cpp`), with its `Level` set to 0.25 by hand
and given a value input that nothing feeds. Its state is Test Synth's own, made-up
bytes, and its sound sheet names `Level` at 0.25. Test-only nodes of
`tests/test_plugin_persistence.cpp`, saved by their kind alone, play a fixed tune into
it and a steady sibling beside it, each into a capture. It holds node kinds, ids, the
plugin's reference by class id and bundle file name, never a path, and no personal
data. `plugin_persistence_tests` opens it where Test Synth is not installed, as every
build without a plugin format is, the `web` build's included, and checks that it plays
the rest and saves the same bytes; in a build with the VST3 format, it checks that the
same graph saves these bytes.

That Save wrote it on plugin-hosting ticket 04's branch, at its commit `987c2ad`, from a
line added to that test for one run and then removed. It is committed exactly as Save wrote
it, and `.gitattributes` exempts it from line-ending conversion.
