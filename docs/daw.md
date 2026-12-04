# The command-line DAW

`daw_cli` is a small DAW driven by typed commands with text views. Its project is
nothing but an authored Modular graph and the annotations on it: the track list, the
arrangement and the sound are all read from that graph each time, and no list of
tracks is kept anywhere beside it. It is the walking skeleton of
[the roadmap](roadmap.md); its spec is `.scratch/walking-skeleton/spec.md`, and the
decisions behind it are [ADR-0005](adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
to [ADR-0008](adr/0008-a-node-reports-its-own-warnings.md).

Status: walking-skeleton tickets 07 (the first song), 08 (Save and Open), 09 (rules
and problems), 10 (Play and Stop) and 11 (the remaining commands and scripts).
[Plugin tracks](#plugin-tracks) are a provisional slice on the draft VST3 branch,
not on `main`.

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
  preset. Builds with plugin hosting add a second, `pluginInstrument`
  ([Plugin tracks](#plugin-tracks)).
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
at `quit` or with its input (Ctrl+Z then Enter on Windows, Ctrl+D elsewhere).
`daw_cli <project file>` opens that project first. Tests drive the same
session with command text, so the prompt has no test-only command. A command that
fails prints one line starting `error:` and changes nothing.

Words are separated by spaces; double quotes keep spaces in one word, such as a path,
and nothing is escaped, so a Windows path reads as typed.

| Command | What it does |
| --- | --- |
| `new` | Replaces the project with a new one |
| `open <file>` | Replaces the project with the one saved in the file |
| `save [file]` | Writes the project to the file, or to the one it was opened from or last saved to |
| `quit` | Ends the program |
| `tempo [bpm]` | Prints the tempo, or sets it, from 1 to 1000 beats per minute |
| `track add <name> <soundfont file> [preset]` | Adds a track playing the soundfont; the preset is `program` or `bank:program`, 0:0 by default |
| `clip import <track> <MIDI file> [position] [name]` | Puts the file's notes on the track as one clip, at bar 1 by default, named after the file by default |
| `tracks` | Lists the tracks |
| `problems` | Lists every violation and node warning, or says there are none |
| `arrangement` | Lists the tempo, the tracks and their clips |
| `track rename <track> <name>` | Changes the track's name annotation; nothing heard changes |
| `track move <track> <place>` | Puts the track at that place, counted from 1, by rewriting every track's `daw.order` to its new place |
| `track remove <track>` | Removes the track's supernode, its wires and every annotation on it or inside it, and frees its mix input |
| `track sound <track> <soundfont file> [preset]` | Links the track's soundfont node to another file or preset; with no preset, the track keeps the one it plays. On a plugin track it puts a soundfont instrument back, at 0:0 by default |
| `track plugin <track> <VST3 plugin>` | Replaces the track's instrument with the VST3 instrument at that path, a bundle folder or a `.vst3` file. Provisional; see [Plugin tracks](#plugin-tracks) |
| `clip move <track> <clip> <position>` | Sets the clip's start; nothing else changes |
| `clip remove <track> <clip>` | Removes the clip node, its wires, the merge input it fed and its annotations |
| `bounce <WAV file>` | Writes the song to a WAV file |
| `play` | Plays from the playhead and gives the prompt back at once |
| `stop` | Stops playing; the playhead stays where it stopped |
| `seek <position>` | Moves the playhead, stopped or playing |
| `status` | Prints the playhead as bar and beat, the tempo, and playing or stopped |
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

`daw_cli --script <file> [project file]` runs each line of the file as a command,
prints what the prompt would print, without the `daw> ` prompt, and exits. Blank lines
and lines whose first character other than spaces and tabs is `#` are skipped. A
failed command does not stop the script. The exit status is 1 when any command failed
and 0 otherwise, also when there are violations, warnings or notices; a script that
cannot be read prints one `error:` line and exits with 1, and other arguments print
the usage, `daw_cli [--script <file>] [project file]`, and exit with 2.

- **With a project file** the project is opened first, as at the prompt, and the
  script runs on it. A project that does not open prints its `error:` line and runs
  no script, so the script's commands never act on a project nobody asked for; the
  exit status is 1.
- **`quit`** ends the script. A script has nobody to answer the unsaved-changes notice,
  so a `quit` that gets it is repeated: the notice prints and the script ends without
  saving. A script that should keep its work says `save` first.
- **`play`** starts playing and the script goes on at once, as the prompt gives itself
  back; a script does not wait for the sound. `seek`, `tempo`, `status` and `stop`
  work while it plays, and an edit answers `error: stop before editing`, as at the
  prompt. When the script ends, at its last line or at `quit`, Play stops and the
  program exits, so a `play` never leaves it running. A script that should be heard
  to the end bounces instead.
- **A UTF-8 byte order mark**, which some editors write at the start of a file, is
  dropped from the first line of a script and of input piped to the prompt.
`Session::failed()` says whether the last command failed, and `runScript` in
`Script.h` is the loop the program runs, so tests run scripts without the program.

## Save, Open and linked files

The project file is an ordinary `MODULAR_GRAPH 3` file
([graph-persistence.md](graph-persistence.md)): the graph part holds every node and
wire, supernodes and their inner graphs included, and the app part holds the
annotations, so a track's role, name and order, a clip's name and the instrument's
role come back with it. The tempo is the timer's own setting; the playhead is where
the user is, not what they authored, and is not saved. `ProjectFile.h` holds
`saveProject` and `openProject`.

- **Linked files.** A soundfont is linked, never held (ADR-0007): the project file
  names it by its path relative to the project file's folder, with forward slashes,
  in the `modular.soundfont-link/1` codec, and holds none of its bytes. Three tracks
  on one soundfont name it three times. An absolute path is never written: where a
  soundfont has no relative path from that folder, such as one on another drive on
  Windows, Save refuses and names the file. The DAW passes only the link codec, so a
  project never holds a soundfont whole.
- **A missing soundfont.** Open reads each linked file once. A project whose file is
  missing or unreadable still opens; Open prints one `warning:` line per such node,
  naming its track and the file relative to the project file
  (`warning: Bass: soundfont: cannot find sounds/bass.sf2`).
  That track bounces as silence and the others sound. The node keeps its link and
  preset, so Save writes them back unchanged and the track sounds again once the file
  is back.
- **`open <file>`** builds the opened project apart from the session's, so a failed
  Open prints one `error:` line and keeps the project as it was. It prints `opened
  <file>` and then the warnings.
- **`save [file]`** writes the whole project, replacing the file only once it is
  encoded. `save` alone writes to the file the project was opened from or last saved
  to, and says so when there is none. It prints `saved <file>`.
- **Unsaved changes.** The session keeps a snapshot of the project, as a save would
  hold it, at each `new`, `open` and `save`. `new`, `open` and `quit` compare against
  it: with unsaved changes they answer once with a `notice:` line, and act when the
  same command comes as the very next line. Any other line between the two disarms
  the notice. A change is anything a save would hold, annotations included; a view,
  a failed command, a tempo set to the tempo it was and the playhead are not changes.

The Windows graph editor refuses a DAW project as it refuses a soundfont graph: it has
no presentation for the timer, the main output or supernodes, so Open names the first
kind it cannot show and keeps the editor's graph.

## Rules and problems

The DAW has four rules. They are app code in `apps/daw/Rules.h`, handed to the
workspace's `checkConstraints()` (`modular/Constraints.h`), which runs them over the
whole project and returns violations naming the nodes concerned; the workspace learns
no DAW word (ADR-0005). A broken rule is only reported: nothing is refused and
nothing is repaired, so a project another tool edited into a broken shape still opens,
shows and plays what its graph plays.

1. **Track shape.** A supernode declaring the Track role has exactly one transport
   event input and exactly one audio output. It is a track only while it has them.
2. **Instrument shape.** A supernode declaring the Instrument role, at any depth, has
   exactly one MIDI event input and exactly one audio output.
3. **One timer, one main output.** The top level holds exactly one of each.
4. **Every clip is in the arrangement and can be heard.** A clip node sits directly
   inside a track, is driven by the timer through the track's transport input, and its
   output leads through the track's output to the main output. One check reports a
   track not driven by the timer or whose output does not reach the main output, a
   clip not wired from its track's transport input or not reaching the track's output,
   and a clip outside any track. Where rule 3 is broken, what would be wired to the
   missing or doubled node is not checked.

Rules 1 and 2 check no other port, so a later input such as automation breaks no role.
Not violations: an empty project, a track with no clips, equal names, equal or missing
order numbers, an unknown `daw.role` value, and a role on a primitive node.

**Three kinds of trouble** stay apart (ADR-0008): a **violation** breaks one of these
rules; a **node warning** is a node saying something about itself while everything
still plays, such as a missing soundfont; a **failure** is a node that cannot go on
while running, which stops a bounce with an `error:` line.

Violations print as `violation:` lines and node warnings as `warning:` lines, each
naming the track concerned by its `daw.name` where there is one:

```
daw> problems
violation: Keys: track: not driven by the timer
violation: clip stray: outside any track
warning: Lead: soundfont: cannot find sounds/lead.sf2
```

They print after Open, after each command that changes the project, and before
Play and bounce; `problems` prints them on request and says `no problems` when there
are none.
A command changes the project when a save would hold something different, so a view,
a failed command or a tempo set to the tempo it was prints none. With violations of
rules 1, 2 and 4, Play and bounce run and play what the graph plays. Without exactly
one timer and one main output they do not run and say why, in their one `error:` line.

The remaining violation texts:

| Rule | Text |
| --- | --- |
| 1 | `track: needs exactly one transport input, has 2` (or `audio output`) |
| 2 | `instrument: needs exactly one MIDI input, has 0` (or `audio output`) |
| 3 | `project: needs exactly one timer, has 2` (or `main output`) |
| 4 | `track: cannot be heard: its output does not reach the main output` |
| 4 | `clip riff: not driven by the track's transport input` |
| 4 | `clip riff: cannot be heard: its output does not reach the track's output` |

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

A soundfont instrument prints its file's name and its preset; a plugin instrument
`plugin` and its file's name (`1. Lead: plugin Synth.vst3, 2 clips`); any other
instrument prints `instrument`, and a track with none `no instrument`. Views are
total: after the tracks, both print one generic line for each top-level node they do not know, so
nothing in the project goes unseen. The timer, the main output and the mix node
feeding it are known; a supernode declaring Track without the track's shape, a clip
outside any track or any other node is not:

```
other: node 7, a supernode named Bass
other: node 12, a clip named stray
other: node 15
```

A clip's start prints as its bar and beat and the seconds it falls at under the current tempo, to the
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
  `arrangement`, `problems`, `help`, `save` and `quit` run, since none changes the
  project. `quit` stops the sound before
  the program ends. Every other command, `new` and `open` included, and a mistyped
  one, answers `error: stop before editing` and changes nothing: one check, in one
  place, in the session. Editing while playing is the live editing that roadmap map
  ticket 10 (prepare on recompile) has to make possible first; it is what lifts this
  ban.
- Without exactly one timer and one main output, `play` does not start and says so.
- A device failure, or a node failure in the project, stops playback. The prompt has
  nothing to print it with while it waits for a line, so the next command's reply
  begins with `playback stopped:` and the node's failure message.
- Real sound exists on Windows only. Elsewhere `play` answers
  `error: play: there is no sound device`, and everything else works.
- Bounce is refused while playing, and leaves the playhead where it was.

## Plugin tracks

Provisional: a slice of ticket 5 in `.scratch/plugin-hosting/research.md`, built on the
draft `Vst3InstrumentNode` branch before the user has ruled on its decisions. Only in
builds with `MODULAR_VST3` on (the `windows` preset); elsewhere `track plugin` answers
`error: track: this build has no plugin hosting`. Nobody has tried a third-party
plugin with it yet: `.scratch/plugin-hosting/try-it.md` is the hand check.

```
daw> track add Lead piano.sf2
added track Lead
daw> track plugin Lead "C:\Program Files\Common Files\VST3\Synth.vst3"
Lead plays plugin Synth.vst3 (Synth)
daw> tracks
1. Lead: plugin Synth.vst3, 0 clips
```

- **What it builds.** `pluginInstrument(file)` (`PluginInstrument.cpp`, the one file
  in `apps/daw/` that names the node) is an Instrument template like the soundfont
  one: a supernode around one `Vst3InstrumentNode`, MIDI in to audio out
  ([node-io.md](node-io.md#vst3instrumentnode)), with the plugin file's whole path in
  a `daw.plugin` annotation on the supernode. `replaceInstrument` (`Edits.h`) swaps a
  track's instrument for what any template builds, wired where the old one was. A
  track still starts from `track add` with a soundfont; `track plugin` then replaces
  its instrument, and `track sound` can put a soundfont back.
- **Failures.** The plugin is loaded before the track changes, so a file that is
  missing, is no library, is no plugin or holds no instrument class prints the node's
  one `error: vst3: ...` line, naming the file by its name alone, and leaves the track
  as it was. Like every edit it is refused while playing.
- **Play and bounce** run the plugin like any node. A plugin's reported latency is
  **not compensated**: its sound arrives that many frames late, in play and bounce
  alike. Block-size invariance holds exactly when the plugin's own output is
  invariant (provisional decision D3).
- **Threads.** Every call to the plugin but `process()` is made on the command
  thread, the one `daw_cli` reads commands on: `track plugin` loads it there, `play`
  builds its Engine (which prepares and activates the plugin) there before starting
  the play thread, and `stop` destroys it there, deactivating the plugin. Only
  `process()` runs on the play thread. A message the processor sends its controller
  when activated arrives, on the command thread. So the DAW does not hit the problem
  the prototype found under `GraphExecution` (`prototype-notes.md`, Q4) and needs no
  change to it. The command thread runs no window message loop, so a plugin that
  relies on one (a timer, an editor) is untested; the DAW opens no editor.
- **Save is refused.** How a saved project names a plugin is the user's open decision
  D1, so `save` on a project with any plugin track prints `error: save: plugin tracks
  cannot be saved yet: Lead` (every such track, by name) and writes nothing. Unsaved
  changes are still noticed: `quit`, `new` and `open` ask first as usual.
- **Not built:** saving and opening plugin tracks, a plugin as a new track's first
  instrument, a plugin's own params, presets or editor, effects, latency compensation,
  and scanning the installed plugins.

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

`daw_plugin_tests` (`tests/test_daw_plugin.cpp`, `MODULAR_VST3` builds only) puts
Modular's own fixture instruments on a track: the views; each kind of failed load
changing nothing; a bounce equal to the fixture's formula sample for sample at three
block sizes, and the latent fixture's 37 frames uncompensated; Play matching it while
`track plugin` waits for Stop; Save refused with the file untouched; `track sound`
putting a soundfont back; and, through a thread probe in the fixture, which thread
each plugin call runs on under a real play thread.

Play is tested without a sound card: the tests give the session a device of their own
and step the play loop by hand, one block at a time. Play, Stop and Play again match a
bounce of the same passages sample for sample; a seek while playing falls silent and
plays the new beat as the bounce does; a tempo change lands the next note on the frame
the timer's anchor gives; each command that runs while playing, and each refusal, is
checked, as are `quit` while playing, a failing device and the worker thread's start
and stop. Real sound is checked by hand (walking-skeleton ticket 12).

`daw_project_tests` (`tests/test_daw_project_file.cpp`) covers Save and Open: a song
saved and reopened prints the same `tracks` and `arrangement` and bounces the same
bytes; with every annotation stripped the bounce is identical byte for byte; the file
names each soundfont by a relative path and holds no bytes of it; `save` alone; a
failed Open; the unsaved-changes notice; a missing soundfont; and, on Windows, a
soundfont with no relative path. `daw_cli_open` (`tests/test_daw_cli_open.cmake`) runs
the real program with a project file as its argument and checks that `quit` ends it.

`daw_rules_tests` (`tests/test_daw_rules.cpp`) breaks each rule in turn through the
plain graph calls, as another tool would, and checks the violation text; checks what
is not a violation; that bounce runs with rules 1, 2 and 4 broken and refuses without
one timer and one main output; when the problems print; the generic view lines; that a
broken project saved to a file opens and lists its violations; the falsifier's second
check, a track deleted through the plain graph calls leaving no trace in any view, also
after save and reopen; and a missing soundfont named relative to the project file. The
workspace's constraint runner is covered in `authoring_tests`. `daw_cli_tests` runs a script on a
project with a violation and a missing soundfont and checks that the problems print
after Open, after a change, on request and before bounce, and that it exits with 0.
