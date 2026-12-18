# 25: A slider reads its value to the steps it is dragged in, and a depth takes its unit

**What to build:** a modulator's slider writes the value it shows as precisely as the
steps a drag of it sends, so its digits stop running on as a lane plays, while the value
the project holds and what typing takes stay exact; and a slider takes a number typed with
the unit it reads with, `-6 dB` in a volume's depth, as the faders have since
[ticket 24](24-faders-press-and-typing.md). See the [spec](../spec.md): "The window" and
"Modulators".

**Musician.** A volume LFO's depth follows a lane that bends from -3 to -9 dB. As the song
plays its slider reads `depth -4.7 dB`, `depth -4.8 dB`, not `depth -4.73958 dB`. I
double-click it, type `-6 dB` and press Enter, and the lane is overridden at -6 dB.

**Blocked by:** 24 (The faders move once dragged, and take a value typed), merged.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Given** on 2026-12-18 by the session that runs the automation hand-over, under the
user's go-ahead of that day, written as they left on a flight: "feel free to do what you
feel like is the right thing. asking the user will have no response. it is fine to make
mistakes as i will be reviewing things you've done once im back". Scope as given: round
the number a slider shows while a lane or a modulator moves it, at a precision that suits
each control (decibels to a tenth, a pan in whole steps, 0 to 127 in whole numbers, a rate
to two decimals were the examples), in every slider and fader that follows a lane, the
modulator rows and the mixer strip, and ticket 23's Device tab once it lands; only the
text shown changes. And let a modulator's depth slider take the control's unit.

**Behaviour**

- [ ] A slider nobody drags reads its value to the decimals a drag of it sends, without
      rounding the value to the drag's steps: a volume's depth to a tenth of a decibel, a
      pan's depth to a hundredth, a depth on a 0 to 127 control or a pitch bend in whole
      numbers, a rate or a follower's time to three significant figures; its ends as
      they are. So a pitch bend's depth of 8192 still reads `depth 8192`.
- [ ] So does the value its lane gives at the playhead while the song plays, and a number
      typed while its line waits.
- [ ] The field a double click opens holds the value the project holds, to six
      significant figures, as before, and what is typed goes out as typed.
- [ ] A number typed into a slider may end with the unit the slider reads with, in either
      case, with spaces before it or none: `-6 dB` in a volume's depth, `20 ms` in an
      attack. The line holds the number alone. A fader and a slider drop a unit through
      one function.
- [ ] The faders, which read to a tenth of a decibel and a hundredth of a pan already,
      are unchanged.

**Proof**

- [ ] Tests seen failing first, in `tests/test_daw_gui_modulators.cpp` and
      `tests/test_daw_gui_window.cpp`.
- [ ] `docs/daw-gui.md`, "Modulators", says what a slider reads and what it takes typed.
- [ ] Test data is made up.
