# The DAW's window

`daw_gui` is the DAW's window: a Windows program beside [`daw_cli`](daw.md) that holds
the same DAW session and drives it with the same command text. Its spec is
`.scratch/daw-gui/spec.md`; the rule it is built on is
[ADR-0009](adr/0009-a-gui-changes-the-project-through-command-text-only.md): the window
changes the project only by handing command lines to the session's `run()`, the call
`daw_cli` makes, and it draws from the session's view data, never from printed text.

Status: daw-gui tickets 04 (the shell) and 08 (the transport bar, the arrangement and
the File menu). The window opens, plays, seeks, sets the tempo, saves, opens and
bounces; the arrangement's editing gestures, the piano roll and the mixer come with
later tickets.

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

- a transport bar: the **File** menu, **Play**, **Stop**, the playhead's position as
  `Bar <bar>:<beat>` and the **Tempo**;
- the arrangement, in the middle;
- one bottom pane with three tabs, **Piano roll**, **Mixer** and **Console**; the
  window opens on the console, and the other two are empty for now;
- a status line: `Working...` while a line runs, otherwise the count of violations
  and warnings, or `Ready` when there are none.

The window's title is the project's file name, or `Untitled`, with a `*` while the
project has unsaved changes: `song.modular* - daw_gui`. Both come from the session
(`Session::file()` and `Session::unsaved()`), the same check that makes `new`, `open`
and `quit` give their notice.

Every line the window sends, from a button, a key, a click or the File menu, goes
through the console and is listed there with its reply, as a typed line is. Copied
into a file, the console's lines replay with `daw_cli --script`.

### The transport bar

**Play** sends `play` and **Stop** sends `stop`; each is greyed while it would do
nothing. **Space** plays and stops too, wherever the keyboard is, except while a tempo
or a console line is being typed: an empty console prompt does not take Space, and a
line typed there never starts with a space. Dear ImGui's keyboard navigation is off,
since its Space would also press the last button clicked. The position shows the bar and beat the
playhead is at, read from the view data, and moves while the song plays. The tempo
field shows the tempo; a tempo typed there is sent as `tempo <bpm>` when Enter or a
click elsewhere ends the typing, and an out-of-range tempo is the session's error in
the console.

### The arrangement

The arrangement draws from the view data alone:

- a **header** per track on the left, with its name and, below it, its instrument
  (`soundfont bass.sf2, preset 0:33`), in the order of `tracks`; then one plain row
  per node the DAW does not recognize, `other #7 supernode Bass`;
- the **bar ruler** along the top, a line and a number for each bar, every second or
  fourth bar when they would crowd, and faint beat lines once a beat is 16 pixels wide;
- each **clip** in its track's row from its start, as long as its length, with its
  name; a clip later in the track's list is drawn over an earlier one it overlaps;
- the **playhead**, a red line at the transport's position.

Clicking the ruler sends `seek <bar>:<beat>` to the start of the beat under the
pointer, stopped or playing: a click anywhere in a beat seeks to its start, so the
playhead lands on a beat, not between two. Clicking a clip selects it and sends nothing; clicking
anywhere else in the arrangement selects nothing. The mouse wheel scrolls the tracks;
Shift with the wheel, or a sideways wheel, scrolls time; Ctrl with the wheel zooms time
around the pointer, from 2 to 400 pixels per beat. Selection, scroll and zoom are
where the user is looking: they never reach the project and are not saved.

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
turn. Closing the window while a line runs does nothing until it ends.

The console lists each line sent, as `daw> <line>`, with the session's reply below
it, exactly the text `daw_cli` would print; a failed command's reply is drawn in red.
The prompt at its foot sends a typed line through the same call when Enter is pressed
and keeps the keyboard for the next line. A line of nothing but spaces is not sent,
and a line never starts with a space: Space in an empty prompt plays and stops.
The log scrolls to its end when a line is added.

Where the user is looking, such as the open tab, is the window's own state and never
reaches the project; nothing of it is saved between runs.

The window draws when a message arrives, such as input, a resize or the window being
uncovered, and for two more frames after it, then rests until the next message. While
it is live, as while the song plays or a line runs, it draws a frame at least every 10
milliseconds besides, so the playhead moves. The
text caret does not blink, since that would need frames while the window rests. Text
is drawn in Segoe UI, read from the Windows fonts folder at run time; without it, Dear
ImGui's built-in font stands in. The repository ships no font. Since every message
wakes it, not only input, the window also draws for a timer or a repaint; and since a
resting window draws nothing, Dear ImGui's timed effects, such as a tooltip's delay,
wait for the next message. The interface is scaled once, for the primary monitor's
DPI at start; a window moved to a monitor of another DPI is not rescaled yet.

## Layers

