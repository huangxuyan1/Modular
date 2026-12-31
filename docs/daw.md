# The command-line DAW

`daw_cli` is a small DAW driven by typed commands with text views. Its project is
nothing but an authored Modular graph and the annotations on it: the track list, the
arrangement and the sound are all read from that graph each time, and no list of
tracks is kept anywhere beside it. It began as the walking skeleton of
[the roadmap](roadmap.md) (`.scratch/walking-skeleton/spec.md`) and has grown with the
DAW's window (`.scratch/daw-gui/spec.md`) and with automation and modulation
(`.scratch/automation/spec.md`). The decisions behind it are
[ADR-0005](adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
to [ADR-0008](adr/0008-a-node-reports-its-own-warnings.md) and
[ADR-0010](adr/0010-undo-is-a-journal-the-workspace-keeps.md) to
[ADR-0012](adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md).

Status: walking-skeleton tickets 07 to 11; the DAW GUI's command tickets, from undo and
editing while playing to [the mixer](#the-mixer), the loop and the instrument's level;
and automation tickets 01 ([controls](#controls)), 03
([time signatures](#time-signatures)), 04 ([a clip's controllers](#controllers)), 06
([lanes](#lanes)), 07 and 17 ([modulators](#modulators)), 08
([the tempo lane](#the-tempo-lane)) and 09
([the instrument's controls](#the-instruments-controls)), with ticket 15 their
[demo](#verification).

## Layers

Everything DAW-shaped lives in `apps/daw/` (`modular_daw`, and `daw_cli` around it):
the Track and Instrument roles, the templates that build them, the table of controls,
the lanes and modulators on them, the tempo lane and the bars, the views, bounce and
the session. The words "track" and "clip" are spelled there and nowhere below it: the
kernel and the workspace never learn them, and `kernel_purity` checks both. The nodes
it uses live in `nodes/`: the timer, the loop node and the clip (`TimelineNodes.h`), the event merge
and the mix node (`BasicNodes.h`), the soundfont node, the main output
(`MainOutputNode.h`), the mixer's nodes (`MixerNodes.h`), the nodes of a control's
chain (`ValueNodes.h`), a lane's line node (`LineNode.h`), the LFO and the envelope
follower (`ModulatorNodes.h`) and the controller node (`ControllerNode.h`). See
[node-io.md](node-io.md).

## The project's shape

```
top level:   transport ─┬─► Bass ─┬─► mix ──► main output
                        └─► Keys ─┘
             each track's solo out ──► solo node ──► each track's any solo in

inside the transport: timer ──► loop node ──► transport out

inside Bass: transport in ─┬─► clip ─┬─► merge ─┬─► instrument ──► strip ──► audio out
                           └─► clip ─┤          │    ▲ sustain ... pressure
                         live notes ─┘          └─► controller node ──► (their chains)

inside the instrument: MIDI in ──► soundfont node ──► level gain ──► audio out
                sustain ... pressure ──┘                  ▲
                                                     level source
```

- **A new project** holds three nodes: the transport, a stereo mix node with one free
  input, and the main output, wired mix to output.
- **The transport** is a top-level supernode that declares the transport role
  (`daw.role = transport`) and holds the timer, at 120 beats per minute in a new
  project, and the loop node, wired timer to loop node to its one transport output,
  which feeds every track. The loop of a new project runs from bar 1 to bar 5 and is
  off. `Transport.h` holds the template and the queries; see
  [The transport and the loop](#the-transport-and-the-loop). A project saved before
  the transport supernode has a bare timer at the top level in its place, which is a
  transport too.
- **A track** is a top-level supernode that declares the Track role: one transport
  input, an event merge node, an instrument and one stereo audio output. The transport
  feeds its transport input and its output feeds a mix input. `makeTrack(project,
  name, instrument)` builds it, takes a free mix input or adds one, and writes the
  track's `daw.role = track`, `daw.name` and `daw.order` annotations. A new track's
  order is one more than the highest. A new track holds a [mixer strip](#the-mixer)
  between its instrument and its audio output, and its solo flag goes through the
  solo node.
- **A track's live notes** are a live event node (`LiveEventNode` in
  [node-io.md](node-io.md)) on an input of the merge, beside its clips (the first in a
  track made with them, the last in one given them later): what the
  session sends there between blocks, an [audition](#notes)'s key, reaches the track's
  own instrument through the running Engine. It saves nothing it was sent, so a project
  with live notes saves the same bytes whatever was auditioned. `makeTrack` adds it last,
  so a clip's id is three more than it was before tracks had one. A project saved
  before them opens without them, plays as it did and saves the bytes it was; its first
  `audition` gives every track its live notes (`ensureLiveNotes`) as that line's step of
  undo, as the first mixer command gives a project saved before strips its strips. A
  track without exactly one MIDI merge is left without, and an audition on it says so.
- **An instrument** is a supernode inside a track that declares the Instrument role,
  with one MIDI input and one audio output. The instrument is an argument of
  `makeTrack`: a template that builds it in the track's graph and returns its
  supernode and ports; `makeTrack` declares the role. The DAW has one,
  `soundFontInstrument`: one soundfont node linked to its file (ADR-0007) at a chosen
  preset, then its [level stage](#the-instruments-level), with its seven
  [controls](#the-instruments-controls) on its face, each fed in the track at rest and
  carrying its clips' controller.
- **A clip** is one clip node directly inside its track, wired from the transport
  input to a new input of the merge node, and named by its `daw.name` annotation.
  `importClip` takes a parsed MIDI file and a start in beats; the clip holds the
  file's notes in beats, so the file is not needed afterwards, and plays at the
  project's tempo, not the file's. `addClip` takes the messages and the window
  itself; `clip new`, `clip copy` and `clip split` use it.
- **A clip plays a window of its content**: from its offset into the content, for
  its length, placed at its start (ClipNode in [node-io.md](node-io.md#timernode-and-clipnode)).
  A note that starts before the window is not sounded, and a note still held at the
  window's end is released there. An imported clip's window is its whole file, so a
  project made before windows bounces the same bytes. Trimming moves an edge and
  keeps every message: the content stays where it is on the timeline, so trimming
  back gives the clip back exactly. A copy shares nothing with its source; linked
  clips are out of scope. Clips on one track may overlap.

A template builds what can fail, such as reading the soundfont, apart from the project
and only then adds it. The templates and the edits change the project only through the
workspace's edit calls ([graph-persistence.md](graph-persistence.md#edit-calls-and-the-journal)),
so each command is recorded in the journal (see [Undo and redo](#undo-and-redo)).

## Units

A beat is a quarter note and a position is kept in beats. A bar exists only in the
views and in what the user types, read through the project's
[time signatures](#time-signatures); a new project is in 4/4, four beats to a bar. A
position is typed as a bar, `9`, or as a bar and a beat, `9:3`, both counted from 1.
The beat after the colon is the bar's own beat, the note its signature's denominator
names: a quarter note in 4/4 and 3/4, an eighth in 6/8 and 7/8, a half note in 2/2. So
`9:4` in a bar of 6/8 is its fourth eighth, a beat and a half after the bar line. That
beat may have a fraction of its own, `9:4.5`, halfway through the fourth eighth, and
lies from 1 to below 1 plus the bar's own beats: below 5 in 4/4, below 4 in 3/4, below
7 in 6/8, below 8 in 7/8, below 3 in 2/2, and below 5 in a short bar of 6/8 that holds
4 eighths. Note lengths, a clip's length in bars and the tempo are not positions: a
note's length is in beats, quarter notes, in every signature. A beat past its bar's end
is refused with the bar's own beats:
`error: position: bar 10 holds beats from 1 to below 7: 10:7` in 6/8. Positions print
the same way, to a thousandth of the bar's own beat, or of a beat where the bar's own
beat is longer, so every 32nd note prints exactly and reads back to its beat: a 32nd
note into a bar of 2/2 is `9:1.0625`.

## The session and the program

`Session` owns the project and runs one command given as text, returning the text to
print. `daw_cli` is a prompt around it: one command per line, plain text back, ending
at `quit` or with its input (Ctrl+Z then Enter on Windows, Ctrl+D elsewhere).
`daw_cli <project file>` opens that project first. Tests drive the same
session with command text, so the prompt has no test-only command. A command that
fails prints one line starting `error:` and changes nothing, also when it fails
halfway: its batch is rolled back (see [Undo and redo](#undo-and-redo)).

Words are separated by spaces; double quotes keep spaces in one word, such as a path,
and nothing is escaped, so a Windows path reads as typed.

| Command | What it does |
| --- | --- |
| `new` | Replaces the project with a new one |
| `open <file>` | Replaces the project with the one saved in the file |
| `save [file]` | Writes the project to the file, or to the one it was opened from or last saved to |
| `quit` | Ends the program |
| `tempo [bpm]` | Prints the tempo, or sets it, from 1 to 1000 beats per minute; setting it overrides a tempo lane (see [The tempo lane](#the-tempo-lane)) |
| `loop [<start> <end>] [on\|off]` | Prints the loop, or sets its range from one position up to another and switches it on or off (see [The transport and the loop](#the-transport-and-the-loop)) |
| `signature [<position> <numerator>/<denominator>]` | Prints the time signatures, or sets one from a bar (see [Time signatures](#time-signatures)) |
| `signature move <position> <position>` | Moves the time signature change at a bar to another bar |
| `signature remove <position>` | Removes the time signature change at a bar |
| `track add <name> <soundfont file> [preset]` | Adds a track playing the soundfont; the preset is `program` or `bank:program`, 0:0 by default |
| `track volume <track> <decibels>` | Sets the track's volume, from `-inf`, silence, to 6 dB |
| `track pan <track> <pan>` | Sets the track's pan, from -1, full left, through 0 to 1, full right |
| `track mute <track> [on\|off]` | Mutes the track, or with `off` unmutes it |
| `track solo <track> [on\|off]` | Solos the track, or with `off` takes its solo off |
| `mixer` | Lists every track's volume, pan, mute and solo |
| `controls <track>` | Lists the track's controls and their hand-set values (see [Controls](#controls)) |
| `set <track> <control> <value>` | Moves the track's control by hand, as `track volume` moves its volume |
| `lane add <track> <control>` | Adds a lane to the control, at its hand-set value (see [Lanes](#lanes)) |
| `lane remove <track> <control>` | Removes the control's lane; the control keeps its hand-set value |
| `lane enable <track> <control>`, `lane enable all` | Plays a lane a hand overrode again, or every such lane (see [Override](#override)) |
| `points <track> <control>` | Lists the lane's points by number |
| `point add <track> <control> <position> <value> [straight\|hold\|curve [tension]]` | Adds a point to the lane |
| `point move <track> <control> <points> <position> [value]` | Moves the points together, the first to the position and value |
| `point shape <track> <control> <points> straight\|hold\|curve [tension]` | Sets the shape of the segments leaving the points |
| `point remove <track> <control> <points>` | Removes the points; a lane keeps at least one |
| `lane add\|remove\|enable tempo` | Adds a tempo lane at the tempo, removes it, or plays it again after `tempo` overrode it (see [The tempo lane](#the-tempo-lane)) |
| `points tempo`, `point add\|move\|shape\|remove tempo ...` | Lists and edits the tempo lane's points, each a tempo in beats per minute, as a control lane's |
| `mod add <track> <control> lfo\|follower\|controller <controller>` | Adds an LFO, an envelope follower or a clip's controller to the control, at depth 0 (see [Modulators](#modulators)) |
| `mod remove <track> <control> <modulators>` | Removes the control's modulators and what is on their controls |
| `mod wave <track> <control> <modulator> <wave>` | Sets an LFO's wave: sine, triangle, square, rising-saw or falling-saw |
| `mod length <track> <control> <modulator> <length>` | Sets an LFO's length: 1/8 to 16 beats, straight, dotted (`1/2.`) or triplet (`1/2t`), or milliseconds (`350ms`) |
| `mod phase <track> <control> <modulator> <degrees>` | Sets where an LFO's wave starts, from 0 to 360 degrees |
| `mod attack <track> <control> <modulator> <milliseconds>` | Sets a follower's attack, from 0 to 10000 milliseconds |
| `mod release <track> <control> <modulator> <milliseconds>` | Sets a follower's release, from 0 to 10000 milliseconds |
| `gesture <key> <command>` | Runs the command as one undo step with the others of its key (see [Gestures](#gestures)) |
| `clip import <track> <MIDI file> [position] [name]` | Puts the file's notes on the track as one clip, at bar 1 by default, named after the file by default |
| `tracks` | Lists the tracks |
| `problems` | Lists every violation and node warning, or says there are none |
| `view` | Prints the view data, everything the views show, in one stable form (see [View data](#view-data)) |
| `arrangement` | Lists the tempo, the tracks and their clips |
| `track rename <track> <name>` | Changes the track's name annotation; nothing heard changes |
| `track move <track> <place>` | Puts the track at that place, counted from 1, by rewriting every track's `daw.order` to its new place |
| `track remove <track>` | Removes the track's supernode, its wires and every annotation on it or inside it, and frees its mix input |
| `track sound <track> <soundfont file> [preset]` | Links the track's soundfont node to another file or preset, and sets the instrument's [level](#the-instruments-level) for it; with no preset, the track keeps the one it plays |
| `clip new <track> <position> [bars] [name]` | Adds an empty clip, 4 bars long and named `clip` by default; bars may have a fraction, up to 1000000, and are counted through the time signatures |
| `clip move <track> <clip> <position>` | Sets the clip's start; its window and notes move with it |
| `clip rename <track> <clip> <name>` | Changes the clip's name annotation; nothing heard changes |
| `clip copy <track> <clip> <position> [to track]` | Adds a copy of the clip, its whole content, window and name, at the position, on its own track or the one named |
| `clip split <track> <clip> <position>` | Cuts the clip in two at a position inside it: a copy plays from there to the end and the clip itself now ends there |
| `clip trim <track> <clip> start\|end <position>` | Moves the window's start or end edge to the position and keeps every message |
| `clip remove <track> <clip> [<track> <clip>]...` | Removes each clip node, its wires, the merge input it fed and its annotations, as one step of undo; every clip is named as before the command, and one named twice is refused |
| `notes <track> <clip>` | Lists the clip's notes by number and counts its other messages (see [Notes](#notes)) |
| `note add <track> <clip> <position> <beats> <key> [velocity] [channel]` | Adds a note, velocity 100 and channel 1 by default |
| `note move <track> <clip> <notes> <position> [key]` | Moves the notes together: the first to the position and, if given, the key |
| `note resize <track> <clip> <notes> [+\|-]<beats>` | Sets each note's length, or changes it by the beats after `+` or `-` |
| `note velocity <track> <clip> <notes> <velocity>` | Sets each note's velocity |
| `note remove <track> <clip> <notes>` | Removes the notes |
| `controllers <track> <clip> [controller]` | Lists the clip's controller messages by number, or one controller's (see [Controllers](#controllers)) |
| `controller add <track> <clip> <controller> <position> <value> [<position> <value>]...` | Adds the controller's messages on channel 1, as one step of undo |
| `controller move <track> <clip> <controller> <messages> <position> [value]` | Moves the messages together: the first to the position and, if given, the value |
| `controller remove <track> <clip> <controller> <messages>` | Removes the messages |
| `audition <track> <key> [velocity]` | Sounds the key on the track's instrument; changes nothing |
| `bounce <WAV file>` | Writes the song to a WAV file |
| `play` | Plays from the playhead and gives the prompt back at once |
| `stop` | Stops playing; the playhead stays where it stopped |
| `seek <position>` | Moves the playhead, stopped or playing |
| `status` | Prints the playhead as bar and beat, the tempo, and playing or stopped |
| `device [always-on on\|off]` | Prints the sound device's setting and whether it is open, or sets it (see [The sound device](#the-sound-device)) |
| `undo` | Takes back the last command that changed the project, and prints it |
| `redo` | Makes the last command undone again, and prints it |
| `help` | Lists every command, one line each |

A track is named by its id, its name, or the number the views print. A clip is named
the same way within its track: by its id, its name, or its number in the arrangement.
An **id** is the node id the graph minted, written with a leading `#`: `#7` is the track
whose supernode is node 7 at the top level, and a clip's id is its node's id inside its
track's graph, so `clip move #7 #171 3` names clip 171 of track 7. The views print both.
An id never shifts when other tracks or clips are added, renamed, moved or removed, and
it survives save and open; a removed node's id is never minted again, except that an
undo also takes back the ids its command minted (see [Undo and redo](#undo-and-redo)).
A word of the id
form, `#` and digits only, is always read as an id, and one that names no track, or no
clip of the track, is an error that changes nothing: `error: track: no track #99`. A
name of that form is refused by `track add`, `track rename`, `clip import`, `clip new`
and `clip rename`, so an id
always means an id; `#1-bass` is a name. Otherwise a name is looked for first, so a
number is used only when nothing has that name. A name that more than one track, or
more than one clip of the track, has is an error that lists their numbers.

Ids come from a counter each graph keeps, so the same commands on a new project mint
the same ids, and a script that names ids replays exactly.

### Clip editing

A clip's window is edited by position, as everything else is typed. The start edge
goes no earlier than where the clip's content begins, and stays before the end; the
end edge stays after the start and may go past the content's last message, which
plays silence. A split must fall inside the clip, after its start and before its end:
both halves keep the whole content and each plays its own side, so the two sound as
the one did, except that a note crossing the split ends there. Each refusal says
where the edges may go and changes nothing:

```
daw> clip trim Bass 2 start 8
error: clip: the start edge must be from 9:1, where its content begins, and before 13:1: 8
daw> clip split Bass 1 3
split clip riff on Bass at 3:1
daw> clip trim Bass 1 start 2
trimmed clip riff on Bass: 2:1 to 3:1
daw> clip copy Bass 3 13 Keys
copied clip riff on Bass to Keys at 13:1
```

A copy, and each half of a split, is named as its source is. Trimming an edge to
where it is, or renaming a clip to its own name, changes nothing and is no step of
undo.

`track remove` frees the mix input the track fed: trailing free inputs of the mix node
go, down to the one input a new project has, and a free input left between wired ones
is taken by the next `track add`. `track sound` puts a new soundfont node, with the
old one's voice limit, on the old one's wires inside the instrument, so it also
repairs a track whose soundfont file was missing: the new node plays and the warning
goes. The new node has control inputs; an instrument made before them gains its
[controls](#the-instruments-controls) there, each carrying its clips' controller. The old node leaves with what it had loaded, so `undo` gives it back without
reading its file. A file that does not parse or lacks the preset fails the command
after the old node is out, and the rollback puts it back.

### Notes

A **note** is a start, a length, a key, a velocity and a channel. A clip keeps MIDI
messages at beats of its content, and its notes are read from them each time
(`Notes.h`): a note-on is paired with the next note-off of its channel and key, the
oldest note-on first when several of one key wait, as a soundfont plays them; a
note-on with no note-off ends at the end of the content, which is its last message or
the window's end, whichever is later. Every other message, a pedal, a pitch bend or a
note-off that ends nothing, is counted, kept where it is and never touched by a note
command. A note has no id: `notes` numbers a clip's notes by start, then key, and the
note commands name them by those numbers, one (`3`), several (`1,4`), a range (`2-5`)
or a mix (`1,3-5`).

```
daw> notes Bass riff
1. bar 9:1, 1 beat, key 60, velocity 100, channel 1
2. bar 9:1, 1.5 beats, key 64, velocity 90, channel 1
3. bar 9:3, 0.5 beats, key 67, velocity 80, channel 2
4. bar 9:4, 1 beat, key 72, velocity 70, channel 1, not heard
4 other messages
daw> note move Bass riff 1,2 9:2 62
moved 2 notes of riff on Bass to 9:2, key 62
daw> note resize Bass riff 3 +0.5
resized note 3 of riff on Bass
```

- A note's place prints as its bar and beat on the timeline and is typed so; it is
  kept relative to the clip's content and must not start before the content begins.
  A length is in beats, more than 0, with a fraction if wanted. Key 0 to 127,
  velocity 1 to 127, channel 1 to 16, with 1 the default.
- A note that does not start inside the clip's window is listed with `not heard`;
  it is kept and comes back when the window is trimmed over it.
- `note move` moves the first named note, by number, to the position and key, and
  the others with it, each keeping its distance in time and key. `note resize` keeps
  each start; `note velocity` changes only the note-on's velocity, in place.
- An edited note is written as a note-on and a note-off: one that had no note-off gains
  one, and a moved note keeps its own messages' other bytes. A new note-on goes after
  the messages at its beat and a new note-off before them, so a note ending where
  another of its key begins stays apart from it.
- **The content grows.** A note that comes to end past the content's end extends the
  content. The window follows only when it ended at the content's end, as an imported
  clip's and an empty clip's do; a window trimmed short of its content stays where it
  ends.
- Each command checks everything before it changes the clip, and a refusal (a number
  that names no note, a key, velocity, channel or length out of range, a note before
  the content) changes nothing. A note command that changes nothing, such as a velocity
  a note already has, is no step of undo.

**Audition.** `audition <track> <key> [velocity]` sounds one key on the track's
instrument, for the piano roll's keyboard, and changes nothing: it is no batch, no step
of undo and no change a save would hold, and it runs stopped or playing. The one
exception is the first audition in a project saved before tracks had
[live notes](#the-projects-shape), which gives every track its live notes as its own
step of undo; an `undo` of it while the key is held releases the key. The key goes
through the project's own Engine (`Audition.h`), which runs whenever the sound device is
open (see [The sound device](#the-sound-device)): the session sends its note-on, on
channel 1, into the track's [live notes](#the-projects-shape) between two blocks, and its
note-off half a second later, a beat at 120 beats per minute. So it is heard as the track
plays it, through whatever instrument the track has, its controls as they are, and its
mixer strip: volume, pan and mute. A key on a muted track is not heard. Stopped, the
first audition opens the device if it is closed and starts the Engine. A new key on a
track releases the one that track still holds, where the new one begins; keys on other
tracks go on. A key is held for its half second and rings out as the instrument rings.
It sounds while commands run, for as long as they allow: an edit elsewhere carries the
instrument over and the key with it, while removing the track, `track sound`, or `new`,
`open` and `bounce`, which release the Engine, end it, and Stop releases it, as it
releases every note.
The key is heard after what the device has queued: under three blocks stopped, so about
40 ms from the command, and Play's queue while playing, about 100 ms. A bounce hears
nothing of it. A track without live notes answers
`error: audition: <track>: the track has no live notes`; without a sound device it
answers `error: audition: there is no sound device`.

### Controllers

A clip keeps its **controllers** as the MIDI messages they are, beside its notes
(`Controllers.h`): a sustain pedal, a mod wheel, a pitch bend. A controller is named as
the controller node names it: `cc0` to `cc127` for a control change by its number,
`pitch-bend` and `pressure` (channel pressure). Its values are 0 to 127, and -8192 to
8191 for the pitch bend, 0 being its centre. `controllers` lists a clip's messages, each
controller with its count and then its messages, numbered by beat as notes are, in the
order cc0 to cc127, `pitch-bend`, `pressure`; named, one controller alone. The controller
commands name messages by those numbers, as the note commands name notes.

```
daw> controllers Keys 1
cc1: 2 messages
   1. bar 5:1.5, value 20, channel 1
   2. bar 5:3, value 90, channel 1
cc64: 2 messages
   1. bar 5:1, value 127, channel 1
   2. bar 5:2.5, value 0, channel 1
pitch-bend: 1 message
   1. bar 5:2, value -1000, channel 2
daw> controller add Keys 1 cc64 5:3 127 5:4.5 0
added 2 cc64 messages to played on Keys
daw> controller move Keys 1 cc1 1,2 5:2 30
moved 2 cc1 messages of played on Keys to 5:2, value 30
daw> controllers Keys 1 cc7
cc7: no messages
```

- A message's place prints as its bar and beat on the timeline and is typed as `note
  add` types a note's: kept relative to the clip's content, never before the content
  begins. A message outside the clip's window, before its start or past its end, is
  listed with `not heard`; one on the window's end is sent there and is heard. Of those
  before the start, the last of each controller and channel is in force at the clip's
  start, where the clip sends it (see the chase below), and is listed with `heard at
  the clip's start`.
- `controller add` writes each message on channel 1, after the messages already on its
  beat, in the order typed. One add may carry several messages, so a pedal block, its
  press and its release, is one step of undo.
- `controller move` moves the first named message, by number, to the position and, if
  given, the value, and the others with it, each keeping its distance in time and value
  and its own channel. A move that leaves every message where it is, with its value,
  changes nothing and is no step of undo.
- A message that comes to lie past the content's end extends the content, and the
  window follows when it ended there, as for a note.
- Each command checks everything before it changes the clip; a refusal (a word that
  names no controller, a value out of range, a number that names no message of the
  controller, a position before the content) changes nothing.
- The notes view, `notes`, still counts every controller message among the other
  messages, so its layout does not change, and no note command touches one.
- Every controller is kept and saved with the clip. A soundfont track hears them
  through its instrument's controls, each carrying its controller
  ([The instrument's controls](#the-instruments-controls)), so the pedal holds notes
  and the mod wheel, the volume, the pan, the expression, the pitch bend and the
  pressure are heard. A soundfont track made before control inputs ignores the
  controllers in its clips, as before, until `track sound` runs on it.

**The chase.** A clip that starts playing from a beat inside its window, at Play, a
seek or a loop's wrap, first sends, on that frame and before its notes, the last message
of each controller and channel its content sets before the beat (see
[ClipNode](node-io.md#clipnode)). So a passage reached by a jump hears the pedal and the
controllers its clip set before it, as when the song plays through. A controller is a
value, so the content before the window counts too: a clip trimmed at its start keeps
what was set before it in force at its start, and so does the second half of a `clip
split`, a copy trimmed at the cut, which inherits a pedal held across the cut. Such a
clip sends those values on reaching its start as well,
whether the song plays into it or jumps there, so a seek or a loop inside it hears the
pedal down. A clip whose window has ended sends nothing. A clip with nothing set before
its window, played from its start, sends only its own messages. The controller node
puts every controller
back to rest at that frame before the chase, so a passage heard after a jump hears what
its clips set before it, and nothing an earlier play left.

### Undo and redo

Each command that changes the project is one batch of the workspace's journal
([ADR-0010](adr/0010-undo-is-a-journal-the-workspace-keeps.md)), labelled with the
line as typed, without the spaces around it. `undo` plays the newest batch backwards
and `redo` plays the newest undone one forwards, each printing one line with the
label, or saying there is nothing:

```
daw> track remove Bass
removed track Bass
daw> undo
undid track remove Bass
daw> redo
redid track remove Bass
daw> redo
nothing to redo
```

- **What is a step.** Every command but `new`, `open`, `save`, `quit`, `undo`,
  `redo` and `audition` runs inside a batch; one that changes nothing a save would hold makes no
  step, so views, a failed command, a tempo set to the tempo it was, `seek` and Play
  are not undone and drop nothing that could be redone. Any other command does drop it.
- **What comes back.** A removed track or clip returns as the same node, with its ids,
  its clips, its name and place and its loaded soundfont, which is not read again; the
  views, the saved bytes and the bounce are those from before the command, and after
  `redo` those from after it. A graph's id counter goes back with an undo, so ids a
  command minted are minted again by the next command once it is undone. The playhead
  stays where it is.
- **A failed command** rolls its batch back, so even one that fails halfway, such as a
  `track sound` whose file lacks the preset once the old node is out, leaves the project
  and the journal as they were.
- **The journal lives for the session.** `new` and `open` start with an empty one, and
  it is never saved. Undoing back to the state of the last `new`, `open` or `save`
  reads as saved: the unsaved-changes notice does not fire.
- After `undo` and `redo` the violations and node warnings print, as after any change.

### Gestures

A continuous control, such as a fader dragged in the window, sends a command each time
it moves, so it is heard while it moves. `gesture <key> <command>` runs the command with
`key` as its batch's merge key: a batch committed with the same key as the one just
before it joins that one, so the whole run is one step of undo, labelled with its last
command. The key is letters, digits, `.`, `-` and `_`; a client gives each gesture a
key of its own, since nothing else ends a run. The label is the command without the
`gesture <key>` before it. `new`, `open`, `save`, `quit`, `undo`, `redo` and another
`gesture` are not commands a gesture can carry.

```
daw> gesture fader-7 track volume Keys -1
Keys volume -1 dB
daw> gesture fader-7 track volume Keys -3.5
Keys volume -3.5 dB
daw> undo
undid track volume Keys -3.5
daw> mixer
1. #7 Bass: volume 0 dB, pan 0, mute off, solo off
2. #12 Keys: volume 0 dB, pan 0, mute off, solo off
```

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
  back; a script does not wait for the sound. Every command but `new`, `open` and
  `bounce` works while it plays, as at the prompt. When the script ends, at its last line or at `quit`, Play stops and the
  program exits, so a `play` never leaves it running. A script that should be heard
  to the end bounces instead.
- **A UTF-8 byte order mark**, which some editors write at the start of a file, is
  dropped from the first line of a script and of input piped to the prompt.
- **A window's console log** is a script: the lines [`daw_gui`](daw-gui.md) sent, one
  to a line, as its **Copy lines** button copies them, rebuild on a new project the same project file and the same bounce, on
  the machine where the files they name are.
`Session::failed()` says whether the last command failed, and `runScript` in
`Script.h` is the loop the program runs, so tests run scripts without the program.

## The mixer

Every track has a **strip** between its instrument and its audio output, made of the
small nodes of `MixerNodes.h` ([node-io.md](node-io.md)) on value wires, and built by
`Mixer.h`:

```
instrument ──► volume gain ──► pan ──► gate gain ──► level meter ──► audio out
                   ▲            ▲          ▲
            volume source   pan source   mute-solo gate ◄── mute source
                                           ▲       ▲
                  solo source ─────────────┘       └──── any solo in
                       └──► solo out
```

- **Values.** Each control's number comes down a value wire from a value source (a
  `ConstFloatNode`) inside the track. A lane or a modulator puts the control's chain
  between the two (see [Controls](#controls)). The volume source holds the gain the
  volume gain multiplies by, 1 for 0 dB and 0 for silence, or decibels once its control
  has a chain; the pan source the balance;
  the mute and solo sources 1 or 0. They are node settings, saved by the nodes'
  codecs, so the mix is part of the project and survives Save and Open; nothing
  annotates the strip, and it is found by its chain of wires alone, read upstream from
  the track's audio output. Volume, pan and mute are [controls](#controls): the strip
  is found by its gains, pan node, gate and meter and its solo source, whatever feeds
  the three controls' inputs, a value source or a control's chain, and they are read
  and set as controls.
- **Solo is in the graph.** Each strip's solo source also feeds a value output on the
  track's face, `solo`, wired into one input of the top-level **solo node** (an
  `AnySetNode`), which says whether any track is soloed; its output comes back into
  every track's `any solo` input and on to its gate. A track sounds when it is not
  muted and either nothing is soloed or it is, so solo silences the others without
  changing their mute settings. `track add` adds the solo node with the first strip
  and an input for each strip after it; `track remove` takes the track's input off it,
  and the solo node itself once it has no wire left.
- **The track rule** still checks only the transport input and the audio output, so
  the two value ports break no role.
- **What is typed.** `track volume` takes decibels up to 6, or `-inf` for silence;
  `track pan` a number from -1, full left, to 1, full right, centre 0; `track mute` and
  `track solo` `on`, the default, or `off`. A volume and a pan are read through their
  rows of the [control table](#controls), as `set` reads them, so both commands take
  the same numbers, `-1e1` among them; the mixer's refusal also names what pan's ends
  mean, `pan: must be from -1, full left, to 1, full right: 2`, where `set` says
  `pan: must be from -1 to 1: 2`. A volume of 0 dB, a centred pan and the gate
  open pass the sound through bit for bit, so a strip at its defaults changes nothing
  heard. A volume or pan change is smoothed over 5 ms by the gain and pan nodes, and a
  mute is a 5 ms fade; a bounce starts at its values with no ramp.
- **A value change** is one batch and sets its value source's setting, and for a
  control with a chain its select's switch too: no node, wire or port changes, so it
  needs no compile. A value it already has is no step of undo.
  While playing it is set between two blocks and heard from the next one, through the
  5 ms ramp (see [Editing while playing](#editing-while-playing)).
- **`mixer`** prints every strip, and the [view data](#view-data) carries the four
  values per track:

```
daw> mixer
1. #7 Bass: volume -6 dB, pan 0, mute off, solo off
2. #12 Keys: volume -inf dB, pan -0.5, mute on, solo on
```

- **A project saved before strips** has tracks with none. It opens, plays and bounces
  the bytes it did; the views show such a track's defaults. The first mixer command on
  any track gives every track without a strip one, in that command's batch, so solo
  reaches every track and one `undo` takes the strips back with the command. A track
  whose stereo output is not fed by exactly one wire has nothing a strip could follow:
  it is left without one, and a mixer command naming it says
  `error: track: it has no mixer strip`.

### The instrument's level

A General MIDI soundfont keeps headroom for 16 channels in one synth: FluidR3's piano
plays middle C at velocity 100 near -23 dBFS, and SGM's near -35. A DAW track is one
instrument with its own fader, so every soundfont instrument holds a **level stage**
after its soundfont node: a gain node whose gain comes down a value wire from a value
source inside the instrument, as a strip's volume does. The soundfont node itself is
unchanged; level is a gain node's job.

- **Its value** is set when the sound is chosen, by `track add` and `track sound`, from
  the chosen preset, so that the preset's loudest note at velocity 127 peaks near
  -6 dBFS (`InstrumentLevel.h`). It is computed from the preset's zones, never by
  rendering: for each key, each zone it plays at velocity 127 adds its sample's peak,
  over the points the zone plays, times the gain a note-on of the soundfont node gives
  it, from its `initialAttenuation` and the default modulators (CC7 held at 100, the
  velocity at 127), its resonance and its pan's share of each side. The loudest side
  of the loudest key decides. The level is rounded to a tenth of a decibel, so the
  maths library's last place, which differs between builds, all but never changes
  it, and it raises a preset 40 dB at most, so near-silent samples are not raised
  into noise; a preset that sounds nothing stays at 0 dB. It reads every sample the
  preset plays once, a few milliseconds for a General MIDI preset, before the project
  changes. Middle C at velocity 100 then plays at -10.6 dBFS on FluidR3 and -11.4 on
  SGM.
- **The fader** still runs from silence to +6 dB, and its 0 dB is the instrument's
  level. Nothing names the level in the views; it is the stage's setting, saved with
  the project.
- **An audition** plays through the track's own instrument, its level stage
  included, so a key sounds as the track plays it.
- **Found by its wires**: the gain node the soundfont node alone feeds, which feeds the
  instrument's audio output, with a value source on its gain input. The rules check
  only the instrument's ports, so the stage breaks none.
- **A project saved before level stages** has instruments without one: the soundfont
  node feeds the audio output directly. Such an instrument opens, plays and bounces as
  it did, and its audition is as quiet as it is; no problem is listed and the views
  show nothing new. `track sound` on it gives it a stage at its new preset's level
  (`addLevelStage`), in that command's batch, so `undo` takes the stage back with the
  sound. An instrument of any other shape is left without one.
- **No limiter.** Several loud tracks at once can pass full scale; the bounce says
  how many samples it clipped, and the faders bring it back.

## Controls

A **control** is a value input the DAW lets a user move by hand, automate with a
[lane](#lanes) and modulate with [modulators](#modulators): a track's volume, pan and
mute, its soundfont instrument's sustain pedal and six controllers, and the depths and
rates of their modulators. The kernel and the workspace see a
value input; the word is the DAW's. One table in `apps/daw/Controls.h` declares each
control once: its name in commands, how its input is found (by node types, wires and
ports, never by an annotation), its units, its range and, for a track's pan, what its
ends mean, its resting value, whether it is a flag, and the unit node it needs, if
any. `controls`, `set`, the mixer commands and the views work from the table, and
nothing else in the DAW knows a control by kind.

| Control | Name | Units and range | Resting value | Its input | Unit node |
| --- | --- | --- | --- | --- | --- |
| A track's volume | `volume` | decibels, `-inf` to 6 | 0 | the strip's volume gain, `gain` | decibels to gain |
| A track's pan | `pan` | -1, full left, to 1 | 0 | the strip's pan node, `pan` | none |
| A track's mute | `mute` | a flag, `off` or `on` | `off` | the strip's mute-solo gate, `mute` | none |
| The soundfont's sustain pedal | `instrument.sustain` | a flag | `off` | the instrument's `sustain` | none |
| The soundfont's mod wheel (CC1) | `instrument.mod-wheel` | 0 to 127 | 0 | the instrument's `mod-wheel` | none |
| The soundfont's volume (CC7) | `instrument.volume` | 0 to 127 | 100 | the instrument's `volume` | none |
| The soundfont's pan (CC10) | `instrument.pan` | 0 to 127 | 64 | the instrument's `pan` | none |
| The soundfont's expression (CC11) | `instrument.expression` | 0 to 127 | 127 | the instrument's `expression` | none |
| The soundfont's pitch bend | `instrument.pitch-bend` | -8192 to 8191 | 0 | the instrument's `pitch-bend` | none |
| The soundfont's channel pressure | `instrument.pressure` | 0 to 127 | 0 | the instrument's `pressure` | none |
| A modulator's depth | `<control>.mod<n>.depth` | the modulated control's units, any finite number | 0 | the modulator's `depth` | none |
| An LFO's rate | `<control>.mod<n>.rate` | cycles in each of the LFO's lengths (`per length`), 1/64 to 16 | 1 | the LFO's `rate` | none |

The last two rows are not in the code's table: a modulator's controls are read through
their modulator (see [Modulators](#modulators)).

Solo is not a control: the DAW keeps it out of automation as a listening switch.

```
daw> controls Keys
volume: -6 dB, lane on with 2 points, modulators none
pan: 0, lane none, modulators none
mute: off, lane none, modulators none
...
daw> set Keys volume -9
Keys volume -9 dB
daw> controls Keys
volume: -9 dB, lane overridden with 2 points, modulators none
pan: 0, lane none, modulators none
mute: off, lane none, modulators none
...
```

The `...` here and below stands for the
[instrument's controls](#the-instruments-controls), which follow on a soundfont track.

- **`controls <track>`** lists the track's controls in the table's order, each with its
  hand-set value, its lane and its modulators, and each followed by its modulators'
  controls, and theirs, depth first. Its lane is `lane none`, `lane on with 2 points`,
  or `lane overridden with 2 points` while a hand overrides it (see [Lanes](#lanes)).
  A track made before strips lists its strip's controls at their resting values, as
  the mixer view shows them. A track whose instrument has no control inputs, as a
  soundfont track made before them, lists only its strip's controls and its
  modulators'.
- **`set <track> <control> <value>`** moves the control by hand. It takes what the
  control's range allows: decibels up to 6 or `-inf` for a volume, -1 to 1 for a pan,
  `on` or `off` for a flag. It refuses anything else, saying what it takes, and a
  control the track does not have, and changes nothing. On a track without a strip it
  gives every track without one a strip, as the mixer commands do, in the command's
  one step of undo.
  It moves a modulator's depth or rate as it moves any control: `set Keys
  pan.mod1.depth 0.5`. A depth takes any finite number a float holds, and an LFO's
  rate 1/64 to 16 cycles in each of its lengths.
  It replies with what the control now holds, as `track volume` does. `track volume`,
  `track pan` and `track mute` move the same controls the same way, and `set` lines
  under one `gesture` key are one step of undo. Moving a control that has a lane
  overrides the lane (see [Override](#override)).
- **The wire into a control.** Moved by hand only, a control is wired as before: its
  value source feeds its input. Its **chain** puts three small nodes between them
  ([node-io.md](node-io.md#value-nodes)):

  ```
  hand-set value ──► select ──► sum ──► [unit node] ──► control input
  transport ──► lane ─▲         ▲
                             modulators
  ```

  The select's switch picks the hand-set value until a lane is wired to its second
  input, and the sum has the base as its one input, so a chain with neither passes the
  hand-set value bit for bit. Volume's unit node turns decibels into the factor its
  gain multiplies by, held at +6 dB. `buildChain` in `Controls.h` builds a control's
  chain in one go, as one structural edit inside the caller's batch: value source,
  select, sum, the unit node where the table names one, then the input. Building
  volume's chain sets its value source, which holds a factor before, to the same level
  in decibels: the number of decibels whose factor is that factor exactly, the shortest
  such number, so nothing heard changes. Every level typed into this DAW has one. A
  factor that no float number of decibels makes, which only a level that is not a
  float, typed into a DAW before controls, can have, and then only some quieter than
  -8 dB, takes the nearest, a change of at most one float rounding of the factor.
  `lane add` and `mod add` build a control's chain when it has none, and so does a
  soundfont track as it is built, for each of its instrument's controls.
- **Read the same either way.** `controls`, `set`, the mixer commands and the views read
  a control the same with a chain as without one, and moving a chained control sets
  its value source and its select's switch to the hand-set value in one batch, a value
  change. A volume is kept as a float number of decibels, and its factor is what the
  decibels-to-gain node makes of it, with or without a chain. Both shapes are found by
  node types and wires, so a project with every annotation stripped finds its chains
  and bounces the same bytes.
- **A control the DAW cannot read**, because another tool rewired its input into a
  shape the table does not know, or fed its select's second input with anything but
  one lane that feeds nothing else, lists as `volume: unknown`, and its view record's value is `none`. `set`,
  the mixer command and the lane and point commands on it are refused with the reason
  and change nothing: `error: control: Keys volume is wired in a way the DAW cannot
  read`. The mixer view shows such a control at its resting value. A chain whose sum is fed by anything
  but its base and its modulators is such a shape too.

### The instrument's controls

Status: automation ticket 09 (`.scratch/automation/issues/09-controllers-reach-the-instrument.md`).

A soundfont instrument shows the soundfont node's seven
[control inputs](node-io.md#control-inputs) on its face, as value inputs named as the
node names them, `sustain` to `pressure`, each wired inside to the node
(`apps/daw/InstrumentControls.h`). They are the table's `instrument.` rows. The
Instrument role checks only the MIDI input and the audio output, so they break no role.
A control finds its input by the port's name on the face of the instrument the track's
MIDI merge feeds, by wires alone, so a project with every annotation stripped lists
them as before.

```
daw> controls Keys
volume: 0 dB, lane none, modulators none
pan: 0, lane none, modulators none
mute: off, lane none, modulators none
instrument.sustain: off, lane none, modulators mod1 controller cc64
instrument.sustain.mod1.depth: 1, lane none, modulators none
instrument.mod-wheel: 0, lane none, modulators mod1 controller cc1
instrument.mod-wheel.mod1.depth: 127, lane none, modulators none
...
instrument.pitch-bend: 0, lane none, modulators mod1 controller pitch-bend
instrument.pitch-bend.mod1.depth: 8192, lane none, modulators none
instrument.pressure: 0, lane none, modulators mod1 controller pressure
instrument.pressure.mod1.depth: 127, lane none, modulators none
```

- **Built with its controllers.** `track add` builds a soundfont track whose seven
  controls each carry a [controller modulation](#modulators) at the depth that passes
  the clip's controller through exactly: `cc64` onto `instrument.sustain` at depth 1,
  and `cc1`, `cc7`, `cc10`, `cc11`, `pitch-bend` and `pressure` onto the mod wheel, the
  volume, the pan, the expression, the pitch bend and the pressure at their span, 127,
  or 8192 for the pitch bend. A controller's signal is its value less its resting value
  as a share of its span, so with each control at its resting value the sum gives back
  the controller's value exactly, and the instrument hears the clip's controllers as
  MIDI means them: the pedal holds notes, and a bend or a swell moves notes already
  sounding. With no controller in the clips, each control rests and the instrument
  renders what a soundfont node without control inputs renders, bit for bit.
- **One way in.** The soundfont node ignores controllers in its MIDI, so a clip's
  controller reaches it only through the controller node, the control's sum and its
  input, the way a lane takes: a controller in a clip and the same values on a lane,
  its modulation removed, bounce the same bytes.
- **Moving them.** `set Keys instrument.volume 80` moves one by hand, and the clip's
  controller then moves it around that value; a lane replaces the hand-set value, as
  on any control. `mod remove Keys instrument.volume 1` takes its controller off, and
  the control keeps its hand-set value. Every lane, modulator and `set` command works on
  them as on a strip's controls.
- **A follower is refused** on each of them, and on the depths and rates of their
  modulators, since their wires lead into the instrument it would hear: `error: mod: a
  follower hears Keys's instrument, which instrument.sustain feeds`.
- **Older soundfont tracks** keep their soundfont node without control inputs, list
  none of the seven and ignore the controllers in their clips, so a project saved
  before this work bounces the bytes it did. `track sound` gives such a track a node
  with control inputs, the seven inputs on its instrument's face, each fed at rest, and
  each carrying its controller, in its one step of undo, as the level stage arrived:
  from then on it hears its clips' pedal and controllers. A track that has its controls
  keeps them through `track sound`, with whatever was done to them.

## Lanes

A **lane** is one automation of one control of a track, as the user draws it: points
along the timeline in beats, each with a value in the control's units and the shape of
the segment that leaves it. It belongs to its track and runs the whole song. Every
control `controls` lists takes a lane the same way, a modulator's depth and rate
included ([Modulators](#modulators)), and nothing knows a control by kind beyond the
table. In the graph a lane is one line node
([node-io.md](node-io.md#the-line-node)) in the track, following the track's transport
input as clips do, so a loop, a seek and a tempo change reach it with no wiring of its
own, and feeding its control's select, found by that node and its wires alone
(`apps/daw/Lanes.h`):

```
hand-set value ──► select ──► sum ──► [unit node] ──► control input
transport ──► lane ─▲
```

```
daw> lane add Keys volume
added a lane to Keys volume
daw> point add Keys volume 5 -12
added point 2 to Keys volume at bar 5:1, -12 dB
daw> point shape Keys volume 1 curve -0.5
set point 1 of Keys volume to curve -0.5
daw> points Keys volume
1. bar 1:1, -6 dB, curve -0.5
2. bar 5:1, -12 dB, straight
```

- **A new lane** has one point at bar 1 holding the control's hand-set value, its
  segment straight, or held for a flag, and its select switches to it, so nothing
  heard changes. `lane add` builds the control's chain in the same batch when it has
  none: a structural edit. On a track without a strip it gives every track without
  one a strip, as `set` does. A control has at most one lane.
- **Its line.** Before its first point a lane holds the first point's value, and after
  its last the last one's. A segment is straight, held, or a curve with a tension from
  -1 to 1, 0 being the straight line; [node-io.md](node-io.md#the-line-node) gives the
  curve's formula. A positive tension moves fast at first and settles into the next
  point; a negative one starts slowly. A **volume lane** is in decibels, so a ramp is
  straight in decibels; a point may be `-inf`, silence on its own beat, and counts as
  -96 dB inside a ramp. A **flag's lane** has points that are `on` or `off` and held
  segments only: a straight or curved segment is refused,
  `error: point: Keys mute is a flag: its lane holds only held segments`.
- **What is heard.** Every point's value is a step on its own beat's frame, the frame a
  clip would send a note at that beat. Between two points a straight or curved segment
  steps at each frame of a grid of about a millisecond, 48 frames at 48 kHz, counted
  from the frame Play, a seek or a loop's wrap started the lane from; a held segment
  adds none. So a play and a bounce from the same start step alike, every pass of a
  loop steps alike, and a song with lanes bounces the same bytes at every block size.
  The volume gain and the pan node smooth each step over 5 ms, as they smooth a hand.
  Points are in beats, so a tempo change moves them with the music.
- **Points** are numbered in beat order, as notes are, and named `3`, `1,4` or `2-5`.
  `points` lists them, each with its bar and beat, its value and the shape leaving it.
  `point add` puts a point after any already on its beat, so it holds there, with the
  segment leaving it straight, or held for a flag, unless told; `curve` with no tension
  takes 0.5. `point move` moves the points together, as `note move` does: the first by
  number to the position and, if given, the value; each other keeps its distance from
  it in beats and in value. A distance in decibels counts `-inf` as -96 dB, and a point
  at `-inf` stays there; of a flag's points, those equal to the first stay equal to it
  and the others stay different. Moved points go after the others on a beat they
  share, and a move that would put a value outside the control's range is refused.
  `point shape` sets the segments leaving the points, and `point remove` removes them:
  a lane keeps at least one point.
- **Removing a lane** switches the select back to the hand-set value and removes the
  line node, so the control keeps its hand-set value. The chain stays, and passes that
  value bit for bit.
- **Each command is one batch** and one step of undo. It refuses what it cannot do with
  the reason, `error: lane: Keys mute has no lane`, and changes nothing then, and it is
  no step of undo when it changes nothing, as `lane enable` on a lane already on.
- **Saved** as the points drawn, never the steps: the line node's codec, `modular.line/1`
  ([graph-persistence.md](graph-persistence.md#line-representation)). A project saved
  before lanes opens and plays as it did, and its value sources stay until a lane is
  added beside one.

### Override

- **A hand overrides a lane.** Moving a control by hand, with `set`, `track volume`,
  `track pan` or `track mute`, sets its value source and switches its select to the
  hand-set value in one batch, a value change. The lane is then off, **overridden**,
  until `lane enable <track> <control>` switches it back (`Keys volume lane on`), or
  `lane enable all` switches back every overridden lane of every track, and
  [the tempo's](#the-tempo-lane)
  (`enabled 2 lanes`, or `no lane is overridden`). Play does not enable a lane.
- `controls` shows the lane `overridden`, and `mixer` prints the hand-set values.
- The switch is a setting of the select node, so an override is saved, undone and
  redone like any edit, and found by the node and its wires: a project with every
  annotation stripped bounces the same bytes, overrides included.

## Modulators

Status: automation ticket 07 (`.scratch/automation/issues/07-modulators-the-lfo-and-the-envelope-follower.md`); an LFO's length and phase, ticket 21 (`.scratch/automation/issues/21-an-lfos-length-and-phase.md`).

A **modulator** moves a control by itself: an **LFO**, which follows the beat or keeps
its own time, an **envelope follower**, which follows the track's own playing, or a **controller** in
the track's clips (automation ticket 09). It is a node in the control's track whose
output feeds one input of the control's sum beside the base, so what it writes is added
to the hand-set value ([node-io.md](node-io.md#modulator-nodes), `apps/daw/Modulators.h`).
One modulator modulates one control.

```
daw> mod add Keys pan lfo
added lfo pan.mod1 to Keys
daw> set Keys pan.mod1.depth 0.5
Keys pan.mod1.depth 0.5
daw> mod length Keys pan 1 1/2.
Keys pan.mod1 length 1/2. beat
daw> mod phase Keys pan 1 270
Keys pan.mod1 phase 270 degrees
daw> mod wave Keys pan 1 square
Keys pan.mod1 wave square
daw> mod add Keys volume follower
added follower volume.mod1 to Keys
daw> controls Keys
volume: 0 dB, lane none, modulators mod1 follower attack 10 ms release 150 ms
volume.mod1.depth: 0 dB, lane none, modulators none
pan: 0, lane none, modulators mod1 lfo square length 1/2. beat phase 270 degrees
pan.mod1.depth: 0.5, lane none, modulators none
pan.mod1.rate: 1 per length, lane none, modulators none
mute: off, lane none, modulators none
...
```

- **`mod add <track> <control> lfo|follower|controller <controller>`** adds a
  modulator to any control the track lists, a modulator's own included: `lfo` and
  `follower` alone, `controller` with the controller it follows, named as the clip
  commands name it, `cc0` to `cc127`, `pitch-bend` or `pressure`. It builds the
  control's chain in the same step if the control has none. A new modulator's depth is
  0, and a new LFO is a sine one beat long at phase 0 and rate 1, so nothing heard
  changes. On a track
  without a strip it gives every track without one a strip, as `set` does.
- **Numbers.** A modulator is numbered among its control's modulators from 1, in the
  order the sum's inputs run, which is the order they were added: a new one is last,
  and removing one numbers those after it one lower, as removing a note numbers the
  notes after it.
- **Its controls.** A modulator's depth and an LFO's rate are controls of their own,
  named `<control>.mod<n>.depth` and `<control>.mod<n>.rate`: listed by `controls`
  after the control they modulate, moved by `set`, and taking lanes and modulators
  through the same commands, `lane add Keys pan.mod1.depth` included, so `mod add Keys pan.mod1.rate lfo` makes a sway speed up and slow
  down, and `mod add Keys pan.mod1.depth lfo` makes it swell.
- **Depth.** A depth is typed in the modulated control's units: decibels for a volume
  (`dB`), -1 to 1 for a pan, and a plain number for a mute, whose sum is set from 0.5;
  a depth of a rate is in cycles in each length (`per length`). It may be any finite number a float holds,
  and `set` refuses another: `must be a number a float holds`. The sum adds
  each modulator's output before the unit node, so a volume's depth adds decibels and
  the DAW converts nothing. What the sum makes is held to the control's range by the
  node that reads it: a pan past full right stays full right, a volume above +6 dB
  stays at +6 dB, and the LFO holds its rate from 1/64 to 16.
- **The LFO** follows the track's transport input. Its **length** is how long a cycle
  takes, and the user chooses whether it follows the beat or keeps its own time:
  - *In beats* it is one of a musician's lengths, 1/8, 1/4, 1/2, 1, 2, 4, 8 or 16
    beats, each straight, dotted, half as long again, or triplet, two thirds as long.
    A beat is a quarter note, so `1/2.`, a dotted half beat, is three quarters of a
    beat, and `1t`, a triplet beat, two thirds. It stays on the beat through every
    tempo, the tempo lane's included.
  - *In milliseconds* it is a number of milliseconds from 10 to 60000, and keeps its
    own time: no tempo alters it.

  Its **rate** counts its cycles in each length: 1, the default, is one cycle a
  length, 2 two. Its place in its wave is the beats, or in milliseconds the time, since
  beat 0 times the rate over the length: at Play, a seek or a loop's wrap it starts
  from the beat there, or in milliseconds the time the song takes to reach that beat
  from bar 1 at its tempo and through its tempo lane, and from there it moves on at
  the rate and length it reads. So Play at bar 9, a seek, every pass of a loop and the
  bounce agree on where the wave is; a rate or a length that changes changes the speed
  without a jump in the wave, until the next Play, seek or wrap starts it again from
  the beat. Its **phase**, 0 to 360 degrees, moves the wave along its cycle: 270 starts
  a sine at its lowest, so a sway on the pan starts from the left. Its waves are `sine`
  (the default), `triangle`, `square`, `rising-saw` and `falling-saw`, from -1 to 1; at
  the start of each cycle a sine, a triangle and a square are at 0, 0 and 1, and the
  saws jump there. It steps every millisecond, so a square's edge is heard on the first
  millisecond of the grid at or after its place.
- **The envelope follower** hears the track's instrument output before the strip, so a
  follower on the track's volume never hears its own result. Its signal, from 0 to 1,
  full scale being 1, rises with an attack of 10 ms and falls with a release of 150 ms;
  it starts at rest at Play, a seek and a loop's wrap, so a bounce does not depend on
  what was played before. `mod attack` and `mod release` set its two times. It is
  refused on any control whose wire leads into the instrument it hears, saying why: `error: mod: a follower hears Keys's instrument, which instrument.pan
  feeds`: the [instrument's controls](#the-instruments-controls) and the depths and
  rates of their modulators.
- **A controller modulation** follows one controller in the track's clips, on every
  channel alike, the latest message winning. Its signal is the controller's value
  less its resting value as a share of its span, 127, or 8192 for the pitch bend, so it
  runs within -1 and 1; `cc64`, the sustain pedal, is a switch, 0 below 64 and 1 from 64
  ([Controller node](node-io.md#controller-node)). Each message is a step on its own
  frame, and at Play, a seek and a loop's wrap every controller goes back to rest
  before the clips' chase on that frame sets what came before. `mod add Keys pan
  controller cc1` and `set Keys pan.mod1.depth 0.5` let the mod wheel move the pan:
  at the wheel's top the pan sits half right.

  ```
  clips ──► merge ──► controller node ──cc1──► product ──► pan's sum
                            ▲                    ▲
                     transport input       pan.mod1.depth's source
  ```

  In the graph a track has one **controller node**, fed by its clips' merge, the MIDI
  the instrument plays, and by its transport input, with one output for each
  controller its modulations follow. Each modulation is a **product** of that output
  and its depth, feeding the control's sum: the depth multiplies beside the node, not
  in it, so two modulations follow one controller at their own depths from one output.
  The first controller modulation makes the node, a controller no modulation followed
  adds an output to it, and removing a modulation takes off an output no other
  follows, and the node with the last. A controller modulation has no rate and no wave.
- **`mod remove <track> <control> <modulators>`** removes modulators, named by number
  as notes are, `2`, `1,3` or `2-4`, each with its depth and rate and anything on them,
  their own modulators included. The control keeps its chain, which passes the
  hand-set value bit for bit.
- **`mod wave <track> <control> <modulator> <wave>`** sets an LFO's wave, and is
  refused for a follower or a controller, which have none.
- **`mod length <track> <control> <modulator> <length>`** sets an LFO's length: in
  beats, `1/8`, `1/4`, `1/2`, `1`, `2`, `4`, `8` or `16`, with `.` after it for dotted
  or `t` for triplet, `1/2.`, `16t`; in milliseconds, a plain decimal and `ms`,
  `350ms`. A length in the other unit switches the LFO between the beat and time, and
  the wave goes on from where it was. It replies `Keys pan.mod1 length 1/2. beat` or
  `Keys pan.mod1 length 350 ms`, and refuses any other word, saying what it takes:
  `error: mod: a length is 1/8, 1/4, 1/2, 1, 2, 4, 8 or 16 beats, straight, dotted
  (1/2.) or triplet (1/2t), or 10 to 60000 milliseconds (350ms): 1/3`.
- **`mod phase <track> <control> <modulator> <degrees>`** sets an LFO's phase, a plain
  decimal from 0 to 360, and replies `Keys pan.mod1 phase 270 degrees`.
- An LFO's length and phase, like its wave, are settings of the node, not controls:
  they take no lane and no modulator. A lane or a modulator on its rate speeds it up or
  slows it down by that many cycles in each length, alike in beats and in time, so a
  lane holds across a switch between them: one held at 2 doubles a dotted half beat's
  speed, or 350 ms's. `mod length` and `mod phase` are refused for a follower or a
  controller, which have neither: `error: mod: Keys pan.mod2 is a follower, which has
  no length`.
- **`mod attack <track> <control> <modulator> <milliseconds>`** and **`mod release ...`**
  set a follower's attack and release, from 0 to 10000 milliseconds, 0 taking the
  envelope to each sample at once: `mod attack Keys volume 1 2` replies `Keys
  volume.mod1 attack 2 ms`. A time is a plain decimal, no exponent. They are refused
  for an LFO or a controller, which have neither, and for a time out of range: `error:
  mod: attack is from 0 to 10000 ms: 20000`. The two times
  are settings of the follower, not controls: they take no lane and no modulator, as
  a wave takes none, and `controls` and `view` print them with the follower.
- Each command is one step of undo, refuses what it cannot do and changes nothing then,
  and is no step of undo when it changes nothing, as a wave the LFO already has or a
  time the follower already holds. While playing, a depth, a rate, a wave, a length, a
  phase, an attack and a release are value changes and build no Engine; adding or
  removing a modulator is a structural edit, and the next Engine carries the running
  nodes over, the new modulator starting from the timer's place anchor
  ([Editing while playing](#editing-while-playing)).
- **Saved and not.** A modulator's wiring, depth, rate, wave, length, phase, attack and
  release are saved; what it writes never is. An LFO one beat long at phase 0 saves
  the bytes it saved before it had a length, so a project saved before opens with each
  LFO one beat long, its rate then in cycles a beat and now in cycles a length of one
  beat, and bounces the bytes it did (`tests/fixtures/before-lfo-length/`). Modulators are found by node types and wires, so a
  project with every annotation stripped finds them and bounces the same bytes.

## Save, Open and linked files

The project file is an ordinary `MODULAR_GRAPH 3` file
([graph-persistence.md](graph-persistence.md)): the graph part holds every node and
wire, supernodes and their inner graphs included, and the app part holds the
annotations, so a track's role, name and order, a clip's name and the instrument's
role come back with it. The tempo and the time signatures are the timer's own settings;
the loop's range and switch and the tempo lane are the loop node's (`modular.loop/1`, or
`modular.loop/2` with a tempo lane). Lanes, overrides and modulators are nodes and
settings like any other, so they are saved too. The playhead is where the user is, not
what they authored, and is not saved. A project saved before the transport supernode
opens as it is, with its bare timer, and plays and bounces as it did. `ProjectFile.h` holds
`saveProject` and `openProject`.

- **Linked files.** A soundfont is linked, never held (ADR-0007): the project file
  names it by its path relative to the project file's folder, with forward slashes,
  in the `modular.soundfont-link/2` codec, or `/1` for a track made before its
  instrument had controls, and holds none of its bytes. Three tracks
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
3. **One transport, one main output.** The top level holds exactly one of each. A
   transport is a supernode declaring the transport role that holds exactly one timer
   and one loop node, the timer feeding the loop node and the loop node its one
   transport output; or a bare timer, as projects saved before the transport supernode
   have.
4. **Every clip is in the arrangement and can be heard.** A clip node sits directly
   inside a track, is driven by the timer through the track's transport input, and its
   output leads through the track's output to the main output. One check reports a
   track not driven by the timer or whose output does not reach the main output, a
   clip not wired from its track's transport input or not reaching the track's output,
   and a clip outside any track. Where rule 3 is broken, what would be wired to the
   missing or doubled node is not checked.

Rules 1 and 2 check no other port, so a strip's value ports and an instrument's control
inputs break no role.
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
rules 1, 2 and 4, Play and bounce run and play what the graph plays. They find the
timer by its type, at the top level or directly inside a top-level supernode, and the
loop node beside it, so that no annotation changes what is heard: without exactly one
such timer and one main output they do not run and say why, in their one `error:`
line.

The remaining violation texts:

| Rule | Text |
| --- | --- |
| 1 | `track: needs exactly one transport input, has 2` (or `audio output`) |
| 2 | `instrument: needs exactly one MIDI input, has 0` (or `audio output`) |
| 3 | `project: needs exactly one transport, has 2` (or `main output`) |
| 3 | `transport: needs exactly one timer, has 0` (or `loop node`, `transport output`) |
| 3 | `transport: its timer does not feed its loop node` |
| 3 | `transport: its loop node does not feed its output` |
| 4 | `track: cannot be heard: its output does not reach the main output` |
| 4 | `clip riff: not driven by the track's transport input` |
| 4 | `clip riff: cannot be heard: its output does not reach the track's output` |

## Views

Views are printings of one structured reading of the project, the
[view data](#view-data), read again for every view. Tracks are found by asking the
graph for top-level supernodes that declare the Track role, and sorted by each track's
own `daw.order`: numbered tracks by number, then those with no readable number, and
equal numbers in the order the nodes were added. A clip's number is its place in its track by start.

```
daw> tracks
1. #7 Bass: soundfont bass.sf2, preset 0:33, 2 clips
2. #12 Keys: soundfont keys.sf2, preset 0:0, 1 clip
daw> arrangement
tempo 128
1. #7 Bass: soundfont bass.sf2, preset 0:33
   1. #167 riff: bar 1:1 at 0.000 s, 4 bars
   2. #171 riff: bar 9:1 at 15.000 s, 4 bars
2. #12 Keys: soundfont keys.sf2, preset 0:0
   1. #167 chorus: bar 5:3 at 8.438 s, 1.5 bars
```

Each track and clip prints its number, then its id, then its name. A clip's id is
counted in its own track's graph, so a clip and a track, or clips of two tracks, may
share one.

A soundfont instrument prints its file's name and its preset; any other instrument
prints `instrument`, and a track with none `no instrument`. Views are total: after the
tracks, both print one generic line for each top-level node they do not know, so
nothing in the project goes unseen. The transport, the main output, the mix node
feeding it and the solo node are known; a supernode declaring Track without the track's shape, a clip
outside any track or any other node is not:

```
other: node 7, a supernode named Bass
other: node 12, a clip named stray
other: node 15
```

A clip's start prints as its bar and beat and the seconds it falls at under the
current tempo, to the millisecond, through the [tempo lane](#the-tempo-lane) while it
plays; its length prints in bars. So a clip at bar 9 reads 15 seconds at tempo
128 and 30 at tempo 64, with no clip changed. A clip whose window does not begin at the
start of its content says where it begins, counted in the content from 1:1:
`2. #175 riff: bar 3:1 at 3.750 s, 2 bars, content from 3:1`. `daw_tests` holds this
layout character by character. Bars are read through the
[time signatures](#time-signatures): a length in bars as the ruler counts them from the
clip's start, and the content's bars as if the content began at bar 1.

### View data

`readView` in `apps/daw/ViewData.h`, and `Session::view()` for the session's project,
return one structured reading of the project: the tempo; the transport's status
(playing or stopped, the playhead in beats, the loop's range and switch and, while
playing, the meter levels); each
track with its id, number, name, instrument description, volume, pan, mute and solo,
its [controls](#controls), each with its name, units, hand-set value and range (the
values a hand may set it to) and its [lane](#lanes), if any: whether a hand overrides it, its floor and its points, each with
its number, beat, value, shape and tension; and its [modulators](#modulators), each with
its number, kind, settings (an LFO's wave, its length's unit, amount and word and its
phase, a follower's attack and release, the controller a controller modulation
follows) and the names of its own controls, which
follow it among the track's controls; and
below it each clip with its id, number, name and window: its start, length and offset in
beats, its notes, each with its number, start in the content's beats, length, key,
velocity and channel, the count of its other messages, and its controller messages,
each with its controller, its number, its beat in the content's beats, its value and
its channel; one entry for each top-level
node the DAW does not recognize; and the violations and node warnings. `tracks`,
`arrangement`, `mixer`, `controls`, `points`, `notes`, `controllers`, `status` and
`problems` print it, and a window draws it; nothing else is read. It holds nothing the
graph, its annotations, the timer and whether the session plays do not. The transport's
part also holds the timer's [time signatures](#time-signatures), each with the bar it
starts, its beat, its numerator and its denominator, and the
[tempo lane](#the-tempo-lane), if any: whether `tempo` overrides it and its points, each
with its number, beat, tempo, shape and tension. `secondsAt` gives the second a beat is
heard at, through the tempo lane while it plays. Later fields are added as new members,
so code reading the members it knows is unchanged.

`view` prints it in one stable text form, a line per record, the same bytes for the same
project:

```
daw> view
tempo 128
transport stopped position 0 loop off start 0 end 16
signature bar 1 beat 0 numerator 4 denominator 4
signature bar 9 beat 32 numerator 7 denominator 8
tempo-lane state on
  point number 1 beat 0 value 128 shape straight tension 0
  point number 2 beat 32 value 96 shape curve tension -0.5
track #7 number 1 name "Bass" instrument "soundfont bass.sf2, preset 0:33" volume -6 pan 0 mute off solo off
  control name "volume" units "dB" value -6 low -inf high 6
    lane state on floor -96
      point number 1 beat 0 value -6 shape straight tension 0
      point number 2 beat 16 value -inf shape curve tension 0.5
  control name "pan" units "" value 0 low -1 high 1
  control name "mute" units "flag" value off low off high on
  ...
  clip #167 number 1 name "riff" start 0 length 16 offset 0 others 0
    note number 1 start 0 length 0.5 key 40 velocity 100 channel 1
    note number 2 start 1 length 0.5 key 40 velocity 100 channel 1
  clip #171 number 2 name "riff" start 32 length 16 offset 0 others 2
    note number 1 start 0 length 1 key 45 velocity 80 channel 1
track #12 number 2 name "Keys" instrument "soundfont keys.sf2, preset 0:0" volume 0 pan 0 mute off solo off
  control name "volume" units "dB" value 0 low -inf high 6
  control name "pan" units "" value 0 low -1 high 1
    modulator number 1 kind lfo wave square depth "pan.mod1.depth" rate "pan.mod1.rate" length "1/2." unit beats amount 0.75 phase 270
  control name "pan.mod1.depth" units "" value 0.5 low -3.4028234663852886e+38 high 3.4028234663852886e+38
  control name "pan.mod1.rate" units "per length" value 1 low 0.015625 high 16
  control name "mute" units "flag" value off low off high on
  ...
  clip #167 number 1 name "chorus" start 18 length 6 offset 0 others 0
other #15 kind clip name "stray"
violation text "clip stray: outside any track"
```

Each `...` stands for the instrument's seven controls, each with its controller
modulation and then that modulation's depth.

The time signatures follow the transport's line, one `signature` record each, by beat,
the first at bar 1. The tempo lane follows them, its state `on` or `overridden`, and
its points follow it, by number, each indented by two spaces, a value in beats per
minute. A track's controls follow its line, in the table's order, each
indented by two spaces and followed by its modulators' controls, depth first;
a flag's value is `on` or `off`, and a value the DAW cannot read is `none`; its `low`
and `high` are its range, written as its value is: `-inf` where silence starts it, and
the most a float holds either way for a modulator's depth. A control's
lane follows it, indented by four spaces, its state `on` or `overridden` and its floor,
the value a point at `-inf` counts as inside a ramp; the lane's points follow it, by
number, each indented by six spaces, a flag's value as `on` or `off`. A control's
modulators follow its lane, by number, each indented by four spaces: `kind lfo wave
square`, `kind follower attack 10 release 150` (milliseconds) or `kind controller
controller cc64`, then `depth` and an LFO's `rate`, the names of its own controls, and
an LFO's `length`, the word `mod length` takes, its `unit`, `beats` or `ms`, its
`amount` in that unit and its `phase` in degrees. A clip's
notes follow its line, by number, each indented by four spaces, and then its controller
messages, in `controllers`' order, as `controller` records:
`    controller name cc64 number 1 beat 0 value 127 channel 1`. Each record is
a keyword and then pairs of a key and a value. Numbers are written in their shortest
exact form, a silent volume as `-inf` and a flag as `on` or `off`; text is quoted, with
`"` and `\` escaped by a backslash and
a line feed written `\n`. A missing tempo or position is `none`, and a bare timer's
missing loop is `loop none`, with no range; an `other` node of no known kind has no
`kind`, and a problem that concerns no track has no `track`. While
playing, the transport record ends with the song's `level`, and after the tempo lane a
`meter` record follows for each track with a strip, `meter track #7 level 0.25`: the
largest sample magnitude of the last block, the song's read from the main output and a
track's from its strip's level meter, between blocks on the play loop's thread. Play
finds those meters and the main output when it starts, and the session finds them again
after each command while it holds the play loop, since an edit may add or take away a
track; the play loop reads only those nodes and never looks anything up in the project,
because the views read the project at the same time and a lookup, such as a track's
ports, is not safe beside them. Stopped, there are none. A later field is a new pair, so
the form only grows. Printed by a script, saved, and printed again by a fresh `daw_cli`
that opens the file, it is the same bytes: nothing the views show lives outside the
project file, except the playhead, which is where the user is and is not saved.

## Bounce

`bounce <file>` runs the project's own graph as fast as it can and writes a stereo,
16-bit WAV at 48,000 Hz, read block by block from the main output. Nothing is added
to the graph, taken from it or swapped in it, so what is bounced is what plays. The
song runs from beat 0 to the end of the last clip, its frame worked out through the
[tempo lane](#the-tempo-lane) while it plays, plus the ring-out rule the web
render uses: up to two seconds more, cut after the last frame where either channel
reaches −80 dBFS. A project with no clips writes an empty WAV with a valid header.

It renders in 512-frame blocks; the bytes do not depend on the block size or on a
sound card. It plays the timer from beat 0 and afterwards stops it and puts it back
where it was. It ignores the loop: the loop node is switched off for the render and
back as it was afterwards, so a bounce is the whole song once, the same bytes with the
loop on or off. It prints the frames written and, if any samples went beyond full scale
and were clipped, how many. Without exactly one timer and one main output it does not
run and says so. A song too long for a WAV file's 32-bit sizes is refused before it is
rendered.

## Play

`play` runs the project's own graph, unchanged, in step with the sound card, and gives
the prompt back at once; the sound runs on the sound device's own thread. The project's
Engine runs whenever the device is open, playing or stopped: it starts at Play, at an
audition, or after the first command once the device has opened on its own thread, so a
key auditioned sounds through its track at any time, and Stop cuts the song while what
it was sounding rings on (below). Each turn of the device's thread makes one
block, the Engine run for it, or silence before there is one, and copies it into a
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

- Play starts from the timer's position, once the device plays what it is given, so the
  note at the playhead is heard whole. Stop ends Play at once and sets the timer to the
  beat heard at the command, where the views last drew the playhead, so it does not
  move: `stopped at` prints it, and the next `play` continues from there, so nothing the
  device dropped is skipped. The blocks the device still queued are dropped, so the
  song ends within about two blocks of the command, about 20 ms on Windows, as a by-hand
  try asked (daw-gui ticket 24). The Engine runs on: every note gets its note-off on the
  next block, a key still held included, and the releases and effects' tails they leave
  ring out, as in a DAW whose reverb rings after Stop (see
  [The sound device](#the-sound-device)). A Play after Stop goes on with the same
  Engine, so what still rings rings on into it.
- The playhead, in `status` and the views, is the beat heard: the timeline's beat at the
  frame the device plays now, which is the frame made less the blocks the device still
  queues, less the main output's path latency, the delay every path is lined up to when
  a node on one of them delays (`Engine::pathLatency`), in beats at the tempo played
  there, so it goes on behind the beat made. With the loop on, the beat heard is the loop
  node's, not the timer's, and Stop sets the timer to it, also on the lap before a wrap
  the device has not played yet (see
  [The transport and the loop](#the-transport-and-the-loop)). Stopped, the playhead is
  the timer's. A seek while playing
  releases held notes and plays on from the new beat; a tempo change while playing moves later notes and cuts
  no held note. Both act at the start of the next block (see the timer in
  [node-io.md](node-io.md)). A seek while playing drops the blocks the device still
  queues, as Stop does (see [The sound device](#the-sound-device)), so the beat
  sought is heard next and the sound and the playhead move together. The playhead is
  the beat sought at once, and stays there until the device plays the first block
  made from it, and Stop before then stops at the beat sought.
- Every command runs while playing but `new`, `open` and `bounce`: see
  [Editing while playing](#editing-while-playing). Stopped, those three halt the Engine
  just before they replace or render the nodes it runs, so a key still ringing stops,
  and it starts again for the project they leave; one that fails halts nothing. `quit`
  stops the sound before the program ends.
- Without exactly one timer and one main output, `play` does not start and says so.
- A device failure, or a node failure in the project, stops playback. The prompt has
  nothing to print it with while it waits for a line, so the next command's reply
  begins with `playback stopped:` and the node's failure message. A device that fails
  closes, and the next `play` opens it again.
- Real sound exists on Windows only. Elsewhere `play` answers
  `error: play: there is no sound device`, and everything else works.
- Bounce is refused while playing, and leaves the playhead where it was.

### The sound device

The sound device stays on, as most DAWs keep theirs: once open it plays the project's
Engine while stopped, silent but for the keys, so Play and Stop
never open or close it. Opening a Windows output takes about
50 milliseconds on a quiet machine and over a second on a busy one, and a device just
opened can take a while to start; neither now falls on Play. Its one setting is the
session's, not the project's: it is not saved, starts on in each program, and `undo`
passes it by.

```
daw> device
sound device always on, open
daw> device always-on off
sound device opens at play, closed
```

- **When it opens.** The prompt and the window open it as they start, in the
  background, so the first `play` finds it running. A script, which runs unattended,
  opens it only when it plays. A `play` that finds it closed, or still opening, waits
  for it.
- **Always on off.** `play` and `audition` open the device. Once stopped, it plays what
  rings after Stop or the key, and closes as soon as the main output has stayed below
  -80 dBFS for a tenth of a second and its path latency more, so a delayed sound is not
  cut, or after 30 seconds at most: each Play pays for the open again. Turned off while
  stopped and quiet, the device closes at once; turned on, it opens at once.
- **The song waits for the device.** A device just opened plays the blocks it is given
  only after a moment: the play loop hands it silence until it has played one block
  back, and only then runs the song, so its first block is the note at the playhead.
- **When it fails.** A device that fails to open or to play closes, and `device` says
  why. While playing, Play stops and the next reply says so; the next `play`, or turning
  the setting on, opens it again. A change of the Windows default output is followed
  when the device next opens: turn the setting off and on, or restart.
- **Stop drops the queue, and what rings goes on.** The device's thread drops the
  song's blocks the device still queues at its next turn, after the block it is
  writing. On Windows the drop is `waveOutReset`, which takes about 10 ms, so the song is
  gone from the device 11 to 23 ms after the command where it went on for about 100 ms
  before; the device plays again about 30 ms after the reset. The song is cut, not faded:
  a fade written after the drop would be heard alone after that gap. The Engine keeps
  running, and the notes it was sounding are released at the timeline's stop, so their
  releases and the effects' tails ring after the gap, as a reverb rings after Stop in
  other DAWs. They come in from where the Engine had got to, about the length of the queue
  past what was heard, so the first 10 ms after the drop fade in and the jump is no
  click. A Play right after Stop is heard whole, with no fade. So no note from the beat
  heard on is heard, and the playhead never moves past it: but for one thing the queue
  cannot undo. A note that begins in the dropped blocks has already reached its
  instrument; its start is dropped with them, and its release from the beat made is
  heard, faded in. A device with a shorter queue narrows that window. A seek while playing
  drops the queue the same way, and the song goes on from the beat sought after that
  gap; a key still held sounds on.
- **`quit`** stops Play, dropping the song's queue as Stop does, and closes the device.
- **Audition** sounds through the same device and the same Engine, into the track's own
  instrument (see [Notes](#notes)). With the setting off, an audition opens the device,
  as Play does, and it closes once the key has rung out and nothing plays. A key still
  held at Stop is released with the song.
- **Stopped, the queue stays short.** A block is made only as the device needs it,
  never more than three blocks ahead, so a key is heard soon and Play's first block
  follows little of what was made stopped.
- **Commands wait for a block, not for the device.** The device's thread holds the
  play loop's lock while it makes a block and lets it go before it hands the block to
  the device, which may wait while its queue is full. A command while playing waits at
  most one block's processing.

### Editing while playing

Every command runs while the song plays, `undo` and `redo` included, and the song is
not restarted ([ADR-0011](adr/0011-a-recompile-carries-running-nodes-over.md)). Three
commands still answer `error: stop before editing` and change nothing: `new` and `open`
replace the project the play loop is running, and `bounce` runs the same nodes at
another rate. Since the Engine runs while stopped too, an edit while stopped is taken
the same way, between two blocks, and what rings is not cut by an edit elsewhere; all
that follows holds stopped as it does playing, but for what the timeline plays.

```
daw> play
playing from bar 1:1
daw> clip move Bass riff 3
moved clip riff on Bass to 3:1
daw> track add Pad sounds/pad.sf2
added track Pad
daw> undo
undid track add Pad sounds/pad.sf2
```

- **Between two blocks.** The play loop and the session share one lock. The loop holds
  it while it makes each block, not while the device takes it; a command takes it for
  its change, so no change is made beside a
  block that is being processed, and nodes need no setters that are safe beside
  `process()` for it. The loop lets a waiting command in after the block it is in.
- **What is slow comes first.** `track add`, `track sound` and `clip import` read and
  parse their file, and `track add` builds the whole track apart from the project,
  before the lock is taken. Only the insert falls between two blocks, so a large
  soundfont does not make the sound stutter while it loads.
- **Two pathways.** After each command the play loop compares the graph's shape, every
  node at every depth with its ports and every wire, with the shape its Engine was
  compiled for. A **value change** (`tempo`, `clip move`, `clip trim`, a note command,
  a controller command, a rename, a track's place, its volume, pan, mute and solo, a
  control set by hand, a lane's points and override, a modulator's wave, attack and
  release, the loop's range and switch, the time signatures, the tempo lane added or
  removed, its points and its override) leaves the shape as it was: the node is set
  between two blocks and no Engine is built. A **structural edit** (a track or a clip
  added, copied, split or removed, a lane or a modulator added or removed,
  `track sound`, the strips given to a project saved before them, the first `loop` or
  `lane add tempo` on a project with a bare timer, and an `undo` or `redo` of one)
  changes it: the next Engine is built from the edited graph
  and the running one, so nodes in both keep their state and the stream clock counts
  on. The comparison is the whole test; the session keeps no list of which command is
  which, so a new command needs nothing to be safe while playing.
- **When it is heard.** At the next block the loop renders, so once the device has
  played the few blocks it had queued: under a tenth of a second.
- **Tracks that were not touched** play on to the sample: no click, no restart, no cut
  note. The tests compare them with an uninterrupted run.
- **A track or clip added** starts from the current place. After a structural edit the
  timer says its place again, in an anchor that does not jump the timeline; the nodes
  already following ignore it, and a new clip starts following there, chasing its
  controllers as at Play. A note that began before that is not sounded.
- **A clip removed** sends nothing from the next block, and the notes it held are
  released there, through the merge it fed, so none is left sounding in the instrument.
  A removed track is silent at once, its instrument with it.
- **A clip moved or trimmed, or its notes edited,** finds its place again at the next block: it releases the
  notes it holds, plays on with the notes of its window not yet due, and sends none
  twice. A window whose end is already behind stays silent. A clip whose controllers
  are edited does the same, and does not chase them; only a window's start moved ahead
  of the playhead chases when it is reached.
- **A clip split** is trimmed to its first part, and the second part is a new clip that
  starts from the current place, and chases, a pedal held across the cut included: a
  note sounding across the cut is released, and plays again only from its next note-on.
- **The mixer.** `track volume`, `pan`, `mute` and `solo` each set a value source the
  strip reads at its next block. A track added or removed is wired into or out of the
  solo node as part of that structural edit.
- **Lanes.** A lane added starts following from the current place, as a new clip does,
  so adding one changes no sample. A lane's points edited, or its override switched,
  are set between two blocks and build no Engine; the lane works its value out again
  at its next block, from the anchor it follows.
- **Modulators.** `set` on a depth or a rate, `mod wave`, `mod length`, `mod phase`,
  `mod attack` and `mod release` are value changes, taken at the next block. `mod add`
  and `mod remove` are structural edits; a new modulator starts following at the
  timer's place anchor, an LFO at the beat there, or in milliseconds the time the
  followers already running count, times its rate over its length, and a follower at
  rest, and steps on a grid counted from that anchor.
- **The tempo lane.** Its points edited, its override switched, or the lane added or
  removed, are set between two blocks and build no Engine; the loop node finds the tempo
  again at its next block, sending a tempo anchor at the beat heard where the tempo
  there changed.
- **The first `loop` on a project saved before the loop** replaces the timer while it
  plays; so does its first `lane add tempo`. The new timer plays on from the beat heard,
  which releases held notes once; an `undo` gives the old timer back the same way.
- **`track sound`** puts a new soundfont node in the old one's place, so what the old
  one was sounding stops at once and the next notes play the new sound.
- **Undo and redo** are edits like any other. An undone removal brings the same nodes
  back; they start a new running life, so a track that comes back sounds from the
  current place, as a new one does.
- **An edit the play loop cannot run** fails like any command, with the reason, and is
  taken back with its batch while the song plays on: for instance one that would leave
  the project without its timer or main output. No command of today can cause it.
- **Only the session's thread reads the project.** The play loop's thread runs the
  Engine and reads the meter nodes the session found for it, nothing else: a view may
  be reading the graph at the same moment, and reading a supernode's ports is not safe
  from two threads.
- **Not yet.** The milestone's bar of an edit heard within a few blocks at a 256-frame
  buffer needs a sound device that asks for blocks itself; that is a later claim. A
  new soundfont node is prepared, its voices made ready, between two blocks.

## The transport and the loop

The transport supernode holds the timer and the loop node (`Transport.h`, and the
nodes in [node-io.md](node-io.md)). The timer counts straight on and does not know the
loop. The loop node passes every anchor through while the loop is off and no
[tempo lane](#the-tempo-lane) plays; while the loop is on, when
the beat it sends reaches the loop's end it sends "play from the loop's start" on that
exact frame, releasing held notes, and again each time round. Tracks see the one wire
either way.

```
daw> loop 5 9
loop bar 5:1 to bar 9:1, off
daw> loop on
loop bar 5:1 to bar 9:1, on
daw> loop 2:3 3 off
loop bar 2:3 to bar 3:1, off
daw> loop
loop bar 2:3 to bar 3:1, off
```

- **`loop`** prints the range and the switch. `loop on` and `loop off` switch it;
  `loop <start> <end>` sets the range, from the start up to, not including, the end,
  so `loop 5 9` goes round bars 5 to 8, and keeps the switch as it was, as the
  window's loop handles send it; `loop <start> <end> on|off` does both in one
  step. Positions are typed as everywhere
  else. The end must be at least 1/16 beat after the start. Each form that sets
  something is one step of undo, and setting what the loop already holds is none.
- **The beat heard.** While playing, `status`, the views and the view data read the
  loop node's position, the beat heard, not the timer's; stopped, they read the
  timer's. Stop sets the timer to the beat heard, so the next `play` continues from
  what was heard, inside the loop. A seek while playing moves both. A playhead that
  starts or is moved beyond the loop's end plays on without looping; one before its
  start plays into it and loops. A tempo change goes on from the beat heard.
- **Saved.** The range and the switch are the loop node's settings, saved with the
  project. A new project's loop runs from bar 1 to bar 5 and is off.
- **While playing** every form runs (see
  [Editing while playing](#editing-while-playing)). The range and the switch are
  values the loop node reads at its next block: a loop switched on is gone round from
  the next time the beat heard reaches its end, a range moved behind the beat heard
  plays on without looping, and switching it off plays on from the beat heard. No
  held note is cut by the command itself.
- **Bounce ignores the loop** and leaves it as it was (see [Bounce](#bounce)).
- **Projects saved before it.** A project whose transport is a bare timer opens,
  plays and bounces as it did, and `loop` alone prints `no loop`. The first `loop` that
  sets something replaces the bare timer with a transport supernode at the same tempo,
  playhead and time signatures, holding a new project's loop, moves every wire the timer fed onto the
  supernode's output, and then sets what it was asked, all in one batch: one `undo`
  gives back the bare timer, the same node, and the file saves as it was. The old
  timer's annotations, which the DAW never writes, leave with it.
- **Play and bounce** find the timer and its loop node by type, not by the transport
  role, because no annotation may change what is heard
  ([ADR-0005](adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)): a
  project with every annotation stripped still bounces the same bytes.

## Time signatures

The timer holds the project's time signatures as a list of changes
([node-io.md](node-io.md#timernode-and-clipnode)). Each change starts a bar, at a beat,
with a numerator from 1 to 64 and a denominator of 1, 2, 4, 8, 16 or 32, and its bars
run to the next change. A bar is numerator × 4 / denominator beats, since a beat stays
a quarter note: 3 for 3/4 and 6/8, 3.5 for 7/8. The first change is at bar 1 and can be
changed but not removed. A new project, and one saved before time signatures, is in
4/4. `apps/daw/Bars.h` reads the list into bars; `SignatureCommand.h` holds the
commands.

```
daw> signature
bar 1: 4/4
daw> signature 9 3/4
bar 1: 4/4
bar 9: 3/4
daw> signature 13 6/8
bar 1: 4/4
bar 9: 3/4
bar 13: 6/8
daw> signature 1 7/8
bar 1: 7/8
bar 11: 3/4, after a short bar of 1 beat
bar 15: 6/8
daw> signature move 15 16
bar 1: 7/8
bar 11: 3/4, after a short bar of 1 beat
bar 16: 6/8
daw> signature remove 11
bar 1: 7/8
bar 15: 6/8, after a short bar of 3 beats
```

- **Each command prints the list**, one change a line, by bar. `signature <position>
  <numerator>/<denominator>` sets the change at that bar: a new one, or the one already
  there changed. `signature move <position> <position>` moves the change at the first
  bar to the second; `signature remove <position>` removes it.
- **A change starts a bar.** It is set or moved only to a bar line of the signatures
  before it, so `signature 9:2 3/4` is refused. A move reads its second position as
  the bars would be without the change it moves, so the change then starts the bar
  typed; a bar another change starts is refused, and so is moving or removing the
  first.
- **A change keeps its beat** when an earlier one changes, and still starts a bar there.
  The bars of the change before it may then not reach it exactly, and the last of them
  is short: the list says so, counted in that bar's own beats, and a position in a
  short bar holds only those. Above, `signature 1 7/8` makes bars of 3.5 beats from
  bar 1, and the 3/4 change, still at beat 32, now starts bar 11, after a bar 10 of one
  eighth, half a beat. Nothing on the timeline moves: clips, notes, the loop's range and
  the playhead are all kept in beats.
- **Bars everywhere.** Every typed position and every view that prints one reads its bar
  through the list, and its beat in the bar's own beat ([Units](#units)), with the
  views' layouts otherwise unchanged: `status`, `seek`, `arrangement`, `notes`,
  `controllers`, `points`, `loop`, the replies of the clip, note, controller and point
  commands. A signature change moves no beat, so it may print a position again in
  other numbers: beat 22 is `6:3` in 4/4, `8:3` in 6/8 and `6:2` in 2/2. A clip's
  length in bars, in `arrangement` and in `clip new`, is counted as the ruler counts
  bars from the clip's start: a short bar counts as one bar, and a bar of another
  signature as one of its own, so `clip new Bass 8 2` before a change to 3/4 at bar 9
  is 4 + 3 beats long. A clip's content offset reads through the list as if the
  content began at bar 1.
- **Nothing heard depends on a signature.** The timer never reads them as it plays: the
  bounce is the same bytes, and the saved graph is the same but for the timer's list
  (`modular.timer/2`, [graph-persistence.md](graph-persistence.md)). A timer in 4/4
  alone still saves `modular.timer/1`, so a project in 4/4 saves the bytes it did.
- **Each command is one batch**, and one step of undo when it changes something: a
  refusal changes nothing, and so does what the list already holds. The list is a
  setting of the timer, set between two blocks while playing, so it builds no Engine.
- **The view data** carries the list on the transport, each change with the bar it
  starts, and `view` prints one `signature` record each (see [View data](#view-data)).

## The tempo lane

Status: automation ticket 08 (`.scratch/automation/issues/08-the-tempo-lane.md`).

The **tempo lane** draws the tempo along the timeline, as a control's [lane](#lanes)
draws a control: points in beats, each a tempo in beats per minute from 1 to 1000, with
the shape of the segment that leaves it, held, straight or curved. In the graph it is
the tempo line of the transport's loop node ([node-io.md](node-io.md#loopnode)), beside
the timer: the timer keeps the tempo set by hand and counts by it, and the loop node,
which knows the beat heard, plays the lane into the anchors it sends
(`apps/daw/TempoLane.h`).

```
daw> lane add tempo
added a lane to the tempo
daw> point add tempo 9 120
added point 2 to the tempo at bar 9:1, 120 bpm
daw> point add tempo 17 90
added point 3 to the tempo at bar 17:1, 90 bpm
daw> points tempo
1. bar 1:1, 120 bpm, straight
2. bar 9:1, 120 bpm, straight
3. bar 17:1, 90 bpm, straight
daw> tempo 100
tempo 100
daw> lane enable tempo
the tempo lane on
```

- **The commands** are a control lane's with `tempo` for `<track> <control>`:
  `lane add tempo`, `lane remove tempo`, `lane enable tempo`, `points tempo`, and
  `point add`, `move`, `shape` and `remove` on `tempo`, each as on a control's lane, a
  value typed and printed as a tempo, `120 bpm`. The word `tempo` where a lane is named
  is always the tempo lane, so a track named `tempo` is named there by its number or
  its id. A new tempo lane has one point at bar 1 holding the hand-set tempo, its
  segment straight, so nothing heard changes; without it the hand-set tempo is heard.
- **What is heard.** The loop node plays the lane as tempo steps, each an ordinary tempo
  anchor ([ADR-0012](adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md)):
  every point on its own beat's frame, the frame a clip would send a note at that beat,
  and a straight or curved segment between two different tempos at each frame of the
  lanes' grid, 48 frames at 48 kHz, counted from the frame Play, a seek or a loop's
  wrap started from. A held segment, and one between two equal tempos, steps only on
  its points, so the song above plays bars 1 to 8 at 120 exactly. No node that follows
  the beat changes: every note lands where the anchors put it, on its beat, and a song
  with a tempo lane bounces the same bytes at every block size.
- **A loop and a seek.** The loop node knows the beat heard, which the timer does not
  after a wrap, so a loop over a tempo change plays every pass at the tempo the lane
  gives there, each pass alike, and a seek lands at the lane's tempo at the beat sought.
- **`tempo` overrides it.** `tempo <bpm>` sets the hand-set tempo and, with a tempo lane
  on, overrides it, as a hand on a control overrides its lane
  ([Override](#override)): the hand-set tempo is heard, from the beat heard, until
  `lane enable tempo` or `lane enable all`, which counts the tempo lane among the others.
  A tempo equal to the hand-set one still overrides. `tempo` alone prints the hand-set
  tempo, as before, and changes nothing; Play does not enable the lane. The override is
  the loop node's tempo-line switch, saved and undone like any edit.
- **Seconds follow the lane.** `arrangement`'s seconds and the bounce's length are
  worked out by the steps the loop node plays, at 48 kHz (`secondsAt` in
  `apps/daw/ViewData.h`, `LoopNode::framesToBeat`); overridden or absent, by the
  hand-set tempo, as before.
- **A bare timer.** A project whose transport is a bare timer gets the transport
  supernode at `lane add tempo`, in that batch, as at its first `loop`, and one `undo`
  gives the bare timer back. The other tempo lane commands are refused there,
  `error: lane: the tempo has no lane`, and upgrade nothing.
- **Each command is one batch** and one step of undo when it changes something; a
  refusal changes nothing. The lane, its points and its override are settings of the
  loop node, so while playing they build no Engine, except where the first replaces a
  bare timer.
- **Saved** as the points drawn and the switch, in the loop node's `modular.loop/2`
  ([graph-persistence.md](graph-persistence.md#timeline-representation)); a loop node
  with no tempo lane saves `modular.loop/1`, so a project without one saves the bytes
  it did, and one saved before the tempo lane opens with none.
- **The view data** carries the lane on the transport, and `view` prints a `tempo-lane`
  record after the time signatures, its points after it (see [View data](#view-data)).
  `status` prints the hand-set tempo.

## Verification

`daw_tests` (`tests/test_daw_session.cpp`) drives the session with command text and
builds every soundfont and MIDI file it uses. It checks the
project's and the track's shape node by node, the views character by character, the
naming and position rules, that each failed command changes nothing at any depth, and
the bounce: the WAV's format, the ring-out, the same bytes at four block sizes, the
graph and the playhead left as they were, the clipped-sample count and an empty
project. It also drives each of ticket 11's commands: its effect on the views, the
graph and the bounce (a renamed or moved track bounces the same bytes; a removed clip
bounces as a song that never had it; a removed track leaves nothing in a saved file),
each refusal changing nothing, the naming rules, `help` and scripts; and several clips
removed by one `clip remove`, named by name, number and id as the arrangement printed
them before it, undone and redone as one step, and refused whole, changing nothing,
when a clip is missing or named twice. For ids and the
view data it checks that the views print each id, that every command taking a track or
a clip accepts one, that ids survive renames, moves and removals of others, that an id
naming nothing changes nothing, that a name of the id form is refused, what
`Session::view()` holds, the `view` form, and that two runs of the same commands mint
the same ids. For undo and redo it checks that after each command `undo` gives back
the view, the saved bytes and the bounce from before it and `redo` those from after it;
that an undone `track remove` returns the same node with the same ids while its
soundfont file is gone from disk; what each prints; what is and is not a step; that a
command failing halfway leaves the saved bytes and the journal as they were; that
`new` and `open` empty the journal; that undoing back to the saved state reads as
saved; and that the problems print after both. For the clip commands it checks each
one's effect on the views, the saved file and the bounce: a new clip sounds nothing; a
copy bounces as the same file imported there and stays as it was when its source is
trimmed or removed; a trimmed clip bounces as the notes inside its window imported
there, and trimming back gives the saved bytes and the bounce from before; a split
clip bounces the same bytes, but for a note crossing the split, which ends there; each
refusal changes nothing; and undo and redo of each. For the notes it checks the notes
view and the view data of an imported part with a pedal, a pitch bend, a note-on with no
note-off and a note-off that ends nothing; that two note-ons of one key pair oldest
first; that notes written into an empty clip read and bounce as the same notes imported
there, on the frames the clip formula gives; that each of move, resize, velocity and
remove, of one note and of several, reads and bounces as the expected notes imported;
that every message that is not a note stays in place through each note command; when
the content and the window grow; that each refusal changes nothing; undo and redo of
each; and that `audition` sounds a one-note bounce of the key on the test's device,
changes nothing, is no step of undo and runs while playing. While playing, what the
device hears is the song's blocks with the key from the next block, sample for sample,
where the two do not overlap; the device is opened once across Play, Stop and
auditions, and with the setting off an audition opens it and it closes once the key has
rung out.

`daw_playback_tests` (`tests/test_daw_playback.cpp`) covers the Engine while stopped, at
block sizes 1, 7, 64, 97, 509 and 512. Stop drops the blocks the device held, so what is
heard is the song to the beat heard, sample for sample as its bounce, and then what the
Engine sounded at the beat made, sample for sample as the bounce of the notes stopped
there, its first 10 ms faded in: the release of a note held across Stop, and of a note
begun in the dropped blocks only its millisecond of release; the playhead stays at the
beat heard; a key auditioned after Stop is heard sample for sample
as its bounce; a Play after Stop goes on with the same Engine, the release ringing into
it; an audition on a track with its volume and pan set is heard
sample for sample as the bounce of a one-beat note on that track, and not at all once it
is muted; a second key on a track releases the first where it begins, as the bounce of
the two notes (at 1, 7 and 64 frames, where it begins on a beat a double holds within
the first key's hold); a key held while a track is added sounds on whole, and a track
removed while its key is held is silent from the next block; with a node delaying one
track by 37 frames, the playhead is the beat 37 frames behind the frame heard, with the
device holding blocks and without, at two tempos, and Stop leaves it there; `new`,
`open` and `bounce` halt what rings and the Engine starts again at once,
while one that fails halts nothing. `track add` builds a track's live notes, and the
project saved before automation opens without them and saves the bytes it was, gains
them at its first audition as one step of undo, and an undo of that step while the key
is held releases the key. `live_event_node_tests` (`tests/test_live_event_node.cpp`)
covers the live event node: each event on the frame it was asked for at every block
size, what it holds sent at once when flushed, nothing held from a running life before,
and its codec saving only its subtype and refusing anything else.
`daw_cli_tests` (`tests/test_daw_cli.cpp`, native builds only) runs the real program
with a script that builds a song of three tracks and bounces it, and checks the exit
status, the WAV and that the program prints and bounces what the session does. It also
runs a script that builds and saves a song and prints `view`, then a second program
that opens the file and prints `view` again, and compares the two byte for byte; the
script writes and edits notes first, so the comparison covers them, and then a clip's
controller messages.
`daw_controller_tests` (`tests/test_daw_controllers.cpp`) covers a clip's controllers
by command, on a made-up part with a pedal, a mod wheel, a pitch bend and a channel
pressure on two channels: `controllers` of all and of one, messages outside the window
marked; the view data and the `view` records; the notes view counting controllers among
the other messages; each of add, move and remove, a pedal block as one step of undo;
each refusal changing nothing; undo and redo of each giving back the view, the saved
bytes and the bounce, and a move that changes nothing being no step; each command that
changes what a controller sets changing the bounce; save and reopen; and, while playing,
every command, undo and redo building no Engine; and a split's second half listing the
pedal held across the cut as heard at its start. `node_tests` checks the clip's chase by
the MIDI it sends (`tests/test_clip_controllers.cpp`), with a clip split across a held
pedal: sought into the second half, or looped inside it, the pedal is down, and played
from beat 0 it goes down and up on the same frames as before the split.
`daw_gui_window_tests` runs the same program on a log the window made: the console's
lines from a session of gestures on a new project, replayed by `daw_cli --script`, save
and bounce the bytes the window saved and bounced, and a fresh program that opens the
file prints the window's view data again but for the playhead. The session draws lanes,
modulators, a clip's controllers, the tempo lane and time signatures too
([daw-gui.md](daw-gui.md#the-claim)).
`main_output_tests` covers the main output node and its codec.
`daw_mixer_tests` (`tests/test_daw_mixer.cpp`) covers the mixer: the strip's and the
solo node's shape, kept in step as tracks come and go; each command's text, the `mixer`
view and the view data; refusals changing nothing; -6 dB halving the samples, pan, mute
and solo by samples, solo leaving mute settings alone; the bounce using the mix, through
Save and Open and with every annotation stripped; undo of each command giving back the
view, the saved bytes and the bounce; a value change leaving the graph's shape alone; a
`gesture` run undone as one step; a project saved before strips, held in the test as the
bytes `daw_cli` wrote, bouncing as a song made today does, gaining its strips at its first
mixer command and saving its own bytes again after `undo`; a track that cannot take a
strip left without one; and, while playing, each mixer command heard from the block
after its ramp with `undo` and `redo`, the meter levels, and the meters following a
track added and removed.

Play is tested without a sound card: the tests give the session a device of their own
and step the play loop by hand, one block at a time. Play, Stop and Play again match a
bounce of the same passages sample for sample; a seek while playing falls silent and
plays the new beat as the bounce does, drops what the device held so the beat sought is
heard next, as the bounce plays it, and keeps the playhead at the beat sought until the
device plays it; a tempo change lands the next note on the frame
the timer's anchor gives; each command that runs while playing, and each refusal, is
checked, as are `quit` while playing, a failing device and the worker thread's start
and stop. The device's setting is tested the same way: always on, Play and Stop open
it once and never close it; off, each Play opens it and each Stop drops its queue and
closes it once the release after it is quiet; a device that is not yet running holds the song back, which then starts
with its first sample; the playhead while playing is the beat of the block the device
plays now; and a failed device closes and opens again at the next Play. Stop, with a
test device that holds the last blocks it was given, sets the playhead to the beat of
the block the device plays and drops the rest, so nothing more of the song is heard but
the release of the note it held; the next Play starts at that beat and is the bounce
from there; with the loop on, the beat is kept on the lap before the wrap and the next
Play goes round it; off, the device closes without playing them, once the release is
quiet; and a key still sounding is released with the song. On the device's thread, a
command answers while the device's write is held, and after Stop and what rings the
device hears only silence; with a device that queues, the beat printed at Stop is the
one `status` printed with the device's write held, and after the drop the held note's
release, within a block, then only silence; and a seek made while the device's write is held gives the beat
sought in `status` before the device's thread has dropped anything, and after the drop
the device hears the new place. One test plays on the worker thread, unpaced, while the session reads
`status`, `tracks`, `mixer` and `arrangement` hundreds of times, so the play loop's
meters and the views read beside each other. Real sound is checked by hand (walking-skeleton ticket 12).

Editing while playing is tested the same way: a clip removed mid-song is silent from the
next block and its held note released, and `undo` brings it back; a removed track comes
back sounding on `undo`; a track added mid-song sounds from the current place and no
note that began earlier, also when a tempo change falls between the same two blocks; a
track that is not touched plays through fourteen edits
elsewhere, undo and redo among them, sample for sample as an uninterrupted run; a clip
moved while it holds a note releases it and plays on as the bounce of the moved song
does; a clip trimmed, split, copied, made and renamed, and a gesture's run, each with
`undo` and `redo`; a value change builds no Engine and a structural edit builds one; a
transport replaced while playing plays on from the same place; an edit the loop cannot follow is refused
and, taken back, leaves the song playing; and forty rounds of fifteen commands, a track added and removed with the meters read among them, run
beside a real play thread with no deadlock and no failure. `daw_transport_tests` plays
the loop switched on, off and moved mid-song, and the first `loop` on a project saved
before it, with its `undo` and `redo`, all while playing.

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
check, a track deleted through the plain graph calls leaving no trace in any view but
the gap in the ids, also after save and reopen; and a missing soundfont named relative to the project file. The
workspace's constraint runner is covered in `authoring_tests`. `daw_cli_tests` runs a script on a
project with a violation and a missing soundfont and checks that the problems print
after Open, after a change, on request and before bounce, and that it exits with 0.

`daw_transport_tests` (`tests/test_daw_transport.cpp`) covers the transport and the
loop: a new project's transport supernode, node by node; the `loop` command's forms,
its refusals changing nothing, and each step of undo; the range and switch saved and
reopened; a bounce with the loop on giving the bytes of one with it off and leaving
the loop as it was. It steps the play loop by hand with the loop on: several wraps,
falling inside blocks, sound as the bounce's passages laid end to end, sample for
sample; Stop inside the loop and Play again go on from the beat heard; a note held
at the loop's end is released at the wrap; and a seek inside, beyond and before the
range, and a tempo change, land where the anchors say. It opens
`tests/fixtures/daw-project-before-transport.modular`, a project saved by the walking
skeleton with a bare timer: it opens with no problems, bounces the bytes the same song
built today bounces, plays as its bounce, takes a track and, undone, saves the bytes
it saved as opened; its first `loop` that sets something upgrades it, bounces the same
bytes, saves and reopens, and one `undo` gives back the bare timer and those bytes. Its
first mixer command and its first `loop` each upgrade it in their own step of undo, in
either order.

`daw_signatures_tests` (`tests/test_daw_signatures.cpp`) covers the time signatures:
each `signature` command, each refusal changing nothing, undo and redo; typed positions
and printed bars through changes to 3/4, 6/8, 7/8 and 2/2, worked out by the test, each
beat counted in its bar's own and a clip's controller messages among them; every 32nd
note printed and read back to its beat; a change that prints every position again,
in `notes`, `points`, `controllers`, `status`, `loop` and `arrangement`, and moves no
beat; short bars counted in their own beats; a change
keeping its beat when an earlier one changes; no clip, note, loop range or playhead
moving; the bounce and the saved graph, but for the timer's list, unchanged; save and
reopen; a change while playing building no Engine; the project saved before automation
opening in 4/4 and bouncing the bytes it did; and a bare timer's list kept through the
loop's upgrade. `daw_cli_tests`' fresh-process comparison of `view` covers them too.
`daw_tempo_lane_tests` (`tests/test_daw_tempo_lane.cpp`) covers the tempo lane: a new
lane changing no sample; a ramp, a held and a curved segment landing each note on the
frame the steps put it, worked out by the test, at block sizes 17, 64, 97, 509 and 512;
`tempo` overriding the lane and `lane enable` playing it again, Play not enabling it; a
loop over a tempo change playing each pass alike, sample for sample; a seek into a
ramp; the views' seconds and the bounce's length through the lane; every command, its
refusals, undo and redo; save and reopen; edits while playing building no Engine; the
project saved before automation opening with no lane and bouncing its bytes; and a bare
timer upgraded at `lane add tempo` and given back by one `undo`. `daw_cli_tests`'
fresh-process comparison of `view` covers the lane too.
`daw_controls_tests` (`tests/test_daw_controls.cpp`) covers the controls: what `controls`
and `view` print; `set` moving each as its mixer command does, sample for sample; a
gesture's run as one step; a track made before strips; a control the DAW cannot read; a
chain on every control leaving the bounce the same at every block size; `set` while
playing building no Engine; and the project saved before automation
(`tests/fixtures/before-automation/`) bouncing the bytes it did.
`daw_lanes_tests` (`tests/test_daw_lanes.cpp`) covers the lanes: a new lane changing no
sample; each point heard from its own beat's frame, worked out by the test, at every
block size; ramps in decibels, `-inf`, held and curved segments and a flag's lane; the
point commands and their refusals; the override and `lane enable`; save, reopen and every
annotation stripped; and, while playing, a lane added building one Engine and a point
edit none.
`daw_modulators_tests` (`tests/test_daw_modulators.cpp`) covers the LFO and the envelope
follower: a new one changing no sample; an LFO heard on the frames its phase works out
to; a follower hearing the instrument before the strip; modulators and lanes on depths
and rates; every pass of a loop alike; attack and release; `mod remove`; refusals, undo,
save and reopen; and edits while playing. For an LFO's length and phase (ticket 21) it
covers `mod length` with every length of the list and milliseconds, and `mod phase`,
as `controls` and `view` print them; their refusals and undo; a square on the mute
heard on the grid frames the test works out, in beats through a tempo lane and in
milliseconds unmoved by it; Play at a later bar, a seek and every pass of a loop
swaying as the bounce sways there; the same bytes at every block size, over a tempo
lane, after save and reopen and with every annotation stripped; a lane on the rate
holding across a switch to milliseconds; both as value changes while playing; and the
project saved before ticket 21, which opens, bounces the bytes it did and saves them
again.
`daw_instrument_controls_tests` (`tests/test_daw_instrument_controls.cpp`) covers the
instrument's controls: each of the seven carrying its controller; the pedal holding
notes; a clip's controller heard as the same value set by hand and as a lane on the
control; a seek and a loop hearing what was set before them; controller modulations on
any control; a follower refused; and an older track ignoring its controllers until
`track sound`.
`daw_automation_demo_tests` (`tests/test_daw_automation_demo.cpp`) is the automation
claim's demo (ADR-0012). The falsifier's song, a script with a volume lane, a tempo
curve, a pan LFO, a clip with a sustain pedal and an envelope follower, bounces the same
bytes through the real `daw_cli` and through the session at block sizes 17, 64, 97, 509
and 4093, each a fresh graph; each held point of its volume lane is heard from the frame
its beat falls on, worked out by the test from the tempo lane; stripped of every
annotation, or with the clip's pedal drawn as a sustain lane and the pedal's controller
modulation removed, it bounces the same bytes. A track given an LFO, a follower and a
controller modulation lists its controls with `controls`, and every one takes a lane and
an LFO through the same commands, each heard first inside a stretch of the song of its
own, the same at two block sizes a step; a control added to the table later is covered
with no change to the test. A script using every feature saves and prints `view`, and a
fresh `daw_cli` opening the file prints it again, but the timeline position, and bounces
the same bytes. The cases that run the real `daw_cli` are native only. Against the
block-latched kernel kept beside the spec as a diff, every case but the last fails.
`daw_rules_tests` covers the third rule in both shapes and each way of breaking it,
and that a project with the transport role stripped still bounces the same bytes.
