# 11: The remaining commands and scripts

**What to build:** the rest of the agreed command list, and running the DAW from a script.
See the [spec](../spec.md): "The DAW session and the program".

**Musician.** I can rename, reorder and remove tracks, point a track at another soundfont
file or preset, move and remove clips, and read `help`.

**Script author.** `daw_cli --script <file>` runs the same commands from a file and exits.
The exit status is non-zero when a command failed, and zero otherwise, also when there are
violations or warnings.

**Blocked by:** 07 (First song through `daw_cli`).

**Status:** done

**Commands**

- [x] `track rename` changes the track's name annotation and nothing heard.
- [x] `track move <track> <place>` changes the order by rewriting order annotations on
      tracks; no list is created. A bounce before and after is identical byte for byte.
- [x] `track remove` removes the track's wires, its supernode and its annotations, and
      frees or removes its mix input. Nothing of it remains in a saved file.
- [x] `track sound <track> <file> [preset]` points the track's soundfont at another file
      or preset. It repairs a track whose file was missing, and its warning goes away.
- [x] `clip move <track> <clip> <position>` changes the clip's start and nothing else.
- [x] `clip remove` removes the clip node, its wires, its merge input and its annotations.
- [x] A clip is named by its name or its number in the track. A name that matches more
      than one track or clip is an error that lists the numbers.
- [x] `help` lists every command with one line each.

**Scripts**

- [x] `--script <file>` runs each line as a command, prints what the prompt would print,
      and exits. Blank lines and lines starting with `#` are skipped.
- [x] A failed command does not stop the script; the exit status is non-zero if any
      failed.
- [x] One test runs the real program with a script that builds a song with several tracks,
      saves it and bounces it, and checks the exit status and the WAV.
      *Open:* the script does not save yet: `save` is ticket 08's, built at the same
      time. Whichever of 08 and 11 reaches `main` second adds a `save` line to
      `songScript` in `tests/test_daw_cli.cpp`.

**Tests and docs**

- [x] Session tests cover each command's effect on the views and the bounce, and each
      refusal.
- [x] The DAW app's doc lists every command, the naming rules and the script option.
- [x] The full suite passes on Windows.

## Record

**2026-12-04, implementation.** Branch `claude/skeleton-11-commands-and-scripts-1055f7`.

**How it was built.**

- *Edits.* New `apps/daw/Edits.{h,cpp}`: `moveTrack`, `removeTrack`, `setTrackSound`,
  `moveClip` and `removeClip`, the graph and annotation changes behind the commands.
  Each checks what can fail before changing anything.
- *Commands.* In `Session.cpp`, beside ticket 07's: `track rename|move|remove|sound`,
  `clip move|remove`, `help`, and `findClip` beside `findTrack`. `Session::failed()`
  says whether the last command failed.
- *Scripts.* New `apps/daw/Script.{h,cpp}`: `runScript(session, in, out)`, the loop
  `daw_cli --script` runs. `main.cpp` takes `--script <file>` (wide arguments on
  Windows, as `midi_cli` does) and keeps the prompt otherwise.
- *Tests.* `daw_tests` gains 11 cases (now 31). New `daw_cli_tests`
  (`tests/test_daw_cli.cpp`, native builds only, as `midi_cli_smoke` is) runs the real
  program through `std::system` with the path CMake gives it. `daw_tests` links
  `modular_primitive_persistence` to save a project in one case; ticket 08 links it
  into the app.
- *Docs.* `docs/daw.md`: the commands, the naming rules, a Scripts section and the
  verification; `docs/windows.md` names `daw_cli_tests`.

**Decided here** (app policy the spec left to this ticket):

- *Commands.* `track rename <track> <name>`, `track move <track> <place>` (a place from
  1 to the number of tracks), `track remove <track>`, `track sound <track> <soundfont
  file> [preset]`, `clip move <track> <clip> <position>`, `clip remove <track> <clip>`.
  A second word that is not a subcommand answers with `usage: track
  add|rename|move|remove|sound ...` or `usage: clip import|move|remove ...`.
- *`track move`* rewrites every track's `daw.order` to its new place, 1 to N, so tracks
  that had no number, or equal ones, get one. Nothing else changes.
