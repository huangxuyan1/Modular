# 12: Hear it on Windows

**What to build:** nothing. This is the one check of the walking skeleton that needs a
person: real sound on Windows, with the user's own soundfont and MIDI files. Automated
tests cover everything else and need no speakers. See the [spec](../spec.md), "Testing
Decisions".

**Blocked by:** 10 (Play and stop), 11 (The remaining commands and scripts).

**Status:** done

- [x] Start `daw_cli`, make a project with at least two tracks and a clip on each from
      your own files, and `play`: both tracks sound, in time with each other.
- [x] `stop` silences everything at once, with no stuck note.
- [x] `play` again continues from where it stopped.
- [x] `seek` to a later bar while playing: playback jumps there with no stuck note.
- [x] Change the `tempo` while playing: the speed changes and held notes are not cut.
- [ ] ~~Type `track add` while playing: it answers "stop before editing".~~ *Struck:
      superseded by ADR-0011. An edit while playing is taken between two blocks (DAW GUI
      ticket 09), so nothing answers "stop before editing" any more.*
- [x] `save`, `quit`, start again with the project file: it opens and plays the same.
- [x] Rename a soundfont file and open the project: it opens, warns about the missing
      file, and that track is silent while the others sound.
- [x] `bounce` the song and listen to the WAV: it matches what you heard.
- [x] Record what you ran and heard under a `## Comments` heading here, including anything
      that sounded wrong.

## Comments

**2026-12-12 — done on the user's ruling.** In the automation grilling (Q2,
`.scratch/automation/grilling.md`) the user ruled that this ticket counts as done on their
tries of the DAW's window: four rounds on Windows with their own soundfonts and MIDI
files, recorded in `docs/roadmap.md` under the window's close. The window plays through
the same session as `daw_cli` (ADR-0009). No separate `daw_cli` run was made for this
list; the items above are ticked on that ruling. The `stop before editing` step is struck,
as the same ruling says.
