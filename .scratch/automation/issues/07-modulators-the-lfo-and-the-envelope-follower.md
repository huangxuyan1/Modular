# 07: Modulators: the LFO and the envelope follower

**What to build:** controls that move by themselves, in time with the beat or with the
track's own playing. See the [spec](../spec.md): "Modulators", "Controls" and
"Commands".

**Musician.** `mod add Keys pan lfo` adds an LFO to Keys' pan at depth 0.
`set Keys pan.mod1.depth 0.5` makes it sway half way to each side once a beat,
`set Keys pan.mod1.rate 0.25` slows it to once every four beats, and
`mod wave Keys pan 1 square` chops it. `mod add Keys volume follower` with a depth in
decibels makes Keys swell with its own playing.

**Blocked by:** 01 (Controls), 02 (Value steps in the kernel).

**Status:** ready-for-agent

**Suggested model:** Opus.

**The nodes**

- [ ] **The LFO** follows the track's transport input (01's helper). Its phase is the
      beat times its rate: at an anchor that starts it following, it takes the beat it is
      given and moves on from there at the rate it reads, so a rate that steps changes the
      speed without a jump in the wave. A passage played from the same beat, by Play, a
      seek or a loop's wrap, moves alike every time.
- [ ] Its waves are sine, triangle, square, rising saw and falling saw, sine by default;
      the wave is a setting. Its rate, in cycles per beat from 1/64 to 16 and held at
      those ends, and its depth are value inputs. Its signal runs from -1 to 1 and its
      output is the signal times its depth. It writes a step at each frame of the grid
      (01), and while stopped it holds its last value.
- [ ] **The envelope follower** hears an audio input. Its signal is the envelope of the
      largest sample magnitude across channels, rising with an attack and falling with a
      release, 10 ms and 150 ms by default, as settings; full scale is 1. Its output is
      its signal, 0 to 1, times its depth, a step at each frame of the grid. It follows
      the transport input too, and starts at rest at each anchor that starts it
      following, so a bounce does not depend on what was played before it.
- [ ] Each has a codec saving its settings, never its output, and refusing malformed
      content.

**Modulators in the DAW**

- [ ] `mod add <track> <control> lfo|follower` adds a modulator to the control, building
      its chain (01) in the same batch if it has none: a structural edit. The node sits
      in the track and its output feeds the control's sum. A new modulator's depth is 0,
      so nothing heard changes. One modulator modulates one control.
- [ ] A modulator is numbered among its control's modulators, as notes are in a clip; how
      the numbers run is this ticket's to document. Its depth and an LFO's rate are
      controls of their own, named `<control>.mod<n>.depth` and `<control>.mod<n>.rate`,
      listed by `controls` and taking `set`, lanes and modulators through the same
      commands as any control.
- [ ] A depth is typed in the modulated control's units, decibels for volume and -1 to 1
      for pan, and may be any finite number; the DAW does any conversion. What the sum
      makes of it is held to the control's range by the node that reads it.
- [ ] `mod remove <track> <control> <modulators>` removes modulators, with anything on
      their own controls. `mod wave <track> <control> <modulator> <wave>` sets an LFO's
      wave; the five waves' spellings are this ticket's.
- [ ] The follower hears its track's instrument output, before the strip, so a follower
      on the track's volume never hears its own result. It is refused, saying why and
      changing nothing, on any control whose wire leads into the instrument: the
      instrument's own controls and the depths and rates of their modulators. Ticket 09
      adds the first such controls and tests the refusal.
- [ ] `controls` lists each control's modulators with their kind and settings. The view
      data gains each modulator with its kind, its settings and its own controls; `view`
      prints them as new records.
- [ ] Depths, rates and waves are value changes, never recompiling. Adding or removing a
      modulator is structural, and the next Engine carries the running nodes over.
- [ ] Each command is one batch, refuses what it cannot do and changes nothing then, and
      is no step of undo when it changes nothing. `help` lists them.

**Proof**

- [ ] Session tests: an LFO's wave on its beats at several tempos, the frames worked out
      by the test; the same through a loop's passes; a rate stepping without a jump; a
      follower on volume; depth in decibels on volume and in pan units on pan; a
      modulator on another modulator's depth and on an LFO's rate; a new modulator
      changing no sample; refusals, undo and redo; save and reopen. All at several block
      sizes, odd and prime among them.
- [ ] Editing while playing: a depth, rate or wave change builds no Engine; a modulator
      added builds one, and untouched tracks play on sample for sample.
- [ ] Node tests: the LFO's waves, phase and rate; the follower's attack, release and rest
      at an anchor; each codec.
- [ ] The fresh-process comparison of `view` covers modulators.
- [ ] Test data is made up.
- [ ] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.

**Shared files.** 01's control table and the `controls` listing, which 06 extends beside
this ticket with lanes: keep the modulators' part of each to its own functions. The
session's dispatch and `help`, the view data, the text views and codec registration.
