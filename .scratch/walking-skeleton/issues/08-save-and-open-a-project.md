# 08: Save and open a project

**What to build:** the project file. See the [spec](../spec.md): "The project file",
"Linked files" and "The DAW session and the program".

**Musician.** `save` writes my song to one project file, and `open` brings back every
track, clip, name, order, tempo and soundfont choice. The file names my soundfont files by
relative path and holds none of their bytes. `new`, `open` and `quit` tell me once when I
have unsaved changes and act when I repeat them. I can start `daw_cli` with a project file
as its argument.

**Project owner.** Two of the three tests ticket 06 named pass here: every view prints the
same after save and reopen, and stripping every annotation leaves the bounce identical
byte for byte.

**Blocked by:** 03 (Version 3 saves supernodes), 07 (First song through `daw_cli`).

**Status:** done

- [x] `save <file>` writes the project; `save` alone writes to the file it was opened from
      or last saved to, and says so when there is none.
- [x] `open <file>` replaces the session's project only when Open succeeds. A failed Open
      prints one `error:` line and keeps the project.
- [x] `daw_cli <file>` opens that project at start.
- [x] `quit` ends the program. `new`, `open` and `quit` with unsaved changes answer once
      with a notice and act when repeated.
- [x] Build a song with several tracks and clips, save, reopen: `tracks` and `arrangement`
      print the same text, and a bounce gives the same bytes.
- [x] Strip every annotation from a project and bounce: the WAV is identical byte for byte
      to the bounce with annotations.
- [x] The saved file holds no soundfont bytes and no absolute path. Three tracks on one
      soundfont file name it three times.
- [x] A project whose soundfont file is missing opens; `warning:` lines name the tracks
      concerned; those tracks bounce as silence and the others sound; saving keeps the
      links.
- [x] Saving where a soundfont has no relative path from the project file is refused with
      a message naming the file.
- [x] The Windows editor refuses a DAW project with a clear message and keeps its graph;
      an app test covers it.
- [x] The DAW app's doc describes Save, Open and linked files.
- [x] The full suite passes on Windows.

## Record

**2026-12-04, implementation.** Branch `claude/skeleton-08-save-open-project-d0cbf6`.

**How it was built.**

- *Project file.* `apps/daw/ProjectFile.{h,cpp}`: `saveProject` and `openProject`
  pass `primitiveCodecs()`, `eventMergeCodecs()`, `timelineCodecs()`,
  `mainOutputCodecs()` and `soundFontLinkCodecs(linkedFilesBeside(file))`, built per
  file; never the whole-file soundfont kind. Ticket 03's format carries the supernodes
  and the annotations; nothing DAW-specific was added to the format. `modular_daw`
  now links `modular_primitive_persistence`.
- *Commands.* `new`, `open`, `save` and `quit` run in `Session::projectCommand`, kept
  in its own file (`apps/daw/ProjectCommands.cpp`) so the shared `Session.cpp` gains
  only a dispatch line and three members. `daw_cli [project file]` opens its argument
  first, takes wide arguments on Windows so any file name arrives whole, and stops at
  `quit`.
- *Tests.* `daw_project_tests` (`tests/test_daw_project_file.cpp`, 9 cases) and the
  smoke test `daw_cli_open` (`tests/test_daw_cli_open.cmake`). The editor's app test
  gains one DAW project refused at Open. Ticket 07's `new` case now expects the
  notice first, since its song is unsaved.

**Decided here** (app policy the spec left to this ticket):

- *Unsaved changes by snapshot.* The session keeps the text a save would write, taken
  at each `new`, `open` and `save`, and compares the project's current text with it.
  So no command has to remember to mark the project changed, and commands added by
  tickets 10 and 11 are covered as they land. A tempo set to its own value, a view, a
  failed command and the playhead are not changes; an annotation is. The snapshot
  names soundfonts by their whole path (an app-local codec that is never opened), so
  it needs no project file and never refuses.
- *Repeated means the very next line.* A notice arms its command; the same command as
  the next non-blank line acts, and any other line disarms it. `open` acts on the file
  the repeat names. The notice is a `notice:` line, not `error:`, so a script that
  meets it is not failed by it (ticket 11 decides scripts' exit status).
- *Texts.* `saved <file>`, `opened <file>` then the warnings, `new project`, `quit`
  prints nothing. `save` with no file: `error: save: the project has no file yet: save
  <file>`. Notices: `notice: unsaved changes; repeat new to discard them`, and for
  quit `... repeat quit to quit without saving`. A file is printed as typed.
- *Warnings after Open.* `warningLines` in `ProjectFile.h` prints one
  `warning: <track name>: <node warning>` per node warning, naming the top-level track
  holding the node, or no name for a node outside a track. Printing them after every
  command and before Play is ticket 09's and 10's; they can call the same function.
- *The editor's refusal.* It already refused a DAW project with "open: unsupported
  node kind modular.timer/1", the same refusal as a soundfont graph, as the spec asks;
  no editor code changed. Its test passed on first run: it pins existing behaviour.

**Red and green.** Every `daw_project_tests` case ran red first (no `save` or `open`
command), then green with `ProjectFile` and the commands, the Windows relative-path
case included. `daw_cli_open` ran red against the old prompt (the argument ignored,
lines after `quit` run), then green. The editor's refusal test was green at once, as
said above. Ticket 07's `new` case went red with the notice and was updated.

**Checks.** On `9bd5c47`: `scripts/build_windows.ps1` in Debug and in Release, desktop
editor tests included, 18 of 18 each (`daw_project_tests` 9 cases, `daw_cli_open`,
`daw_tests` 20). `check_docs.py`, `check_line_length.py` and `git diff --check`
clean. After the review fixes, on `733109e`: Debug and Release again 18 of 18 each.

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `9bd5c47`, on its
two axes.

*Standards.* No hard violations. Fixed: the test file lacked `<stdexcept>`;
`main` and `wmain` repeated the argument check (one template now serves both);
`projectCommand` treated any unknown word as `quit` (it now throws a logic error,
since `run` passes only the four project commands); the snapshot codec's comment
now says why it need not follow the link codec's text and which codec
`soundFontCodecs()[0]` is. Declined: the usage-check lambda in
`ProjectCommands.cpp` and the test helpers repeat ones in the shared files, kept
apart on purpose while tickets 10 and 11 edit those files; a later tidy can share
them. `daw_cli` passes its argument through the command parser, so a file name
holding a double quote cannot open from the command line; no Windows name can.

*Spec.* Every checklist item implemented and tested. Fixed: a line whose quote is
not closed failed before the notice was disarmed, so a following `new` acted at
once; the notice is now disarmed before the line is read, and kept only across a
blank line (red, then green). Noted and kept: the editor's refusal test uses a new
project, not a song with tracks; the timer is the first kind it meets either way.
The relative-path refusal is tested on Windows only, where another drive or a share
gives a file no relative path. Repeating `open` with another file acts on that file
without a second notice, as recorded above.

**Left open.**

- A UTF-8 byte order mark at the start of piped input reaches the first command
  (`unknown command: ﻿save` from PowerShell's pipe). That is the prompt's input
  handling, ticket 11's `--script` territory, not Save and Open.
- `open` and `new` replace the project; ticket 10 must refuse them while playing, as
  its "stop before editing" check does for other shape-changing commands.
