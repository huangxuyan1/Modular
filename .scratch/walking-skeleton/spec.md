# Spec: The walking skeleton — a DAW project that is nothing but an authored graph

Status: ready-for-agent
Date: 2026-12-04

This spec turns the roadmap's next claim into buildable work:

> A project that is nothing but an authored graph holds a few tracks of MIDI clips on a
> timeline, plays and stops, and bounces to WAV through the soundfont node, driven from a
> command line with text views.
>
> Falsified by: a track or clip concept forced into the kernel or the workspace, or a track
> list held anywhere but the graph.

It builds on these settled records and does not reopen them, except where
[Changes to earlier decisions](#changes-to-earlier-decisions) says the user did:

- [What is the recognizable-DAW acceptance test?](../roadmap/issues/05-recognizable-daw-acceptance-test.md)
  (the milestone and this claim);
- [The constraint mechanism and the annotation layer](../roadmap/issues/06-constraint-and-annotation-layer.md)
  and [ADR-0005](../../docs/adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md)
  (a track is a supernode with a role, a clip is one primitive node, one project file in two
  parts, annotations, constraints and violations);
- [The realtime callback probe](../roadmap/issues/08-realtime-callback-probe.md) (the block
  loop survives a real callback; live editing is gated by ticket 10).

The user answered eleven questions in a grilling on 2026-12-03 and 2026-12-04. Decisions
marked **(user)** are theirs. Decisions marked **(policy)** are node, codec or app policy
that the user delegated to the grilling session, which decided and reported them.
[Decided while writing this spec](#decided-while-writing-this-spec) lists the few details
this spec had to fix itself.

## Problem Statement

Modular's experiment is whether a DAW can emerge from a small graph language instead of
being built into its kernel. So far that has been shown in pieces: supernodes, identity,
persistence of plain graphs, a soundfont instrument, an event merge. Nobody has yet made a
song with it. There is no timeline, no clip that knows where it sits in a song, no way to
play from the middle and stop, no project file that holds tracks, and no program a person
can drive to arrange a few MIDI clips and get a WAV.

The usual way to build that is an app with its own model of tracks and clips, converted
into a graph for the engine. That design would end the experiment: the graph would become
an output and the views would read the app's model. The user needs the opposite shown
end to end: a project that is only an authored graph, where the track list, the
arrangement and the sound are all read from that graph, and where neither the kernel nor
the workspace learns what a track or a clip is.

## Solution

A small command-line DAW, `daw_cli`, whose project is an ordinary Modular graph saved in
one project file.

The user starts it, makes a project, sets a tempo, adds tracks that each play a soundfont,
imports MIDI files onto them as clips at chosen bars, looks at the track list and the
arrangement as text, plays and stops with real sound on Windows, moves the playhead, saves,
reopens and bounces the song to a WAV file.

Underneath, every one of those things is graph:

- the transport is one timer node that tells the tracks when to play and from which beat;
- a track is a supernode that declares the DAW's Track role;
- a clip is one node inside its track that holds its own start and notes in beats;
- the instrument is a supernode that declares the Instrument role and wraps the soundfont
  node;
- the track's name and its place in the order are annotations on the track itself;
- the views are functions of the graph and its annotations, with no list kept beside them.

The user never wires anything. They type DAW words, and templates in the app make the
nodes, the wires and any wrapper. The graph stays open to scripts and other apps, so the
DAW checks four rules and reports what breaks them, and any node can raise a warning about
itself.

## User Stories

### Starting, saving and opening

1. As a musician, I want to start `daw_cli` and get a prompt, so that I can type one
   command at a time and read plain text back.
2. As a musician, I want `new` to give me an empty project that is ready to play, so that I
   do not build a transport or an output myself.
3. As a musician, I want `save` to write my project to one project file, so that I can
   close the program and come back.
4. As a musician, I want `open` to bring back every track, clip, name, order, tempo and
   soundfont choice exactly, so that a saved project is the same project.
5. As a musician, I want `new`, `open` and `quit` to tell me when I have unsaved changes
   and act only when I repeat the command, so that I do not lose work by one slip.
6. As a musician, I want to start the program with a project file as its argument, so that
   I open a song in one step.
7. As a script author, I want `daw_cli --script <file>` to run the same commands from a
   file and exit, so that a demo or a build check drives the DAW without a person.
8. As a script author, I want the exit status to be non-zero when a command failed and
   zero otherwise, so that a build check can tell.
9. As a musician, I want `help` to list the commands, so that I do not need the docs open.

### Tempo and the timeline

10. As a musician, I want one tempo for the project in beats per minute, so that the song
    has a speed.
11. As a musician, I want a clip placed at bar 9 to start 15 seconds in at tempo 128 and 30
    seconds in at tempo 64, so that clips follow the tempo as they do in other DAWs.
12. As a musician, I want changing the tempo to leave every clip and note where it is in
    bars and beats, so that a tempo change never edits my arrangement.
13. As a musician, I want the tempo saved with the project, so that the song sounds the same
    when I reopen it.
14. As a musician, I want to type a position as a bar, or as a bar and a beat such as
    `9:3`, so that I work in musical time.
15. As a future user, I want tempo changes inside a song and time signatures to be possible
    later without changing any saved clip, so that today's projects survive those features.

### Tracks

16. As a musician, I want `track add <name> <soundfont file>` to give me a track that plays
    that soundfont, so that one command makes something I can put clips on.
17. As a musician, I want to choose the soundfont's preset when I add a track, so that a
    General MIDI soundfont can give me a bass on one track and strings on another.
18. As a musician, I want `track sound` to point a track at another soundfont file or
    preset, so that I can change an instrument or repair a lost file.
19. As a musician, I want `track rename`, so that a track's name says what it is.
20. As a musician, I want `track move` to change where a track sits in the list, so that
    the order is mine.
21. As a musician, I want `track remove` to take a track and everything in it away, so that
    nothing of it is left in the project or the file.
22. As a musician, I want to name a track by its name, or by the number the views print
    when two share a name, so that every track can always be addressed.
23. As a musician, I want several tracks to use the same soundfont file without the project
    file growing, so that a large soundfont costs nothing extra per track.

### Clips

24. As a musician, I want `clip import <track> <MIDI file> [position]` to put that file's
    notes on the track as one clip, so that I arrange with material I already have.
25. As a musician, I want the clip's notes to come in at their beat positions and play at
    my project's tempo, so that an imported file follows my song, not its own tempo.
26. As a musician, I want the clip named after the file by default, so that I can tell
    clips apart without typing names.
27. As a musician, I want the notes kept inside the project, so that I can move or delete
    the MIDI file afterwards.
28. As a musician, I want `clip move` to put a clip at another bar, so that I can
    rearrange.
29. As a musician, I want `clip remove`, so that a clip I do not want is gone.
30. As a musician, I want clips on one track to be allowed to overlap, so that the skeleton
    does not invent a limit ticket 06 did not set.
31. As a musician, I want to name a clip by its name or by its number in the track, so that
    two clips called "verse" can both be addressed.

### Views

32. As a musician, I want `tracks` to list each track with its number, name, instrument and
    how many clips it holds, so that I see the song's parts.
33. As a musician, I want `arrangement` to list each track's clips with their start, length
    and the seconds that start falls at, so that I see the song laid out in time.
34. As a musician, I want `status` to tell me where the playhead is and whether it is
    playing, so that I know where Play will start.
35. As a musician, I want a supernode the DAW does not recognize to appear in the views with
    a plain generic line, so that nothing in my project is hidden from me.
36. As a musician, I want the views to print the same text after save and reopen, so that I
    can trust the file.

### Playing

37. As a musician on Windows, I want `play` to start real sound and give the prompt back at
    once, so that I can type while it plays.
38. As a musician, I want `stop` to silence held notes and remember where it stopped, so
    that the next `play` continues from there.
39. As a musician, I want `seek` to move the playhead while stopped or while playing, so
    that I can jump to the chorus.
40. As a musician, I want a note that began before the place I start from to stay silent,
    so that playing from the middle never produces a stuck or partial note.
41. As a musician, I want to change the tempo while it plays and hear later notes at the
    new speed without held notes being cut, so that the tempo is a live control.
42. As a musician, I want an edit typed during playback to be answered with "stop before
    editing", so that I know why it did not happen.
43. As a user on another system, I want `play` to say there is no sound device and
    everything else to work, so that I can still arrange and bounce.
44. As a future user, I want editing while playing to be possible later, so that the prompt
    staying live during playback is not wasted.

### Bouncing

45. As a musician, I want `bounce <file>` to write the whole song to a WAV file, so that I
    have something to share.
46. As a musician, I want the bounce to keep the ring-out after the last note, so that the
    ending is not cut off.
47. As a musician, I want the bounce to leave my playhead where it was, so that bouncing
    does not disturb my place.
48. As a musician, I want the bounce to tell me how many samples it had to clip, so that I
    know when several loud tracks overloaded it.
49. As a script author, I want a bounce on a machine with no sound card to give the same
    bytes as on any other machine, so that a build check can compare it.
50. As a project owner, I want the bounced graph to be the very graph that plays, with no
    node added, removed or swapped, so that what I bounce is what I heard.

### Linked files

51. As a musician, I want my project file to name each soundfont file and not hold it, so
    that the project stays small and a 140 MiB soundfont is usable.
52. As a musician, I want the name saved as a path relative to the project file, so that I
    can move or send the folder that holds both.
53. As a musician, I want my user name never written into a project file, so that I can
    share projects safely.
54. As a musician, I want a project whose soundfont file is missing to open anyway, so that
    one lost file does not lock me out of my song.
55. As a musician, I want that track to play silence and the program to say which file it
    cannot find, so that I know what to fix.
56. As a musician, I want saving such a project to keep the link, so that putting the file
    back repairs it.
57. As a future user, I want audio files to be linked the same way when audio tracks
    arrive, so that audio is never stored inside a project.

### Trouble: violations, warnings and failures

58. As a musician, I want any node to be able to warn me about itself, so that the DAW does
    not need to know every instrument's ways of going wrong.
59. As a musician, I want warnings printed after Open, after each command and before Play
    and Bounce, so that I cannot miss a silent track.
60. As a musician, I want `problems` to list every violation and warning again, so that I
    can check the project's health when I choose.
61. As a project owner, I want a project that another tool edited into a broken shape to
    open and list what is broken, so that it is never refused and never silently repaired.
62. As a project owner, I want a track that lost its wiring to be reported as "cannot be
    heard", so that the arrangement never shows a clip I cannot hear without telling me.
63. As a project owner, I want a clip node placed outside any track to be reported, so that
    nothing sounds without a view showing it.
64. As a project owner, I want Play and Bounce to say they cannot run when the project has
    no timer, two timers, no main output or two, so that they never guess.

### The claim itself

65. As the project owner, I want the kernel to learn no DAW word from this work, so that the
    experiment's premise holds.
66. As the project owner, I want the workspace to learn no DAW word either, so that the
    track and clip concepts stay in the app.
67. As the project owner, I want a track deleted through the plain graph calls, not through
    the DAW, to vanish from every view with nothing left over, so that I know no track list
    exists beside the graph.
68. As the project owner, I want stripping every annotation to leave the bounce identical
    byte for byte, so that I know presentation data never changes what is heard.
69. As a future app author, I want an instrument to be anything that turns MIDI into audio,
    so that a synth or a plugin can replace the soundfont without changing what a track is.
70. As a future app author, I want an audio track or a return track to fit beside today's
    Track role without changing it, so that the skeleton's rules do not block them.

### The Windows editor

71. As a user of the Windows graph editor, I want it to look and behave as it does today,
    so that this work costs me nothing there.
72. As a user of the Windows graph editor, I want my version 1 and version 2 graphs to keep
    opening, so that no old file is stranded.
73. As a user of the Windows graph editor, I want it to refuse a DAW project with a clear
    message and keep the graph it had, so that a file it cannot show never half-opens.

## Implementation Decisions

### Layers

- **Kernel.** One addition: a call on `Node` that returns the node's warnings, empty by
  default (see [Node warnings](#node-warnings)). Nothing else in the kernel changes. No
  transport, tempo, beat, clip or track reaches it. **(user, Q6)**
- **Nodes.** New primitives: the timer node, the clip node and the main output node. The
  soundfont node learns to be linked to its file and to play silence when that file is
  missing. The MIDI file reader learns to hand out beat positions. New codecs for each.
- **Workspace.** Annotations and the app part of the project file; file format version 3
  with supernodes and boundary nodes; running an app's constraint checks; a query for every
  node warning in a project. All of it is media-neutral.
- **App.** A new `apps/daw/` holding the Track and Instrument roles, their checks, the
  whole-project checks, the templates, the session, the text views and the `daw_cli`
  program. The words "track" and "clip" are spelled here and nowhere below.
- **Windows editor.** Node positions become annotations; behaviour is unchanged.

### Units

- A **beat** is one quarter note, always, whatever the time signature. A MIDI file's ticks
  count the same unit. **(user, Q2)**
- **Tempo** is beats per minute. The project has one. **(user, Q2)**
- A timeline position, a clip's start, a clip's length and a note's time are beats, held as
  doubles and saved with 17 significant digits, as the existing codecs save doubles.
  Nothing saved holds a bar number or a time in seconds. **(policy)**
- A **bar** exists only in views and in what the user types. One function in the app turns
  a beat into a bar and a beat, assuming four beats to a bar: bar = floor(beat ÷ 4) + 1.
  **(user, Q2; policy)**

### The timer node

- One primitive node with no inputs and one event output of a new transport event subtype.
  It holds the timeline position in beats and the tempo. **(user, Q1 and Q2)**
- The app calls play, stop, set-position and set-tempo on it. Each call is safe beside
  `process()`, in the way the manual trigger node's press is, and takes effect at the start
  of the next block. **(policy)**
- The position survives Stop and a rebuilt Engine. It is not saved in the project: it is
  where the user is, not what they authored. The tempo is authored and is saved by the
  node's codec. **(policy)**
- Where it stops is where the next Play starts. Reset is set-position to zero. **(user, Q1)**
- It has no loop and no position output. Loop is a later node, to be grouped with the timer
  in a transport supernode; tracks will see the same single wire. **(user, Q1)**
- It knows beats and tempo, so it is not medium-neutral and does not belong with the
  medium-neutral basic nodes. **(policy)**

### The transport message

- The timer's output carries one message type, an **anchor**: "at this frame the timeline
  is at beat B and moves at tempo T". It has three kinds. **(policy, from Q1 and Q2)**
  - *play from*: the timeline jumped, by Play or by a seek. A clip releases what it holds
    and looks for notes from B.
  - *tempo*: the speed changed and the timeline did not jump. A clip keeps its held notes
    and its place.
  - *stop*: a clip releases what it holds.
- Nothing is sent between anchors. A clip follows the last one. **(user, Q1)**
- A clip works out each note's frame directly from its beat:
  due frame = F + round((b − B) × frames per beat), where F is the anchor's frame.
  Nothing is added up block by block, so timing is exact to the sample and does not depend
  on block size. **(policy)**
- At a *tempo* anchor, notes before the anchor's beat are emitted under the old anchor.
  The choice is made by beat, not by frame, so no note is sent twice or missed. **(policy)**
- Set-position while playing sends a *play from* anchor. Set-tempo while playing sends a
  *tempo* anchor from the current beat. On Stop the position becomes the last anchor's beat
  plus the frames since it divided by frames per beat. **(policy)**
- The message fits the kernel's 32-byte event payload with room to spare.

### The clip node

- A new primitive node, not a subclass of the existing MIDI block node. It has one
  transport input and one MIDI output. **(policy; ticket 06 required it)**
- It keeps its start in beats, its length in beats and its notes as (beat from the clip's
  start, MIDI message). Its codec saves exactly that. **(policy)**
- The length is set at import from the MIDI file's end-of-track tick. The arrangement prints
  it. Nothing heard depends on it. **(policy)**
- Starting inside a clip, a note whose note-on lies before the start beat is not sounded:
  the clip begins with the first message at or after that beat, and a note-off without its
  note-on is dropped. **(policy)**
- It counts held notes per channel and key, so Stop and a seek release every note,
  including two of the same key. **(policy)**
- The existing MIDI block node and MIDI file node stay as they are.

### MIDI import

- The MIDI file reader gains a way to hand out each message's beat position, which is its
  tick divided by the file's division, and the file's end in beats. It already has both
  numbers in hand while it works out seconds. **(policy)**
- A clip takes the beat positions. The file's own tempo events are ignored and the
  project's tempo applies. **(user, Q2)**
- The MIDI file node, what it saves and the web render keep using the file's own tempo in
  seconds, unchanged. **(policy)**
- Files with SMPTE timing stay refused, as today.
- Notes are stored inside the project. The original file is not needed again. **(user)**

### The main output and how sound leaves

- The project's top level ends in one **main output** node: stereo audio in, nothing out.
  It opens no device. After each block, whatever runs the engine takes that block from it.
  **(user, Q3)**
- It lives in the nodes layer with a codec, so a project can save it. **(policy)**
- **Bounce** runs the engine as fast as it can and writes the blocks to a WAV file.
  **Play** runs the engine in step with the sound card. Both use the same graph, unchanged.
  **(user, Q3)**
- For Play the app keeps a private graph of its own: a source node that hands on one block,
  wired into the existing Windows audio output node. Each turn of the play loop runs the
  project's Engine for a block, copies the main output's block into the source, and runs
  the private graph's Engine, which waits when the device queue is full and so sets the
  pace. No new device code is written. The private graph is never authored, never saved,
  and holds nothing about the project. **(policy)**
- The project stores no sample rate. Bounce uses 48,000 Hz; Play uses the rate the app
  opens the device at. **(policy)**

### Project and track shape

```
top level:   timer ─┬─► Bass ─┬─► mix ──► main output
                    └─► Keys ─┘

inside Bass: transport in ─┬─► clip ─┬─► merge ──► instrument ──► audio out
                           └─► clip ─┘

inside the instrument: MIDI in ──► soundfont node ──► audio out
```

- A new project holds three nodes: the timer, an ordinary mix node and the main output.
  **(user, Q4)**
- `makeTrack` is a template in the app. It adds one supernode with a transport input, an
  event merge node, an instrument and a stereo audio output. It wires the timer into the
  track and the track into the mix node, and writes the track's role, name and order as
  annotations. **(user, Q4)**
- The instrument is an argument of `makeTrack`: a function that builds it inside the track
  and returns its MIDI input and audio output. The skeleton has one, the soundfont.
  **(user, Q4; policy)**
- **Instrument is a role.** An instrument is a supernode that declares the Instrument role
  and has one MIDI event input and one audio output. ADR-0005 lets only supernodes declare
  roles, so the soundfont node sits alone inside such a supernode, and the template makes
  that wrapper. Flattening makes it free at run time. **(user, Q5; policy)**
- Importing a clip adds one clip node directly inside the track, wired from the transport
  input to a new input on the merge node. Its name is an annotation. **(user, Q4)**
- The merge node starts with no inputs, gains one per clip, and loses that input when the
  clip is removed. A new project's mix node has one free input; a new track takes a free
  input or adds one, and removing a track frees or removes its input. **(policy)**
- A track has no volume, pan or mute. **(user, Q4)**
- Annotations the DAW writes: `daw.role` (`track` or `instrument`), `daw.name` on tracks
  and clips, `daw.order` on tracks. A new track's order is one more than the highest.
- The user never wires anything and never sees a wrapper; the templates do it. **(user)**

### Roles and rules

The DAW checks four rules. A broken one is reported as a violation after Open and after
each command. Nothing is refused and nothing is repaired. **(user, Q7)**

1. **Track shape.** A supernode that declares the Track role has exactly one transport
   event input and exactly one audio output.
2. **Instrument shape.** A supernode that declares the Instrument role has exactly one MIDI
   event input and exactly one audio output.
3. **One timer, one main output.** The top level holds exactly one of each.
4. **Every clip is in the arrangement and can be heard.** A clip node sits directly inside
   a track, is driven by the timer, and its output leads to the main output.

- Rule 4 is one reachability check. It reports a track not wired to the timer or the mix
  node, a clip not wired inside its track, a track whose clips have no path to audio, and a
  clip node outside any track.
- For rules 1 and 2, other ports are not checked, so later inputs such as automation do not
  break a role. An unknown `daw.role` value, or one on a primitive node, is not a
  violation: the node gets the generic rendering. **(policy)**
- Not violations: an empty project, a track with no clips, a track with no instrument and
  no clips, equal names, equal or missing order numbers.
- With violations of rules 1, 2 and 4, Play and Bounce run and play what the graph plays.
  Without exactly one timer and one main output they cannot run, and say so.
- The Track rule names neither the soundfont nor MIDI. An audio track later is the same
  role with audio clip nodes inside and no instrument; no track kind is stored. A return
  track later is its own role with its own shape rule. **(user, Q4 and Q7)**
- The skeleton only reports. Refusing an edit waits for ticket 07's atomic batches, as
  ADR-0005 says.

### Node warnings

- A **node warning** is something a node reports about itself that the user should know
  and that does not stop it running. **(user, Q6)**
- The kernel's `Node` gains one call that returns the node's warnings as text, returning
  none by default. It sits beside the existing error message call. The kernel never calls
  it. **(user, Q6)**
- It is read on the authoring thread and never from `process()`. Like a codec's Save during
  Run, it may read only authored state that stays stable while processing. **(policy)**
- Warning text follows the project's message style: short, lowercase,
  "context: what went wrong". **(policy)**
- The workspace offers one query: every warning in a project with its graph path and node
  id, the inner graphs of supernodes included. **(policy)**
- Warnings are derived and never saved.
- Three kinds of trouble stay apart: a **violation** breaks an app's rule; a **node
  warning** is a node speaking about itself while everything still plays; a **failure** is
  a node that cannot go on while running, which stops the run, as today. **(user, Q6)**
- The skeleton's one user of the call is the soundfont node whose linked file is missing.
  The soundfont node's existing list of ignored features and the existing ready checks stay
  as they are.

### Linked files

- The rule is about kinds of data: what the user authors lives in the project; source
  material is linked. MIDI notes live in the project. Soundfonts are linked. Audio, when
  audio clips arrive, will be linked. **(user, Q5 and the closing note)**
- A linked soundfont node saves the path of its file, its preset and its voice limit, and
  no soundfont bytes. **(user, Q5)**
- The path is written relative to the project file, with forward slashes. An absolute path
  is never written. Where no relative path exists, such as a file on another drive on
  Windows, Save refuses and names the file. **(user, Q5; policy)**
- The file is read when the project opens or the track is added, not at Play. **(user, Q5)**
- This is a new codec kind beside the existing one that saves the file whole. The existing
  kind is unchanged and keeps opening for clients that pass it. The DAW passes only the
  link kind. **(policy)**
- The link codec is built with a loader the app supplies: "the bytes for this relative
  path, or nothing". The desktop app reads from the project file's folder; tests serve
  bytes from memory. The loader is not written so that only the soundfont codec can use it.
  **(policy; user's closing note)**
- The node remembers where its file is and which preset was wanted, also while the file is
  missing, so Save writes the link back unchanged. **(policy)**
- A linked node whose file is missing or unreadable prepares without throwing, plays
  silence and raises a node warning. A soundfont node that was never given a file keeps
  refusing to prepare, as today. **(user, Q5; policy)**
- Each track still parses its own copy of a soundfont into memory. Sharing one loaded copy
  is a later saving and not a file question.

### The project file: format version 3

- Save writes `MODULAR_GRAPH 3`. Open reads versions 1, 2 and 3. **(ticket 06; policy)**
- Version 3 adds what a DAW project needs: supernodes with their inner graphs, to any
  depth; boundary nodes; and the app part, which holds annotations keyed by graph path and
  id, each key prefixed by the app that wrote it.
- The workspace saves and loads annotations without reading them, keeps those of apps it
  does not know, and drops a node's annotations, and everything under a deleted supernode,
  with the node. An annotation's value is opaque text. **(ADR-0005)**
- Node positions move into the app part as graph-editor annotations. A version 1 or 2 file
  opens with its positions carried into them. **(ADR-0005)**
- Before version 3's writer lands, a fixture written by version 2's own Save is committed,
  as the format's version rule requires.
- The record shapes for supernodes, boundary nodes and the app part are left to the
  implementing ticket, within the existing container's conventions: text, inspectable,
  classic-locale numbers, quoted strings, explicit errors that leave the caller's graph as
  it was, and the 256 MiB limit.

### The Windows editor

- It behaves as today. It moves to version 3 because Save does, reads and writes node
  positions as annotations, and its tests run again. **(user, Q10)**
- It refuses a DAW project as it refuses a soundfont graph today, because it has no
  presentation for supernodes or the new node kinds. **(user, Q10)**

### The DAW session and the program

- The program is `daw_cli`: one prompt, one command per line, plain text back.
  `--script <file>` runs the same commands from a file and exits. **(user, Q8)**
- A **session** class in the app owns the workspace, runs commands given as text and
  returns the text to print. The prompt is a thin loop around it. Tests call the session
  directly and step its engine themselves, so the prompt has no test-only command.
  **(policy)**
- Play returns at once and the sound runs on a worker thread. While playing, `stop`,
  `seek`, `tempo`, `status` and the views work; a command that changes the graph's shape
  answers `error: stop before editing`. That refusal is one check in one place. **(user, Q8)**
- Real sound exists on Windows only. Elsewhere `play` reports that there is no sound
  device. **(user, Q8)**
- Commands **(user, Q9)**:
  - project: `new`, `open`, `save`, `quit`;
  - timeline: `tempo`, `play`, `stop`, `seek`, `status`;
  - tracks: `track add`, `track remove`, `track rename`, `track move`, `track sound`;
  - clips: `clip import`, `clip move`, `clip remove`;
  - views: `tracks`, `arrangement`, `problems`;
  - output: `bounce`;
  - help: `help`.
- A track or a clip is named by its name, or by the number the views print. A name that
  matches more than one is an error that lists the numbers. **(policy)**
- A position is typed as a bar, or as `bar:beat`, both counted from 1; the beat may have a
  fraction. **(policy)**
- `new`, `open` and `quit` with unsaved changes answer once with a notice and act when
  repeated. **(policy)**
- A failed command prints one line starting `error:`. Violations print as lines starting
  `violation:` and node warnings as lines starting `warning:`, each naming the track
  concerned by its `daw.name` where there is one. **(policy)**
- A script's exit status is non-zero when a command failed, and zero with violations or
  warnings alone. **(policy)**

### Views

- `tracks`, `arrangement` and `status` are pure functions of the graph, its annotations and
  the timer's position. The arrangement asks the graph for its tracks each time and sorts
  them by each track's own order annotation, with ticket 06's fallback. No list is kept.
- A view finds a track's instrument by its role. A soundfont instrument prints its file and
  preset; any other prints a generic line.
- Views are total: a top-level supernode that is not a valid track, and anything else a
  view does not recognize, prints a generic line.
- The arrangement prints the tempo, then each track with its number, name and instrument,
  then each clip with its number, name, start as bar and beat, length in bars, and the
  seconds its start falls at under the current tempo.
- The exact layout is fixed by the implementing ticket and then held by tests that compare
  it character by character.

### Bounce

- A stereo, 16-bit WAV at 48,000 Hz, rendered in 512-frame blocks from beat 0 to the end of
  the last clip plus the ring-out: up to 2 seconds, cut where the sound has fallen below
  −80 dBFS. This is the rule the web render already uses. **(policy)**
- Bounce is refused while playing and leaves the playhead where it was. **(policy)**
- Bounce prints how many samples it had to clip, if any. **(policy)**
- An empty project bounces to an empty WAV file with a valid header.

### Changes to earlier decisions

- **Soundfonts are linked, not saved whole (user, Q5).** The persistence doc's rule that a
  soundfont is saved inside the graph was written for the graph editor's small imports and
  carried over. The user reversed it for the DAW. The save-it-whole kind stays for other
  clients. ADR-0005's "a project is one file" meant the graph part and the app part
  together; linked source files sit outside it.
- **The kernel's `Node` gains a warnings call (user, Q6).**
- **ADR-0005's "transport inputs" on a track becomes one transport input (user, Q1).** The
  foundations doc's sketch of a clip that "consumes a transport-start event and a position
  value" becomes a clip that follows anchors on one wire.
- **Word clash.** Ticket 06 and ADR-0005 say the app may "warn" about a violation instead
  of refusing an edit. With node warnings, that verb should read "report".

### Decided while writing this spec

- A note already sounding at the beat Play starts from is not sounded (the grilling left
  this as a lean; it is fixed here as above under the clip node).
- An empty project bounces to an empty WAV file instead of refusing.
- A track with neither clips nor an instrument is not a violation.
- The annotation keys are `daw.role`, `daw.name` and `daw.order`, as ADR-0005's examples
  show.

## Testing Decisions

A good test here checks what a caller can observe: samples at exact frames, saved bytes,
reopened state, the text a command prints. It does not look at a node's private fields or
at how a view is built. Each test file covers one layer. Frame offsets are odd or prime so
they cannot line up with block edges by accident. Renders are compared across several
block sizes, and each render builds a fresh graph because nodes hold state. The user agreed
these seams in Q11.

**1. The new nodes** (nodes layer; prior art: the node tests, the MIDI file tests and the
soundfont tests, which already compare samples and events across block sizes).

- A clip's notes land on the frames the formula gives, at several block sizes, with clip
  starts and note beats that need rounding.
- Stop releases every held note, two of one key included. A seek does the same and plays
  on from the new beat.
- A tempo change while playing moves later notes and cuts no held note; no note is sent
  twice or lost at the change.
- Play from inside a clip sounds no note that began earlier.
- The timer's position after Stop is where the next Play starts; it survives a rebuilt
  Engine.
- The MIDI file reader's beat positions for a file with tempo changes, and the unchanged
  seconds beside them.
- Codecs for the timer, the clip, the main output and the linked soundfont: round trips,
  every malformed-content refusal, and beats that need all 17 digits.
- The linked soundfont: present file renders as the whole-file kind does; missing file
  prepares, renders silence and raises its warning; Save keeps the link either way.

**2. The workspace** (prior art: the authoring tests, which hold the version 1 fixture
test and every Save/Open failure case).

- A project with supernodes two deep, boundary nodes and annotations saves and reopens the
  same in version 3.
- The version 1 and version 2 fixtures open, positions included, and save as version 3.
- Annotations go when their node goes, and those under a deleted supernode go with it. An
  unknown app's annotations survive open and save.
- A constraint check supplied by a test receives the project and its violations come back.
- The warnings query finds a test node's warning inside a supernode, with its path.

**3. The DAW session** (app layer, driven by command text with no sound card; prior art:
the web core tests, which render a soundfont graph offline and compare samples, and the
soundfont test helper that builds tiny SoundFont 2 files in memory).

- The three tests ticket 06 named:
  - build a song, save, reopen, and every view prints the same text;
  - strip every annotation, bounce, and the WAV is identical byte for byte;
  - open a broken project and its violations are listed.
- Play, Stop, seek and a tempo change by stepping the session's engine and checking the
  samples against a bounce of the same passage.
- Each command's effect and each refusal, including "stop before editing", ambiguous names
  and unsaved changes.
- Each of the four rules broken in turn, and the two cases where Play and Bounce cannot
  run.
- A missing soundfont file: the project opens, the warning prints, that track is silent and
  the others sound.
- Bounce: the same bytes at different engine block sizes, the ring-out rule, the playhead
  left alone, the clipped-sample count.
- The falsifier's second check: delete a track's node through the plain graph calls, and
  `tracks` and `arrangement` no longer show it, also after save and reopen.

**4. The real program** (prior art: the smoke runs of the existing command-line apps).

- One script through `daw_cli --script` builds a small song with several tracks and
  bounces it; the test checks the exit status and the WAV.

**The falsifier's first check.** The existing purity check that keeps media words out of
the kernel is extended to the workspace, so "track" and "clip" can be spelled only in the
app. Its word list matches parts of words today, so "tempo" would match "temporary"; the
check needs whole-word matching, or the offending text renamed, before it covers the
workspace. The kernel's new warnings call must pass the check as it stands.

**The Windows editor.** Its existing app tests run again and must pass with positions held
as annotations. One test opens a DAW project in it and expects the refusal.

**By hand.** Real sound on Windows: the user plays, stops, seeks and changes the tempo with
their own soundfont and MIDI files, once, at the end. Automated tests do not need speakers.

The repository ships no soundfont. Tests build their own.

## Out of Scope

- A loop, and a transport supernode that groups the timer with one.
- Tempo changes inside a song, gradual tempo ramps, a tempo driven by another node's
  signal, time signatures, a metronome and a grid.
- Volume, pan and mute on a track.
- Audio tracks, audio clips, return tracks, sends and effects.
- Editing notes; splitting, trimming, copying or renaming clips; linked clips; comping.
- Undo and redo.
- Recording.
- Bouncing part of a song, other sample rates or bit depths.
- Editing while playing. It is a planned feature, gated by roadmap ticket 10.
- Refusing an edit that would add a violation, and any repair command. They wait for
  roadmap ticket 07.
- Collecting linked files into the project folder, searching for a moved file, noticing
  that a linked file's contents changed, and sharing one loaded soundfont between tracks in
  memory.
- Any instrument other than the soundfont.
- Real sound on systems other than Windows, device choice, and a callback-driven audio
  backend.
- A graphical DAW. The user treats the DAW system and its GUI as separate efforts.
- The Windows editor opening DAW projects, showing supernodes, or wrapping a node in a role
  when the user drops it in. The user's direction is that the editor will open almost any
  graph later.
- Moving existing per-node status calls onto the new warnings call.

## Further Notes

- **Glossary and decision records.** These land with the planning PR, which the user must
  ask for. Draft glossary entries: timer node, transport, beat, tempo, bar, main output,
  instrument, linked file, node warning. The user's "playhead position" is the glossary's
  timeline position; "playhead" stays the widget. Three decision records are recommended:
  the transport as a timer node sending anchors on a beat timeline; source material
  linked and authored data in the project; node warnings as a call on the kernel's `Node`.
- **Docs that follow.** The persistence doc (version 3, the link kind, the external-file
  policy), the node I/O doc (the new nodes, the soundfont node's link), the foundations doc
  (the clip paragraph, the layer list), ADR-0005 (one transport input, "report" for
  "warn"), a new doc for the DAW app, and the roadmap's next-claim entry.
- **Why the door stays open for tempo changes.** A later tempo list is the timer sending a
  *tempo* anchor at each change. The skeleton already sends that anchor when the tempo is
  changed during playback, so the clip code that feature needs is exercised now.
- **Why the door stays open for time signatures.** Nothing saved holds a bar. A signature
  later is a list that views and a metronome read.
- **For the later loop.** The user sketched a loop node that reads the position and sends
  a jump back to the timer. That is a cycle, which the Engine refuses today, and a cycle's
  delay would cost sample accuracy. The trade-off is recorded for that claim, not decided.
- **Order of work.** The file format change needs the version 2 fixture first. The nodes
  can be built and tested before the app exists. The app needs the nodes, the annotations
  and the format. The ticket split is for `/to-tickets`.
