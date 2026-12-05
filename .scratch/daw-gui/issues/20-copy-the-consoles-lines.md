# 20: Copy the console's lines

**What to build:** a **Copy lines** button on the `daw_gui` console that puts the
command lines the window has sent, in order, one to a line, on the system clipboard,
so that pasted into a file they are a script `daw_cli --script` replays to the same
project and bounce. See the [spec](../spec.md): user story 67 and the claim. Ticket 19
found the story unmet: the console's text is drawn and cannot be selected.

**Script author.** I click **Copy lines**, paste into a text file and run
`daw_cli --script` on it, and I get the project and the bounce I made in the window.

**Blocked by:** none

**Status:** ready-for-agent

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

- [ ] The console gives its lines as script text: every line sent that did not fail,
      in order, one to a line, without replies.
- [ ] The console pane has a **Copy lines** button that puts that text on the
      clipboard; it is disabled while the console holds no line to copy.
- [ ] Nothing else changes: no selectable log, no file dialog.

**Proof**

- [ ] Core tests in plain C++: typed and gesture lines in order, replies out, failed
      lines out, a notice line in, lines kept across `new` and `open`.
- [ ] Window test: the button's text, fed to `daw_cli --script` on a new project, gives
      a project file and bounce identical byte for byte to the window's.
- [ ] Ticket 19's by-hand script gains the manual replay step, and the `daw_gui` doc
      follows.
