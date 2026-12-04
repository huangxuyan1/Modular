# The command-line DAW

`daw_cli` is a small DAW driven by typed commands with text views. Its project is
nothing but an authored Modular graph and the annotations on it: the track list, the
arrangement and the sound are all read from that graph each time, and no list of
tracks is kept anywhere beside it. It is the walking skeleton of
[the roadmap](roadmap.md); its spec is `.scratch/walking-skeleton/spec.md`, and the
decisions behind it are [ADR-0005](adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
to [ADR-0008](adr/0008-a-node-reports-its-own-warnings.md).

Status: walking-skeleton tickets 07 (the first song) and 10 (Play and Stop). Saving and
opening, the rules and problems, and the remaining commands and scripts are tickets 08,
09 and 11.

## Layers

Everything DAW-shaped lives in `apps/daw/` (`modular_daw`, and `daw_cli` around it):
the Track and Instrument roles, the templates that build them, the views, bounce and
the session. The words "track" and "clip" are spelled there and nowhere below it: the
kernel and the workspace never learn them, and `kernel_purity` checks both. The nodes
it uses live in `nodes/`: the timer and the clip (`TimelineNodes.h`), the event merge
and the mix node (`BasicNodes.h`), the soundfont node and the main output
(`MainOutputNode.h`). See [node-io.md](node-io.md).

## The project's shape

```
top level:   timer ─┬─► Bass ─┬─► mix ──► main output
                    └─► Keys ─┘

inside Bass: transport in ─┬─► clip ─┬─► merge ──► instrument ──► audio out
                           └─► clip ─┘

inside the instrument: MIDI in ──► soundfont node ──► audio out
```

- **A new project** holds three nodes: a timer at 120 beats per minute, a stereo mix
  node with one free input, and the main output, wired mix to output.
- **A track** is a top-level supernode that declares the Track role: one transport
  input, an event merge node, an instrument and one stereo audio output. The timer
  feeds its transport input and its output feeds a mix input. `makeTrack(project,
  name, instrument)` builds it, takes a free mix input or adds one, and writes the
  track's `daw.role = track`, `daw.name` and `daw.order` annotations. A new track's
  order is one more than the highest.
- **An instrument** is a supernode inside a track that declares the Instrument role,
  with one MIDI input and one audio output. The instrument is an argument of
  `makeTrack`: a template that builds it in the track's graph and returns its
  supernode and ports; `makeTrack` declares the role. The skeleton has one,
  `soundFontInstrument`: one soundfont node linked to its file (ADR-0007) at a chosen
  preset.
- **A clip** is one clip node directly inside its track, wired from the transport
  input to a new input of the merge node, and named by its `daw.name` annotation.
  `importClip` takes a parsed MIDI file and a start in beats; the clip holds the
  file's notes in beats, so the file is not needed afterwards, and plays at the
  project's tempo, not the file's.

A template builds what can fail, such as reading the soundfont, apart from the project
and only then adds it, so a failed command leaves the project as it was.

## Units

A beat is a quarter note and a position is kept in beats. A bar exists only in the
views and in what the user types, at four beats to a bar. A position is typed as a
bar, `9`, or as a bar and a beat, `9:3`, both counted from 1; the beat may have a
fraction, `9:2.5`, and lies from 1 to below 5.

## The session and the program

`Session` owns the project and runs one command given as text, returning the text to
print. `daw_cli` is a prompt around it: one command per line, plain text back, ending
with its input (Ctrl+Z then Enter on Windows, Ctrl+D elsewhere). Tests drive the same
session with command text, so the prompt has no test-only command. A command that
fails prints one line starting `error:` and changes nothing.

Words are separated by spaces; double quotes keep spaces in one word, such as a path,
and nothing is escaped, so a Windows path reads as typed.

| Command | What it does |
| --- | --- |
| `new` | Replaces the project with a new one |
| `tempo [bpm]` | Prints the tempo, or sets it, from 1 to 1000 beats per minute |
| `track add <name> <soundfont file> [preset]` | Adds a track playing the soundfont; the preset is `program` or `bank:program`, 0:0 by default |
| `clip import <track> <MIDI file> [position] [name]` | Puts the file's notes on the track as one clip, at bar 1 by default, named after the file by default |
| `tracks` | Lists the tracks |
| `arrangement` | Lists the tempo, the tracks and their clips |
| `bounce <WAV file>` | Writes the song to a WAV file |
| `play` | Plays from the playhead and gives the prompt back at once |
| `stop` | Stops playing; the playhead stays where it stopped |
| `seek <position>` | Moves the playhead, stopped or playing |
| `status` | Prints the playhead as bar and beat, the tempo, and playing or stopped |

A track is named by its name, or by the number the views print. A name that more than
one track has is an error that lists their numbers.

## Views

Views are functions of the graph, its annotations and the timer, asked again on every
call. Tracks are found by asking the graph for top-level supernodes that declare the
Track role, and sorted by each track's own `daw.order`: numbered tracks by number,
then those with no readable number, and equal numbers in the order the nodes were
added. A clip's number is its place in its track by start.

```
daw> tracks
1. Bass: soundfont bass.sf2, preset 0:33, 2 clips
2. Keys: soundfont keys.sf2, preset 0:0, 1 clip
daw> arrangement
tempo 128
1. Bass: soundfont bass.sf2, preset 0:33
   1. riff: bar 1:1 at 0.000 s, 4 bars
   2. riff: bar 9:1 at 15.000 s, 4 bars
2. Keys: soundfont keys.sf2, preset 0:0
   1. chorus: bar 5:3 at 8.438 s, 1.5 bars
```

A soundfont instrument prints its file's name and its preset; any other instrument
prints `instrument`, and a track with none `no instrument`. A clip's start prints as
its bar and beat and the seconds it falls at under the current tempo, to the
millisecond; its length prints in bars. So a clip at bar 9 reads 15 seconds at tempo
128 and 30 at tempo 64, with no clip changed. `daw_tests` holds this layout character
by character.

## Bounce

`bounce <file>` runs the project's own graph as fast as it can and writes a stereo,
16-bit WAV at 48,000 Hz, read block by block from the main output. Nothing is added
to the graph, taken from it or swapped in it, so what is bounced is what plays. The
song runs from beat 0 to the end of the last clip, plus the ring-out rule the web
render uses: up to two seconds more, cut after the last frame where either channel
reaches −80 dBFS. A project with no clips writes an empty WAV with a valid header.

It renders in 512-frame blocks; the bytes do not depend on the block size or on a
sound card. It plays the timer from beat 0 and afterwards stops it and puts it back
where it was. It prints the frames written and, if any samples went beyond full scale
and were clipped, how many. Without exactly one timer and one main output it does not
run and says so. A song too long for a WAV file's 32-bit sizes is refused before it is
rendered.

## Play

`play` runs the project's own graph, unchanged, in step with the sound card, and gives
the prompt back at once; the sound runs on a worker thread. Each turn of the play loop
runs the project's Engine for one block and copies the main output's block into a
private graph of the app's own: a source node that hands on that block, wired into the
existing Windows audio output node. That graph's Engine waits while the device's queue
is full, and so sets the pace. The project graph gains no device node, and the private
graph is never authored, never saved and holds nothing about the project. Play runs at
48,000 Hz in 512-frame blocks.

```
daw> play
playing from bar 1:1
daw> seek 9
at bar 9:1
daw> tempo 140
tempo 140
daw> stop
stopped at bar 10:2.375
daw> status
bar 10:2.375, tempo 140, stopped
```

- Play starts from the timer's position. Stop ends the loop, lets the few blocks
  the device still queued play out (under a tenth of a second) and closes it, so held
  notes fall silent and the playhead stays at the beat last heard: the next `play`
  continues from there. A seek while playing releases held notes and
  plays on from the new beat; a tempo change while playing moves later notes and cuts
  no held note. Both act at the start of the next block (see the timer in
  [node-io.md](node-io.md)).
- **Stop before editing.** While playing, `stop`, `seek`, `tempo`, `status`, `tracks`,
  `arrangement` run, and so will `problems`, `save`, `help` and `quit` once tickets
  08, 09 and 11 add them, since they only read the project. Every other command, a
  mistyped one included, answers `error: stop before editing` and changes nothing:
  one check, in one place, in the session. Editing while playing is the live editing that roadmap map ticket 10
  (prepare on recompile) has to make possible first; it is what lifts this ban.
- Without exactly one timer and one main output, `play` does not start and says so.
- A device failure, or a node failure in the project, stops playback. The prompt has
  nothing to print it with while it waits for a line, so the next command's reply
  begins with `playback stopped:` and the node's failure message.
- Real sound exists on Windows only. Elsewhere `play` answers
  `error: play: there is no sound device`, and everything else works.
- Bounce is refused while playing, and leaves the playhead where it was.

## Verification

`daw_tests` (`tests/test_daw_session.cpp`) drives the session with command text and
builds every soundfont and MIDI file it uses; the repository ships none. It checks the
project's and the track's shape node by node, the views character by character, the
naming and position rules, that each failed command changes nothing at any depth, and
the bounce: the WAV's format, the ring-out, the same bytes at four block sizes, the
graph and the playhead left as they were, the clipped-sample count and an empty
project. Play is tested without a sound card: the tests give the session a device of
their own and step the play loop by hand, one block at a time. Play, Stop and Play
again match a bounce of the same passages sample for sample; a seek while playing
falls silent and plays the new beat as the bounce does; a tempo change lands the next
note on the frame the timer's anchor gives; each command that runs while playing, and
each refusal, is checked, as are a failing device and the worker thread's start and
stop. Real sound is checked by hand (walking-skeleton ticket 12).
`main_output_tests` covers the main output node and its codec.
