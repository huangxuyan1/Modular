# The DAW's window

`daw_gui` is the DAW's window: a Windows program beside [`daw_cli`](daw.md) that holds
the same DAW session and drives it with the same command text. Its spec is
`.scratch/daw-gui/spec.md`; the rule it is built on is
[ADR-0009](adr/0009-a-gui-changes-the-project-through-command-text-only.md): the window
changes the project only by handing command lines to the session's `run()`, the call
`daw_cli` makes, and it draws from the session's view data, never from printed text.

Status: daw-gui tickets 04 (the shell), 08 (the transport bar, the arrangement and
the File menu), 10 (the arrangement's gestures at parity with the walking
skeleton's commands), 15 (clip editing and undo), 16 (the piano roll), 17 (the mixer),
18 (the loop) and 19 (the claim's automated proof), and automation tickets 10 (lanes
under the tracks), 11 (time signatures in the window), 12 (the controller lane under
the piano roll), 13 (the tempo lane in the window), 14 (modulators in the window), 16
(the replay of them all), 19 and 24 (a value typed into a modulator's slider or a
fader), 20 (points by a double click, no rows for an instrument's own controllers), 22
(an LFO's settings and its curve on its control's row) and 23 (the Device tab).
The window opens, plays, seeks, loops, sets the tempo, saves, opens and bounces, adds,
renames, reorders, resounds and removes tracks, makes, imports, moves, trims, splits,
copies, renames and removes clips by mouse, writes and edits notes in the piano roll and
a clip's pedal and other controllers in the lane under it, undoes and redoes, sets each
track's volume, pan, mute and solo with meters to watch, draws a lane for any of a
track's controls, adds, shapes and removes its modulators, draws the curve an LFO makes
of its control along the song, its faders moving with their
lanes as the song plays, draws a track's soundfont and mixer strip as its chain with the
instrument's controls on it, sets, moves and removes time signatures under the ruler, its
bars following them everywhere, and draws the tempo in a lane below them. The spec's
claim, that the window drives the DAW system through command text alone and holds
nothing the graph does not, is [checked by tests](#the-claim) that run on every build,
and closed in the [roadmap](roadmap.md) on the user's tries.

## Starting it

`daw_gui` starts with a new project, as `daw_cli` does. `daw_gui <project file>` opens
that project first, by sending `open "<project file>"` through the console, so the
line and its reply are the first in the console. More than one argument shows the
usage and exits with status 2. Closing the window sends `quit`, after asking about
unsaved changes (below), and `quit` typed in the console ends the program too.

Build it with the normal Windows build ([windows.md](windows.md)); it is
`build/windows/Debug/daw_gui.exe`. It builds on Windows only, never under Emscripten.

## The window

One window, top to bottom:

- a transport bar: the **File** and **Edit** menus, **Play**, **Stop**, **Undo**,
  **Redo**, **Loop**, the playhead's position as `<bar>.<beat>.<sixteenth>`, the
  **Tempo** and **Re-enable all**;
- the arrangement, in the middle: the ruler, the signature lane, the tempo lane when the
  song has one, and the tracks, each with its lanes and modulators under it;
- one bottom pane with four tabs, **Piano roll**, **Device**, **Mixer** and **Console**; the
  window opens on the console. A splitter along the pane's top edge, dragged up or
  down, makes it taller or shorter, leaving it and the arrangement at least four lines
  of text each; the arrow before the tabs folds the pane to its row of tabs and opens
  it again, and so does a tab clicked or the splitter dragged while it is folded. A
  new window gives the pane a third of the space between the bars. Its size and fold
  are the window's layout: they send nothing and are not saved. The splitter takes the
  pointer but no room, so on every tab, and folded, the pane holds no more than it
  shows, and the wheel has nothing to scroll it to, unless the window is too narrow
  for a row of the pane, such as the piano roll's bar;
- a status line: `Working...` while a line runs; otherwise the `error:` line of the
  last command when the session refused it, then the count of violations and
  warnings, or `Ready` when there are none. Clicking the count lists every problem,
  `violation: ...` and `warning: ...` as the `problems` command prints them.

The window's title is the project's file name, or `Untitled`, with a `*` while the
project has unsaved changes: `song.modular* - daw_gui`. Both come from the session
(`Session::file()` and `Session::unsaved()`), the same check that makes `new`, `open`
and `quit` give their notice.

Every line the window sends, from a button, a key, a click or the File menu, goes
through the console and is listed there with its reply, as a typed line is.
**Copy lines** in the console puts them on the clipboard as a script; pasted into a
file, they replay with `daw_cli --script` ([Slow commands](#slow-commands) says which
lines it copies).

### The transport bar

**Play** sends `play` and **Stop** sends `stop`; each is greyed while it would do
nothing. **Space** plays and stops too, wherever the keyboard is, except while a tempo
or a console line is being typed: an empty console prompt does not take Space, and a
line typed there never starts with a space. Dear ImGui's keyboard navigation is off,
since its Space would also press the last button clicked. **Loop** is a check box that
shows whether the loop is on, read from the view data, and sends `loop on` or
`loop off` when clicked; it is the only control that switches the loop. It is greyed
while a line runs or the project has no single
transport; a project saved before the transport supernode has no loop yet, shows it
off, and gains one at that line, as at the prompt. The counter shows
the bar, beat and sixteenth the playhead is in, each counted from 1 and joined by dots,
`2.2.4`, as Ableton shows it; its tooltip names the parts. Bars follow the
[time signatures](daw.md#time-signatures), and the beat is the bar's own, the note its
signature's denominator names, as a position's beat is: a quarter in 4/4 and 3/4, an
eighth in 6/8 and 7/8, a half in 2/2. The sixteenth is the one inside that beat: an
eighth holds two, a half eight, and a beat shorter than a sixteenth, in x/32, one, so
the fourth eighth of a bar of 6/8 reads `13.4.1` and `13.4.2`. It is read from the view
data, the same way playing or stopped, and while the song plays it changes four times
a beat. While the playhead is dragged on the ruler, and until its `seek` has run, the
counter follows the playhead being dragged, as the piano roll's playhead does. A
project without a single transport has no position, and the counter reads
`-`. The sixteenth is the one the place is in, rounded down: `2:2.75` reads
`2.2.4`, `2:2.333` reads `2.2.2` and `1:1` reads `1.1.1`. The place is rounded first
as the console writes it, to a thousandth of the bar's own beat, or of a beat where its
own beat is longer, so where the console names `2:1` the counter reads `2.1.1`, never
`1.4.4`.
The counter sits in a slot as wide as its longest text up to bar 999 in the song's
signatures, `999.4.4` in 4/4 and `999.7.4` with a 7/8 among them, with every digit the
font's widest, so the Tempo field beside it stays put, playing or stopped, whatever the
digits (past bar 999 the slot widens); a signature with more digits widens it. Only the
counter reads this way: the console's replies, `status` and the lines the window sends
write `bar:beat` as a position ([daw.md](daw.md#units)), `2:1.0625` for a 32nd note into
a bar of 2/2. While the loop plays,
it is the beat heard, so at the loop's end it jumps back to its start with the sound
([daw.md](daw.md#the-transport-and-the-loop)). While the song plays, the position and
the playhead are the beat the sound device plays now, not the beat made ahead of it.
**Stop** leaves the playhead there, and the counter then shows where it stopped: the
song ends at the press while what it was sounding rings out, and the next Play starts
from it ([daw.md](daw.md#play)). The
window opens the sound device as it starts and keeps it on, so Play starts at once
([daw.md](daw.md#the-sound-device)). The tempo field shows the tempo; a tempo typed
there is sent as `tempo <bpm>` when Enter or a click elsewhere ends the typing, and an
out-of-range tempo is the session's error in the console.
While the song's [tempo lane](#the-tempo-lane) plays, the field shows the lane's tempo
where the playhead shows, moving with it while the song plays; a tempo typed overrides
the lane, and the field then shows the tempo typed. The right button on the field opens
the tempo's menu, which adds the tempo lane.

**Re-enable all** sends `lane enable all`, which plays again every lane a hand
overrides ([Lanes](#lanes)); it is greyed while no lane is overridden or a line runs.

**Undo** sends `undo` and **Redo** sends `redo`; each is greyed while there is nothing
to undo or redo, or while a line runs. Whether there is is the session's
(`Session::canUndo()` and `canRedo()`), read with the view data after each line. The
**Edit** menu holds the same two, as **Undo** (Ctrl+Z) and **Redo** (Ctrl+Y), **Split
at playhead** (Ctrl+E) and **Duplicate** (Ctrl+D) for the selected clip, and
**Delete** (Delete or Backspace), greyed while nothing is selected, which removes
what the keys do (see the gestures below). The four Ctrl keys follow the rule Space does:
they act wherever the keyboard is except while text is being typed, where an empty
console prompt does not count, so a name or a line being typed keeps Ctrl+Z for its
own text; and not during a drag or with a form open. With nothing to undo or redo,
the keys send nothing, as the buttons do.

### The arrangement

The arrangement draws from the view data alone:

- a **header** per track on the left, with its name and, below it, its instrument
  (`soundfont bass.sf2, preset 0:33`), in the order of `tracks`; then one plain row
  per node the DAW does not recognize, `other #7 supernode Bass`; then the **Add
  track** button. A track that a problem concerns, such as a soundfont whose file is
  missing, is marked: its name reads `! Bass` and the problem's text, which names the
  missing file, stands in place of the instrument, with `(+N more)` when there are
  others. Along the header's foot are the track's [mixer controls](#the-mixer). Under a
  track's row, a row for each of its [lanes](#lanes) and for each control with an
  [LFO](#an-lfos-curve), and a shorter one for each of its [modulators](#modulators);
- the **bar ruler** along the top, its bars through the
  [time signatures](daw.md#time-signatures): a line and a number for each bar, or for
  every second or fourth bar of a signature when they would crowd, counted from the
  signature's first bar, and faint lines on each bar's own beats once such a beat is 16
  pixels wide, so on eighths in 6/8 only zoomed in twice as far as on quarters. The top
  two fifths of the ruler are the **loop strip**, where the loop's handles are;
- the **signature lane** under the ruler, a line of text tall, named **Signature** in
  the headers' column: each time signature change at its bar line, as its line and
  `3/4` after it ([The signature lane](#the-signature-lane));
- each **clip** in its track's row from its start, as long as its length, with its
  name over its notes in miniature: each note its window plays, across the time it
  sounds there, its keys spread over the clip's height from its lowest to its
  highest; a clip later in the track's list is drawn over an earlier one it overlaps;
- the **loop's range** in the loop strip, from its start to its end, with a
  **handle** at each end: amber while the loop is on, a dim grey while it is off,
  read from the view data. A project whose transport is a bare timer shows the range
  `loop` would give it, bar 1 to bar 5, off;
- the **playhead**, a red line at the transport's position with a head on the ruler
  below the loop strip.

A press on the ruler takes the **playhead**: it is drawn at once at the start of the
bar's own beat under the pointer and follows the pointer, beat by beat, while the button
is held,
never before bar 1; letting go sends one `seek <bar>:<beat>` there, stopped or
playing, and **Escape** first sends nothing. So a click anywhere in a beat seeks to its
start, and the playhead lands on a beat, not between two. The whole ruler is the
playhead's grip but the loop's handles: a press in the loop strip within 8 pixels of a
handle takes that handle, the nearer of the two (below). Dragging across the ruler
never sets or switches the loop. Clicking a clip selects it alone and sends
nothing; Ctrl with a click adds a clip to the selection or takes it out; a box drawn
from empty space in the lanes selects the clips it touches; clicking a header selects
its track alone; clicking anywhere else in the arrangement, without Ctrl, selects
nothing. The mouse
wheel scrolls the tracks;
Shift with the wheel, or a sideways wheel, scrolls time; Ctrl with the wheel zooms time
around the pointer, from 2 to 400 pixels per beat. The arrangement's area is a window
of its own that never scrolls with the wheel, so every turn over it, with Shift, Ctrl,
Alt or none, and sideways, moves the arrangement alone. Selection, scroll and zoom are
where the user is looking: they never reach the project and are not saved.

### The arrangement's gestures

Each gesture ends in one command line, naming tracks and clips by id (`#8`), so the
console's lines replay with `daw_cli --script` whatever names the user gave. A drag
in progress, the open menu and a name being typed are the window's own state; only
the finished gesture's line reaches the session.

| Gesture | Line sent |
| --- | --- |
| **Add track**, a soundfont chosen, then OK | `track add "<name>" "<soundfont>" <preset>` |
| A MIDI file dropped on a track's lane or clip | `clip import #<track> "<file>" <bar>:<beat>` |
| A clip dragged along its track and let go | `clip move #<track> #<clip> <bar>:<beat>` |
| Empty space in a track's lane double-clicked | `clip new #<track> <bar>:<beat>` |
| A clip's left or right edge dragged and let go | `clip trim #<track> #<clip> start\|end <bar>:<beat>` |
| A clip dragged with Ctrl held and let go | `clip copy #<track> #<clip> <bar>:<beat> [#<to track>]` |
| **Duplicate** in a clip's menu or the Edit menu, or Ctrl+D | `clip copy #<track> #<clip> <bar>:<beat>`, where the clip ends |
| **Split here** in a clip's menu | `clip split #<track> #<clip> <bar>:<beat>` |
| **Split at playhead** in a clip's menu or the Edit menu, or Ctrl+E | `clip split #<track> #<clip> <bar>:<beat>`, at the playhead |
| A press on the ruler, dragged or not, let go | `seek <bar>:<beat>` |
| A loop handle dragged and let go | `loop <bar>:<beat> <bar>:<beat>` |
| **Loop** in the transport bar | `loop on` or `loop off` |
| A header dragged up or down and let go | `track move #<track> <place>` |
| A name double-clicked, edited and ended | `track rename #<track> "<name>"` or `clip rename #<track> #<clip> "<name>"` |
| Delete or Backspace, the Edit menu's **Delete**, or **Remove** in the right-click menu | `clip remove #<track> #<clip> [#<track> #<clip>]...` or `track remove #<track>` |
| **Sound...** in a header's right-click menu, then OK | `track sound #<track> "<soundfont>" [preset]` |

- **The grid.** Positions snap to the grid the ruler draws, on the song's bars: in a
  bar whose own beat is 16 pixels wide or more, each of its beats; in the others,
  zoomed out further, the bar lines alone. A clip dragged into a 6/8 at a zoom where
  quarters show snaps to its bar lines there, and to quarters in a 4/4 beside it. A dropped file
  lands at the grid cell under the pointer; a dragged clip's start moves by the beats
  the pointer moved and snaps to the nearest grid line, never before bar 1.
- **Add track** opens the system's soundfont chooser, then a small form: the
  soundfont (with **Choose...** to pick another), the name, which is the file's name
  until typed, and the preset, `program` or `bank:program`, 0:0 unless typed. OK sends
  the line; Cancel, Escape or a cancelled chooser sends nothing.
- **Sound...** works the same way for a track that exists: the chosen soundfont and,
  when one is typed, a preset; left empty, the track keeps the preset it plays. It
  also repairs a track whose soundfont went missing. The view data names a track's
  instrument only as text, which the window does not parse, so changing just the
  preset means choosing the same soundfont again.
- **Dropping files.** Files dropped from Windows Explorer each become a `clip import`
  at the same place, sent as one batch. A drop on the ruler, a header, an other row or
  empty space below the tracks sends nothing. A file that is not MIDI is the
  session's error.
- **The loop's handles.** A press in the loop strip within 8 pixels of the loop's
  start or end takes that handle, and the pointer shows a sideways arrow over one. It
  becomes a drag once the pointer has moved 4 pixels; dragged, the handle follows the
  pointer, snapped to the nearest grid line, never before bar 1 and never onto or past
  the other end: the start stays a grid line, or 1/16 beat for an end off the grid,
  before the end, and the end a grid line after the start. The range is previewed in
  blue. Letting go sends one `loop <start> <end>`, which sets the range and leaves the
  loop on or off as it was, or nothing when the handle is back where it was or was only
  clicked; **Escape** cancels it and sends nothing. The handles move with the loop off
  too; a bare timer's handles give it a loop at the first drag, still off. The handles
  and **Loop** work stopped or playing, as `loop` does at the prompt
  ([daw.md](daw.md#editing-while-playing)): while the song plays a new range or switch
  is heard from the next block, and the playhead goes round the new range.
- **Dragging.** A press on a clip or a header becomes a drag once the pointer has
  moved 4 pixels; a press and release closer together is a click, which moves
  nothing. While a clip is dragged it is drawn as an outline where it is and whole
  where it would land; a dragged header shows a line where the track would land.
  Letting go sends the one line, or nothing when the clip or track would end where it
  started. **Escape** during a drag cancels it and sends nothing.
- **Let go.** What a drag moved stays where it was let go while its line runs, and
  never goes back to its old place for a frame. The playhead, the loop's range, a clip
  moved, trimmed or copied, and in the piano roll a note drawn, moved, resized or
  erased keep their preview until the window has read the project after the line,
  and from the release they are drawn as the line will leave them: a moved or trimmed
  clip without its outline, a copy as a clip not selected, the loop's range in the
  colour of its switch, an erased note gone. A header dragged keeps its landing line
  until the rows change. A line the session refuses leaves the project as it was, and
  the view data then shows it so. While the song plays the same holds; the playhead
  stays at the beat sought, which is also the beat the session reports from the seek
  on, and the sound goes there with it, since the seek drops what the device had
  queued ([daw.md](daw.md#play)). A [fader](#the-mixer) let go shows the value it sent
  the same way, and so do the controls that show the view data: the **Loop** box, a
  tempo or a velocity typed and ended, a value typed into a fader or a
  [modulator's slider](#modulators) and a name renamed in place show what they sent
  until the project has been read after their line, never their old value for a
  frame. While a note move waits, the velocity field reads the notes moved.
- **New clips.** Double-clicking empty space in a track's lane makes an empty clip
  there, with the length and name `clip new` gives, starting at the grid cell under
  the pointer, as a dropped file does. A double click on a clip renames it instead.
- **Trimming.** A press within 5 pixels inside a clip's left or right edge, or a third
  of its width for a clip narrower than 15 pixels, takes that edge, and the pointer
  shows a sideways arrow there. Dragged, the edge moves by the beats the pointer moved
  and snaps to the nearest grid line; the clip is drawn as an outline where it is and
  whole at the window it would play. The start edge stays from the first grid line at
  or after where the clip's content begins and before the end; the end edge stays
  after the start and may go past the content. Where no grid line lies between, the
  edge stays where it is. A trim keeps every note, so trimming back brings them back.
  A clip is drawn at its window: from where it starts playing, as long as it plays.
- **Copying.** A clip pressed with Ctrl held, on its edges too, is copied rather than
  moved: the copy's start follows the pointer as a moved clip's does, and its track is
  the one under the pointer, so a copy can go to another track. It is drawn whole
  where it would land while the clip stays in place. A copy is independent of its
  source. **Duplicate** copies the clip to start where it ends, on its own track.
- **Splitting.** **Split here** splits at the grid line nearest where the clip was
  right-clicked, and **Split at playhead** at the playhead; each is greyed unless that
  lies inside the clip, after its start and before its end, and Ctrl+E then sends
  nothing.
- **Selecting several clips.** Ctrl with a click on a clip adds it to the selection,
  or takes it out when it is selected; a click without Ctrl selects the clip alone, and
  a click on a header the track alone. A press on empty space in the lanes, with no
  clip under it, becomes a box once the pointer has moved 4 pixels: the clips it
  touches are drawn selected as it grows, and letting go selects them, alone or, with
  Ctrl held at the press, besides those selected; **Escape** cancels it, and a press
  and release without a drag selects nothing. The clip selected last is the one the
  piano roll shows and **Split at playhead** and **Duplicate** act on; moving,
  copying, trimming and splitting take one clip at a time. A double click on empty
  lane space still makes a clip, and a double click on a clip renames it, Ctrl held
  or not: two quick Ctrl clicks on one spot of a clip rename it.
- **Renaming.** Double-clicking a header or a clip opens its name in place; Enter, or
  a click elsewhere, sends the rename when the name changed, and Escape leaves the
  old name. A double quote cannot be typed into a name, since a command's word cannot
  hold one. **Rename** in the right-click menus does the same.
- **Removing.** Delete, or Backspace as Ableton has it, removes the selected clips in
  one line, so one `undo` brings them all back, or the selected track with everything
  on it (but the notes selected in the [piano roll](#the-piano-roll) while it shows; a
  click in the arrangement leaves no note selected), unless something is being typed
  (the console's prompt has the keyboard until a click elsewhere, and a line begun in
  it keeps Backspace for its text), a form is open or a drag is under way; Space does
  nothing during a drag either. The Edit menu's **Delete** does what the keys do. The
  right-click menus of a clip (**Rename**, **Split at playhead**, **Split here**,
  **Duplicate**, **Remove**) and of a header (**Rename**, **Sound...**, **Remove**) do
  the same for what was right-clicked. A clip right-clicked inside a selection of
  several keeps the selection, and its **Remove** takes every selected clip; a clip
  right-clicked outside the selection is selected alone, and its **Remove** takes it
  alone. Its other items act on the clip right-clicked.
- **Refusals.** A line the session refuses, such as a rename to `#5`, which reads as an
  id, shows its `error:` line in red in the console and in the status line, and the
  window, drawn from the session's view data, shows the project unchanged.

### The signature lane

The lane under the ruler draws the song's time signatures from the view data, each
change as a line at its bar line and its signature after it, the first at bar 1. Each
gesture ends in one `signature` line, naming bars as the command reads them
([daw.md](daw.md#time-signatures)), and nothing on the timeline moves: clips, notes,
the loop's range and the playhead keep their beats, and only the bars drawn over them
change.

| Gesture | Line sent |
| --- | --- |
| The lane right-clicked, then a signature chosen | `signature <bar> <numerator>/<denominator>` |
| The lane double-clicked, or **Other...** in its menu, a signature typed and ended | `signature <bar> <numerator>/<denominator>` |
| A change dragged along the lane and let go | `signature move <bar> <bar>` |
| **Remove** in a change's menu | `signature remove <bar>` |

- **The bar.** A right-click or a double click names the bar a change starts when it
  is on that change, from 6 pixels before its line to its signature's text, and
  otherwise the bar under the pointer.
- **The menu** names the bar and offers 2/4, 3/4, 4/4, 5/4, 6/8, 7/8, 9/8 and 12/8,
  each setting the bar's signature, or changing the change there, and **Other...**;
  the signature in force at that bar is ticked and sends nothing. Its
  **Remove** removes the change at that bar, greyed where none starts and on bar 1,
  whose change can be changed but not removed.
- **Typing.** A double click, or **Other...**, opens a field at the bar's line with the
  signature in force there; it takes digits and a slash. Enter, or a click elsewhere,
  sends it when it was changed; Escape sends nothing. A signature the session refuses,
  such as `3/5`, is its error in the console and changes nothing.
- **Dragging.** A press on a change, any but the first, becomes a drag once the pointer
  has moved 4 pixels, and the pointer shows a sideways arrow over one. Dragged, it
  lands on the bar line nearest the pointer of the bars without it, which
  `signature move` reads, never on one another change starts, nor on bar 1; it may also
  stay at its own beat. It is drawn as a line where it is and whole, in blue, where it
  would land. Letting go sends one `signature move`, or nothing where it started;
  **Escape** cancels it. Let go, it keeps its place while its line runs, as every drag
  does ([Let go](#the-arrangements-gestures)); Space and Delete do nothing meanwhile.
- **Undo.** Ctrl+Z, **Undo** or a typed `undo` takes back one gesture at a time.
- A project without a single transport has no signatures: the lane is empty and its
  menu does not open.

### The tempo lane

While the song has a tempo lane ([daw.md](daw.md#the-tempo-lane)), it is drawn under
the signature lane, a lane's row tall, above the tracks, which move down by its height;
without one there is none, so it is shown exactly when it exists. Beside it, in the
headers' column, are its name as commands name it, `tempo`, and the tempos at its top
and foot (`170 bpm`, `80 bpm`). Its line, points and curves' handles are drawn as a
[lane's](#lanes), from the view data alone, and every gesture on it is a lane's
gesture, ending in one line on `tempo`.

| Gesture | Line sent |
| --- | --- |
| **Add lane** in the tempo's menu | `lane add tempo` |
| **Remove lane** in the tempo's menu | `lane remove tempo` |
| A double click on the lane, its second press dragged or not, let go | `point add tempo <bar>:<beat> <bpm>` |
| A tempo point dragged and let go | `point move tempo <points> <bar>:<beat> [<bpm>]` |
| A shape chosen in a point's menu, or a curve's handle dragged and let go | `point shape tempo <points> straight\|hold\|curve [<tension>]` |
| Delete or Backspace with tempo points selected, or a right-click on one | `point remove tempo <points>` |
| A tempo typed in the transport bar's Tempo field | `tempo <bpm>` |
| **Re-enable** beside the overridden lane, or **Re-enable lane** in the tempo's menu | `lane enable tempo` |
| **Re-enable all** in the transport bar | `lane enable all` |

- **The tempo's menu** opens with the right button on the Tempo field and on the lane's
  name, and on the lane away from its points and segments. It holds **Add lane** while
  the song has no tempo lane, and otherwise **Re-enable lane**, greyed unless a typed
  tempo overrides the lane, and **Remove lane**. The tempo takes no modulator. A project
  without a single transport has no tempo: its Tempo field is greyed and opens no menu.
  A transport that is a bare timer, as in a project saved before the loop, becomes the
  transport supernode at `lane add tempo`, as at its first `loop`; the lane starts with
  one point at the hand-set tempo.
- **The lane's height** spans its points, from below the slowest to above the fastest by
  half their distance and at least 40 bpm, out to whole tens, within 1 and 1000 bpm; the
  hand-set tempo, which the lane does not draw, does not move it. The span follows the
  points after each line, so a point dragged to the top, let go, leaves room to drag it
  further. A point takes the whole tempo at its height, and the top and foot their own.
- **Points** are added by a double click, moved, shaped, bent and removed as a lane's:
  on the grid the arrangement snaps to, on the song's bars through its
  [time signatures](#the-signature-lane), or with Alt to a thousandth of a beat; Ctrl
  with a click adds a point to the selection; a press on the tempo lane leaves the
  lanes' selection to it, and a press elsewhere in the arrangement but a lane leaves no
  point selected.
- **Override.** A tempo typed in the Tempo field is `tempo <bpm>`, which overrides the
  lane until it is re-enabled ([daw.md](daw.md#override)): the lane is then drawn dimmed,
  its name says `overridden`, and its **Re-enable**, at the foot of its name, plays it
  again. **Re-enable all** counts it with the other lanes.
- **Let go, refusals and undo** are a lane's: a point drawn, moved or bent keeps its
  preview while its line runs, a refused line leaves the lane as it was, and Ctrl+Z,
  **Undo** or a typed `undo` takes back one gesture at a time, the lane added or removed
  included. Adding or removing the tempo lane builds no new engine; only a bare timer's
  upgrade to the transport supernode does.

### Lanes

Every lane a track has is drawn under it, a row each, in the order of the track's
controls, so a lane is shown exactly when it exists, from the view data alone
([daw.md](daw.md#lanes)). A lane's header names its control as commands name it
(`volume`, `pan.mod1.rate`); beside it, the lane's line runs across the timeline, with a
square at each point and, on a curve, a ring in the middle of its segment, the curve's
handle. A control with an LFO has a row in the same place whether it has a lane or
not, and the curve the LFO makes of it is drawn over it ([An LFO's
curve](#an-lfos-curve)). A track with a row under it, a lane's, a control's or a
[modulator's](#modulators), has an
arrow at the end of its name: clicked, it folds their rows away and shows them again.
Folding is where the user is looking: it sends nothing, is not saved, and the lanes,
folded or not, play as they are.

The line is the line the lane's node plays, worked out from the points in the view data
by the line node's formula (`laneValueAt()`), since the window never asks the graph. A lane's
height spans its control's range, which the view data gives with each control: a volume
in decibels from -60 dB, at its foot, where a point is silence (`-inf`), to +6 dB, so a
straight segment is a straight line in decibels; a flag, such as mute, off at its foot
and on at its top, its segments held; any other control across its range. A control
whose range has no sensible ends, a modulator's depth, which takes any number a float
holds, spans as far either side of 0 as its points and hand-set value reach, at least 1,
rounded up to 1, 2 or 5 of a power of ten.

A control's menu opens with the right button on its fader or button, the volume and pan
faders and the **M** in a track's header or in its mixer strip, a modulator's depth or
rate in its row, an instrument's control or its depth in the
[Device tab](#the-device-tab), and on a lane's header; it names the control and holds **Add lane**,
or, for a control with a lane, **Re-enable lane**, greyed while no hand overrides the
lane, and **Remove lane**; then the [modulators](#modulators) it can take. A track's header
menu lists every control the view data lists for the track, a modulator's depth and
rate included, each opening the same items, so a control the window draws no widget
for, such as an LFO's rate, gets a lane the same way, and a control added to the DAW's
table later needs no window code. Solo is no control and has no menu.

| Gesture | Line sent |
| --- | --- |
| **Add lane** in a control's menu | `lane add #<track> <control>` |
| **Remove lane** in a control's menu | `lane remove #<track> <control>` |
| A double click on a lane, its second press dragged or not, let go | `point add #<track> <control> <bar>:<beat> <value>` |
| A point dragged and let go | `point move #<track> <control> <points> <bar>:<beat> [<value>]` |
| A shape chosen in a point's menu | `point shape #<track> <control> <points> straight\|hold\|curve` |
| A curve's handle dragged up or down and let go | `point shape #<track> <control> <point> curve <tension>` |
| Delete or Backspace with points selected, or a right-click on a point | `point remove #<track> <control> <points>` |
| **Re-enable** in an overridden lane's header, or **Re-enable lane** in its menu | `lane enable #<track> <control>` |
| **Re-enable all** in the transport bar | `lane enable all` |

- **Adding a point.** A double click on a lane away from its points and handles puts a
  point at the grid line nearest the pointer, the grid the arrangement snaps to, and at
  the value of its height: a volume to a tenth of a decibel, a flag on above the lane's
  middle and off below, any other control to about a two-hundredth of its range, and the
  top and foot their own values exactly. While the second press is held the point follows
  the pointer; letting go sends `point add` there, and the new point is selected. With
  Alt held, a point goes to the beat under the pointer to a thousandth instead of the
  grid line. One click there adds nothing and leaves no point selected.
- **Moving points.** A press within 6 pixels of a point selects it alone, unless it is
  selected already; Ctrl with a click adds it to the selection, or takes it out, and
  drags nothing. Dragged once the pointer has moved 4 pixels, the pressed point follows
  the pointer, its beat snapped as a new point's, and the others selected keep their
  distance from it in beats and in value, never before the song's start; a value
  changes only once the pointer has gone 4 pixels up or down, so a drag along the
  timeline keeps every value. The line names the first selected point's new place and,
  when it changed, value, as `point move` takes them: a point at silence stays there; a
  move up or down stops where a point would leave the control's range; a flag's points
  switch, each from what it was. A press and release without a drag selects the point
  alone, and a drag back where it began, or Escape, sends nothing.
- **Shapes.** A right-click on a lane between two points opens the menu of the point the
  segment leaves: **Straight**, **Hold** and **Curve**, the segment's shape ticked. It
  shapes every selected point when that point is one of them, and that point alone,
  selected, otherwise. A curve chosen takes the session's default tension; a flag's lane
  offers only **Hold**. A curve's handle, dragged up, raises the middle of the curve,
  dragged down, lowers it: its tension follows the pointer, half the lane's height from
  -1 to 1 or back, by a hundredth, and letting go sends one `point shape`.
- **Removing points.** Delete or Backspace removes the selected points in one line,
  unless notes are selected in the piano roll while it shows, which go first; a
  right-click on a point removes it. A lane keeps at least one point: the session
  refuses the last. A press anywhere in the arrangement but a lane leaves no point
  selected.
- **Override.** A control moved by hand, by its fader, its button or `set`, overrides its
  lane ([daw.md](daw.md#override)): the lane is then drawn dimmed, its header says
  `overridden`, and its **Re-enable**, under its name, plays it again. **Re-enable all**
  enables every overridden lane. A fader shows the lane's value at the playhead while
  its lane plays, and its hand-set value while a hand overrides it
  ([Controls that move with their lanes](#controls-that-move-with-their-lanes)).
- **Let go, refusals and undo.** As the arrangement's other drags, a point drawn, moved
  or bent keeps its preview until the window has read the project after its line, and
  nothing is sent while a line runs. A line the session refuses shows its `error:` and
  leaves the lane as it was. Each gesture is one line, so Ctrl+Z, **Undo** or a typed
  `undo` takes back one gesture at a time. While the song plays, each line is a value
  change the session makes between two blocks, heard from the next one, but a lane added
  or removed, which carries the running nodes over ([daw.md](daw.md#editing-while-playing)).
- **Bars.** A point's position is written `bar:beat` in the song's bars, through its
  [time signatures](#the-signature-lane), as the ruler counts them, and a point snaps to
  the arrangement's grid on those bars.

### Modulators

Every modulator added to a track's controls is shown under it, a row each, from the view
data alone ([daw.md](daw.md#modulators)): a control's modulators in a row each under its
row, its lane's or, for a control with an LFO and no lane, the row the LFO gives it
([An LFO's curve](#an-lfos-curve)), or, for a control with neither, where its lane
would be, so the rows under a track follow the order of its controls, a control's row
before its modulators. A modulator's row is one control tall, shorter than a lane's. Its header names the modulator as
commands name it, `pan.mod1`, and, fainter, its kind: `LFO`, `follower`, or the
controller a controller modulation follows, `cc64 sustain`. Along the row, from the left
of the timeline, are its controls:

- its **depth**, a slider reading `depth 0.5`, in the units of the control it
  modulates (`depth -6 dB` on a volume), for every kind;
- an LFO's **rate**, `rate 0.25 per length`, the cycles in each of its lengths; its
  **wave**, a list of **Sine**, **Triangle**, **Square**, **Rising saw** and **Falling
  saw**; its unit, a list of **Beats**, where its length follows the beat, and
  **Time**, where it keeps its own time; its **length**, read as `mod length` writes
  it, `length 1/2.` for a dotted half beat or `length 350ms`; and its **phase**,
  `phase 90 degrees`. So all an LFO's settings sit in its row, under the row where its
  curve is drawn;
- a follower's **attack** and **release**, `attack 10 ms`, `release 150 ms`.

The seven controller modulations a soundfont track is built with, which carry its clips'
pedal and controllers to its instrument
([daw.md](daw.md#the-instruments-controls)), have no row: they came with the instrument,
and a row each would fill the timeline with what nobody added. So a new track starts with
none. They are the first modulation of each instrument control by the controller MIDI
gives it, `cc64` on `instrument.sustain`; a second one, or any other modulator on those
controls or on their depths, is shown. Every instrument control and its depth is drawn in
the [Device tab](#the-device-tab) and listed in the track's header menu; either opens the
menu that adds its lane. The track's arrow folds its modulators' rows
away with its lanes, and shows them again; a track with neither has no arrow, and a
fold ends when the last row it hides is removed.

A control's menu (above) holds, after its lane's items, **Add LFO**, **Add envelope
follower** and **Add controller**, a submenu of the controllers its clips can send it:
the seven the soundfont hears, `cc1 mod wheel`, `cc7 volume`, `cc10 pan`,
`cc11 expression`, `cc64 sustain`, `pitch-bend` and `pressure`, and every other
controller a clip of the track holds, in the controllers' order. They are greyed for a
control the DAW cannot read. A modulator's menu, opened with the right button on its
row's header or on the row away from its depth and rate, names it and holds **Remove**.

| Gesture | Line sent |
| --- | --- |
| **Add LFO** or **Add envelope follower** in a control's menu | `mod add #<track> <control> lfo\|follower` |
| A controller chosen under **Add controller** | `mod add #<track> <control> controller <controller>` |
| A depth or a rate pressed, dragged and let go | `gesture mod-<track>-<n> set #<track> <control>.mod<m>.depth\|rate <value>`, each time it moves |
| A depth or a rate double-clicked and a number typed | `set #<track> <control>.mod<m>.depth\|rate <number>` |
| A wave chosen from an LFO's list | `mod wave #<track> <control> <m> <wave>` |
| **Beats** or **Time** chosen from an LFO's unit | `mod length #<track> <control> <m> <length>`, its length as long in the other unit |
| An LFO's length or phase pressed, dragged and let go | `gesture mod-<track>-<n> mod length\|phase #<track> <control> <m> <length\|degrees>`, each time it moves |
| An LFO's length or phase double-clicked and typed | `mod length\|phase #<track> <control> <m> <typed>` |
| A follower's attack or release pressed, dragged and let go | `gesture mod-<track>-<n> mod attack\|release #<track> <control> <m> <milliseconds>`, each time it moves |
| A follower's attack or release double-clicked and a number typed | `mod attack\|release #<track> <control> <m> <number>` |
| **Remove** in a modulator's menu | `mod remove #<track> <control> <m>` |

- **A drag is one gesture,** as a fader's is ([the mixer](#the-mixer)): a line each time
  the value it sends changes, every line of one drag under one key, `mod-7-3`, the value
  let go sent last, so one `undo` takes the whole drag back. As with a fader, a press
  alone moves nothing and sends nothing until the pointer has moved 6 pixels. Let go, a
  slider shows the value let go until the project has been read after its line, and a
  wave or a unit chosen shows that wave or unit meanwhile.
- **A number typed.** A double click on a slider, a depth, a rate, an attack, a
  release, an LFO's length or its phase, opens it for typing, as it does
  [a fader](#the-mixer), with the value the project holds selected, to six significant
  figures and no finer than a millionth, a whole number in full, or a length as it
  reads, and changes nothing by itself. Enter, or a click elsewhere, sends what was
  typed as it was typed, without the spaces around it, in one line, so a pitch bend's
  depth goes back to exactly `8192`. A number may be typed with the unit the slider
  reads with, in either case, with spaces before it or none, `-6 dB` in a volume's
  depth, `20ms` in an attack or `90 degrees` in a phase, and the line holds the number
  alone, as a volume fader's does. A number out of range, or what is no number, such as
  `0,5` or `0.5 dB` in a pan's depth, which has no unit, is the session's `error:` and
  changes nothing. Escape, a field left as it opened and an empty one send nothing, as
  does a slider that leaves the view while it is open. Until its line has run the
  slider reads the number typed, as precisely as a drag sends (below), and a length as
  it was typed. Typed over a lane that plays, it overrides the lane, as any hand does.
  A fader or another slider pressed to end the typing stays where it is, as
  [there](#the-mixer). An LFO's length takes what `mod length` takes, `1/2.`, `16t` or
  `350ms`, and in time a plain number is milliseconds: `350` typed sends `350ms`.
- **Values.** A depth's slider spans either side of 0 as far as the control it
  modulates runs in its lane, `-2` to `2` for a pan, `-66` to `66` decibels for a
  volume, `-127` to `127` for an instrument's controller, or further when the depth is
  typed beyond that, and sends in that lane's steps: a tenth of a decibel, a hundredth
  of a pan. A rate runs from 1/64 to 16 cycles a length and a follower's time from 0 to
  10000 milliseconds, each on a logarithmic scale, and sends three significant figures,
  no finer than a thousandth; the ends are sent exactly, `0.015625`. An LFO's length in
  beats steps through the musician's lengths, shortest first, from a triplet eighth
  (`1/8t`) to a dotted sixteen beats (`16.`), on a logarithmic scale, so dragged right a
  sway gets slower; in time it runs from 10 to 60000 milliseconds on a logarithmic
  scale, by three significant figures. Its phase runs from 0 to 360 by whole degrees.
  Those steps are the drag's alone. A slider nobody drags reads the value the project
  holds, its lane's while the lane plays and a number typed while its line waits, as
  precisely as a drag of it sends, without rounding it to the drag's steps: a volume's
  depth to a tenth of a decibel, a pan's to a hundredth, a depth on an instrument's
  controller in whole numbers, a rate and a follower's time to three significant
  figures, a phase in whole degrees, a whole number whole, and its ends exactly. So its
  digits do not run on while a lane moves it; a pitch bend's depth of 8192 reads `depth
  8192`, though its slider sends hundreds; and a volume's depth typed as -6.04 reads
  `depth -6 dB`, as a fader at -6.04 reads `-6.0 dB`, and opens for typing as `-6.04`.
  An LFO's length reads as `mod length` writes it, `length 1/2.` or `length 350ms`,
  which is already exact. Dragged, a slider reads the value it sends, until the project
  has been read after the last; pressed, with nothing sent or to send, it still reads
  the project's.
- **A depth's or a rate's own lane and modulators.** A depth and a rate are controls:
  the right button on either opens its control's menu, so it takes a lane and
  modulators of its own, as any control does, and its slider shows its lane's value at
  the playhead while that lane plays. A follower's attack and release and an LFO's
  unit, length and phase are settings, not controls; the right button on them opens the
  modulator's menu.
- **Beats or time.** Choosing the other unit keeps the length as long as it is at the
  tempo where the playhead stands: a beat at 128 beats a minute is 468.75 milliseconds,
  sent to three figures, `469ms`; back in beats, the listed length nearest as long on
  the length's slider, `350ms` at 128 becoming `1/2.`. With no tempo, 120 beats a
  minute stands in. One choice is one line, so one step of undo.
- **Refusals.** A modulator the session refuses, such as a follower on an instrument's
  control or on the depth of a modulator of one, which would hear what it moves, shows
  its `error:` in the console and the status line and changes nothing.
- **Undo.** Each gesture is one line or one drag under one key, so Ctrl+Z, **Undo** or a
  typed `undo` takes back one gesture at a time: a modulator added, a drag, a wave, a
  unit, a removal, which also brings back the lane of its depth that it took with it.

#### An LFO's curve

A control with an LFO has a row under its track whether it has a lane or not, a lane's
row tall, where its lane would be (automation ticket 22). With a lane, it is the lane's
row; without one, its header names the control and says `no lane`. Where no lane's line
plays, without a lane or with one a hand overrides, the row draws the control's hand-set
value as a flat line in the lanes' colour, the value the curve swings around. Over it, in
a colour of its own, is the curve: the value the control takes along the song with its
LFOs, as heard when the song plays from bar 1. The right button on the row of a control
with no lane opens the control's menu, which adds a lane; a press on it does nothing
else, since it has no points. Removing the control's last LFO takes the row away with
the curve, unless the control has a lane.

- **Worked out from the view data alone,** as a lane's line is (`lfoCurve()`, in
  `apps/daw_gui/LfoCurve.h`): at each beat, the control's value without its LFOs, its
  lane's while the lane plays and its hand-set value while it has none or a hand
  overrides it, plus each LFO's depth times its signal, held to the control's range as
  the node that reads it holds it. The signal is the LFO node's own formula
  ([node-io.md](node-io.md#modulator-nodes)), which the view data gives the window as
  `lfoSignalAt()`; its place in its wave is the sum, from bar 1, of its speed, the rate
  over the length, times the beats that pass, or in time the seconds that pass, read
  from the tempo and the tempo lane as a bounce plays them (`secondsAt()`). With a rate
  that never moves that is the beats, or the seconds, times the speed, exactly the
  formula node-io.md gives; with a rate that moves, it is what is heard from bar 1, to
  within the steps the window sums it in, not
  what Play at a later bar starts from ([daw.md](daw.md#modulators) says how those
  differ). A depth and a rate are worked out the same way: their lanes, and LFOs on
  them, swelling the swing or speeding the wave, are in the curve.
- **Not drawn ahead.** A follower moves its control by what is heard and a controller
  modulation by what the clips send, so neither is in the curve, on the control or on
  an LFO's depth or rate: the curve is what the LFOs make of the control. Each keeps its
  row and the shaded range on its control's fader and sliders
  ([below](#controls-that-move-with-their-lanes)).
- **Several LFOs on one control** make one curve, their sum, since that is what the
  control does; each sets its own settings in its own row under the control's row.
- **Too fast to draw.** The curve is worked out at the edge of each column of pixels and
  drawn as a line through them. Where a wave moves more than an eighth of its cycle
  across a column, a line through the edges would show a false, slower wave, so that
  column is drawn as a band, fainter, from the least to the most the curve reaches in it.
  So a fast LFO zoomed out is a band as wide as its swing, and zoomed in it becomes a
  line where the pixels can show its cycles. Inside a slower column the line reaches
  the top or the foot a wave turns at, a sine's peak between two columns' edges, and a
  square's edge is a line straight up or down.
- **The curve follows the hand.** It is drawn from the view data as it will be once the
  lines sent have run: while a depth, a rate, a length or a phase is dragged, or after a
  number is typed into one, a wave or a unit chosen, or a point of the control's lane,
  of a depth's or a rate's lane, or of the tempo lane dragged, it shows the curve the
  line will make, from the first frame, as the slider and the lane show their own
  value. A value out of range, such as a phase of 400 typed, which the session refuses,
  changes nothing drawn.
- **On the lane's scale.** The curve lies on the row's scale, the one the lane's line
  uses; where it goes beyond it, as a depth's own curve may, it is held at the row's
  edge.

#### Controls that move with their lanes

A control whose lane plays shows the lane's value at the playhead, worked out from the
points in the view data by the lane's formula (`laneValueAt()`), never read from the
running graph: a header's or a strip's volume and pan fader, the **M**, lit while the
lane is on there, and a modulator's depth and rate. So while the song plays they move
with their lanes, and stopped they show the lane where the playhead stands. A control
whose lane a hand overrides shows its hand-set value. The **M** sends the opposite of
what it shows, so a click on it while its lane holds it on sends `track mute #<track>
off`, which overrides the lane.

Around a control with modulators, its fader or slider shows the range they move it
through as a band across its run: from where it shows, each modulator adds its signal
times its depth, an LFO's signal running from -1 to 1, a follower's from 0 to 1, and a
controller's as far as its messages take it from where it rests, as the controller node
follows it ([daw.md](daw.md#modulators)): the pedal, the mod wheel and the pressure
only up from 0, the expression only down from 127, the volume and the pan either way
from 100 and 64, the pitch bend either way from its centre. The window keeps its own
copy of those resting values, General MIDI's. A depth is where it shows itself,
widened by its own modulators. The band is held to the control's range; a volume at
silence stays silent. It is the range, not the modulated value at the moment, which
the window does not read.

### The piano roll

The **Piano roll** tab shows the notes of the clip selected in the arrangement, from
the view data alone; with no clip selected it says to select one. Along its top, a bar
names the clip and its track (`riff on Bass`) and holds the **Snap**, the selected
notes' **Velocity** and the count of the clip's other messages, such as a pedal or a
pitch bend: `2 other messages`, and `, 1 not editable here` for those that are no
controller's. Every note command keeps them as they are; the controllers among them
are drawn and edited in the [controller lane](#the-controller-lane) under the grid,
and the others are not shown.

Below the bar, the keyboard runs down the left side, the highest key at the top and
each C named (`C4` is key 60, middle C), and the grid of keys and beats lies beside
it, under a ruler of the song's bars: a note lies at the clip's start, less its
offset, plus its own start, the same place on the timeline as in the arrangement.
Black keys' rows are darker; a line marks each bar, a fainter one each of a bar's own
beats and each step of the snap while they stand 8 pixels apart; the ruler numbers its
bars through the time signatures as the arrangement's does. Time outside the clip's window is
shaded, darker before its content begins, where no note can start; a note the window
does not play is drawn faint, as `notes` lists it `not heard`. Selected notes are
orange, and the playhead crosses the grid too, following the ruler's playhead while it
is dragged and until its `seek` has run.

Opening a clip shows its window across the grid's width and its notes' keys, or
middle C, in the middle. The bar's **Time** `-` and `+` and **Keys** `-` and `+`
buttons zoom time and the keys around the grid's middle, by half again a press, and
**Fit** shows the clip's window whole again; their tooltips name the wheel's
shortcuts. The wheel scrolls the keys; Shift with the wheel, or a sideways wheel,
scrolls time; Ctrl with the wheel zooms time around the pointer, from 2 to 400 pixels
a beat, where a 1/32 note is 50 pixels wide, and Alt with the wheel zooms the keys,
from 6 to 40 pixels a key. Every turn of the wheel over the roll, its grid, keyboard
or ruler, with a drag held or not, moves the roll alone and never the pane around it:
the roll claims the wheel from Dear ImGui, which would otherwise hand a turn it does
not scroll with on to the pane, sideways when Shift is held. Over the ruler the wheel
does nothing. Each octave's C is named at every key zoom: when a key is
shorter than a line of text, the name stands over the C and the keys just above it,
on white at the keyboard's right edge. Scroll, zoom, the snap,
the selected notes and a drag are where the user is looking and never reach the
project.

| Gesture | Line sent |
| --- | --- |
| A click on empty grid, or a drag along it | `note add #<track> #<clip> <bar>:<beat> <beats> <key>` |
| A note dragged and let go | `note move #<track> #<clip> <notes> <bar>:<beat> <key>` |
| A note's end dragged and let go | `note resize #<track> #<clip> <notes> <beats>`, or `+<beats>` or `-<beats>` for several |
| A velocity typed in the bar, then Enter or a click elsewhere | `note velocity #<track> #<clip> <notes> <velocity>` |
| Delete or Backspace with notes selected, or the Edit menu's **Delete** | `note remove #<track> #<clip> <notes>` |
| A note right-clicked, or the right button dragged over notes, then let go | `note remove #<track> #<clip> <notes>` |
| A key of the keyboard pressed | `audition #<track> <key>` |

- **Notes by number.** A line names notes by their numbers in the view data read when
  the gesture began, ascending, with runs as ranges (`1,3-5`), as the note commands
  take them. The selection keeps each note by its start, key and channel, since
  numbers change with every edit, and follows the notes a move sends.
- **The snap.** **Off**, **1/32**, **1/16** (to start with), **1/8**, **Beat** and
  **Bar**, on the song's bars: a note's length counted from each bar's start, each of
  a bar's own beats, the eighths in 6/8, or its bar lines, where the last cell of a
  short bar ends at the change after it. With it off, a position is the beat under the pointer
  to a thousandth, as fine as a position is typed.
- **Drawing.** A press on empty grid starts a note in the snap's cell under the
  pointer, on that key, one step long (an eighth of a beat with the snap off); a drag
  stretches its end to the grid line nearest the pointer, never shorter than a step.
  Letting go sends `note add`, velocity 100 and channel 1 by default, and the new
  note is selected. A press before the clip's content begins draws nothing.
- **Moving.** A press on a note selects it alone, unless it is selected already, and
  a drag moves every selected note: the pressed note's start follows the pointer,
  snapped, its key is the key under the pointer, and the others keep their distance
  from it. The line names the first selected note's new place and key. No note moves
  before the content's start or past key 0 or 127. A press and release without a drag
  selects the note alone.
- **Resizing.** A press within 6 pixels of a note's right edge, in its right half,
  takes its end, which follows the pointer to the nearest grid line, never shorter
  than a step. One note is set to its new length; several change by the same beats,
  none shorter than a step unless it already was.
- **Selecting.** Ctrl with a click on a note adds it to the selection or takes it out;
  Ctrl with a drag on empty grid draws a box, and every note it touches is added.
- **Removing.** Delete or Backspace removes the selected notes. A right-click on a
  note removes it, as FL Studio has it; held and dragged, the right button takes every
  note the pointer passes over on the grid, however fast it moves, drawn as a red
  outline until the release, which sends one `note remove` of them all, one step of
  undo. A right-click or a right drag over empty grid sends nothing; **Escape**
  cancels the drag, and Space and Delete do nothing meanwhile.
- **Velocity.** The field shows the first selected note's velocity, and is greyed
  while no note is selected; a velocity typed, from 1 to 127, is set on every
  selected note.
- **The keyboard** sends `audition` once for each press, for the clip's track, and
  shows the key held. The session sends the key into the track's own instrument
  through the running Engine, stopped or playing, so it is heard at once through the
  track's strip, whatever instrument the track has ([daw.md](daw.md#notes)).
  `audition` changes nothing, so it is no step of undo.
- **Dragging.** As in the arrangement, a press becomes a drag once the pointer has
  moved 4 pixels. While dragging, moved or resized notes are drawn as an outline
  where they are and whole where they would land, a drawn note whole, and a box as
  its outline. Nothing is sent until the release; Escape cancels the drag, and Space
  and Delete do nothing meanwhile. A drag does not start while a line runs. Let go,
  the notes are drawn where the line leaves them, without their outlines, until it has
  run, and a right drag's notes are gone at once (see
  [Let go](#the-arrangements-gestures)).
- **Refusals.** A line the session refuses, such as a note that would overlap another
  of the same key and channel, shows its `error:` line, and the notes stay as the view
  data has them: a note moved onto another goes back once the refusal is read.
- **Undo.** Ctrl+Z, **Undo** or a typed `undo` takes back a note line, one gesture at
  a time; neither Ctrl+Z nor Ctrl+Y acts during a note drag.
- **While playing,** each note line is an edit the session makes between two blocks
  ([editing while playing](daw.md#editing-while-playing)); editing a note of a clip
  that is playing releases the clip's held notes.

### The controller lane

Under the piano roll's grid, the **controller lane** draws one controller of the clip
shown, from the view data's controller messages (`controllers`, [daw.md](daw.md)), and
edits them with the controller commands. It is no lane in the DAW's sense
([CONTEXT.md](../CONTEXT.md)): what it draws are the clip's own messages, and nothing is
automated. It is how a clip's controllers are shown for now; the user wants other ways
in the end.

Its bar, a line across the roll's foot, holds an arrow that opens the lane and folds it
away, the **Controller** list and how many messages of the controller the clip holds.
The lane starts folded, so the grid keeps its height until the lane is asked for;
choosing from the list opens it, and so does a clip shown that holds controllers,
unless the user folded the lane by its arrow, which keeps it folded until they open
it. The fold and the controller shown are where the user is looking and never reach
the project; a clip opened anew keeps the controller shown
when it holds messages of it or holds no controller, and shows the first it holds
otherwise.

The list offers every controller the clip holds a message of, and the seven the
soundfont hears, held or not: `cc1 mod wheel`, `cc7 volume`, `cc10 pan`,
`cc11 expression`, `cc64 sustain`, `pitch-bend` and `pressure`, in the controllers'
order, each with its count of messages when it has any. Another controller, such as
`cc91`, is listed only for a clip that holds it, since the soundfont hears no other.

Below the bar the strip lies under the grid, on its time, with its shading outside the
clip's window, its bar lines and lines on each bar's own beats on the song's bars, as
the grid has them, and the playhead, beside a scale under the keyboard. Its gestures
snap to the piano roll's snap on the same bars, and its lines write positions in them,
the eighths in 6/8:

- **The pedal**, `cc64`, is drawn as on and off blocks: a press, a message of 64 or
  more, with the messages after it up to its release, the next message below 64 on its
  channel, is one block, and a press never let go reaches the window's end. A pedal
  message outside any block is drawn as a point at its value. The scale reads `on` and
  `off`.
- **Any other controller** is drawn as values over time: a point at each message's
  beat and value, the value held to the next message of its channel, as MIDI holds it,
  and the last held to the strip's end. The pitch bend runs from -8192 at the foot to
  8191 at the top about a centre line, the others from 0 to 127, as the scale reads.
- **What the clip sends** is drawn as heard, the rest faint: a message inside its
  window, its end included, and the last of each channel before the window, which is in
  force at the clip's start (the chase; `controllers` prints it `heard at the clip's
  start`). A block is heard when any of its messages but its release is.

| Gesture | Line sent |
| --- | --- |
| A drag on empty pedal strip, or a click there | `controller add #<track> #<clip> cc64 <bar>:<beat> 127 <bar>:<beat> 0` |
| A double click on empty strip of any other controller, its second press dragged or not, let go | `controller add #<track> #<clip> <controller> <bar>:<beat> <value>` |
| A block or a value dragged and let go | `controller move #<track> #<clip> <controller> <messages> <bar>:<beat> [<value>]` |
| A block's start or end dragged and let go | `controller move #<track> #<clip> cc64 <message> <bar>:<beat>` |
| Delete or Backspace with items selected, a right-click on one, or the right button dragged over several and let go | `controller remove #<track> #<clip> <controller> <messages>` |

- **Messages by number.** A line names messages by their numbers among the
  controller's messages in the view data read when the gesture began, as the piano
  roll names notes. The selection keeps each item by its first message's beat and
  channel, and follows the items a move sends.
- **Drawing a press.** A press on empty pedal strip starts a block in the snap's cell
  under the pointer; a drag stretches its release to the grid line nearest the
  pointer, never shorter than a step, and a click draws one step. It stays clear of the
  pedal's items either side on channel 1, blocks and lone messages alike: from the end
  of the one before, and its release up to the one after, a thousandth of a beat short
  of a block's press, since a message added goes after those on its beat and a
  release on that press's beat would let it go.
  Let go, one `controller add` of its press, 127, and its release, 0: one step of undo.
  New messages are on channel 1. A press before the clip's content begins draws
  nothing.
- **Adding a value.** A double click on the empty strip of any other controller adds a
  point at the grid line nearest the pointer and the value under it, and a drag of its
  second press carries it there before it is let go, its value written beside it. One
  click there adds nothing and leaves nothing selected.
- **Moving.** A press on an item selects it alone, unless it is selected already, and
  a drag moves the selected items: the pressed one's beat follows the pointer, snapped,
  and for values its value moves as far as the pointer does, written beside it; the
  others keep their distance. A pedal's items move in time alone, and stay between
  the others of their channel as a block drawn does, so a move never splits or merges
  a block. Nothing moves before the content's start or past the controller's values. The line names where the first
  message by number goes, and its value when that changes. A press and release
  without a drag selects the item alone.
- **A block's edges.** A press within 6 pixels of a block's start, or of its end where
  it has a release, on that half of the block, takes that edge: its press or its
  release moves alone, never nearer its other end than a step unless it already was,
  and never past the items either side on its channel, kept from them as a block
  drawn is. A block narrower than 18 pixels offers its end alone, as a note does, and
  one whose press and release share a beat is drawn 4 pixels wide, so it can be
  taken.
- **Selecting.** Ctrl with a click on an item adds it to the selection or takes it
  out. A press in the lane takes the selection from the notes, and a press on the grid
  from the lane, so Delete removes what was clicked last. Folding the lane forgets its
  selection.
- **Removing.** Delete or Backspace removes the selected items. A right-click on an
  item removes it; held and dragged, the right button takes every item the pointer
  passes over on the strip, however fast it moves, outlined in red until the release,
  which sends one `controller remove` of them all. A block goes whole: its press, its
  release and every message between.
- **Dragging.** As in the piano roll: a press becomes a drag once the pointer has moved
  4 pixels, nothing is sent until the release, Escape cancels, Space and Delete do
  nothing meanwhile, and a drag does not start while a line runs. Let go, the items
  are drawn where the line leaves them until it has run.
- **The wheel** over the strip moves time alone: Shift with the wheel, or a sideways
  wheel, scrolls it, and Ctrl with the wheel zooms it around the pointer.
- **Undo.** Each gesture is one line, so Ctrl+Z takes back one gesture at a time.
- **While playing,** each controller line is an edit the session makes between two
  blocks; the clip finds its place again and does not chase
  ([editing while playing](daw.md#editing-while-playing)).

### The Device tab

The **Device** tab draws a track's chain: what its sound passes through, left to right,
from the view data alone. A chain is the track's instrument and then its mixer strip, so
today a soundfont track's is its soundfont and its strip; plugin instruments and effects
will join it when plugin hosting comes. The tab shows the chain of the track selected by
its header or one of its clips, with the track's name above it, and keeps showing that
track while a press elsewhere, on a lane or on empty space, leaves none selected, so a
control's lane can be drawn in the arrangement with the control in sight. Before any
track is selected, and once the track shown is removed, it reads
`Select a track in the arrangement to see its chain.` Which track it shows is where the
user is looking: it sends nothing and is not saved.

Each link is a box with its title, and an arrow stands between two links the way the
sound goes:

- **Soundfont**, with its file and preset after it, `tone.sf2, preset 0:0`, and a
  **Sound...** button, which asks for the soundfont and the preset as the track's own
  **Sound...** does. Its seven controls ([daw.md](daw.md#the-instruments-controls)) are
  a row each: the pedal, `instrument.sustain`, as a **sustain** button, lit while on; the
  others as sliders reading `mod wheel 0`, `volume 100`, `pan 64`, `expression 127`,
  `pitch bend 0` and `pressure 0`. Beside each is the depth of the controller
  modulation it was built with, the one that carries the clips' pedal or controller to
  it and has no row in the timeline: `cc64 depth 1`, `cc7 depth 127`,
  `pitch-bend depth 8192`. Taken off with `mod remove`, it leaves the control's row
  without a depth. The rows run down a column as far as the pane is tall and on into the
  next, so a short pane makes the box wider, and a chain wider than the pane scrolls
  sideways.
- A soundfont set before instruments had controls has none of the seven: its box says
  so, and its **Sound...** sets it again, with them
  ([daw.md](daw.md#the-instruments-controls)). An instrument the DAW does not recognize
  is **Instrument**, and a track without one has **No instrument**; neither has
  controls.
- **Mixer strip**: the track's **M** and **S** and its volume and pan faders, the
  mixer's own ([the mixer](#the-mixer)), with the same lines, typing and menus.

| Gesture | Line sent |
| --- | --- |
| A control's or a depth's slider pressed, dragged and let go | `gesture chain-<track>-<n> set #<track> <control> <value>`, each time it moves |
| A slider double-clicked and a number typed | `set #<track> <control> <number>` |
| **sustain** clicked | `set #<track> instrument.sustain on` or `off`: the opposite of what it shows |
| **Sound...**, then **OK** in the form | `track sound #<track> "<soundfont>" [<preset>]` |
| A mixer strip's control | the mixer's line ([the mixer](#the-mixer)) |

- **A drag is one gesture,** as a modulator's slider's is ([modulators](#modulators)),
  under a key of the tab's own, `chain-7-3`: a press alone moves nothing, the slider
  goes to the pointer once it has moved 6 pixels, and the value let go is sent last. A
  control's slider spans its range, 0 to 127, or -8192 to 8191 for the pitch bend, and a
  drag sends whole numbers, a pitch bend's in tens, as its lane takes them; a depth's
  slider spans as a modulator's depth does. Nobody dragging, a slider reads the value
  the project holds, its lane's while the lane plays, as precisely as its drag sends, as
  a modulator's slider does: a control in whole numbers, so `volume 63.7` reads
  `volume 64`.
- **A number typed** goes out as it was typed, in one line, as into a modulator's slider:
  a double click opens the slider with the value the project holds, and Enter or a click
  elsewhere sends it, without the unit the slider reads with if it was typed with one.
  What is out of range is the session's `error:` and changes nothing.
- **Menus.** The right button on a control, its slider or the **sustain** button, or on
  a depth, opens that control's menu, the one its lane's header opens
  ([lanes](#lanes)): **Add lane** draws its lane under the track, and **Add LFO**,
  **Add envelope follower** and **Add controller** add a modulator, which then has its
  row in the timeline.
- **Lanes and modulators.** A control whose lane plays shows the lane's value at the
  playhead, as a fader does
  ([Controls that move with their lanes](#controls-that-move-with-their-lanes)), and
  the top left corner of its slider or button is marked in the lanes' colour, grey while
  a hand overrides the lane. Moved in the tab, it overrides its lane, as any hand does.
  Across a control a hand gave modulators lies the band of the range they move it
  through; the modulation it was built with is left out of the band, since it follows
  the clips' MIDI over the control's whole range and would band every control of every
  soundfont. The **sustain** button draws no band, as the **M** draws none: a modulator
  on the pedal shows in its row in the timeline.
- **Undo** takes back one gesture at a time: a drag, a number typed, a click.

### The mixer

Every track has four controls, drawn from its view data (`volume`, `pan`, `mute`,
`solo`) along the foot of its header and again as a channel strip in the **Mixer**
pane: an **M** (mute) and an **S** (solo) button, a volume fader in decibels and a pan
fader. The pane's strips stand side by side in the tracks' order, each with the
track's name, the two buttons, the pan fader, a standing volume fader beside a level
meter, and the meter's readout; the song's meter, named **Song**, stands after them.
More strips than the pane is wide scroll sideways, by the scroll bar, Shift with the
wheel or a sideways wheel.

| Gesture | Lines sent |
| --- | --- |
| **M** or **S** clicked | `track mute #<track> on` or `off`, `track solo #<track> on` or `off`: the opposite of what the button shows |
| A volume fader pressed, dragged and let go | `gesture volume-<track>-<n> track volume #<track> <dB>`, each time it moves |
| A pan fader pressed, dragged and let go | `gesture pan-<track>-<n> track pan #<track> <pan>`, each time it moves |
| A volume fader double-clicked and a value typed | `track volume #<track> <dB>` |
| A pan fader double-clicked and a value typed | `track pan #<track> <pan>` |

- **A fader drag is one gesture.** It sends a line each time the value it shows changes,
  so the song is heard as the fader moves, and every line of one drag carries the same
  [gesture key](daw.md#gestures), so one `undo` takes the whole drag back. The key names
  the fader, the track (`7` for `#7`) and a count of the window's drags, `volume-7-3`,
  so two drags never share one. A line is sent only when the one before it has run; the
  moves between are not sent, and the value let go is always sent last, so the drag ends
  exactly where it was let go. A press alone moves nothing and sends nothing: once the
  pointer has moved 6 pixels with the button held, as far as a double click's two clicks
  may lie apart, the fader goes to it, or, pressed by its grab, moves with it. While a
  line runs, a drag does not start. Let go, the fader shows the value let go at until
  its last line has run and the project has been read after it, never the value before
  it.
- **A value typed.** A double click on a fader, in a header or in a strip, opens it for
  typing, and changes nothing by itself. Its field holds, selected, the value the project
  holds, its lane's at the playhead while the lane plays, to six significant figures: a
  volume in decibels, `-6.04`, or `-inf` for silence, and a pan as the fader reads it,
  `L50.4`, `C` or `R25`. Enter, or a click elsewhere, sends what was typed in one line,
  without the spaces around it, so one `undo` takes it back. A volume goes out as it was
  typed, and so does a pan typed as a number from -1 to 1. A volume typed with its unit,
  as a header reads it, `-3 dB`, `-3db` or `-inf dB`, goes out without it, `-3` or
  `-inf`; a pan typed as it reads, by its side, `L50` or `l 33.3`, or as `C`, goes out
  as the number its command takes, `-0.5`, `-0.333` or `0`. So the line is one any client
  can run. What is out of range, or no value, such as `0,5` or a pan of `50`, is the
  session's `error:` and changes nothing.
  Escape, a field left as it opened and an empty one send nothing, as does a fader that
  leaves the view while it is open. Until its line has run the fader reads the value
  typed, in the header and in the strip. Typed over a lane that plays, it overrides the
  lane. Another fader or a modulator's slider pressed to end the typing stays where it
  is, since its press falls while that line runs ([Slow commands](#slow-commands)); with
  nothing typed, the press is its own. A button clicked to end it, such as **Play**, acts
  on the release, after that line.
- **Values.** The volume fader runs from -60 dB, which it sends as `-inf`, silence,
  to +6 dB, and sends to a tenth of a decibel; the pan fader from -1, full left, to
  1, and sends to a hundredth. A header shows them as `-6.0 dB` and `L50`, `C` or
  `R25`; a strip's standing fader shows the decibels alone. Those steps are the drag's
  and the reading's: a value typed between them reaches the project as it is, and a
  volume of -6.04 reads `-6.0 dB`. At 0 dB a soundfont track plays at its instrument's
  level, which the window never shows
  ([the instrument's level](daw.md#the-instruments-level)).
- **Marks.** A lit **M** (amber) marks a muted track and a lit **S** (green) a soloed
  one. A track that is not heard, because it is muted or because another track is
  soloed and it is not, has its faders and its strip's name drawn faint.
- **Meters.** While the song plays, each strip's meter shows its track's level and
  the song's meter the song's, from the transport status in the view data: the
  largest sample magnitude of the last block, drawn from -60 dB at the foot to full
  scale at the top, red at full scale, and read out in decibels below it. Stopped,
  the view data has no levels, and every meter rests empty and reads `-inf`. The
  window reads levels only from the view data the console reads between lines,
  never from the play loop or the project.
- **Undo.** Ctrl+Z, **Undo** or a typed `undo` takes back a whole drag in one step,
  since its lines share one key.
- **While playing,** each line of a drag is a value change the session makes between
  two blocks ([editing while playing](daw.md#editing-while-playing)), so the fader is heard as it moves.

### The File menu

| Item | Key | Lines sent |
| --- | --- | --- |
| New | Ctrl+N | `new` |
| Open... | Ctrl+O | `open "<file>"`, the file from the system's Open chooser |
| Save | Ctrl+S | `save`, or Save As while the project has no file |
| Save As... | | `save "<file>"`, the file from the system's Save chooser |
| Bounce... | | `bounce "<file>"`, a WAV file from the system's Save chooser |
| Exit | | `quit`, as closing the window |

The keys work wherever the keyboard is. The choosers are the system's own (the
Windows common item dialogs); a chooser cancelled sends nothing. The project
chooser offers `*.modular`; any name may be typed.

- **Unsaved changes.** New, Open, Exit and closing the window, when the project has
  unsaved changes, first ask **Save**, **Discard** or **Cancel**. Save sends `save` (or
  `save "<file>"` from the chooser when the project has no file) and then the asked
  line; if the save fails, nothing more is sent. Discard sends the asked line twice:
  the first gets the session's notice, the second does it, exactly as at the
  `daw_cli` prompt (a notice is not a failure, so the batch goes on). Cancel, or
  Escape, sends nothing. Every file is chosen before any line is sent.
- **While playing,** New, Open and Bounce start their lines with `stop`, since the
  session refuses them while playing: `stop`, `new`; `stop`, `save`, `open "<file>"`.
  The question and the choosers come first, so Cancel or a cancelled chooser leaves
  the song playing. Save runs while playing and does not stop it.
- A chooser is shown in the middle of a frame and holds the window until it closes:
  the song plays on, but the playhead is not redrawn meanwhile.

### Slow commands

Lines run on a worker thread of the console's own, one after another, so a slow
command such as a bounce, or a `track add` reading a large soundfont, does not freeze
the window: it keeps drawing, the status line says `Working...`, and the session's
view data is read again only between lines, never beside one. While the song plays
the view is read again every frame; the file and the unsaved check, a snapshot of the
whole project, are read only after a line. While a line runs, the
window's buttons, keys, clicks and File menu send nothing, since what they would send
was read before that line changed the project; a line typed in the console waits its
turn. A drag let go keeps its preview while its line runs, until the view data read
after it shows the same ([Let go](#the-arrangements-gestures)); one let go while another
line runs sends nothing and ends at once. Closing the window while a line runs does
nothing until it ends.

The console lists each line sent, as `daw> <line>`, with the session's reply below
it, exactly the text `daw_cli` would print; a failed command's reply is drawn in red.
The prompt at its foot sends a typed line through the same call when Enter is pressed
and keeps the keyboard for the next line. A line of nothing but spaces is not sent,
and a line never starts with a space: Space in an empty prompt plays and stops.
The log scrolls to its end when a line is added, and the wheel scrolls it.

**Copy lines**, at the prompt's end, puts on the system clipboard the lines the window
sent, typed or not, in order, one to a line, each ending in a newline, so that pasted
into a file they are a script `daw_cli --script` replays to the same project file and
bounce. Replies are left out, and so are lines whose command failed, which changed
nothing; a line answered with the unsaved-changes notice did not fail and stays, so
Discard's repeated `new`, `open` or `quit` replays as it ran. New and Open do not
clear the console: the copy holds every line since the window opened, the first
`open "<file>"` included, and its `new` or `open` replays as the same fresh start.
With no line to copy the button is disabled. The log's text itself cannot be
selected.

Where the user is looking, such as the open tab, is the window's own state and never
reaches the project; nothing of it is saved between runs.

The window draws when a message arrives, such as input, a resize or the window being
uncovered, and for two more frames after it, then rests until the next message. While
it is live, as while the song plays or a line runs, it draws a frame at least every 10
milliseconds besides, so the playhead moves. The
text caret does not blink, since that would need frames while the window rests. Since
every message wakes it, not only input, the window also draws for a timer or a
repaint; and since a resting window draws nothing, Dear ImGui's timed effects, such
as a tooltip's delay, wait for the next message. The interface is scaled once, for the
primary monitor's DPI at start; a window moved to a monitor of another DPI is not
rescaled yet.

### Text

Names, paths and every line are UTF-8, as the DAW keeps them, so a track, a clip or a
file may be named in any language. Text is drawn in Segoe UI, read from the Windows
fonts folder at run time; without it, Dear ImGui's built-in font stands in. A
character the font lacks is drawn from a font merged behind it: Microsoft YaHei
(`msyh.ttc`) for Chinese, Yu Gothic UI (from the first of `YuGothM.ttc`,
`YuGothR.ttc`, `YuGothL.ttc` and `YuGothB.ttc` found) for Japanese kana and Malgun
Gothic (`malgun.ttf`) for Hangul, each where its file is in the folder. Kana are Yu
Gothic UI's where it is found, and Microsoft YaHei's otherwise; Latin text stays
Segoe UI's. Of the faces in a collection, the window takes
the one whose characters come out the size of Segoe UI's, since Dear ImGui sizes a
face by its ascent and descent: Microsoft YaHei rather than YaHei UI, and Yu Gothic
UI rather than Yu Gothic. A character no font has is drawn as the font's mark for a
missing one, and so is any character past U+FFFF in a name the project already holds,
such as an emoji: Dear ImGui is built with 16-bit characters. Typed into a field, such
a character becomes U+FFFD, the replacement character, in the text itself. The
repository ships no font.

The font files are mapped into memory rather than read, and Dear ImGui's dynamic font
atlas (the Direct3D 11 backend sets `ImGuiBackendFlags_RendererHasTextures`) makes a
glyph when it is first drawn, so a fallback costs nothing until a character of its
script is shown, and no glyphs are made ahead.

Text typed through a Windows input method, such as Microsoft Pinyin, reaches the
console's prompt and the name fields as characters through the Win32 backend; Dear
ImGui's own Windows handler places the input method's composition and candidate
windows at the field's caret. The window is drawn only on Windows, so there is no
web build of it, nor of its fonts.

## The claim

The spec's claim is that the window drives the DAW system through command text alone
and holds nothing the graph does not. It would be falsified by an edit that reaches
the project without a command line, by a window session whose console log, replayed
by `daw_cli --script`, does not give the same project file and the same bounce, or by
anything the window shows that save and reopen lose or change, where selection,
scroll, zoom, the open pane and the playhead are where the user is looking. Each is
checked:

- **No other way in.** The [build check](#the-build-check) fails a `daw_gui` source
  that reaches past the session's calls and the view data.
- **The log replays.** A window test performs one session of gestures covering every
  feature, by the pointer and the keys, with no line typed at the prompt: two tracks
  added with **Add track**, a MIDI file dropped on a lane (through `drop()`, as the
  program passes a drop on), an empty clip made by a double click and three notes drawn
  in it in the piano roll, a clip moved, trimmed, split, copied with Ctrl and duplicated
  with Ctrl+D, a volume fader dragged in a header and a pan fader in a strip, a mute
  clicked and taken back by Ctrl+Z, a solo clicked on and off, the loop's end and start
  handles dragged, the loop switched on and off by **Loop**, the switch undone, redone
  with Ctrl+Y and undone with **Undo**, a seek, Ctrl+S through the chooser and
  **Bounce...**. Automation ticket 16 grew it by that work's gestures, so one song holds
  them all:
  - in the controller lane, a pedal block drawn, moved and stretched and another
    right-clicked away, and a pitch bend added, dragged and another deleted;
  - in the signature lane, a 3/4 set at bar 9 and dragged to bar 11, and a 6/8 typed
    and removed;
  - a volume lane added from its fader's menu, points added, one of them inside the 3/4,
    dragged and removed by Delete and by a right-click, a curve chosen and bent, the lane
    overridden by its fader and re-enabled, and a mute lane added from the header's list
    of controls and removed;
  - an LFO on the pan with its depth and rate dragged, its wave chosen and a lane on its
    depth, a follower on the volume with its depth, attack and release dragged, and a
    controller added from the list and removed;
  - the tempo lane added from the Tempo field's menu, removed and brought back by
    Ctrl+Z, its points added and dragged, a curve chosen and bent, a tempo typed over it
    and its **Re-enable**, then the tempo and the volume both overridden and **Re-enable
    all**;
  - in the Device tab, chosen by a track's header, the instrument's expression dragged,
    its pedal switched on, the depth of its pitch bend's controller typed and a lane added
    to its volume from the volume's menu there;
  - a pan lane added from a mixer strip and left overridden in the song that is saved.

  The console's lines, written to a file as they stand, go to the real
  `daw_cli --script` on a new project, which saves and bounces to the same files: both
  are the window's bytes.
  A second test takes the lines as a person would, from **Copy lines**, after typed
  lines one of which failed, and replays them to the same bytes.
- **Nothing shown lives outside the project.** The view data the window drew from,
  printed by `view`, is printed again byte for byte by a fresh `daw_cli` that opens
  the saved project, but the playhead, which is [not saved](daw.md#view-data): the
  lanes, the override, the modulators, the tempo lane, the time signatures and the
  clip's pedal among them.
- **Edits while playing.** A window test plays with a stepped device, draws a note in
  the piano roll and drags a fader between two blocks, and from the block after the
  edit, past the fader's few milliseconds of smoothing, the samples heard are the
  edited song's bounce from the same place, sample for sample; before the edit they
  are the bounce of the song before it. The song is never stopped for an edit: the
  window sends `stop` only from **Stop**, Space and before New, Open and Bounce, which
  the session refuses while playing.

The user writes a short song in the window by hand, once, and judges how it looks,
feels and sounds; that, not a test, closes the claim in the
[roadmap](roadmap.md). It closed on 2026-12-09, after four rounds of the user's tries
whose findings became tickets 21 to 31.

## Layers

Toolkit calls stay in the drawing code, so a later framework replaces that code alone.

| Part | Files | Toolkit | Builds on |
| --- | --- | --- | --- |
| The console onto the session, the frame's layout and the bottom pane's splitter, the arrangement's geometry, gestures and selection, the clip edits, the mixer's controls, the playhead and the loop on the ruler, the piano roll's geometry and gestures, the lanes' rows, scale, points and gestures, the File menu's lines, when to draw, the song's bars and the signature lane | `Console`, `Layout`, `Arrangement`, `Gestures`, `Selection`, `ClipEdits`, `Faders`, `LoopRegion`, `PianoRoll`, `LaneEdits`, `FileMenu`, `Pacer`, `Signatures`, `SignatureLane` (`modular_daw_gui_core`) | none | every platform |
| The modulators' rows, menus, lines and sliders, where a control shows while its lane plays, and its modulation range | `ModulatorEdits` (`modular_daw_gui_core`) | none | every platform |
| A control's curve with its LFOs, from the view data | `LfoCurve` (`modular_daw_gui_core`) | none | every platform |
| The numbers a slider and a fader show and are typed | `Numbers` (`modular_daw_gui_core`) | none | every platform |
| The controller lane's geometry, its list and its gestures | `ControllerLane` (`modular_daw_gui_core`) | none | every platform |
| The tempo lane's key, menu, scale and place, and the tempo the Tempo field shows | `TempoEdits` (`modular_daw_gui_core`) | none | every platform |
| The drawing code and the window's font | `Window`, `WindowEdits`, `WindowSignatures`, `MixerView`, `PianoRollView`, `LanesView`, `Fonts` (`modular_daw_gui_window`) | Dear ImGui, and Win32 to find and map the font files | Windows |
| The controller lane's drawing | `ControllerLaneView` (`modular_daw_gui_window`), drawn by `PianoRollView` | Dear ImGui | Windows |
| The modulators' rows, sliders, wave and unit lists and menus, and the LFOs' curves | `ModulatorsView` (`modular_daw_gui_window`) | Dear ImGui | Windows |
| The Device tab's chain: its links, the controls on them, their sliders' scales and bands, and where it all lies | `Chain` (`modular_daw_gui_core`) | none | every platform |
| The Device tab's drawing | `ChainView` (`modular_daw_gui_window`), drawing a strip's controls through `MixerView` | Dear ImGui | Windows |
| When a press on a slider or a fader is a drag, and the field one is typed into | `NumberField` (`modular_daw_gui_window`), used by `MixerView`, `ModulatorsView` and `ChainView` | Dear ImGui | Windows |
| The program: a Win32 window drawn with Direct3D 11, the system's file choosers and drag and drop | `main.cpp` (`daw_gui`) | Dear ImGui's Win32 and Direct3D 11 backends | Windows |

All are in `apps/daw_gui/`. The plain C++ part holds the window's geometry (beats to
pixels and back, what is under the pointer) and the lines its gestures send (a ruler
click's `seek`, the File menu's lines and question, and in `Gestures` the grid, the
drop, the clip and header drags with their previews and every other arrangement line,
in `Selection` the selected track or clips, the box that selects clips and the one
line removing what is selected, in `ClipEdits` the new clip, the trim and copy drags with their previews, the edges under
the pointer and the split and copy lines, in `Faders` the mixer's lines, a fader's
drag as one gesture, what a fader opens for typing with and what its line says for what
was typed, the meters' scale and where the controls lie in a header and a strip, in
`LoopRegion` the loop's band and handles in the loop strip, the ruler's press
taking the playhead or a handle, and the `seek` and `loop` lines, in `Layout` the
bottom pane's height, fold and splitter, and in `PianoRoll` keys and beats to pixels
and back, the zoom buttons, the octaves' names, the snap,
the selected notes, the note drags with their previews, the right button's drag
removing notes, every note line and the notes a clip shows in miniature, in `LaneEdits`
the lanes shown under each track, a lane's scale, where its points, its curves' handles
and its line lie, the selected points, the point drag with its preview, a control's menu
and every lane and point line, in `Signatures` the song's bars read from the view data's
time signatures, a position's `bar:beat`, the counter, the grids gestures snap to and
the lines and numbers a ruler draws, and in `SignatureLane` the lane's changes under the
pointer, the bar its menu names, where a dragged change lands and the `signature`
lines). `LanesView` draws the lanes and holds their gestures and menus; its
`drawLaneLine()` and the `ShownLane` it draws take any lane, and the tempo lane uses
them: `TempoEdits` builds its `ShownLane` under the signature lane, and `LanesView`
draws it there and takes its presses and menu.
Positions are written `bar:beat` there by the window's own code, counting bars and
each bar's own beat as the DAW counts them, since the build check keeps the DAW's own
bars and formatting out of reach; a test checks that the session reads every position
the window writes back as its beat.

`Chain` holds the Device tab's part: a track's chain read from its view data, the
controls on each link and the depth beside each, a control's slider's scale, the band of
what a hand added, and where the links, their rows, the arrows and the track's name lie.

`ModulatorEdits` holds the modulators' part: the modulators shown under each track,
the control menu's modulator items, every modulator line, an LFO's lengths and the
length the other unit gives, where a modulator's row holds its controls, the sliders'
scales and their words, a slider's drag as one gesture, what a line sent will make of
the track until it is read back, where a control shows while its lane plays, and the
range its modulators move it through, with the band drawn for it across a fader.
`Arrangement` lays the modulators' rows out under each track, after their control's
row. `LfoCurve` works out a control's curve with its LFOs, column by column, with the
least and most it reaches in each and whether a wave there is too fast for a line.

`ControllerLane` holds the controller lane's part: the list and the controller a clip
shows first, where the lane lies under the roll and its fold, values to pixels and
back, the blocks and points it draws and which are heard, what is under the pointer,
the selection, the drags and the right button's drag with their previews, and the
controller lines.

`Console` runs lines on its worker thread in the program and in the window tests; it
runs them in the calling thread where there are no threads, as in the web build of
its tests. A window test may hold the worker, so that a line sent waits as it would
behind a slow one (`Console::hold`).

Dear ImGui is fetched at configure time at a pinned commit, for the Windows GUI
targets only ([third-party notices](../THIRD_PARTY_NOTICES.md)).

## The build check

`daw_gui_sources` (`scripts/check_daw_gui_sources.cmake`) reads every source in
`apps/daw_gui/` and fails when one reaches past the session and the view data. After
comments are removed, a source fails on:

- a quoted `#include` of anything but a `daw_gui` source, `Session.h`, `ViewData.h` or
  a Dear ImGui header, or an angle `#include` of a Modular header (`modular/...`) or of another
  header of `apps/daw/`;
- a name qualified by `modular::` other than the session (`modular::daw::Session`),
  the view data's records (`ViewData`, `TrackView`, `ClipView`, `NoteView`,
  `ControllerView`, `OtherView`, `ProblemView`, `TransportView`, `ControlView`,
  `ModulatorView`, `SignatureView`, `LaneView`, `LanePointView`), `idText`, `kindWord`
  a lane's value at a beat (`laneValueAt`), and an LFO's signal and the second a beat
  is heard at, which an LFO's curve is drawn with (`lfoSignalAt`, `secondsAt`), and the
  id type and no-node value its
  fields hold (`modular::NodeId`, `modular::kNoNode`); `readView()`, which takes the
  project, and `serializeView()`, the printed form, are refused;
- opening or using `namespace modular`, which would make the rest reachable
  unqualified;
- a name qualified by an alias of `modular` (`namespace m = modular;`);
- the word `workspace`, the session's accessor for the project itself.

Character and string literals are emptied before matching, except an `#include`'s
path, so a `/*` or a word inside a literal is not taken for code. A name inside the
allowed class, such as `modular::daw::Session::Options` or
`modular::daw::ProblemView::Kind`, is allowed with it. The
check allows every member of the session, not only `run()`: `failed()`, `quitting()`,
`file()`, `unsaved()`, `canUndo()`, `canRedo()` and `view()` read its state, and `workspace()` is refused by the
word rule.

`daw_gui_check` (`tests/test_daw_gui_check.cmake`) runs the
check on planted sources: one that includes a graph header, names `modular::Graph`,
uses `namespace modular`, calls `workspace()` or `readView()` fails, and the session's
call, the view data, the window's own headers, the toolkit, the standard library and comments pass. Both run
in CTest beside the purity check, on every platform.

## Verification

- `daw_gui_core_tests` (`tests/test_daw_gui_core.cpp`, every platform): the console
  lists each line with the session's reply and whether it failed, a failed line changes
  nothing, a blank line is not sent, its lines copy as a script (every line that did
  not fail, in order, without replies, across `new` and `open`), opening a project
  first is an `open` line, `quit`
  ends the program, a batch of lines stops at the first that fails, and the console
  reads the file, unsaved changes and view data after each line; the frame's four
  areas stack and fill the window, also when it is too small for them; the window
  draws after input and while live, and rests otherwise. The geometry: beats to pixels
  and back at several zooms, scrolls and left edges; zoom keeps the beat under the
  pointer within its limits; scroll stops at beat 0 and at the last row; what is under
  the pointer on the ruler, a header, a clip's edges, overlapping clips, a lane and
  outside; `bar:beat` text and the ruler's `seek`; the transport bar's counter,
  `bar.beat.sixteenth`, on, just before and just after each sixteenth of a beat, at a
  bar's first and last sixteenth, just under a bar line and at bars of one to seven
  digits. The File menu, with
  choosers the test answers: New, Open and closing without unsaved changes; New with
  each of the three answers, a cancelled chooser and a failing save; Open asking before
  choosing; Save, Save As and Bounce; and `stop` before New, Open and Bounce while
  playing. The title. The gestures: the grid at each zoom and snapping; each line's
  words, ids and quoting, and that the session reads them; a drop on a lane and a clip,
  at both grids, and nowhere else; a clip pressed, dragged and released giving exactly
  one `clip move` to the snapped start, also at a bar's grid and before bar 1; a press
  with no drag, a drag back to where it began, and Escape giving none; a header
  dragged giving one `track move`, to the first and last places; and a clip or header
  drag let go with its line pending, as the ruler's is. The clip edits
  (`tests/test_daw_gui_clip_edits.cpp`, in the same program): each line's words and
  that the session takes them; a double click on an empty lane and nowhere else; the
  edges under the pointer, also of a clip too narrow for two full edges; an edge
  dragged giving exactly one `clip trim` to the snapped edge, at both grids, with its
  limits; a trim not dragged, dragged back or cancelled giving none; a Ctrl drag giving
  one `clip copy`, to its own track and another; a trim and a copy let go with their
  line pending, as the ruler's is; the console reading whether undo
  and redo have a step; several clips selected by Ctrl with clicks, taken out again,
  and forgotten when the view no longer holds them, with the line removing them; a
  clip right-clicked keeping the selection it is in, or selected alone; a box
  from empty lane space touching the clips it meets, along one row too, kept on the
  song as the arrangement scrolls, replacing or adding to the selection, a box adding
  nothing changing nothing, and a click or Escape selecting nothing; and that line removing two clips in a real session as
  one step of undo.
  The mixer's controls
  (`tests/test_daw_gui_faders.cpp`): each line's words, values rounded, silence at the
  fader's floor, and that the session reads them; the volume and pan texts; a fader
  drag giving lines under one key, none for a move that rounds to the value sent, the
  moves made while a line runs as one line, the value let go sent last, a new key for
  the next drag, nothing for a press let go where it stood, a press refused while
  the last drag still has a line to send or has not settled, and a drag let go
  holding its value until it settles, or ending at once when it sent nothing; a pressed
  fader showing the project's value until it has one to send; what a fader opens for
  typing with, off its steps and at silence, and the word its line takes for what was
  typed, a volume with its unit, each side of a pan, its centre and each hundredth back
  again; any number typed with the unit it is read in, in either case; a meter's level,
  fill and readout while playing and at rest; which tracks are heard under mute and
  solo; and where the controls lie in a header and a strip, and where a volume is typed.
  The ruler (`tests/test_daw_gui_loop.cpp`): the `loop` lines, and that the session
  takes them, a range keeping the switch; the loop shown, a bare timer's included;
  the band and handles in the loop strip at several scrolls and zooms; a press and
  drag on the ruler, or in the strip away from the handles, moving the playhead beat
  by beat and giving one `seek`, and Escape or a press off the ruler giving none; a
  handle taken only within its grip in the strip, the nearer of two; each handle
  dragged giving one `loop <start> <end>`, snapped, on and off, kept clear of the
  other end and at a bar's grid; a handle clicked, dragged back or cancelled
  giving none; and the playhead or a handle let go with its line pending, its preview
  kept and nothing moving, sending or cancelling it until it settles, and a press let
  go with no line ending at once. The song's bars (`tests/test_daw_gui_signatures.cpp`):
  bars, positions and the counter through changes to 3/4, 6/8 and 7/8, a short bar
  before a change, 2/2, 1/1 and 3/32; a ruler click's `seek` to a bar's own beat; that
  the session reads every position back as its beat and names the bar and beat the
  counter reads; grids of notes, beats and bars through the changes; a ruler's lines
  and numbers; and the signature lane: where it lies, its lines and that the session
  takes them, each a step of undo, a change's marker, the bar a menu names, where a
  dragged change lands, and a drag giving one `signature move`, pending until it
  settles, or none. The frame (`tests/test_daw_gui_core.cpp`): the bottom pane's splitter
  dragged up, down and past its limits, its height kept through a resize, folded and
  opened, and small windows. The piano roll
  (`tests/test_daw_gui_piano_roll.cpp`): keys and beats to pixels and back; the
  layout, the keys' scroll and zoom and a clip shown whole; where a note lies; what is
  under the pointer, a note, its end, the grid or the keyboard; the snap and the key
  names; each note line's words and that the session reads them; a click and a drag
  drawing a note; a note dragged giving one `note move` to the snapped time and the
  key under the pointer, a click selecting it alone, and a drag back or Escape giving
  none; a box selection then a drag giving one command naming every selected note; a
  move held at the content's start and the keys' ends; a note's end resized, one note
  and several; the selection kept through renumbering; the zoom buttons around the
  grid's middle and their limits; a 1/32 note at the most zoom; each C named at the
  fewest, start and most pixels per key, none overlapping; the miniature; and a drawn
  phrase moved, resized and removed in a real session by the lines the drags send; a
  right-click taking the note under it, its end included, and nothing on empty grid;
  a right drag taking each note the pointer passes over in one move, once each,
  only those the grid shows, or none once cancelled; and a note move, a note drawn by
  a click and a right drag let go with their line pending, as the ruler's is, a
  click selecting a note ending at once. The lanes (`tests/test_daw_gui_lanes.cpp`): each
  lane and point line's words, a track's control or `tempo` named, positions in 4/4 and
  in 6/8's eighths, and that the session takes them; a control's menu adding a lane, or re-enabling and removing one, and none
  for a control the DAW cannot read; every control a track lists, a modulator's
  included, with a menu whose line the session takes; **Re-enable all** having a lane to
  enable; the lanes shown under each track and folded; the rows of lanes under their
  tracks, the rows after them moved down, what lies under the pointer in a lane's row
  and its header, and the rows' scroll; a lane's scale for a volume, a flag, a pan, a
  controller's, a pitch bend's and a rate's range and a depth's fitted one, values to
  heights and back; a point, a segment and a curve's handle under the pointer and the
  line drawn; the points selected, kept through renumbering; and in a real session, one
  click adding nothing and a double click a point, on the grid and free of it, at
  silence, on a flag's lane and on 6/8's eighths; a point dragged giving one
  `point move` with its preview, along the timeline keeping its value, never before the
  song's start, and a click, a drag back and Escape giving none; several points moved
  together, a point at silence staying there and the move held to the range; a flag's
  points switched; a curve's tension dragged, falling and rising, held to 1, and a press
  or Escape giving none; and the points selected removed in one line; each drag's
  preview the lane the session then holds.
  The modulators (`tests/test_daw_gui_modulators.cpp`): each modulator line's words,
  and that the session takes them; a control's menu adding an LFO, a follower or a
  controller from the list, the controllers a track's clips hold among them, and none
  for a control the DAW cannot read; every control a track lists taking an LFO and a
  controller through its menu, and a follower where the session allows one, its
  refusal changing nothing; the modulators shown under each track and folded, none for
  the controllers an instrument is built with; a modulator's row under its control's
  lane or where its lane would be, the rows after it moved down, what lies under the
  pointer there and the rows' scroll; where a control shows while its lane plays, on
  straight, held and curved segments, the curve by its documented formula, in decibels
  from silence, and overridden; each kind's signal and each controller's from where it
  rests; the modulation range from LFOs, followers and controllers, negative depths, a
  depth's lane and a depth's own modulators, held to the range, at silence and for a
  control the DAW cannot read; the band across a lying and a standing fader; the
  depth's, rate's and time's scales and words; what a slider reads, as precisely as its
  drag sends and off its steps too, each drag's word read as sent, and its drag's value
  only once that has one to send; what its field opens with, the value the project holds;
  a slider's drag sending its lines under one key, none for a move that rounds to the
  value sent, the value let go last, a new key for the next drag and nothing for a press
  let go where it stood; and a depth's drag in a real session as one step of undo.
  The tempo lane (`tests/test_daw_gui_tempo.cpp`): its lines' words, in 4/4 and in
  6/8's eighths; the tempo's menu with no tempo, with no lane, with a lane playing and
  overridden; where the lane lies under the signature lane only while the song has one,
  the tracks below it and what lies under the pointer there; its scale around its
  points and the hand-set tempo, held to 1 and 1000 bpm, in whole tempos; the lane as
  shown, on the song's bars; the tempo the Tempo field shows, the lane's at the playhead
  or the hand-set one; and in a real session a tempo point added by a double click,
  dragged, its curve bent and removed, each one line on `tempo` the session takes, a
  typed tempo overriding the lane and its re-enable.
  The Device tab's chain (`tests/test_daw_gui_chain.cpp`): a soundfont track's chain,
  its soundfont with its seven controls by their labels, each with the controller
  modulation it was built with, then its mixer strip; a modulator's own controls left
  off the rows, and the built-in modulation found again by its controller once taken
  off and added back; an older soundfont's note, and an unknown instrument and none
  named; the labels; a control's slider's span and steps; the band leaving the built-in
  modulation out; the tab's drags keyed apart from a modulator row's; its lines taken
  by the session; and the links side by side with an arrow between, every control
  inside its link, the rows running on into columns in a short pane, and a note under
  the title.
  The controller lane (`tests/test_daw_gui_controller_lane.cpp`): the list and the
  controller a clip shows first; the lane at the roll's foot, open and folded, and in
  small areas; values to pixels and back; the pedal's blocks, a press never let go, a
  half pedal and messages outside blocks, each channel's blocks, and which items are
  heard, the value in force at the clip's start included; what is under the pointer;
  each line's words, in 4/4 and in 6/8's eighths; a block drawn by a drag and by a
  click, clear of the blocks either side, on the eighths of 6/8, and nothing before the
  content; a block dragged giving one `controller move` of
  its messages, alone and with another selected, none before the content's start; a
  block's start and end dragged, kept clear, and dragged back giving none; a block's
  edges answering to its own channel, a block moved onto its neighbours stopping at
  them, a lone release stopping a block drawn, and a block pressed and let go on one
  beat still taken; a value added by a double click and by its drag, and by no single
  click, moved by one line on release, in time alone, and held within the controller's
  values; a click selecting an item alone, Escape, and an empty press clearing the
  selection; a right-click and a right drag removing items in one line, nothing on empty
  strip or once cancelled; the selection kept through renumbering; and a block and a
  bend drawn, moved, stretched and removed in a real session by the lines the drags
  send, the removal undone.
- `daw_gui_window_tests` (`tests/test_daw_gui_window.cpp`, Windows): the real drawing
  code runs in process on Dear ImGui's null backend, with no window, no graphics device
  and no person. Keys, characters, the mouse and its wheel go into Dear ImGui's input
  queue, as the Win32 backend would put them there, frame by frame as the program's
  pacer draws them; the text the window drew is read back from Dear ImGui's text log,
  and an item is found by moving the pointer until the toolkit says the item with its
  label is under it. Lines run on the console's worker, as in the program. It checks
  that the window opens with its transport bar and console; that a typed command
  reaches the session and its reply is drawn line by line, and a failed one's error;
  that a project saved by a script is drawn from its view data (each track's name and
  instrument, each clip's name, and each clip where a click selects it, sending
  nothing); that clicking the ruler sends `seek`, stopped and playing; that Space, Play
  and Stop play and stop a session stepped by hand while the position drawn follows the
  playhead, and a typed tempo is sent; that the counter's slot is as wide as `999.4.4`
  and no wider; that, across a whole bar played, the counter steps through the bar's
  sixteen sixteenths and the Tempo field's left edge stays on the same pixel, found as
  the pointer finds it, and stays there once stopped and at bars of two and three
  digits, and moves a digit right past bar 999; that resting on the counter shows its
  tooltip; that New with unsaved changes
  asks, and each answer clicked sends its lines; that Ctrl+S and the File menu's Bounce
  send theirs and the title follows the file; that closing asks, then quits; that the
  window keeps drawing while a slow line runs and its gestures send nothing meanwhile;
  and that selection, scroll and zoom send nothing and leave the project unchanged. Each
  arrangement gesture, checked by the console's lines and the view data afterwards:
  Add track with a cancelled chooser, with a typed name and preset, and with the
  defaults after a Cancel; a MIDI file dropped on a lane, and on places that send
  nothing; a clip dragged, with its preview and nothing sent until the drop, Escape
  cancelling a second drag, and a click moving nothing; a header dragged; a track and a
  clip renamed in place, Escape keeping the name and a quote left out; Delete and both
  menus removing clips and tracks; a track's soundfont and preset changed from its
  menu; a project with a missing soundfont, a violation and an unknown node showing the
  marked header, the other row, the count and, clicked, the list; and a refused rename
  showing its error in the console and the status line with the project unchanged.
  Backspace removing a clip and a track as Delete does, and nothing while a line is
  being typed or nothing is selected; several clips selected by Ctrl with clicks and
  by a box, previewed, with Escape cancelling a box, Ctrl adding one, and a double
  click on an empty lane still making a clip, each selection removed by Delete or
  Backspace in one line that one Ctrl+Z takes back; a selected clip's **Remove** taking
  the selection, and an unselected one's the clip alone; and the Edit menu's
  **Delete** greyed with nothing selected, then removing clips and a track.
  The clip edits and undo, each checked by the console's lines and the view data,
  and each followed by Ctrl+Z giving back the view data from before it: a double click
  on an empty lane; both edges trimmed, with the preview and nothing sent until the
  drop, the clip then drawn at its window, and Escape cancelling; a Ctrl drag copying
  to another track and to its own; Split here, Split at playhead from the menu and
  Ctrl+E, and Ctrl+E sending nothing with the playhead outside the clip; Duplicate from
  the clip's menu, the Edit menu and Ctrl+D; Undo and Redo sending nothing while greyed,
  then sending `undo` and `redo` from the buttons and the Edit menu; and Ctrl+Z and
  Ctrl+Y working from an empty prompt without putting text back into it, but not from
  a line being typed. The
  mixer: each header and strip showing its track's volume and pan from the view data,
  and the song's strip; a header's volume fader dragged giving several lines under one
  key, ending at the value the view data then holds, and one `undo` giving back 0 dB; a
  strip's pan and volume faders dragged as a step of undo each, down to silence; in a
  header and in a strip, a press away from a fader's grab moving nothing until the
  pointer is dragged; a double click on each opening it for typing with the project's
  value and sending nothing itself, what is typed sent in one line, on Enter and on a
  click elsewhere, one step of undo, read in both places while its line waits, and
  overriding a lane; silence typed, read and left alone, a volume typed with its unit,
  and a pan typed by its side and at its centre; Escape, an empty field and one left as
  it opened sending nothing, and what is no value or out of range refused and changing
  nothing; a track removed, or a
  strip scrolled out of sight, while its fader is open taking the field with it; a press
  from any of two tracks' faders or a depth being typed into onto any other sending what
  was typed and moving nothing, or, with nothing typed, dragging as ever, and a click on
  **Play** that ends the typing playing after the line; the mute and solo buttons of
  headers and strips sending their lines, solo leaving mute alone; and, with a session
  stepped by hand, the meters' readouts following the levels while playing, a strip's
  fader dragged while playing taking every line, and the meters resting once stopped;
  and Ctrl+Z taking back a whole fader drag in one step and Ctrl+Y bringing it back.
  The ruler and the loop: a drag across the ruler moving the playhead drawn with
  nothing sent until one `seek` on release, the loop untouched; the same in the loop
  strip away from the handles, a click and Escape; a new project's end handle and then
  its start handle dragged, each previewed and sent as one `loop <start> <end>` that
  leaves the loop off; **Loop** switching it on, a handle dragged keeping it on, and
  **Loop** switching it off; a press on the handle's place below the strip seeking;
  and, with a stepped device, a song looping bar 1, set by a handle and **Loop**, whose
  position drawn is inside the loop before the wrap and back near its start after it,
  then the end handle dragged in and **Loop** switched while it plays. The bottom
  pane: its splitter dragged up and down, the arrangement following; folded, without
  the console's prompt, and opened by the arrow and by a tab, sending nothing; and
  holding no more than it shows on each tab and folded. The wheel: each turn, down, up
  and sideways, with Shift, Ctrl, Alt or none, over the piano roll's grid and keyboard
  moving what it moves there (the keys, time, or the zoom of either) and scrolling no
  toolkit window around the pointer, at the window's own size and with the pane made
  to hold more than it shows (an empty item the test adds to it on each frame), over
  the ruler moving nothing, and over the grid with a drag held, while a turn over the
  pane beside the roll's bar scrolls it; over the arrangement's lanes, with rows
  enough to scroll, moving what it moves there and nothing around it, its area made to
  hold more than it shows or not; the console's log still scrolled up and down by the
  wheel, and the mixer's strips sideways by Shift with the wheel and by a sideways
  wheel, the pane staying put.
  The piano roll, opened on a clip by a click in the arrangement and its tab: a
  four-note phrase drawn in an empty clip by clicks and drags, read back by `notes`
  as the expected phrase, each note a step of undo; a note dragged, previewed with
  nothing sent until the drop, Space and Delete doing nothing meanwhile, and Escape
  cancelling another; a note's end dragged; a velocity typed for two notes selected
  with Ctrl; a box drawn with Ctrl and Delete removing its notes; two notes moved
  together by one line; each of these undone by Ctrl+Z to the phrase as it was; a
  click in the arrangement leaving Delete to the clip; Backspace and the Edit menu's
  **Delete** removing selected notes, a right-click removing a note and nothing on empty
  grid, and a right drag removing the notes it passed over in one line, previewed,
  Space and Delete doing nothing meanwhile, and Escape cancelling another; the keyboard
  sending one
  `audition` for a press held over several keys, changing nothing; the snap chosen as
  Off, a note then placed at the beat under the pointer; the wheel scrolling and
  zooming both axes; the zoom buttons and **Fit**, and each C shown named at the
  smallest keys, sending nothing; an imported clip's pedal counted as two other
  messages, and its
  note moved while playing; and the hint with no clip selected. The controller lane:
  folded at first under a clip with no controllers, showing the pedal's name and count,
  opened and folded by its arrow, sending nothing; a pedal press drawn with nothing
  sent until the release, then undone and redone; the block dragged, its end dragged,
  a drag cancelled by Escape and the block removed by a right-click, each one line,
  then undone one gesture at a time; a click in the lane taking the selection from the
  notes and Delete removing the block, and a note clicked after taking it back; pitch
  bend chosen from the list, which opens the lane and sends nothing, two values added
  by double clicks, one dragged, the other selected and removed by Backspace, each undone,
  and the list counting a controller's messages; and an imported clip's pedal opening
  the lane, heard, and removed by a right drag in one line, then the lane folded by
  its arrow staying folded for that clip shown again until opened. The claim
  ([above](#the-claim)): the session of gestures on a new project whose console log,
  run by the real `daw_cli --script` (the build makes `daw_cli` first and gives the
  test its path), saves and bounces the window's bytes, and whose view data a fresh
  `daw_cli` prints again from the saved file; and a note drawn and a fader dragged
  while a stepped device plays, heard as the edited song's bounce from the next
  block, with no `stop` sent. **Copy lines**: disabled with nothing sent; after a
  typed line that fails, a typed line and gestures that save and bounce, the clipboard
  holds the console's script without the failed line, and `daw_cli --script` on it
  exits 0 and gives the window's project file and bounce byte for byte. Chinese text,
  with the window's own font made from the system's fonts folder: a track named in
  Chinese at the prompt, a MIDI file with a made-up Chinese name dropped on its lane,
  the track renamed in Chinese in place and the project saved under a Chinese file
  name, each name drawn and the title naming the file; and, where Microsoft YaHei is
  installed, every character drawn with a glyph of its own. The tests set
  the toolkit's clipboard to a string of their own, never the system's. A drag let go
  ([Let go](#the-arrangements-gestures)), each with the console holding its line
  (`Console::hold`, for tests) and the frames read from Dear ImGui's draw lists: the
  playhead let go on the ruler, stopped, drawn at the beat sought in the arrangement
  and the piano roll and on the counter, while dragged, on every frame while its seek
  waits, and after it has run; the same while playing, with a device that queues
  eight blocks and drops them when asked, the song stepped while the seek waits, and
  the playhead staying at the beat sought until the device plays it; a loop handle let go, its band where it was
  let go on every frame, stopped with the loop off and playing with it on; a clip
  moved, trimmed and copied, and in the piano roll a note drawn, moved, resized and
  erased, every frame from the release on drawing the clips or notes as the view data
  draws them once the line has run; a header dragged keeping its landing line until
  the rows change; a note moved onto another of its key, drawn moved while the line
  waits and back where it was once the session refuses it; a note moved, and that
  refusal, again while the song plays; a header's volume
  fader dragged, showing the value let go at while its last line waits,
  also when that line is sent only after the release; and, stopped and again while
  playing, **Loop** switched on, a tempo and a velocity typed and ended with Enter, a
  note moved with the velocity field reading its velocity, and a clip renamed in place,
  each showing what it sent from the click or the key on, while its line waits and
  after. The signature lane: a signature set at a bar from its menu, changed on its
  change, the ticked one sending nothing, removed, typed after a double click with what
  is no digit or slash left out, Escape and an unchanged field sending nothing and a
  refused one changing nothing, and a change dragged to a bar line, kept there while its
  line waits, with Escape, a drag of the first change and a click sending nothing; each
  checked by the console's lines and the view data's signatures, with every clip, note,
  the loop's range and the playhead where they were, and taken back one gesture at a
  time by undo; and after a change to 3/4 and to 6/8, the counter, the bar lines of the
  arrangement's ruler and of the piano roll's, and a ruler click's `seek` to the bar's
  own beat. The lanes, each checked by the console's lines and the view data: **Add
  lane** from the right-click menu of a header's volume fader and mute button and of a
  strip's pan fader, the lane drawn under its track and the next track a row lower, and
  **Remove lane**; a header's menu listing every control, an LFO's rate included, whose
  submenu adds its lane; one click on a lane sending nothing, a point added by a double
  click, dragged with its preview and nothing sent until the release, a segment made a
  curve from its point's menu, its handle dragged, a point removed by Delete and another
  by a right-click, and Ctrl+Z taking each back in turn; a lane overridden by a header's
  fader, drawn `overridden`, enabled by its **Re-enable**, then two lanes overridden
  enabled by **Re-enable all**, greyed before, and that undone in one step; a track's
  lanes folded and shown again, sending nothing; and a session of lane gestures on a new
  project whose console log, run by the real `daw_cli --script`, saves and bounces the
  window's bytes and prints its view data again from the saved file. The modulators,
  each checked by the console's lines and the view data: a new soundfont track without a
  row; an LFO, a follower and a controller from the list added from the faders' menus,
  each a row under its track and the next track lower; a follower on the sustain's
  controller depth, from the header's menu, refused with its reason in the console and
  nothing changed; a depth, a rate, an attack and a release dragged, each drag's lines
  under one key; a wave chosen from its list; a depth's lane added from its slider's
  menu; a modulator removed from its menu with its depth's lane; and Ctrl+Z taking each
  back in turn. A pitch bend's depth typed off its slider's steps reading as typed, also
  while pressed where it stands, then the value its drag sends and the typed one again
  after an undo, and a volume's depth reading what was typed and what its lane holds,
  each to a tenth of a decibel. A press away from a slider's grab moving nothing, its
  grab drawn where it was and nothing sent, until the pointer is dragged. A double click
  on a depth, a rate, an attack and a release opening each for typing and sending
  nothing itself; the number sent as typed in one line, on Enter, on a click elsewhere
  and on a press on a header's fader, one step of undo, read by the slider while its line
  waits, and overriding a depth's lane; a volume's depth and an attack typed with their
  units, and a pan's depth typed with one refused; a volume's depth reading to a tenth
  and opening with the value it holds; the number it read typed again sent too; Escape,
  an empty field and one left as it opened sending nothing; what is no number, a `%` in
  it too, and a rate out of range refused and changing nothing; a depth near a float's
  largest; and a modulator removed while its slider is open taking the field with it.
  An LFO's length typed in time with its unit, `250 ms`, and its phase typed off its
  whole degrees, reading in them and opening as typed, then typed with its unit,
  `90 degrees`. With a stepped device, a volume fader showing its lane's value at the
  song's start and past the lane's next point while playing, an LFO's range drawn across
  it, a hand overriding the lane and the fader then showing its hand-set value, and the
  **M** of a mute lane holding it on sending `off`. And a session of modulator gestures
  on a new project whose console log, run by the real `daw_cli --script`, saves and
  bounces the window's bytes and prints its view data again from the saved file. The
  tempo lane, each checked by the console's lines and the view data: **Add lane** from
  the Tempo field's menu, the lane drawn under the signature lane with its tempos' span
  and the tracks a row lower, **Remove lane** from its name's menu, and Ctrl+Z taking
  each back; tempo points added by double clicks, one dragged with its preview and
  nothing sent until the release, a segment made a curve and its handle dragged, a point
  removed by Delete and another by a right-click, and Ctrl+Z taking each back in turn;
  the Tempo field showing the lane's tempo at the playhead, a tempo typed overriding the
  lane, which is drawn dimmed and `overridden`, re-enabled by its **Re-enable**, by
  **Re-enable all** and by the tempo's menu, and undone; and a session of tempo gestures
  on a new project whose console log, run by the real `daw_cli --script`, saves and
  bounces the window's bytes and prints its view data again from the saved file. The
  Device tab, each checked by the console's lines and the view data: the tab asking for
  a track, then showing the one selected by its header or a clip, with its seven
  controls and their depths, and keeping it through a press that selects nothing, also
  when selected while another tab showed, until the track is removed, all sending
  nothing; a control and a depth dragged, each drag's lines under one `chain-` key,
  nothing sent by a press alone, and the drag undone in one step; a control and a depth
  typed, each then reading in whole numbers and the depth opening with the value it
  holds, and a pan out of range refused; the **sustain** button on and off, lit while
  on; **Add lane** from a control's, a depth's and the pedal's menus, the control then
  reading its lane at the playhead, its mark in the lanes' colour, grey once a typed
  value overrides it, and **Re-enable lane**; an LFO from a control's menu, its row in
  the timeline and its band across the control, with none for the built-in modulation;
  the strip's faders, buttons, menu and typing sending the mixer's lines; and a
  soundfont track saved before instruments had controls, from the older-project
  fixture, showing its note until its **Sound...** sets it again with seven controls.
  It runs in hosted CI.

  The window's font (`tests/test_daw_gui_fonts.cpp`, in the same program), made by
  the program's own function: from the system's fonts folder, every printable ASCII
  character is Segoe UI's, and Chinese, the full-width brackets included, Microsoft
  YaHei's, kana Yu Gothic UI's and Hangul Malgun Gothic's, none falling back; from a
  folder of the test's own holding copies of some of those files, with none the
  built-in font alone, with Segoe UI alone no fallback, without Segoe UI the fallbacks
  behind the built-in font with kana Microsoft YaHei's, and Yu Gothic UI taken from
  `YuGothR.ttc` when `YuGothM.ttc` does not hold it. A test whose fonts are not
  installed says so and passes.
- `daw_gui_sources` and `daw_gui_check`, above.

Not covered by a test: the Win32 window and Direct3D 11 themselves (`main.cpp`): that
it opens, rests, resizes, sets its title, shows the system's file choosers and ends on
close or `quit`. Those were checked by starting the program: it opened titled
`Untitled - daw_gui`, used no processor time while left alone and ended with status 0
when told to close; started with a saved project, its title named the file. How the
window looks is not checked by a test: the user tried it by hand, in four rounds for
[the claim](#the-claim), and the automation's lanes, modulators, controllers, tempo and
Device tab wait for the same tries (automation ticket 16 holds their script). Nor is a Windows
input method: the tests type characters into Dear ImGui's queue as the Win32 backend
would, so where the input method's windows open waits for a check by hand.

The spec asks for Dear ImGui's test engine to perform the input. It is not used here;
its licence differs from Dear ImGui's, and the user has not approved fetching it. The
null-backend test covers the console, the transport bar, the arrangement's clicks,
wheel and gestures, the mixer, the File menu and the claim's replay without it. Its
input goes into Dear ImGui's queue as the Win32 backend would put it there, so a
dropped file is the one exception: the test calls `drop()` (below). The marks of a muted,
soloed or unheard track and the meters' bars are colours, which the text log does not
show; the tests check the view data and the rule (`heard`) they are drawn from. So
it is with the piano roll's shading, its selected notes' colour and the arrangement's
miniatures: the tests check the geometry (`noteArea`, `miniatureNotes`) and the
selection they are drawn from, not the pixels. Drag and drop from Windows Explorer
(`WM_DROPFILES` in `main.cpp`) is not driven by a test: the test calls the window's
`drop()`, which the program calls with the files and the point the system gives.
