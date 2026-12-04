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

**Status:** ready-for-agent

**Behaviour**

- [ ] A new Windows program in the apps layer holding one DAW session. It builds with the
      normal Windows build and does not build elsewhere.
- [ ] Dear ImGui is fetched at a pinned commit for the Windows GUI targets only, on a
      Win32 window with Direct3D 11. Text uses a system font loaded at run time; the
      repository ships no font.
- [ ] The window has the frame of the agreed layout: a transport bar area, a middle area,
      one bottom pane with tabs for piano roll, mixer and console, and a status line. Only
      the console is filled in.
- [ ] The console lists each line sent and its reply and has a prompt that sends typed
      lines through the same call.
- [ ] The window redraws on input and rests otherwise. Closing the window ends the
      program.
- [ ] Toolkit calls stay in the drawing code. A place exists for geometry and gestures as
      plain C++ with no toolkit type, with its own test target that builds on every
      platform.

**The two checks**

- [ ] A build check, run in CTest beside the purity check, fails when a GUI source uses
      anything but the session and the view data. A test runs it on a planted source that
      reaches for the graph and expects the failure.
- [ ] A GUI test program runs the real window code in process with Dear ImGui's test
      engine performing the input: it types a command in the console and checks the reply
      shown. The test engine is fetched for the test targets only.
- [ ] That test runs in the hosted Windows CI job with no person and no visible window.

**Stop and ask**

- [ ] If the test engine cannot run on the hosted runner without a window or a graphics
      device, stop and report to the user. The fallback the spec names, the graph editor's
      private-desktop method, is the user's choice to make.
- [ ] The test engine's licence text is read and its notice kept with the fetched copy;
      anything in it that does not fit a public repository is reported to the user before
      the ticket goes on.

**Proof**

- [ ] `docs/windows.md` names the GUI build and its tests, and a new doc for `daw_gui`
      starts with what this ticket built.