- *`track remove`* frees the mix input: trailing free inputs go, down to one, through
  the mix node's own `configure`; a free input between wired ones stays and is taken by
  the next track. Removing a middle input outright was possible but would leave two
  inputs with the same port name after the next `configure`.
- *`track sound`* with no preset keeps the track's preset, also the one a missing file's
  node remembers, so repairing a lost file is `track sound <track> <file>`. The file is
  loaded on a trial node first, so a file that fails or lacks the preset changes nothing.
- *`clip remove`* removes the clip's annotations before the node, because a node removed
  from an inner graph directly keeps its entries present though out of reach
  (`Workspace.h`).
- *Clip naming* mirrors track naming: a name first, then a number by the arrangement's
  order; errors `clip: 2 clips on Bass are named riff: 1, 2`, `clip: Bass has no clip
  3`, `clip: Bass has no clip named verse`.
- *`help`* prints each command's usage, padded to one column, then what it does. It
  lists the commands this branch has. **Tickets 08, 09 and 10 add their lines to
  `kHelp` in `Session.cpp`** when they meet this branch; the help test checks that each
  line names a command the session knows and that each of this branch's commands
  appears once.
- *Scripts* print command replies only: no prompt and no echo of the command. Blank
  lines and lines whose first character other than spaces and tabs is `#` are skipped;
  the session itself does not skip comments. Exit status 1 when any command failed, 0
  otherwise; an unreadable script prints `error: file: cannot read <file>` and exits 1;
  other arguments print `usage: daw_cli [--script <file>]` to standard error and exit 2.
  Ticket 07's note is met: `daw> ` is printed only without `--script`.

**Left to other tickets.** `save` in the program test (08, see above); `quit`, starting
with a project file as the argument and the unsaved-changes notice (08); printing
warnings and violations after each command (09); "stop before editing" for these
commands while playing (10): each new command changes the graph, so 10's one check
covers it once it lands.

**Red and green.** The session tests were written first and ran red against stubs
(`runScript` returning true, `failed()` always false, no new commands): every new
command answered with the old usage error and the checks on it failed. One test bug was fixed on the way (a refusal checked through the helper that
requires success). The program test then ran red against the old `main.cpp` (3 of 4
cases; the prompt case passed, as it should) and green after it.

**Checks.** On `b36f03e`: `scripts/build_windows.ps1` in Debug and in Release, 17 of 17
each (`daw_tests` 31 cases, `daw_cli_tests` 4). `python scripts/check_docs.py`,
`check_line_length.py`, `check_public_content.py` and `git diff --check` pass. After
the review fixes, `daw_tests` and `daw_cli_tests` again, and the full suite once more
after merging `origin/main` (see the PR).

## Review

**2026-12-04, `/code-review`** over `git diff origin/main...HEAD` at `b36f03e`, on its
two axes.

*Standards.* No breach of a documented standard; every new error has a context prefix
and the kernel and workspace are untouched. Fixed: `findClip` copied `findTrack`, so
both now go through one `pick` with the wording of each; `setTrackSound` used a
`const_cast` on `soundFontOf`, which now has a non-const overload in `Project`;
`moveTrack` repeated the session's user-facing range message, and now throws its own
precondition text; a check-only call is named `requireClip`; the `Edits.h` comment now
says why the steps after its checks cannot be refused. Declined: one table for
dispatch, usage and help (it would rewrite ticket 07's dispatch, which tickets 08 and
10 edit at the same time); the session's soundfont check in `track sound`, which it
needs before it reads the preset to keep; a helper for the `u8string` conversion
(it predates this ticket in `Views.cpp`); refusing a track name another track has or
a bare number (the spec lets names repeat and looks names up first).

*Spec.* No missing behaviour beyond what the Record hands to other tickets. Fixed: the
saved-file check of `track remove` now also looks for the removed track's clip names.
Noted: the exit status's "zero with violations or warnings alone" has no test, since
no command can raise either yet; ticket 09 should add one when warnings print after
commands. `help` cannot yet list the commands of 08, 09 and 10.

**Left open.**

- `help` lines for `open`, `save`, `quit`, `play`, `stop`, `seek`, `status` and
  `problems`, and the `save` line in the program test, for whichever ticket lands second.
- A script test with a warning or violation and exit status 0, for ticket 09.
