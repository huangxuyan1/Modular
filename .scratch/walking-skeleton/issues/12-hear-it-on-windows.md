# 12: Hear it on Windows

**What to build:** nothing. This is the one check of the walking skeleton that needs a
person: real sound on Windows, with the user's own soundfont and MIDI files. Automated
tests cover everything else and need no speakers. See the [spec](../spec.md), "Testing
Decisions".

**Blocked by:** 10 (Play and stop), 11 (The remaining commands and scripts).

**Status:** ready-for-human

- [ ] Start `daw_cli`, make a project with at least two tracks and a clip on each from
      your own files, and `play`: both tracks sound, in time with each other.
- [ ] `stop` silences everything at once, with no stuck note.
- [ ] `play` again continues from where it stopped.
- [ ] `seek` to a later bar while playing: playback jumps there with no stuck note.
- [ ] Change the `tempo` while playing: the speed changes and held notes are not cut.
- [ ] Type `track add` while playing: it answers "stop before editing".
- [ ] `save`, `quit`, start again with the project file: it opens and plays the same.
- [ ] Rename a soundfont file and open the project: it opens, warns about the missing
      file, and that track is silent while the others sound.
- [ ] `bounce` the song and listen to the WAV: it matches what you heard.
- [ ] Record what you ran and heard under a `## Comments` heading here, including anything
      that sounded wrong.
