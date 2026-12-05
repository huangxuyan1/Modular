# Spec: A DAW window you can write a MIDI song in, driven by command text alone

Status: ready-for-agent
Date: 2026-12-04

This spec covers the DAW's first GUI and the DAW system work it needs. Its claim:

> A window drives the DAW system through command text alone and holds nothing the graph
> does not.
>
> Falsified by: an edit that reaches the project without a command line; a GUI session
> whose console log, replayed by `daw_cli --script`, does not give the same project file
> and the same bounce; or anything the window shows that is lost or changed by save and
> reopen. Selection, scroll, zoom and which pane is open do not count: they are where the
> user is looking.

It builds on these records and does not reopen them, except where
[Changes to earlier decisions](#changes-to-earlier-decisions) says so:

- [The walking skeleton](../walking-skeleton/spec.md) and [the DAW doc](../../docs/daw.md)
  (the project's shape, the session, the commands, the text views, Play and bounce);
- [What is the recognizable-DAW acceptance test?](../roadmap/issues/05-recognizable-daw-acceptance-test.md)
  (the DAW system and its GUI are two problems; every claim is proved without a GUI);
- [ADR-0005](../../docs/adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md) to
  [ADR-0008](../../docs/adr/0008-a-node-reports-its-own-warnings.md);
- [The realtime callback probe](../roadmap/issues/08-realtime-callback-probe.md) (a swap
  that carries running nodes over is bit-exact).

It resolves two open map tickets in the form the user chose:
[How is the command/edit API cut?](../roadmap/issues/07-command-api-cut.md) and
[What does `prepare()` mean when a node is rewired, not restarted?](../roadmap/issues/10-prepare-on-recompile.md).

The user answered ten questions in a grilling on 2026-12-04. Decisions marked **(user, Qn)**
are theirs. Decisions marked **(policy)** are node, codec or app policy the user delegated
to the grilling session, which decided and reported them.
[Decided while writing this spec](#decided-while-writing-this-spec) lists the details this
spec had to fix itself.

## Problem Statement

The walking skeleton proved that a DAW project can be nothing but an authored graph. It is
driven by typed commands and read as text. Nobody makes music that way: there is no
arrangement to look at, no piano roll, no fader, and a wrong note is fixed by editing a
MIDI file in another program and importing it again. The DAW system also stops short of
writing a song: it cannot edit a note, has no volume or mute, no loop, no undo, and
refuses every edit while the song plays.

The user wants a GUI as soon as possible, and wants it ambitious: a window in which a
whole MIDI song can be written. The user also holds that the DAW system and its GUI are
separate problems, and that the command line must stay the basis of the GUI. A GUI built
the usual way, with its own model and its own edit calls, would quietly become a second
source of truth and a second way into the project.

## Solution

A new Windows program, `daw_gui`, beside `daw_cli`. Both hold the same DAW session. The
window draws the session's views and changes the project only by sending the command lines
that `daw_cli` takes. Every finished gesture is one command line, shown in a console pane
with its reply. Copy those lines into a file and `daw_cli --script` rebuilds the same song.

The user opens the window, adds tracks from soundfonts, draws notes in a piano roll,
copies and trims clips along a bar ruler, sets volume, pan, mute and solo, loops four
bars, fixes a note while the loop plays, undoes a bad edit, saves and bounces. They never
touch a MIDI file, a wire or the command line, though the console is there when wanted.

To make that possible the DAW system grows first, each feature landing in `daw_cli` before
its view: note and clip editing, a mixer made of small nodes on value wires, a loop node,
undo and redo from a journal the workspace keeps, and edits applied while the song plays.

## User Stories

### The window

1. As a musician, I want to start `daw_gui` and get one window with an empty project
   ready to play, so that I can start a song without setup.
2. As a musician, I want a transport bar with play, stop, loop, the position, the tempo,
   undo and redo, so that the controls I use most are always in reach.
3. As a musician, I want the tracks down the left and their clips on a bar ruler to the
   right, so that I see the song laid out in time.
4. As a musician, I want one bottom pane that switches between the piano roll, the mixer
   and the console, so that the window stays simple.
5. As a musician, I want a status line that counts the project's violations and warnings
   and opens their list when clicked, so that I cannot miss a silent track.
6. As a musician, I want to scroll and zoom the arrangement and the piano roll, so that I
   can work on a bar or see the whole song.
7. As a musician, I want anything in the project the DAW does not recognize to appear as a
   plain "other" row, so that nothing in my project is hidden from me.
8. As a musician, I want the usual keys to work (Space for play and stop, Ctrl+Z and
   Ctrl+Y, Ctrl+S, Ctrl+O, Ctrl+N, Delete), so that the window feels like other programs.
9. As a musician, I want the window to stay responsive while a soundfont loads or a
   bounce runs, so that it never looks frozen.

### Files

10. As a musician, I want New, Open, Save and Save As in a File menu with the system's
    file choosers, so that I manage projects as in any program.
11. As a musician, I want a `*` in the title while I have unsaved changes, so that I know
    when to save.
12. As a musician, I want New, Open and closing the window to ask Save, Discard or Cancel
    when I have unsaved changes, so that I do not lose work by one slip.
13. As a musician, I want Bounce in the File menu to write the song to a WAV file I
    choose, so that I have something to share.
14. As a musician, I want to start `daw_gui` with a project file as its argument, so that
    double-clicking a project can open it.
15. As a musician, I want a project saved by `daw_gui` to open in `daw_cli` and the other
    way round, so that there is one kind of project.

### Tracks

16. As a musician, I want "add track" to ask for a soundfont file and a preset and give
    me a track that plays it, so that one step makes something I can put notes on.
17. As a musician, I want to rename a track by editing its name in the header, so that a
    track's name says what it is.
18. As a musician, I want to drag a track header up or down to reorder tracks, so that
    the order is mine.
19. As a musician, I want to remove a track with everything in it, so that nothing of it
    is left in the project.
20. As a musician, I want to change a track's soundfont file or preset from its header,
    so that I can try another sound or repair a lost file.
21. As a musician, I want a track whose soundfont is missing to be marked in its header,
    so that I see which track is silent and why.

### Clips in the arrangement

22. As a musician, I want to drop a MIDI file onto a track at a bar and get a clip there,
    so that I can still arrange with material I already have.
23. As a musician, I want to double-click empty space on a track to make an empty clip
    there, so that I can start writing without a file.
24. As a musician, I want to drag a clip along its track to move it, snapped to the grid,
    so that I can rearrange.
25. As a musician, I want to drag a clip's right or left edge to trim it without losing
    the notes outside the edge, so that I can change my mind later.
26. As a musician, I want to split a clip at the playhead or at a clicked bar, so that I
    can move one half.
27. As a musician, I want to copy a clip to another bar, so that a four-bar line can fill
    a verse.
28. As a musician, I want to rename and delete a clip, so that the arrangement stays
    readable.
29. As a musician, I want a copied clip to be independent of its source, so that editing
    one never changes the other by surprise.
30. As a musician, I want a clip to show its notes in miniature, so that I can tell clips
    apart at a glance.
31. As a musician, I want clips on one track to be allowed to overlap, as the command
    line allows, so that the window invents no new limit.

### Notes in the piano roll

32. As a musician, I want selecting a clip to show its notes on a grid of keys and beats,
    so that I can read what it plays.
33. As a musician, I want to draw a note by clicking or dragging on the grid, so that I
    can write a part from nothing.
34. As a musician, I want to move a note in time and pitch by dragging it, so that I can
    fix a wrong note.
35. As a musician, I want to change a note's length by dragging its end, so that I can
    shape a phrase.
36. As a musician, I want to delete notes, so that mistakes go away.
37. As a musician, I want to select several notes and move, resize or delete them
    together, so that I can shift a chord.
38. As a musician, I want to set a note's velocity, so that a part has dynamics.
39. As a musician, I want notes to snap to a grid I choose, and to switch the snap off,
    so that I can work fast or freely.
40. As a musician, I want a piano keyboard down the side that plays a key when clicked,
    so that I can find a pitch by ear.
41. As a musician, I want an imported clip's other MIDI messages, such as pedal and pitch
    bend, to be kept untouched when I edit its notes, so that editing never strips a
    performance.

### The mixer

42. As a musician, I want a volume fader, a pan control, a mute button and a solo button
    on every track header, so that I can balance the song where I arrange it.
43. As a musician, I want the mixer pane to show the same controls as channel strips with
    a level meter, so that I can balance by eye and ear.
44. As a musician, I want to hear a fader while I drag it, so that I mix by ear.
45. As a musician, I want one fader drag to be one step of undo, so that undo does not
    crawl back through a hundred positions.
46. As a musician, I want volume changes to be smooth, so that moving a fader never
    crackles.
47. As a musician, I want solo on one track to silence the others without changing their
    mute buttons, so that un-soloing gives my mix back.
48. As a musician, I want volume, pan, mute and solo saved with the project, so that the
    mix is part of the song.
49. As a musician, I want the bounce to use the mix I hear, so that the file matches the
    window.

### Playing, the loop and live edits

50. As a musician, I want to click the ruler to move the playhead, stopped or playing,
    so that I can jump to the chorus.
51. As a musician, I want to see the playhead move while the song plays, so that I can
    follow it.
52. As a musician, I want to drag the loop's start and end handles on the ruler to set
    its range, and switch it on only with the loop button, so that I can work on four
    bars and a drag on the ruler still moves the playhead. (Ticket 22 replaced a drag
    across the ruler that set the range and switched the loop on.)
53. As a musician, I want the loop to jump back on the exact sample with held notes
    released, so that it goes round cleanly.
54. As a musician, I want to edit notes, clips and tracks while the song plays and hear
    the change within about a tenth of a second, so that I never stop to fix a note.
55. As a musician, I want the tracks I did not touch to keep sounding through an edit
    with no click, no restart and no cut notes, so that an edit is not an interruption.
56. As a musician, I want adding a track with a large soundfont during playback not to
    make the sound stutter while the file loads, so that I can keep listening.
57. As a musician, I want to change the tempo in the transport bar, stopped or playing,
    so that the tempo stays a live control.
58. As a musician, I want the bounce to ignore the loop and render the whole song, so
    that a loop left on never truncates my file.

### Undo and redo

59. As a musician, I want undo to take back my last edit, whatever it was, so that I can
    try things.
60. As a musician, I want redo to bring back what I undid, so that undo is safe to use.
61. As a musician, I want undoing a removed track to bring it back with its clips, name,
    place, mix and sound, so that a wrong delete costs nothing.
62. As a musician, I want undo to work while the song plays, so that I can compare two
    versions by ear.
63. As a musician, I want an edit that fails halfway to leave nothing behind, so that the
    project is never half-changed.
64. As a musician, I want undoing back to the saved state to clear the unsaved mark, so
    that the mark tells the truth.

### The console and the command line

65. As a musician, I want the console pane to show every command line the window sent and
    its reply, so that I can see what a gesture did.
66. As a musician, I want to type a command in the console and see the window follow, so
    that anything the command line can do is available in the window.
67. As a script author, I want to copy the console's lines into a file and have
    `daw_cli --script` rebuild the same project, so that a session is a script.
68. As a script author, I want every feature of the window to exist as a command in
    `daw_cli` first, so that nothing can be done only by mouse.
69. As a script author, I want to name a track or a clip by an id that never shifts when
    others are added, renamed or removed, so that a script stays correct.
70. As a script author, I want the text views to print those ids, so that I can find them
    without the window.
71. As a script author, I want commands for notes, clips, the mixer, the loop, undo and
    redo, with text views for notes and the mixer, so that a song can be written and
    checked from a script.
72. As a `daw_cli` user, I want to edit while it plays, so that the prompt staying live
    during playback is finally useful.

### The claim itself

73. As the project owner, I want the window to have no way to change the project except
    command text, checked by the build, so that the command line stays the basis of the
    GUI by construction.
74. As the project owner, I want every view the window draws to come from one structured
    reading of the graph that the text views also print, so that the window and the
    command line can never disagree.
75. As the project owner, I want that reading written out, saved, reopened in a fresh
    process and compared byte for byte, so that I know nothing shown lives outside the
    graph.
76. As the project owner, I want the kernel and the workspace to learn no DAW word from
    this work, so that the experiment's premise still holds.
77. As the project owner, I want undo and atomic edits to live in the workspace with no
    media word, so that the next app gets them for nothing.
78. As the project owner, I want value changes such as volume to travel on value wires
    and never recompile, so that automation later feeds the same inputs.
79. As the project owner, I want toolkit calls kept to the drawing code, so that a
    framework of our own can replace it later without touching views or gestures.
80. As a future app author, I want a recompile to keep every running node's state, so
    that a plugin's sound survives an edit elsewhere in the project.

### What stays as it is

81. As a user of the Windows graph editor, I want it to look and behave as it does today,
    so that this work costs me nothing there.
82. As a `daw_cli` user, I want every command I use today to keep working as written, so
    that my scripts survive.
83. As a musician, I want a project saved before this work to open, play and bounce as it
    did, so that no song is stranded.
84. As a user on another system, I want `daw_cli` and every new command except real sound
    to work without Windows, so that the DAW system stays portable.

## Implementation Decisions

### Layers

- **Kernel.** One change: the carry-over contract for a recompile (see
  [Recompile carries running nodes over](#recompile-carries-running-nodes-over)). No media
  word enters it. **(user, Q6)**
- **Workspace.** The journal: edit calls, atomic batches, undo and redo (see
  [The journal](#the-journal)). Media-neutral. **(user, Q5)**
- **Nodes.** The clip node learns to be edited and to play a window of its content. New
  small primitives: a loop node, a value source, a pan node, the pieces of the mute and
  solo gate, and a level meter. The gain node learns to smooth. Codecs for each.
  **(policy)**
- **DAW library.** The structured view data and its text printing; the id form; the new
  commands; edits applied while playing; the transport supernode and the mixer strip
  templates. The words "track", "clip" and "note" stay here and above. **(user, Q2, Q3)**
- **`daw_cli`.** Gains every new command, because it is the same session. **(user, Q2)**
- **`daw_gui`.** A new program in the apps layer: the window. **(user, Q4)**
- **Windows graph editor.** Unchanged. **(user, Q10)**

### The rule: command line first, command text only

- No GUI feature exists that `daw_cli` cannot do. Each new feature lands as commands and
  text views, with tests, before its view is built. **(user, Q2)**
- The GUI changes the project only by handing command lines to the session's one
  run-a-command call, the call `daw_cli` uses. It never calls the graph, the workspace or
  the DAW library's edit functions. **(user, Q3)**
- A build check enforces this: the GUI's sources may use only the session and the view
  data, and the check fails on anything else from the DAW library, the workspace or the
  kernel. It runs in CTest beside the purity check. **(user, Q3, Q9)**
- Reading is separate from writing. The GUI draws from structured view data and never
  parses printed text. **(user, Q3)**
- One finished gesture is one command line. A clip or note drag shows a preview of the
  GUI's own and sends its command on drop. A continuous control such as a fader sends
  commands while it moves, so it is heard, and the journal merges them into one undo step
  (see [The journal](#the-journal)). **(user, Q3; policy)**
- The console pane lists each line sent and its reply, and has a prompt that sends typed
  lines the same way. **(user, Q3, Q8)**
- Where one GUI action needs several lines, such as Save then Open after the
  unsaved-changes dialog, it sends several lines. It gets no private shortcut. **(policy)**

### Ids in commands

- A track or a clip can be named in any command by its id, the node id the graph minted,
  written with a leading `#`. Names and list numbers keep working as today. **(user, Q3)**
- The text views print each track's and clip's id, so a script can use them without the
  window. **(user, Q3)**
- Ids are minted by a per-graph counter, so the same commands on a new project mint the
  same ids. That is what makes a console log replay exactly. **(policy)**
- A note has no id: it is not a node. A note is named by its number in its clip's notes
  view, and a note command takes one number or several. The GUI sends numbers from the
  view data it has just read. **(policy)**

### Structured view data

- One function of the project returns everything the views show: the tempo; the transport
  status (playing or stopped, the position, the loop range and whether it is on); each
  track with its id, number, name, instrument description, volume, pan, mute and solo;
  each clip with its id, number, name, start, length and content offset; each clip's
  notes and its count of other messages; one entry for each node the DAW does not
  recognize; and the violations and node warnings. **(user, Q3; policy)**
- The existing text views become one printing of that data. Two more text views print the
  rest: a clip's notes, and the mixer. **(policy)**
- The data has one stable serialized text form, printed by a command, so the
  save-and-reopen comparison runs through `daw_cli` in a fresh process. **(policy)**
- A view holds nothing the graph does not. The session may keep the last reading until
  the next change, as a cache it rebuilds and never saves. **(policy; ticket 06)**
- Level meters and the moving position are part of the transport status, read while
  playing. They are derived and never saved. **(policy)**

### The journal

Resolves map ticket 07. **(user, Q5)**

- The workspace gains edit calls for every change to an authored graph and its
  annotations, at any depth: add a node, remove a node, make a wire, cut a wire, add or
  remove a port, change a node's setting, write or remove an annotation.
- While a batch is open, the workspace records each change. A **command** is one batch:
  it commits whole or rolls back whole. A command that fails halfway leaves the project
  as it was.
- Undo plays the last committed batch backwards. Redo plays it forwards. A new command
  after an undo drops what could have been redone.
- A removed node stays alive in the journal. Undo puts the same object back with its ids,
  its content and its loaded data, so a soundfont is never read from disk again by undo.
  Redo of an add puts the same object back for the same reason. Ids are otherwise still
  never reused.
- A node's setting change is recorded as a pair of steps the caller supplies, one to
  apply and one to revert. The workspace runs them without knowing what they mean.
  **(policy)**
- A batch may carry a merge key. A batch committed with the same key as the one before it
  joins that one, so one fader drag is one undo step. **(policy)**
- The journal lives for the session. It is cleared by New and Open and is never saved.
  It has no size limit in this spec. **(policy)**
- Every DAW edit goes through these calls. The DAW's templates and edits, which call the
  graph directly today, are reworked onto them. Its own "check everything before changing
  anything" discipline is no longer what keeps a failed command clean; the batch is.
- `undo` and `redo` are command lines. Each prints what it undid or redid in one line.
- The unsaved-changes check keeps comparing against the saved snapshot, so undoing back
  to the saved state reads as saved.
- The workspace learns no media word from this. The purity check holds as it stands.
- This gives the atomic batches that refusing an edit which would add a violation was
  waiting for. That refusal itself is out of scope here.

### Recompile carries running nodes over

Resolves map ticket 10's contract. **(user, Q6)**

- A node is prepared once when it starts running and released once when it stops running.
- A recompile while running builds the next Engine from the edited graph and the running
  Engine. A node in both is carried over: neither prepared again nor released. A node only
  in the new graph is prepared. A node only in the old one is released. The stream clock
  goes on counting from where it was.
- A carried node whose own ports changed is told so before its next block, so it can size
  per-port storage and keep everything else. The shape of that call is for the
  implementing ticket. No node in this spec needs it.
- Storage the Engine owns (wire buffers, held values, pending events) starts fresh in the
  new Engine, as the probe found. Nodes that drive a value wire write it every block, so
  nothing in this spec depends on a held value surviving. **(policy)**
- A recompile with no running Engine behaves as today: every node is prepared.
- The swap is made between two blocks by whoever runs the block loop. Nothing in the
  kernel contract depends on which thread that is, so a later callback-driven backend
  changes who swaps, not the rule.
- Two findings of the probe are not addressed here and stay open: allocations on a new
  Engine's first blocks, and the quadratic cost of flattening. Neither is felt at this
  spec's sizes.

### Editing while playing

- `daw_cli` and `daw_gui` stop refusing edits while playing. **(user, Q6)**
- The play loop and the session share one lock. The loop holds it for each block. A
  command takes it between two blocks, makes its change and, when the graph's shape
  changed, swaps in the next Engine under the carry-over contract. No edit ever runs
  beside `process()`, so nodes need no thread-safe setters for it. **(user, Q6; policy)**
- Whatever can be slow is done before the lock is taken: reading and parsing a soundfont
  or a MIDI file, and building a new track apart from the project. Only the insert happens
  between blocks. **(policy)**
- **Two pathways.** A structural edit changes nodes, wires or ports and recompiles. A
  value change (volume, pan, mute, solo, tempo, a position) sets a node's setting between
  blocks and never recompiles. **(user, Q6; policy)**
- An edit is heard once the sound device's queue has drained what was already rendered:
  under a tenth of a second today. The user accepted that for structural edits. The
  milestone's "a few blocks at a 256-frame buffer" needs a callback-driven backend, which
  is a later claim. **(user, Q6)**
- After a structural edit while playing, the transport sends its current place again as
  an anchor that does not jump the timeline. Nodes already following it are unaffected;
  a clip added by the edit starts following from there and, by the existing rule, does
  not sound a note that began earlier. **(policy)**
- A clip whose start, window or notes changed while it runs finds its place again from
  the last anchor at its next block, releases any held note the edit removed or moved
  away, and sends nothing twice. **(policy)**
- `new`, `open` and `bounce` stay refused while playing. The GUI sends `stop` first.
  **(policy)**
- Undo and redo while playing are edits like any other.

### Notes and clips

- To the user a **note** is a start, a length, a key, a velocity and a channel. The clip
  node keeps storing MIDI messages at beats, as today. A note is a note-on paired with
  the next note-off of the same channel and key; a note-on with no note-off ends at the
  clip's content end. Messages that are not notes are kept in place, untouched by note
  edits, and counted in the views. **(policy)**
- Note commands: add, move (in time and key), resize, remove, set velocity. Each takes a
  track, a clip and one or more note numbers where it applies. Key 0 to 127, velocity 1
  to 127, channel 1 to 16 with 1 the default. A position is typed as a timeline position,
  as everywhere else, and stored relative to the clip's content. **(policy)**
- Clip commands added: new (an empty clip at a position, four bars long by default),
  rename, copy (to a position, on the same or another track), split (at a position) and
  trim (set the start edge or the end edge). **(policy)**
- **A clip plays a window of its content.** The clip node gains a content offset beside
  its start and length. It sounds only what falls inside the window: a note that starts
  before the window is not sounded, and a note still held at the window's end is released
  there. Trimming moves an edge of the window and keeps every message, so it can be
  undone by trimming back. **(policy)**
- Split is a copy and two trims: both halves keep the whole content, and each plays its
  own side. A note that crosses the split sounds in the first half until the split.
  **(policy)**
- A copy is independent. Linked clips are out of scope. **(policy)**
- Overlapping clips on one track stay allowed, as the walking skeleton left them.
- A clip's content can grow: a note added past the content's end extends it, and the
  window follows only when it ended at the content's end. **(policy)**
- The piano roll's keyboard plays a key by sending a command that sounds a note on the
  selected track without changing the project. It is not journaled. **(policy)**

### The mixer

- A track gains a strip between its instrument and its audio output, made of small nodes:
  a gain for volume, a pan node, and a gate for mute and solo. Each control's number comes
  down a value wire from a small value-source node inside the track. **(user, Q6;
  policy; the user's lean toward small nodes)**
- An automation lane later is a node feeding that same value input in place of the value
  source. No track changes shape for it, and no command recompiles for a value change.
  Because the inputs are always wired, the open question of what an unconnected value
  input reads (map ticket 13) is not met. **(policy)**
- **Solo is in the graph.** It changes what is heard, so it cannot be an annotation. Each
  track sends its solo flag out on a value port to one top-level node that says whether
  any track is soloed, and that node's value comes back into every track's gate. A track
  sounds when it is not muted and either nothing is soloed or it is. **(policy)**
- The Track rule checks only the transport input and the audio output, so these extra
  value ports break no role. **(walking-skeleton spec)**
- Volume is typed and shown in decibels, from silence to +6 dB, 0 dB by default. Pan runs
  from full left to full right, centre by default, as a stereo balance. **(policy)**
- The gain node smooths a change over a few milliseconds, defined in time, so the result
  does not depend on the block size. A render starts at its value with no ramp.
  **(policy)**
- A level meter node after the strip publishes the track's peak, and one before the main
  output publishes the song's. They are read between blocks for the transport status.
  **(policy)**
- Commands: set a track's volume, pan, mute and solo. A text view prints every strip.
- The strip's values are node settings saved by the nodes' codecs: authored data.
- A track made before this work has no strip. It plays as it did, the views show its
  defaults, and the first mixer command on it adds the strip in the same batch.
  **(policy)**

### The loop and the transport

- The loop is a small node between the timer and the tracks. The timer always feeds it
  and it always feeds the tracks. With the loop off it passes every message through
  unchanged. With the loop on, when the position reaches the loop's end it sends "play
  from the loop's start" on that exact frame. There is no cycle and no kernel change.
  **(user, Q7; the user called it a solution that "might work")**
- If building it shows this does not work, that goes back to the user. It is not swapped
  for another design by the implementing ticket. **(user, Q7)**
- The loop node holds the range in beats and whether it is on. Both are authored and
  saved. A range has a smallest length, fixed by the implementing ticket so that the
  wrap stays exact at every block size. A playhead that starts beyond the loop's end
  plays on without looping. **(policy)**
- The timer counts straight on and does not know the loop. The loop node therefore
  publishes the position that is heard; the views read it, and Stop sets the timer to it,
  so the next Play continues from what was heard. **(policy)**
- The timer and the loop node sit together in a **transport** supernode with one
  transport output, declared by a role annotation. A new project is that supernode, the
  mix node and the main output. **(user, Q7, and the walking skeleton's Q1; policy)**
- The DAW's third rule becomes: the top level holds exactly one transport, which is
  either such a supernode holding one timer and one loop node, or a bare timer as older
  projects have; and exactly one main output. **(policy)**
- A project saved before this work opens and plays as before. The first loop command on
  it replaces its bare timer with a transport supernode at the same tempo and position,
  rewiring every track, in one batch. **(policy)**
- Commands: set the range, switch it on or off, print it. Bounce ignores the loop.
  **(policy)**

### `daw_gui`

- A new program beside `daw_cli`, Windows first. It holds one session. **(user, Q4)**
- It is drawn with Dear ImGui on a Win32 window with Direct3D 11. This is for the first
  version; the user's direction is a framework of the project's own later, "when the
  things get complicated". **(user, Q4)**
- Toolkit calls stay in the drawing code. Three things are plain C++ with no toolkit
  type: the view data, the geometry (beats to pixels, keys to pixels, what is under the
  pointer) and the gestures (what a press, drag and release become as command lines). A
  later framework replaces the drawing layer alone. **(policy)**
- Dear ImGui is fetched at build time at a pinned commit, as the plugin SDK is on its
  branch, and only for the Windows GUI targets. It is MIT-licensed. **(policy)**
- **Layout.** One window. A transport bar on top with a File and an Edit menu. The
  arrangement in the middle: a header per track on the left, the bar ruler and the clips
  on the right, a playhead across them. One bottom pane switching between piano roll,
  mixer and console. A status line at the bottom. Floating windows are not in the first
  version. **(user, Q8)**
- **Gestures**, each ending in the command lines named above **(user, Q8)**:
  - ruler: click to seek, drag to set the loop range;
  - arrangement: drop a MIDI file to import a clip; double-click empty space for an empty
    clip; drag a clip to move it; drag an edge to trim; split, copy, rename and delete
    from a menu and keys; drag a header to reorder tracks;
  - track header: name, mute, solo, volume, pan, and the soundfont and preset;
  - piano roll: draw, move, resize and delete notes, set velocity, choose the snap, click
    the keyboard to hear a key;
  - mixer: the same four controls as strips, with meters;
  - console: read the lines, type a line.
- **GUI state** is where the user is looking and never enters the project: selection,
  scroll, zoom, the open pane, the snap setting and a drag in progress. **(policy)**
- File choosers are the system's. Dropped files come from the system's drag and drop.
  Text is drawn with a system font loaded at run time; the repository ships no font.
  **(policy)**
- The window redraws on input and while playing, and rests otherwise. **(policy)**
- The unsaved-changes dialog offers Save, Discard and Cancel and turns the answer into
  the command lines the session already understands. **(policy)**
- Sending a command that may be slow, such as adding a track or bouncing, must not freeze
  the window. How the session is called off the drawing thread is for the implementing
  ticket; the one-way-in rule holds either way. **(policy)**

### Order of work

One spec, two stages. **(user, Q10)**

- **Stage 1, three lines in parallel:**
  - the window at command-line parity on what is merged today: the program, the
    structured view data, the id form, the console, the transport bar and the
    arrangement with today's gestures;
  - the journal, with `undo` and `redo` in `daw_cli`;
  - the carry-over contract, and edits while playing in `daw_cli`.
- **Stage 2, in parallel once the journal is in,** each as its command-line part followed
  by its view: notes and the piano roll; clip editing; the mixer; the loop.
- The journal goes first because it changes how every DAW command edits the graph.
- This work does not wait for the walking skeleton's listening check.

### Changes to earlier decisions

- **"Stop before editing" is lifted** for edits; it stays for New, Open and bounce.
- **`prepare` is once per running life.** The node contract's "called once" now holds
  across recompiles, and the Engine no longer prepares every node at every build.
- **A clip's length is heard.** The walking skeleton said nothing heard depends on a
  clip's length. A clip now plays only its window. An imported clip's window is its whole
  file, so existing projects bounce the same bytes.
- **The DAW's third rule** accepts a transport supernode as well as a bare timer.
- **A track has volume, pan, mute and solo.** The walking skeleton left them out by
  scope, not by design.
- **The text views print ids,** so their fixed layouts change once.
- **The DAW's own edits no longer need to check everything first** to stay atomic; the
  journal's batch does that.

### Decided while writing this spec

- Trim is non-destructive through a content offset on the clip node, and split is a copy
  and two trims.
- A note is named by its number in the notes view.
- The transport sends its place again after a structural edit while playing.
- The transport supernode's role, the widened third rule and the upgrade of an older
  project at its first loop command.
- A track without a strip gains it at its first mixer command.
- The serialized view data is printed by a command, so the fresh-process comparison runs
  through `daw_cli`.
- Geometry and gestures are plain C++, tested without the toolkit.
- `new`, `open` and `bounce` stay refused while playing.
- A journal batch records a setting change as an apply step and a revert step.
- The piano roll's keyboard audition is a command that changes nothing in the project.

## Testing Decisions

A good test here checks what a caller can observe: the text a command prints, saved
bytes, a bounce's samples, the command lines a gesture sent. It does not look at a node's
private fields, at how a view is built or at toolkit state. Each test file covers one
layer. Frame offsets are odd or prime, renders are compared at several block sizes, and
each render builds a fresh graph. The user agreed the claim, its falsifiers and this
five-part proof in Q9.

The seams, highest first. Existing seams are used wherever one reaches.

**1. The DAW session, by command text** (existing seam; prior art: the DAW session,
project-file and rules tests, which drive the session with command text, compare views
character by character and bounces byte by byte, and step the play loop by hand with a
device of their own).

- Each new command's effect on the views, the saved file and the bounce, and each
  refusal changing nothing.
- Ids: every command accepts an id; ids survive renames, moves and removals of others.
- Notes: add, move, resize, remove and velocity land on the frames the clip formula
  gives; other messages survive untouched; a clip's window silences what lies outside it
  and releases what is held at its end; split and copy bounce as expected.
- Mixer: a track at −6 dB bounces at half the samples; pan and mute and solo by samples;
  solo leaves mute settings alone; a fader's smoothing is the same at four block sizes;
  a project without strips bounces the bytes it did before.
- Loop: the wrap lands on the exact frame at several block sizes and tempos; held notes
  are released at the wrap; a tempo change and a seek inside the loop; loop off is
  byte-identical to no loop node; bounce ignores the loop; an older project upgrades at
  its first loop command and plays the same.
- Undo and redo: after each command, undo gives back the views, the saved bytes and the
  bounce from before it, and redo those from after it; a removed track comes back with
  the same ids; a merged gesture is one step; a failed command leaves the saved bytes
  unchanged; undo to the saved state clears the unsaved mark.
- Edits while playing, by stepping the loop: a note removed mid-song is silent from the
  next block; an untouched track's samples are identical to an uninterrupted run through
  an edit elsewhere; a track added mid-song sounds from the current place and sounds no
  note that began earlier; nothing is sent twice.
- The existing tests keep passing, with their layouts updated once for the ids.

**2. The serialized view data in a fresh process** (prior art: the test that runs the
real `daw_cli` with a script, and the one that opens a project file given as an
argument). A script builds a song using every feature, prints the serialized view data
and saves; a second run of the program opens the file and prints it again; the two
printings are identical byte for byte. This is the roadmap's check that nothing lives
outside the graph.

**3. The workspace journal** (prior art: the authoring tests, which hold the workspace's
annotation, constraint and persistence cases with test-only nodes). Batches commit and
roll back; undo and redo across every kind of change, inside supernodes two deep; a
removed node returns as the same object with its ids and annotations; merge keys; redo
dropped by a new batch; saved bytes equal after undo.

**4. The kernel carry-over contract** (prior art: the kernel tests with their helper
nodes that count calls and hold state). A node in both graphs sees no prepare and no
release and keeps its state; a new node is prepared once; a removed node is released
once; the stream clock continues; a render with a recompile in the middle equals an
uninterrupted render sample for sample, at several block sizes; a recompile with no
running Engine prepares every node.

**5. The new and changed nodes** (prior art: the node tests and the timeline node tests).
The loop node's anchors; the clip's window and its behaviour when edited while running;
the value source, pan, gate and meter; the gain's smoothing; a round trip and every
malformed-content refusal for each codec.

**6. The GUI's geometry and gestures** (new seam, plain C++, runs on every platform).
Given view data, GUI state and a sequence of pointer and key events, the command lines
that come out and the preview shown meanwhile: a clip drag sends one move on drop and
nothing before; a fader drag sends lines with one merge key; a click on the ruler sends
a seek; snapping; hit tests at the edges of clips and notes.

**7. The real window, in process** (new seam; the user agreed it in Q9). The real
`daw_gui` code runs inside a test program with Dear ImGui's test engine performing the
clicks, drags and keys, with no person and no visible window. Each test checks the lines
in the console and the view data afterwards. One of them is the claim's replay test: a
session of gestures covering tracks, clips, notes, the mixer, the loop and an undo, then
the console's lines fed to `daw_cli --script`, and the two saved project files and two
bounces compared byte for byte.

**8. The build check** (prior art: the purity check and the test that runs it on planted
sources). The GUI's sources use only the session and the view data; a planted source
that reaches for the graph fails the check.

**By hand, once.** The user writes a short song in the window and judges how it looks,
feels and sounds. Screenshots are saved for the user to look at and are never compared
by a test.

**Two facts to settle in the first GUI ticket, not assumed here.** The test engine's
pages describe running tests from a command-line program but do not state that it runs
with no window and no graphics device, as a hosted Windows runner needs. The first GUI
ticket proves it on the runner. If it cannot, the fallback is the existing method of the
graph editor's app test, a private desktop driven by window messages, and that choice
goes back to the user. And the test engine has its own licence, not MIT: version 1.04
grants free use to a natural person and to public open-source work, and asks that its
notice travel with copies. It is fetched for the test targets only and never shipped in
the program.

## Out of Scope

- Plugin tracks and plugin editor windows. The two draft plugin PRs and the seven open
  decisions on them are untouched. **(user, Q2, Q10)**
- Audio tracks, audio clips and recording.
- Automation lanes. This spec only keeps their path open on the value wires.
- Sends, buses, return tracks and effects.
- Tempo changes inside a song, time signatures, a metronome.
- Linked clips, comping, time-stretching, quantize, a velocity lane, editing messages
  other than notes.
- Refusing an edit that would add a violation, and any repair command.
- A callback-driven audio backend, device choice, and the milestone's latency bar at a
  256-frame buffer.
- Saving the journal, a limit on its size, and an undo history view.
- Floating or dockable windows, themes, settings, key remapping.
- Any platform other than Windows for `daw_gui`, and a web GUI.
- A framework of the project's own. It is the user's later direction.
- The Windows graph editor opening DAW projects.
- Bouncing part of a song or the loop range, other sample rates or bit depths.
- The probe's two open findings: allocation on a new Engine's first blocks and the
  quadratic flatten.
- Choosing a licence for the repository. It has none today; see the notes.

## Further Notes

- **Glossary and decision records.** They travel with this spec's planning PR. The
  glossary gains journal, structural edit, value change, loop node, note, DAW session and
  console, and sharpens **Command** and **View**. Three decision records:
  [ADR-0009](../../docs/adr/0009-a-gui-changes-the-project-through-command-text-only.md)
  (command text as the GUI's only way into the project),
  [ADR-0010](../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md) (undo as a
  workspace journal, a command as an atomic batch) and
  [ADR-0011](../../docs/adr/0011-a-recompile-carries-running-nodes-over.md) (a recompile
  carries running nodes over).
- **Map tickets.** Tickets 07 and 10 are marked resolved in the same planning PR, and the
  roadmap's tail says that live editing and undo have moved into this effort.
- **Docs that follow.** The DAW doc (commands, views, rules, Play), the foundations doc
  (the kernel contract's recompile line, the layer list), the persistence doc (new
  codecs), the node I/O doc (new nodes), the Windows doc (the GUI build and its tests),
  and a new doc for `daw_gui`.
- **Why automation stays possible.** The user's worry in Q6 was that a project which
  cannot change while playing makes automation very hard. Here a control's number already
  travels on a value wire, and changing it never recompiles. An automation lane later
  replaces the value source on that wire.
- **Why the console log replays.** Commands are the only way in, ids are minted by a
  counter, and nothing a view holds feeds back into the project. So the same lines give
  the same graph. A log names files by the paths the user chose, so it replays on the
  machine it was made on.
- **Licences.** Dear ImGui is MIT. Its test engine's free terms name public open-source
  work under an approved licence as one criterion and a natural person as another; the
  user meets the second today. The repository has no licence file, which will matter
  more as third-party code arrives. That is the user's decision and outside this spec.
- **The second wave.** Plugins and their windows, audio and recording, automation, and
  sends and buses each get a short grilling of their own while this is being built.
- **Ticket split.** For `/to-tickets`. The user wants tickets that can run in parallel.
