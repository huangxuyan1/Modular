# 20: Copy the console's lines

**What to build:** a **Copy lines** button on the `daw_gui` console that puts the
command lines the window has sent, in order, one to a line, on the system clipboard,
so that pasted into a file they are a script `daw_cli --script` replays to the same
project and bounce. See the [spec](../spec.md): user story 67 and the claim. Ticket 19
found the story unmet: the console's text is drawn and cannot be selected.

**Script author.** I click **Copy lines**, paste into a text file and run
`daw_cli --script` on it, and I get the project and the bounce I made in the window.

**Blocked by:** none

**Status:** done

**Policy** (window policy, decided in this ticket)

- *Typed lines are in.* A line typed at the console's prompt changed the project as a
  gesture's line does, so it is copied with them, in the order sent.
- *Replies are out.* Only the lines go; a reply, `error:` line or `notice:` line is not
  a command and would fail in a script.
- *Failed lines are out.* A line whose command failed changed nothing; left in, the
  replay would print its error again and exit 1. A line answered with the unsaved-
  changes notice did not fail and stays, so the repeated `new`, `open` or `quit` of
  Discard replays as it ran. Lines a failed line kept from running were never sent and
  are not listed, so not copied.
- *New and Open do not reset it.* The copy holds every line since the window opened,
  the first `open "<file>"` of `daw_gui <project file>` included; a `new` or `open` in
  it replays as the same fresh start. Nothing else clears the console.
- *Text.* Each line ends with a newline; with nothing to copy the button is disabled.

**Behaviour**

- [x] The console gives its lines as script text: every line sent that did not fail,
      in order, one to a line, without replies.
- [x] The console pane has a **Copy lines** button that puts that text on the
      clipboard; it is disabled while the console holds no line to copy.
- [x] Nothing else changes: no selectable log, no file dialog.

**Proof**

- [x] Core tests in plain C++: typed and gesture lines in order, replies out, failed
      lines out, a notice line in, lines kept across `new` and `open`.
- [x] Window test: the button's text, fed to `daw_cli --script` on a new project, gives
      a project file and bounce identical byte for byte to the window's.
- [x] Ticket 19's by-hand script gains the manual replay step, and the `daw_gui` doc
      follows.

**Built**

**2026-12-05 — implementation.** Branch `claude/gui-20-copy-console-lines-232299`, from
`origin/main` at `daf5ac2`.

- *What.* `Console::script()` (`apps/daw_gui/Console.{h,cpp}`, `modular_daw_gui_core`):
  each listed line that did not fail, in order, with a newline after each. `Window`'s
  console row ends in a **Copy lines** button, disabled while no line would be copied,
  that calls `ImGui::SetClipboardText` with that text and hands the keyboard back to
  the prompt. The prompt is narrowed by the button's width.
- *Proof.* A core test sends typed lines, a failing line, a save, a `new` twice with the
  notice between, a batch stopped by its failure, an `open` and a line after it, and
  checks the text exactly. A window test clicks the disabled button (the clipboard
  stays empty), types `tempo 0` (fails) and `tempo 100`, adds a track, drops a MIDI
  file, saves with Ctrl+S and bounces, clicks **Copy lines**, writes the clipboard to
  a file, removes the project and WAV and runs the real `daw_cli --script` on it: exit
  0, and both files are the window's bytes. The test harness points the toolkit's
  clipboard at a string of its own, so no test touches the system clipboard.
- *Red/green.* Core test red against a stub returning nothing (1 failed assertion);
  window test red without the button (no item `Copy lines`); both green after.
- *Checks.* `scripts/build_windows.ps1` Debug and Release, 27 of 27 each;
  `check_docs.py`, `check_line_length.py origin/main HEAD`,
  `check_public_content.py origin/main HEAD`, `git diff --check`.
- *Docs.* `docs/daw-gui.md` (the console, the claim, Verification), `docs/daw.md`
  (a window's console log), ticket 19's by-hand script step 13.
- *Not verified.* The real program's clipboard: the Win32 build relies on Dear
  ImGui's default Windows clipboard functions, which no test exercises; step 13 of
  ticket 19's by-hand script checks it.

**2026-12-05 — review.** Over `git diff origin/main...HEAD`, Standards and Spec, by the
implementing session itself in turn rather than by parallel review agents.

- *Standards.* Plain logic in the core library with its own test; the toolkit part is
  one button. Comments say what and why; two-space indent; lines within 90. The
  disabled check walks the entries each frame, as the log's drawing already does; the
  text is built only on a click.
- *Spec.* Every policy point is in the core test or the window test; no selectable
  log and no file dialog were added. Nothing found to fix.