Toolkit calls stay in the drawing code, so a later framework replaces that code alone.

| Part | Files | Toolkit | Builds on |
| --- | --- | --- | --- |
| The console onto the session, the frame's layout, the arrangement's geometry, the File menu's lines, when to draw | `Console`, `Layout`, `Arrangement`, `FileMenu`, `Pacer` (`modular_daw_gui_core`) | none | every platform |
| The drawing code | `Window` (`modular_daw_gui_window`) | Dear ImGui | Windows |
| The program: a Win32 window drawn with Direct3D 11 | `main.cpp` (`daw_gui`) | Dear ImGui's Win32 and Direct3D 11 backends | Windows |

All are in `apps/daw_gui/`. The plain C++ part holds the window's geometry (beats to
pixels and back, what is under the pointer) and the lines its gestures send (a ruler
click's `seek`, the File menu's lines and question); later tickets add keys to pixels
and the drags. Positions are written `bar:beat` there by the window's own code, at four
beats to a bar as the DAW counts them, since the build check keeps the DAW's own
formatting out of reach.

`Console` runs lines on its worker thread in the program and in the window tests; it
runs them in the calling thread where there are no threads, as in the web build of
its tests.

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
  the view data's records (`ViewData`, `TrackView`, `ClipView`, `OtherView`,
  `ProblemView`, `TransportView`), `idText` and `kindWord`, and the id type and no-node
  value its fields hold (`modular::NodeId`, `modular::kNoNode`); `readView()`, which
  takes the project, and `serializeView()`, the printed form, are refused;
- opening or using `namespace modular`, which would make the rest reachable
  unqualified;
- a name qualified by an alias of `modular` (`namespace m = modular;`);
- the word `workspace`, the session's accessor for the project itself.

Character and string literals are emptied before matching, except an `#include`'s
path, so a `/*` or a word inside a literal is not taken for code. A name inside the
allowed class, such as `modular::daw::Session::Options` or
`modular::daw::ProblemView::Kind`, is allowed with it. The
check allows every member of the session, not only `run()`: `failed()`, `quitting()`,
`file()`, `unsaved()` and `view()` read its state, and `workspace()` is refused by the
word rule.

`daw_gui_check` (`tests/test_daw_gui_check.cmake`) runs the
check on planted sources: one that includes a graph header, names `modular::Graph`,
uses `namespace modular`, calls `workspace()` or `readView()` fails, and the session's
call, the view data, the window's own headers, the toolkit, the standard library and comments pass. Both run
in CTest beside the purity check, on every platform.

## Verification

- `daw_gui_core_tests` (`tests/test_daw_gui_core.cpp`, every platform): the console
  lists each line with the session's reply and whether it failed, a failed line changes
  nothing, a blank line is not sent, opening a project first is an `open` line, `quit`
  ends the program, a batch of lines stops at the first that fails, and the console
  reads the file, unsaved changes and view data after each line; the frame's four
  areas stack and fill the window, also when it is too small for them; the window
  draws after input and while live, and rests otherwise. The geometry: beats to pixels
  and back at several zooms, scrolls and left edges; zoom keeps the beat under the
  pointer within its limits; scroll stops at beat 0 and at the last row; what is under
  the pointer on the ruler, a header, a clip's edges, overlapping clips, a lane and
  outside; `bar:beat` text and the ruler's `seek`. The File menu, with choosers the
  test answers: New, Open and closing without unsaved changes; New with each of the
  three answers, a cancelled chooser and a failing save; Open asking before choosing;
  Save, Save As and Bounce; and `stop` before New, Open and Bounce while playing. The
  title.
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
  playhead, and a typed tempo is sent; that New with unsaved changes asks, and each
  answer clicked sends its lines; that Ctrl+S and the File menu's Bounce send theirs
  and the title follows the file; that closing asks, then quits; that the window keeps
  drawing while a slow line runs and its gestures send nothing meanwhile; and that
  selection, scroll and zoom send nothing and leave the project unchanged. It runs in
  hosted CI.
- `daw_gui_sources` and `daw_gui_check`, above.

Not covered by a test: the Win32 window and Direct3D 11 themselves (`main.cpp`): that
it opens, rests, resizes, loads the font, sets its title, shows the system's file
choosers and ends on close or `quit`. Those were checked by starting the program: it
opened titled `Untitled - daw_gui`, used no processor time while left alone and ended
with status 0 when told to close; started with a saved project, its title named the
file. Nobody has looked at the window or used the file choosers by hand; how it looks
is not checked by a test.

The spec asks for Dear ImGui's test engine to perform the input. It is not used here;
its licence differs from Dear ImGui's, and the user has not approved fetching it. The
null-backend test covers the console, the transport bar, the arrangement's clicks and
wheel and the File menu without it.
