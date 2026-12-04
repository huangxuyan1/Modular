# 17: The mixer in the window

**What to build:** mixing by mouse. See the [spec](../spec.md): Gestures and "The mixer".

**Musician.** Every track header has a volume fader, a pan control, a mute button and a
solo button. The mixer pane shows the same as channel strips with level meters. I hear a
fader while I drag it, and one drag is one step of undo.

**Blocked by:** 10 (Arrangement gestures at parity), 13 (Mixer strip and commands).

**Status:** ready-for-agent

**Behaviour**

- [ ] Header controls and mixer strips draw the four values from the view data and send
      the four commands.
- [ ] A fader or pan drag sends commands while it moves, with one merge key for the
      gesture, so it is heard and undoes as one step.
- [ ] Meters draw the levels from the transport status while playing and fall to rest when
      stopped. A meter for the song sits beside the strips.
- [ ] A soloed or muted track is visibly marked in its header and its strip.

**Proof**

- [ ] Gesture tests in plain C++: a fader drag yields several volume commands sharing one
      merge key and ending at the released value.
- [ ] Window tests with the test engine: drag a fader and check the view data and that one
      Ctrl+Z restores the value from before the drag; mute and solo by the view data;
      meters move with a stepped device.
- [ ] The `daw_gui` doc follows.
