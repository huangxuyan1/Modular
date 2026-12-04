# 04: The `daw_gui` shell

**What to build:** the window as a program, with the console as its first pane, and the two checks every
later GUI ticket leans on. See the [spec](../spec.md): "`daw_gui`", "The rule: command
line first, command text only", and Testing Decisions 6 to 8.

**Musician.** I start `daw_gui` and get a window. Its console pane lists every command
line sent and its reply, and I can type a command there: `track add`, `arrangement`,
`save`. `daw_gui <project file>` opens that project first.

**Project owner.** The window can reach the project only through the session's
run-a-command call, and the build fails if its sources reach further.

**Blocked by:** None (can start immediately).

**Status:** done

**Behaviour**

- [x] A new Windows program in the apps layer holding one DAW session. It builds with the
      normal Windows build and does not build elsewhere.
- [x] Dear ImGui is fetched at a pinned commit for the Windows GUI targets only, on a
      Win32 window with Direct3D 11. Text uses a system font loaded at run time; the
      repository ships no font.
- [x] The window has the frame of the agreed layout: a transport bar area, a middle area,
      one bottom pane with tabs for piano roll, mixer and console, and a status line. Only
      the console is filled in.
- [x] The console lists each line sent and its reply and has a prompt that sends typed
      lines through the same call.
- [x] The window redraws on input and rests otherwise. Closing the window ends the
      program.
- [x] Toolkit calls stay in the drawing code. A place exists for geometry and gestures as
      plain C++ with no toolkit type, with its own test target that builds on every
      platform.

**The two checks**

- [x] A build check, run in CTest beside the purity check, fails when a GUI source uses
      anything but the session and the view data. A test runs it on a planted source that
      reaches for the graph and expects the failure.
- [ ] A GUI test program runs the real window code in process with Dear ImGui's test
      engine performing the input: it types a command in the console and checks the reply
      shown. The test engine is fetched for the test targets only.
      **Open: the test engine is not fetched** (not approved; see Stop and ask). In its
      place `daw_gui_window_tests` runs the real drawing code in process on Dear ImGui's
      own null backend (`backends/imgui_impl_null.cpp`, part of Dear ImGui, MIT): keys
      go into Dear ImGui's input queue frame by frame as the program's pacer draws, and
      the text drawn is read back from Dear ImGui's text log. It types commands in the
      console and checks each reply line drawn. What remains is the user's choice:
      keep this method, or approve the test engine for later tickets' gestures.
- [x] That test runs in the hosted Windows CI job with no person and no visible window.
      `daw_gui_window_tests` carries no `desktop` label: it needs no window and no
      graphics device, so the hosted `windows (Debug)` and `windows (Release)` jobs
      run it.

**Stop and ask**

- [ ] If the test engine cannot run on the hosted runner without a window or a graphics
      device, stop and report to the user. The fallback the spec names, the graph editor's
      private-desktop method, is the user's choice to make.
      **Open: not reached**, since the engine was not fetched; the facts found are below.
      The private-desktop fallback was not needed for this ticket's test.
- [ ] The test engine's licence text is read and its notice kept with the fetched copy;
      anything in it that does not fit a public repository is reported to the user before
      the ticket goes on.
      **Open: read and reported, not fetched.** See Stop and ask, below.

**Proof**

- [x] `docs/windows.md` names the GUI build and its tests, and a new doc for `daw_gui`
      starts with what this ticket built.

## Delivery record

**Built.** `apps/daw_gui/`: `Console`, `Layout` and `Pacer` (`modular_daw_gui_core`, plain
C++, every platform); `Window` (`modular_daw_gui_window`, the only toolkit calls);
`main.cpp` (`daw_gui`, Win32 + Direct3D 11, `WIN32 AND NOT EMSCRIPTEN`). Dear ImGui
v1.93.1 is fetched by `cmake/DearImGui.cmake` as the archive of commit
`1ddd7ee13d12cf2663ca175141e38398fab39711`, checked by SHA-256; its MIT notice is in
`THIRD_PARTY_NOTICES.md`. The build check is `scripts/check_daw_gui_sources.cmake`
(`daw_gui_sources`) with its planted-source test `tests/test_daw_gui_check.cmake`
(`daw_gui_check`). Docs: `docs/daw-gui.md` (new), `docs/windows.md`, `docs/web.md`,
`docs/project-foundations.md`.

