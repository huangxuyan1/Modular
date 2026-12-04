# The DAW's window

`daw_gui` is the DAW's window: a Windows program beside [`daw_cli`](daw.md) that holds
the same DAW session and drives it with the same command text. Its spec is
`.scratch/daw-gui/spec.md`; the rule it is built on is
[ADR-0009](adr/0009-a-gui-changes-the-project-through-command-text-only.md): the window
changes the project only by handing command lines to the session's `run()`, the call
`daw_cli` makes, and it draws from the session's view data, never from printed text.

Status: daw-gui ticket 04, the shell. The window has its frame and a working console;
the transport bar, the arrangement, the piano roll and the mixer come with later
tickets.

## Starting it

`daw_gui` starts with a new project, as `daw_cli` does. `daw_gui <project file>` opens
that project first, by sending `open "<project file>"` through the console, so the
line and its reply are the first in the console. More than one argument shows the
usage and exits with status 2. Closing the window ends the program, and so does `quit`
typed in the console. The window does not yet ask about unsaved changes when it is
closed; that comes with the File menu.

Build it with the normal Windows build ([windows.md](windows.md)); it is
`build/windows/Debug/daw_gui.exe`. It builds on Windows only, never under Emscripten.

## The window

One window, top to bottom:

- a transport bar (empty for now);
- the arrangement, in the middle (empty for now);
- one bottom pane with three tabs, **Piano roll**, **Mixer** and **Console**; the
  window opens on the console, and the other two are empty for now;
- a status line.

The console lists each line sent, as `daw> <line>`, with the session's reply below
it, exactly the text `daw_cli` would print; a failed command's reply is drawn in red.
The prompt at its foot sends a typed line through the same call when Enter is pressed
and keeps the keyboard for the next line. A line of nothing but spaces is not sent.
The log scrolls to its end when a line is added.

Where the user is looking, such as the open tab, is the window's own state and never
reaches the project; nothing of it is saved between runs.

The window draws when a message arrives, such as input, a resize or the window being
uncovered, and for two more frames after it, then rests until the next message. The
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
| The console onto the session, the frame's layout, when to draw | `Console`, `Layout`, `Pacer` (`modular_daw_gui_core`) | none | every platform |
| The drawing code | `Window` (`modular_daw_gui_window`) | Dear ImGui | Windows |
| The program: a Win32 window drawn with Direct3D 11 | `main.cpp` (`daw_gui`) | Dear ImGui's Win32 and Direct3D 11 backends | Windows |

All are in `apps/daw_gui/`. The plain C++ part is where the window's geometry (beats
and keys to pixels, what is under the pointer) and its gestures (what a press, a drag
and a release become as command lines) go as later tickets add them.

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
check allows every member of the session, not only `run()`: `failed()` and
`quitting()` read its state, and `workspace()` is refused by the word rule.

`daw_gui_check` (`tests/test_daw_gui_check.cmake`) runs the
check on planted sources: one that includes a graph header, names `modular::Graph`,
uses `namespace modular`, calls `workspace()` or `readView()` fails, and the session's
call, the view data, the window's own headers, the toolkit, the standard library and comments pass. Both run
in CTest beside the purity check, on every platform.

## Verification

- `daw_gui_core_tests` (`tests/test_daw_gui_core.cpp`, every platform): the console
  lists each line with the session's reply and whether it failed, a failed line changes
  nothing, a blank line is not sent, opening a project first is an `open` line, `quit`
  ends the program; the frame's four areas stack and fill the window, also when it is
  too small for them; the window draws after input and rests otherwise.
- `daw_gui_window_tests` (`tests/test_daw_gui_window.cpp`, Windows): the real drawing
  code runs in process on Dear ImGui's null backend, with no window, no graphics device
  and no person. Keys and characters go into Dear ImGui's input queue, as the Win32
  backend would put them there, frame by frame as the program's pacer draws them; the
  text the window drew is read back from Dear ImGui's text log. It checks that the
  window opens on the console with its prompt, that a typed command reaches the session
  and its reply is drawn line by line, and that a failed command's error is drawn and
  the prompt takes the next line. It runs in hosted CI.
- `daw_gui_sources` and `daw_gui_check`, above.

Not covered by a test: the Win32 window and Direct3D 11 themselves (`main.cpp`): that
it opens, rests, resizes, loads the font and ends on close or `quit`. Those were
checked by starting the program once: it opened, used no processor time while left
alone and ended with status 0 when its window was closed. How it looks is not checked
by a test.

The spec asks for Dear ImGui's test engine to perform the input. It is not used here;
its licence differs from Dear ImGui's, and the user has not approved fetching it. The
null-backend test covers the console without it.
