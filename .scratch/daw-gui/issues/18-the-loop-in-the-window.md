# 18: The loop in the window

**What to build:** looping by mouse. See the [spec](../spec.md): Gestures and "The loop and the transport".

**Musician.** I drag across the ruler to set a loop range and it switches on. The loop
button in the transport bar switches it. The range is drawn on the ruler, and the
playhead jumps back with the sound.

**Blocked by:** 10 (Arrangement gestures at parity), 14 (Transport supernode and loop
                commands).

**Status:** ready-for-agent

**Behaviour**

- [ ] A drag across the ruler previews a range and sends the loop commands on release,
      snapped to the grid. A click still seeks.
- [ ] The loop button shows and switches the on state.
- [ ] The range is drawn on the ruler from the view data, dimmed when off.
- [ ] The playhead shows the heard position, so it jumps back at the wrap.

**Proof**

- [ ] Gesture tests in plain C++: a ruler drag yields the range command with snapped ends;
      a click without a drag yields a seek.
- [ ] Window tests with the test engine: set a range by drag and check the view data; play
      with a stepped device across a wrap and check the position shown.
- [ ] The `daw_gui` doc follows.
