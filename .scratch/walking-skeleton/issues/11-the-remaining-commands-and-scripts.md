# 11: The remaining commands and scripts

**What to build:** the rest of the agreed command list, and running the DAW from a script.
See the [spec](../spec.md): "The DAW session and the program".

**Musician.** I can rename, reorder and remove tracks, point a track at another soundfont
file or preset, move and remove clips, and read `help`.

**Script author.** `daw_cli --script <file>` runs the same commands from a file and exits.
The exit status is non-zero when a command failed, and zero otherwise, also when there are
violations or warnings.

**Blocked by:** 07 (First song through `daw_cli`).

**Status:** ready-for-agent

**Commands**

- [ ] `track rename` changes the track's name annotation and nothing heard.
- [ ] `track move <track> <place>` changes the order by rewriting order annotations on
      tracks; no list is created. A bounce before and after is identical byte for byte.
- [ ] `track remove` removes the track's wires, its supernode and its annotations, and
      frees or removes its mix input. Nothing of it remains in a saved file.
- [ ] `track sound <track> <file> [preset]` points the track's soundfont at another file
      or preset. It repairs a track whose file was missing, and its warning goes away.
- [ ] `clip move <track> <clip> <position>` changes the clip's start and nothing else.
- [ ] `clip remove` removes the clip node, its wires, its merge input and its annotations.
- [ ] A clip is named by its name or its number in the track. A name that matches more
      than one track or clip is an error that lists the numbers.
- [ ] `help` lists every command with one line each.

**Scripts**

- [ ] `--script <file>` runs each line as a command, prints what the prompt would print,
      and exits. Blank lines and lines starting with `#` are skipped.
- [ ] A failed command does not stop the script; the exit status is non-zero if any
      failed.
- [ ] One test runs the real program with a script that builds a song with several tracks,
      saves it and bounces it, and checks the exit status and the WAV.

**Tests and docs**

- [ ] Session tests cover each command's effect on the views and the bounce, and each
      refusal.
- [ ] The DAW app's doc lists every command, the naming rules and the script option.
- [ ] The full suite passes on Windows.
