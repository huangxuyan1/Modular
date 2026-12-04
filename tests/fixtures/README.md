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
