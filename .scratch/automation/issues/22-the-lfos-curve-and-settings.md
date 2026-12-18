# 22: The LFO's settings and its curve on the control's row

**What to build:** the window's side of ticket 21: an LFO set where its control is drawn, with the movement it makes shown along the song.

**Musician.** I add an LFO to the pan and see the pan's line turn into a wave. I change the length, the wave or the phase and the curve follows as I do.

**Blocked by:** 21 (An LFO's length and phase), 20 (A double click adds a point).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "adding an LFO style modulation could be like on the line, it has like some editable parameters, and after you edit the parameters, it actually shows the curve of how things are moving. That'll be very interesting to see." The answers below were put to them as questions, and they answered "agree".

**Agreed with the user**

- [ ] A control with an LFO has a row in the timeline whether or not it has a lane. The row draws the value the control would have without the LFO, its lane's line or its hand-set value, and over it the value the LFO makes of it.
- [ ] The LFO's settings are with that row: beats or time, the length, the wave, the depth and the phase. While one is dragged the curve follows it.
- [ ] An envelope follower depends on the sound, so it cannot be drawn ahead. It keeps the shaded range it has now.

**Also**

- [ ] The curve is worked out from the view data alone, as a lane's line is, and is the value heard when the song plays from bar 1.
- [ ] Each setting is one command line, so the console's log still replays; the claim's replay test sets each.

**For this ticket to decide and report** (window policy)

- How the settings are laid out beside the row, and what stays of a modulator's own row.
- How a wave faster than the pixels can show is drawn, and several LFOs on one control.

**Proof**

- [ ] Plain C++ tests of the curve against the node's documented formula, window tests of each gesture, and the replay test grown.
- [ ] `docs/daw-gui.md` follows.
