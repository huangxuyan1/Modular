# 22: The LFO's settings and its curve on the control's row

**What to build:** the window's side of ticket 21: an LFO set where its control is
drawn, with the movement it makes shown along the song.

**Musician.** I add an LFO to the pan and see the pan's line turn into a wave. I change
the length, the wave or the phase and the curve follows as I do.

**Blocked by:** 21 (An LFO's length and phase), 20 (A double click adds a point).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "adding an LFO style modulation could be like on
the line, it has like some editable parameters, and after you edit the parameters, it
actually shows the curve of how things are moving. That'll be very interesting to see."
The answers below were put to them as questions, and they answered "agree".

**Agreed with the user**

- [ ] A control with an LFO has a row in the timeline whether or not it has a lane. The
      row draws the value the control would have without the LFO, its lane's line or its
      hand-set value, and over it the value the LFO makes of it.
- [ ] The LFO's settings are with that row: beats or time, the length, the wave, the
      depth and the phase. While one is dragged the curve follows it.
- [ ] An envelope follower depends on the sound, so it cannot be drawn ahead. It keeps
      the shaded range it has now.

**Also**

- [ ] The curve is worked out from the view data alone, as a lane's line is, and is the
      value heard when the song plays from bar 1.
- [ ] Each setting is one command line, so the console's log still replays; the claim's
      replay test sets each.

**For this ticket to decide and report** (window policy)

- How the settings are laid out beside the row, and what stays of a modulator's own row.
- How a wave faster than the pixels can show is drawn, and several LFOs on one control.

**Proof**

- [ ] Plain C++ tests of the curve against the node's documented formula, window tests
      of each gesture, and the replay test grown.
- [ ] `docs/daw-gui.md` follows.

**Decided by this ticket** (2026-12-18, with the user away; each is theirs to overturn)

- **The control's row.** Every control with an LFO has a row in the timeline, a lane's
  row tall, where its lane would be, with a lane or without (`shownLanes()` lists it
  beside the lanes). Without a lane its header names the control and says `no lane`;
  wherever no lane's line plays, without a lane or with one a hand overrides, the row
  draws the hand-set value as a flat line in the lanes' colour, under the curve. The
  right button on a row without a lane opens the control's menu, which adds a lane. A
  press on it does nothing else: it has no points, and a double click there sends
  nothing. *Why:* the row is the place the curve needs, and a lane added later takes the
  same row, so nothing moves. A follower or a controller alone gives a control no row.
- **The settings sit in the LFO's own row, which stays.** The modulator's row, under
  its control's row, keeps its header and holds every setting in one line from the
  start of the timeline: depth, rate, wave, then the unit (a list of **Beats** and
  **Time**), the length and the phase. *Why:* the control's row is the curve's, and
  controls laid over it would hide it; the header beside it is twelve lines wide, too
  narrow for six controls; and with several LFOs on one control each needs its own
  place. The modulator's row lies right under the curve it shapes. *Cost:* the row is
  about 49 control heights long, so a window narrower than that cuts its last controls
  off at the right; nothing scrolls them back into view.
- **The length's slider.** In beats it steps through the 24 musician's lengths, shortest
  first (1/8t to 16.), on a logarithmic scale, so dragged right a sway gets slower; in
  time it runs from 10 to 60000 ms on a logarithmic scale by three significant figures,
  as the follower's times do. It reads as `mod length` writes it: `length 1/2.`,
  `length 2`, `length 350ms`, so what it reads is what may be typed. A double click
  types any word `mod length` takes, and in time a plain number is milliseconds (`350`
  sends `350ms`). *Why:* one slider, built on the window's sliders, with their drag and
  typing rules, gives the length a drag the curve can follow; a list of 24 would not.
  The window keeps its own copy of the list, as it keeps the waves' and General MIDI's
  resting values (the build check keeps it from the DAW's); a core test runs each word
  through a session.
- **Beats or time.** Choosing the other unit sends one `mod length`, keeping the length
  as long at the tempo where the playhead stands, the hand-set tempo or the tempo lane's
  there: to three figures in ms, or the listed length nearest on the slider's
  logarithmic spacing in beats. 120 beats a minute stands in where the song has no
  tempo. *Why:* the musician hears the same speed after the switch, and then moves it.
- **The phase** is a slider from 0 to 360 by whole degrees, `phase 90 degrees`, its
  word as the replies say it. Its right button, the length's and the unit's open the
  modulator's menu, as a follower's times do: they are settings, not controls.
- **The curve** is worked out from the view data alone (`apps/daw_gui/LfoCurve.h`): the
  control's value without its LFOs, its lane's while the lane plays and its hand-set
  value otherwise, plus each LFO's depth times its signal, held to the control's range.
  The signal is the node's own formula, `LfoNode::signalAt`, given to the window as a
  view-data function, `lfoSignalAt()`, beside `laneValueAt()`; `secondsAt()`, which the
  view data had, gives the seconds from bar 1 for an LFO in time. The build check
  allows both. A place in the wave is the sum from beat 0 of the speed times the beats
  or seconds that pass, stepped at each column's edge, each point of a rate's lane, and
  where a rate moves smoothly (a curved segment, an LFO on it) every 1/64 beat, by the
  speed in the middle of each step: exact for a rate that never moves, and in beats for
  straight and held segments; to within the steps otherwise, as for an LFO in time on a
  straight rate segment while the tempo lane moves. *Why:* the ticket asks for the value
  heard when the song plays from bar 1, and with a rate that moves that is the sum, not
  the beat times the rate there, which Play at a later bar starts from (ticket 21's
  limits).
- **What the curve leaves out.** Followers and controller modulations, on the control
  and on its LFOs' depths and rates: one hears the sound, the other the clips' MIDI,
  which the controller node follows with chases and channels the window does not copy.
  Their rows and the shaded range on the faders and sliders stay as they are. LFOs on
  an LFO's depth or rate are in the curve, to 16 deep, as the range band counts them.
- **Several LFOs on one control** make one curve, their sum, the value the control
  takes; each has its own row of settings under the control's row.
- **A wave faster than the pixels.** The curve is worked out at each pixel column's
  edge and drawn as a line through them, through the top or the foot a wave turns at
  inside a column. A column a wave crosses more than an eighth of its cycle in is drawn
  instead as a fainter band from the least to the most the curve reaches in it, the
  whole swing once a column holds a cycle. *Why:* a line through samples of a fast wave
  draws a false slow one; the band says how far it swings, and zoomed in it turns back
  into a line.
- **The curve follows the hand.** It is drawn from the view data as the lines sent will
  leave it: a slider dragged or typed into, a wave or a unit chosen, and a point of a
  lane dragged, the tempo lane's included. `NumberField` now keeps a typed word that is
  no number, such as `1/2.`, so the length shows what was typed until it is read back.
- **The curve's scale** is the row's, the lane's line's; a curve beyond it, as a depth's
  own may be, is held at the row's edge.
