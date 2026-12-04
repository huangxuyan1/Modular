# 13: Mixer strip and commands

**What to build:** volume, pan, mute and solo from the command line. See the [spec](../spec.md): "The
mixer".

**Musician.** `track volume Keys -6` pulls Keys down. `track pan`, `track mute` and
`track solo` do what they say, and `mixer` prints every strip. Solo on one track silences
the others without touching their mute. The bounce uses the mix.

**Blocked by:** 05 (Mixer nodes), 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** ready-for-agent

**Behaviour**

- [ ] A track's strip sits between its instrument and its audio output: gain, pan and
      gate, each fed down a value wire from a value source inside the track. A new track
      is built with it.
- [ ] Solo is in the graph: each track sends its solo flag to one top-level node that says
      whether any track is soloed, whose value comes back into every track's gate. Adding
      and removing tracks keeps that node's inputs in step, as the mix node's are.
- [ ] The four commands and the mixer text view. Volume is typed in decibels from silence
      to +6 dB; pan from full left to full right. The view data carries the four values
      per track.
- [ ] A value change is one batch and does not rebuild the Engine while playing.
- [ ] Commands from one fader gesture can carry a merge key so they undo as one step. How
      a client names the gesture on the command line is this ticket's to spell.
- [ ] A track made before this work has no strip: it plays as it did, the views show the
      defaults, and the first mixer command on it adds the strip in the same batch.
- [ ] The transport status carries each track's meter level and the song's while playing.
- [ ] The Track rule still checks only the transport input and the audio output.

**Proof**

- [ ] Session tests: -6 dB halves the samples; pan, mute and solo by samples; solo leaves
      mute settings alone; the mix survives save and reopen; bounce uses it.
- [ ] A project saved before this work bounces the bytes it did, and gains a strip at its
      first mixer command.
- [ ] A run of volume commands with one merge key is one `undo`.
- [ ] Stripping every annotation still leaves the bounce identical, mix included.
- [ ] `docs/daw.md` follows.