**Decisions taken here (implementation detail, policy).**
- The program opens a project given as its argument by sending `open "<file>"`
  through the console, so the line is the console's first and replays.
- A line of nothing but spaces is not sent or listed.
- `quit` typed in the console ends the program, as closing the window does. Closing
  does not yet ask about unsaved changes (ticket 08).
- The window draws on any message and two frames after it, then waits in
  `WaitMessage`; the caret does not blink, so a resting window draws nothing.
- The font is Segoe UI from the Windows fonts folder, found with
  `SHGetKnownFolderPath(FOLDERID_Fonts)`; Dear ImGui's built-in font stands in without
  it. No `imgui.ini` is written.
- The build check allows `Session.h` and `ViewData.h`, the session, the view data's
  records, `idText`, `kindWord`, `modular::NodeId` and `modular::kNoNode` (the id type
  and value the records hold), added when ticket 01 merged; not `readView()`, which
  takes the project, nor `serializeView()`, the printed form. GUI code
  lives in namespace `daw_gui`, since opening `namespace modular` would make the graph
  reachable unqualified, and the check refuses it.
- The bottom pane's tabs keep the spec's order (piano roll, mixer, console); the window
  opens on the console.

**Stop and ask: the facts found.**
- *Licence.* `imgui_test_engine/LICENSE.txt` is the "Dear ImGui Test Engine License
  (v1.04)", source-available, not OSI open source. It is free for, among others, a
  natural person, a not-for-profit or non-entity, educational use, software released
  publicly under an OSI open-source licence, or an entity under 2 million USD turnover;
  otherwise a 45-day trial and a paid licence. Its notice must be included in all
  copies, and publishing or distributing the software or derivatives is granted to
  licence holders. This repository has no licence file, so the open-source criterion
  does not hold; the natural-person criterion does today. Fetching it at build time
  (never committing it) would keep its source out of the public repository. Not
  fetched: the user has not approved it.
- *Headless.* Its README says it can run headless on a CI server without rendering,
  and its own CI runs `imgui_test_suite.exe -nogui` on a GitHub-hosted
  `windows-2025` runner. Not proved here, since it was not fetched. Dear ImGui itself
  now ships a null backend (no window, no graphics device), and `daw_gui_window_tests`
  runs on it; that was proved locally and is run by the hosted Windows jobs.

**Checks run.** `scripts/build_windows.ps1` in Debug and in Release: 24 of 24 tests
each, the `desktop` tests included, after the review fixes. An earlier Debug run failed
`soundfont_extract` only because a commit landed between its two runs (the tool stamps
the commit into its output); the rerun on a still tree passed. `check_docs.py`,
`check_line_length.py`, `check_public_content.py` and `git diff --check` over
`origin/main...HEAD`. The program was started by hand: it opened a window titled
`daw_gui`, used no processor time while left alone, and ended with status 0 when its
window was closed. Nobody looked at the window; how it looks is unchecked. The web
build was not run locally; the `web` CI job runs it.

**Review** (`/code-review` over `origin/main...HEAD`, Standards and Spec axes).
- Standards: no documented standard broken. Fixed: the build check let a namespace
  alias (`namespace m = modular;`) through; `\.` in its CMake regexes matched any
  character; a `/*` inside a string literal hid the lines after it, and a word inside a
  string failed; `modular::daw::Session::Options` failed. Planted cases cover each.
  Fixed: the Direct3D back buffer's and resize's results were unchecked. Left, and
  written in `docs/daw-gui.md`: every message wakes the window, not only input; Dear
  ImGui's timed effects wait for the next message; the DPI scale is read once, so a
  move to a monitor of another DPI is not rescaled; a lost graphics device is not
  recreated. Left as judgement calls: the comment stripper is a copy of the purity
  check's (that script was not touched); the tests' `quietSession()` is defined twice;
  raw COM pointers rather than `ComPtr`, as in Dear ImGui's example. The purity
  check's own self-test has the same `\.` in `Planted\.cpp` (outside this ticket).
- Spec: the null-backend test is a meaningful stand-in, with two limits: it reads the
  text the window drew, not whether it was in view, and the failure case compares the
  error's first 20 characters. The build check allows every member of the session,
  not only `run()`; this matches ADR-0009's wording ("the session and the view data")
  and is now written in `docs/daw-gui.md`. `Status: done` stands over three open items:
  they wait on the user's decision about the test engine.
