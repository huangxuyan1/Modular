# 16: The piano roll

**What to build:** writing notes by mouse. See the [spec](../spec.md): Gestures and "Notes and clips".

**Musician.** I select a clip and see its notes on a grid of keys and beats. I draw a
note, drag it in time and pitch, drag its end, set its velocity, select several and move
or delete them together. Notes snap to a grid I choose. Clicking the keyboard at the
side plays that key. Clips in the arrangement show their notes in miniature.

**Blocked by:** 10 (Arrangement gestures at parity), 12 (Note commands and the notes
                view).

**Status:** ready-for-agent

**Behaviour**

- [ ] The piano roll pane shows the selected clip's notes from the view data, on song
      bars, with the clip's window marked. It scrolls and zooms on both axes.
- [ ] Draw by click or drag; move; resize by the end; delete; set velocity; multi-select
      with a box or a modifier. A drag previews and sends one note command on drop, naming
      notes by their current numbers.
- [ ] A snap setting with an off position. It is GUI state.
- [ ] The keyboard at the side sends the audition command for the selected track.
- [ ] The count of the clip's other messages is shown; they cannot be edited here.
- [ ] Arrangement clips draw their notes in miniature.

**Proof**

- [ ] Geometry and gesture tests in plain C++: keys and beats to pixels and back; a note
      drag yields one move with the snapped time and the key under the pointer; a box
      selection then drag yields one command naming every selected note.
- [ ] Window tests with the test engine: write a four-note phrase in an empty clip and
      compare the `notes` view with the expected phrase; move, resize, delete, velocity;
      undo after each.
- [ ] The `daw_gui` doc follows.
