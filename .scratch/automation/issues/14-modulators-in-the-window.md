# 14: Modulators in the window

**What to build:** modulators added and shaped with the mouse, and controls that move
with their lanes. See the [spec](../spec.md): "The window", its gestures, and
"Modulators".

**Musician.** From the pan knob's menu I add an LFO and set its depth, rate and wave in a
row under the pan. While the song plays, the knob sways with its range drawn around it,
and a fader with a lane moves with the lane.

**Blocked by:** 07 (Modulators), 09 (Controllers reach the instrument), 10 (Lanes in the
window).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A control's menu (10) adds an LFO, an envelope follower or a controller, the
      controller chosen from a list, each sending `mod add`. A refusal, such as a
      follower on an instrument control, shows in the console and changes nothing.
- [ ] A modulator's depth, rate and wave sit in a row under its control's lane, or in a
      row of their own under the track when the control has no lane, so every modulator a
      track has is shown. *(The user, 2026-12-12, at ticketing.)*
- [ ] Dragging a depth or a rate sends `gesture <key> set ...` lines, one undo step for
      the drag; choosing a wave sends `mod wave`. A depth's or a rate's own lane and
      modulators open from its menu, as any control's do.
- [ ] A modulator's menu removes it (`mod remove`). *(Filled at ticketing: the spec's
      gesture table leaves it out; user story 32 asks for it.)*
- [ ] Faders and knobs move with their lanes while the song plays: a control whose lane is
      on shows the lane's value at the playhead, worked out from the points in the view
      data with 06's formula, nothing read from the running graph. The modulation range is
      drawn around it from the depths. A control whose lane is overridden shows its
      hand-set value.
- [ ] Every gesture ends in one command line, and undo takes back one gesture at a time.
- [ ] The build check's list of allowed view-data records grows by the modulator records
      and by nothing else.

**Proof**

- [ ] Plain C++ tests: a lane's value at the playhead from its points, for straight,
      held and curved segments and in decibels; the modulation range from the depths; a
      depth drag's lines sharing one key; the menu's lines.
- [ ] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a fader moving with its lane under a stepped
      device.
- [ ] The build check and the purity check pass.
- [ ] `docs/daw-gui.md` follows.

**Shared files.** The controls' menus and the track rows (10), the faders and the mixer
strips. Ticket 13 may run beside it under the ruler.
