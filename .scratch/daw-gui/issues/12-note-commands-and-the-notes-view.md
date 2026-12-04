# 12: Note commands and the notes view

**What to build:** writing and fixing notes from the command line. See the [spec](../spec.md): "Notes and
clips".

**Musician.** `notes Bass riff` lists the clip's notes with their numbers. I add a
note, move it in time and key, change its length and velocity, and remove it. Pedal and
pitch-bend messages in an imported clip survive all of it.

**Blocked by:** 11 (Clip window and clip commands).

**Status:** ready-for-agent

**Behaviour**

- [ ] A note is a start, a length, a key, a velocity and a channel, read from the clip's
      MIDI messages: a note-on paired with the next note-off of the same channel and key;
      one with no note-off ends at the content's end.
- [ ] A text view lists a clip's notes, numbered by start and then key, and counts its
      other messages. The view data carries the same.
- [ ] Commands: add, move, resize, remove, set velocity. Each takes a track, a clip and,
      where it applies, one or more note numbers. Key 0 to 127, velocity 1 to 127, channel
      1 to 16 with 1 the default. A position is typed as a timeline position.
- [ ] A note added past the content's end extends the content; the window follows only
      when it ended at the content's end.
- [ ] Messages that are not notes stay in place, untouched.
- [ ] A command that sounds a key on a track without changing the project, for the piano
      roll's keyboard. It is not journaled and is not a change.
- [ ] Each editing command is one undoable batch. `help` lists them.

**Proof**

- [ ] Session tests: notes written from nothing in an empty clip bounce on the frames the
      clip formula gives; move, resize, velocity and remove by the bounce and the notes
      view; several notes in one command.
- [ ] An imported clip with controller messages keeps every one of them, in place, through
      each note command.
- [ ] Each refusal (a number that names no note, a key or velocity out of range) changes
      nothing; undo and redo of each command.
- [ ] The fresh-process comparison of ticket 01 covers notes.
- [ ] `docs/daw.md` follows.
