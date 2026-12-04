# 08: Transport bar, arrangement and File menu

**What to build:** the window showing a song and playing it. See the [spec](../spec.md): "`daw_gui`",
Layout and Gestures.

**Musician.** I open a project and see its tracks down the left and its clips on a bar
ruler. I press Play and watch the playhead move, click the ruler to jump, change the
tempo, stop. I use File for New, Open, Save, Save As and Bounce, and the window asks
Save, Discard or Cancel before it drops unsaved changes.

**Blocked by:** 01 (Structured view data and ids), 04 (The `daw_gui` shell).

**Status:** done

**Behaviour**

- [x] The arrangement draws from the structured view data: a header per track with its
      name and instrument, the bar ruler, each clip at its start with its length and name,
      and the playhead. It scrolls and zooms.
- [x] The transport bar has play, stop, the position as bar and beat, and the tempo. Space
      plays and stops.
- [x] Clicking the ruler sends a seek, stopped or playing. The playhead moves while
      playing.
- [x] The File menu sends `new`, `open`, `save` and `bounce` with paths from the system's
      file choosers. Ctrl+N, Ctrl+O and Ctrl+S work.
- [x] The title shows the project's file and a `*` while there are unsaved changes.
- [x] New, Open and closing the window with unsaved changes ask Save, Discard or Cancel
      and send the command lines that answer does.
- [x] While playing, the window sends `stop` before `new`, `open` and `bounce`.
- [x] A slow command, such as a bounce, does not freeze the window.
- [x] Selection, scroll and zoom are GUI state and never reach the project.

**Proof**

- [x] Geometry tests in plain C++: beats to pixels and back at several zooms and scrolls;
      what is under the pointer on the ruler and on a clip.
- [x] Window tests with the test engine: open a project built by a script and check what
      is drawn against the view data; click the ruler and check the `seek` line in the
      console; play and stop with a stepped device; New with unsaved changes and each of
      the three answers.
      **Done without the test engine,** which is not approved: `daw_gui_window_tests`
      runs the real `Window` on Dear ImGui's null backend, as ticket 04's tests do, and
      now drives the mouse and wheel too, finding an item by moving the pointer until
      the toolkit reports the item with that label's id under it.
- [x] Every line the window sends appears in the console.
- [x] The `daw_gui` doc describes the window so far.

## Delivery record

**Built.** Plain C++ (`modular_daw_gui_core`, every platform): `Arrangement`
(timeline beats to pixels and back, zoom about the pointer, scroll, the ruler,
headers and lanes, row and clip areas, hit test, `bar:beat` text and the ruler's
`seek` line); `FileMenu` (New, Open, Save, Save As, Bounce and closing as command
lines, the unsaved-changes question, `stop` first while playing, the window's title);
`Console` now runs lines on a worker thread of its own in the program (`Running::OnWorker`)
or in the caller (`Running::Here`, the web build of the tests, which has no threads),
sends batches that stop at the first failed line, and keeps the view data, the file
and the unsaved flag read between lines; `Pacer` keeps drawing while live. Toolkit
side: `Window` draws the transport bar (File, Play, Stop, `Bar x:y`, Tempo), the
arrangement (headers, ruler, clips, other rows, playhead), the status line and the
question; `main.cpp` adds the Windows common item dialogs as choosers, `WM_CLOSE`
through the question, the title, and frames every 10 ms while live.
Docs: `docs/daw-gui.md`.

**Outside `apps/daw_gui/`: two read accessors on the session.** The title's file and
`*`, and whether New, Open and closing ask, need the session's file and its
unsaved-changes check, which the session did not offer. Added
`Session::file()` (inline in `Session.h`) and `Session::unsaved()` (in
`ProjectCommands.cpp`, beside the check it shares). Nothing else in `apps/daw/`
changed. Ticket 07 edits `Session.*` at the same time; whichever merges second
keeps both sides. Tested through `daw_gui_core_tests`, not the DAW's own tests, to
stay out of ticket 07's files. The accessors were written before their test, the one
place TDD order was not kept.

**Decided here** (app policy):
- A ruler click seeks to the start of the beat under the pointer (`seek 3:2`).
- Clicking a clip selects it (highlighted, GUI state); later tickets act on it.
- Space plays and stops unless a tempo or a begun console line has the keyboard; an
  empty prompt does not take Space, and a console line never starts with a space.
  Dear ImGui's keyboard navigation is turned off in the program, since its Space would
  also press the last button clicked.
- Discard sends the asked line twice (`new`, `new`), using the session's own
  repeat-after-notice rule, so a console log replays in `daw_cli`.
- While playing, `stop` is the first line of the answer's batch, after the question and
  the choosers, so Cancel leaves the song playing. Save does not stop.
- While a line runs, gestures, keys and the File menu send nothing; typed console lines
  queue. Closing the window during a long bounce waits for it.
- The status line shows `Working...` while a line runs, else the count of violations
  and warnings, or `Ready`. Unknown nodes get a plain `other` row. The File menu has
  Exit, which is closing the window.
- The project chooser offers `*.modular`.
- Wheel scrolls tracks, Shift+wheel or a sideways wheel scrolls time, Ctrl+wheel
  zooms (2 to 400 pixels per beat). No scrollbars yet.
- The window formats `bar:beat` itself (four beats to a bar), since the build check
  keeps the DAW's own formatting out of reach.

**Red and green.** The core tests (geometry, console reading, File menu, title,
pacer) were written first and failed to compile (`Arrangement.h` missing), then
passed. The window tests were written next and failed to compile (`Window::title`
missing); after the drawing code, six failed (a CharFilter that swallowed spaces when
a whole line arrived in one frame, two test mistakes) and were fixed. The review's
stop-before-Cancel finding was a new failing core test before its fix.

**Checks.** See the PR for the head SHA: `scripts/build_windows.ps1` in Debug and in
Release, `python scripts/check_docs.py`, `check_line_length.py`,
`check_public_content.py` and `git diff --check`. The program was started by hand:
titled `Untitled - daw_gui`, no processor time while left alone, status 0 when told
to close (through the new `WM_CLOSE` path, sending `quit`); started with a saved
project, its title named the file. **Nobody has looked at the window**: how the
transport bar, arrangement, playhead and the question look, and the system file
choosers, are unchecked by eye. The web build was not run locally; the `web` CI job
runs it.

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `04e5914`, two
axes.

*Standards.* Fixed: a race where `Console::busy()` was false for a batch that had
finished but was not yet taken in, so a stop's follow-up could be dropped or a gesture
act on stale data (`busy()` now counts it); the slow-line test could hang if a check
threw before the device was released (a guard releases it); a stale duplicate
`daw_gui_window_tests` bullet in the doc. Noted in the doc: a chooser holds the window
mid-frame. Declined (judgement calls): `imgui_internal.h` for `RenderTextClipped`
(the build check allows Dear ImGui headers; it logs text for the tests);
`windowTitle` in `FileMenu.h` (it is about the file); the three `FileAction`
classifications; `kBeatsPerBar`/`positionText` duplicating the DAW's (forced by the
build check, documented).

*Spec.* Fixed: `stop` was sent before the question and the choosers, so Cancel had
already stopped the song; it is now the first line of the answer's batch, with a
test. Fixed: `unsaved()` (a project snapshot) was read every frame while playing; it
is now read only after a line. Documented: the ruler's seek to the start of the beat,
Discard's reliance on the notice, the console's no-leading-space rule and the
keyboard navigation change to ticket 04's shell. Accepted as small scope additions,
recorded above: clip selection, the status line's counts, Exit, `other` rows.
