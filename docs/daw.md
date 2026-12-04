# The command-line DAW

`daw_cli` is a small DAW driven by typed commands with text views. Its project is
nothing but an authored Modular graph and the annotations on it: the track list, the
arrangement and the sound are all read from that graph each time, and no list of
tracks is kept anywhere beside it. It is the walking skeleton of
[the roadmap](roadmap.md); its spec is `.scratch/walking-skeleton/spec.md`, and the
decisions behind it are [ADR-0005](adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
to [ADR-0008](adr/0008-a-node-reports-its-own-warnings.md).

Status: walking-skeleton tickets 07 (the first song) and 11 (the remaining commands and
scripts). Saving and opening, the rules and problems, and Play and Stop are tickets 08
to 10.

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
| `track rename <track> <name>` | Changes the track's name annotation; nothing heard changes |
| `track move <track> <place>` | Puts the track at that place, counted from 1, by rewriting every track's `daw.order` to its new place |
| `track remove <track>` | Removes the track's supernode, its wires and every annotation on it or inside it, and frees its mix input |
| `track sound <track> <soundfont file> [preset]` | Links the track's soundfont node to another file or preset; with no preset, the track keeps the one it plays |
| `clip move <track> <clip> <position>` | Sets the clip's start; nothing else changes |
| `clip remove <track> <clip>` | Removes the clip node, its wires, the merge input it fed and its annotations |
| `bounce <WAV file>` | Writes the song to a WAV file |
| `help` | Lists every command, one line each |

A track is named by its name, or by the number the views print. A clip is named the
same way within its track: by its name, or by its number in the arrangement. A name is
looked for first, so a number is used only when nothing has that name. A name that more
than one track, or more than one clip of the track, has is an error that lists their
numbers.

`track remove` frees the mix input the track fed: trailing free inputs of the mix node
go, down to the one input a new project has, and a free input left between wired ones
is taken by the next `track add`. `track sound` repairs a track whose soundfont file
was missing: once the new file is read, the node plays again and its warning goes. It
reads and checks the file before it changes the track, so a file that does not parse
or lacks the preset changes nothing.

### Scripts

`daw_cli --script <file>` runs each line of the file as a command, prints what the
prompt would print, without the `daw> ` prompt, and exits. Blank lines and lines whose
first character other than spaces and tabs is `#` are skipped. A failed command does
not stop the script. The exit status is 1 when any command failed and 0 otherwise,
also when there are violations or warnings; a script that cannot be read prints one
`error:` line and exits with 1, and other arguments print the usage and exit with 2.
`Session::failed()` says whether the last command failed, and `runScript` in
`Script.h` is the loop the program runs, so tests run scripts without the program.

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

## Verification

`daw_tests` (`tests/test_daw_session.cpp`) drives the session with command text and
builds every soundfont and MIDI file it uses; the repository ships none. It checks the
project's and the track's shape node by node, the views character by character, the
naming and position rules, that each failed command changes nothing at any depth, and
the bounce: the WAV's format, the ring-out, the same bytes at four block sizes, the
graph and the playhead left as they were, the clipped-sample count and an empty
project. It also drives each of ticket 11's commands: its effect on the views, the
graph and the bounce (a renamed or moved track bounces the same bytes; a removed clip
bounces as a song that never had it; a removed track leaves nothing in a saved file),
each refusal changing nothing, the naming rules, `help` and scripts.
`daw_cli_tests` (`tests/test_daw_cli.cpp`, native builds only) runs the real program
with a script that builds a song of three tracks and bounces it, and checks the exit
status, the WAV and that the program prints and bounces what the session does.
`main_output_tests` covers the main output node and its codec.
