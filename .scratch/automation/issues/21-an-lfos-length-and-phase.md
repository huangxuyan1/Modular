# 21: An LFO's length in beats or in milliseconds, and its phase

**What to build:** an LFO whose speed is said as a length, in beats or in time, and whose
wave can start anywhere in its cycle, in the node, its commands and its saved form. The
window follows in ticket 22, the LFO's curve and settings (not in the repository yet).

**Musician.** I set a sway to a dotted half beat and it stays on the beat through a tempo
change. I set another to 350 milliseconds and it keeps its own time. I turn the phase so
the sway starts from the left.

**Blocked by:** none. The draft named 16 (Close the claim); its PR 118 merged on
2026-12-16, and the claim now waits only on the user's tries in the window.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16, after trying ticket 14's rows: "you could go with
like milliseconds. You can also go with like following the current beat. You shouldn't use
like combine these two, like 0.13 of a beat. What does that even mean"; "we're gonna do
with like 1 beat, half of a beat, half of a dotted beat"; "it's kind of up to for the user
to choose. And also, we can adjust the phase." The answers below were put to them as
questions, and they answered "agree".

**Agreed with the user**

- [ ] An LFO follows either the beat or time, and the user chooses which. Nothing shows a
      rate in cycles per beat any more.
- [ ] *In beats* its length is one of 1/8, 1/4, 1/2, 1, 2, 4, 8 and 16 beats, each
      straight, dotted or triplet. A beat is a quarter note, as everywhere.
- [ ] *In time* its length is a number of milliseconds. A tempo change does not alter it.
- [ ] *In time*, the wave at a place in the song is where it would be had the song played
      from bar 1, however playback got there. So Play at bar 9, a seek, every pass of a
      loop and a bounce agree, and the curve ticket 22 draws is the one heard.
- [ ] Its phase moves the wave along its cycle, from 0 up to a whole turn.

**Also**

- [ ] The song bounces to the same bytes at every block size with an LFO in either mode,
      over a tempo lane too, and after save and reopen.
- [ ] A project saved before this ticket opens, shows its LFO's length in the new words
      where one fits, and bounces the bytes it did.
- [ ] Each new setting is one step of undo, a value change that builds no Engine, and is
      printed by `controls` and `view`.

**For this ticket to decide and report** (node and app policy)

- What happens to the rate as a control: today it takes lanes and modulators, in cycles
  per beat. Whether a length chosen from the list sets it, what its units are in time, and
  what a lane on it means in each mode.
- Whether the phase is a control too, so that it takes a lane.
- A rate from an older project, or from a lane, that is none of the list's lengths.
- The commands' spelling, for instance `mod length <track> <control> <modulator> 1/2.`,
  `2/3` or `350ms`.
- How the node learns the time since bar 1 through a tempo lane. The transport's anchor
  carries a beat and a tempo and has room for more; the loop node, which plays the tempo
  lane, can work the seconds out as it does for the bounce's length (`framesToBeat`).

**How other instruments do it.** Steinberg's Retrologue switches its LFO between a speed
in Hz and note values, and its HALion adds dotted and triplet values. Apple's Logic
effects free the rate or tie it to the tempo. (From summaries of their manuals, not the
pages themselves.) None of them showed milliseconds; the user asked for them.

**Proof**

- [ ] Node tests and session tests for each point above, frames worked out by the test.
- [ ] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.
- [ ] Test data is made up.
