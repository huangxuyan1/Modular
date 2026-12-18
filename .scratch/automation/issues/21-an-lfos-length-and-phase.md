# 21: An LFO's length in beats or in milliseconds, and its phase

**What to build:** an LFO whose speed is said as a length, in beats or in time, and whose
wave can start anywhere in its cycle, in the node, its commands and its saved form. The
window follows in ticket 22, the LFO's curve and settings (not in the repository yet).

**Musician.** I set a sway to a dotted half beat and it stays on the beat through a tempo
change. I set another to 350 milliseconds and it keeps its own time. I turn the phase so
the sway starts from the left.

**Blocked by:** none. The draft named 16 (Close the claim); its PR 118 merged on
2026-12-16, and the claim now waits only on the user's tries in the window.

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16, after trying ticket 14's rows: "you could go with
like milliseconds. You can also go with like following the current beat. You shouldn't use
like combine these two, like 0.13 of a beat. What does that even mean"; "we're gonna do
with like 1 beat, half of a beat, half of a dotted beat"; "it's kind of up to for the user
to choose. And also, we can adjust the phase." The answers below were put to them as
questions, and they answered "agree".

**Agreed with the user**

- [x] An LFO follows either the beat or time, and the user chooses which. Nothing shows a
      rate in cycles per beat any more.
- [x] *In beats* its length is one of 1/8, 1/4, 1/2, 1, 2, 4, 8 and 16 beats, each
      straight, dotted or triplet. A beat is a quarter note, as everywhere.
- [x] *In time* its length is a number of milliseconds. A tempo change does not alter it.
- [x] *In time*, the wave at a place in the song is where it would be had the song played
      from bar 1, however playback got there. So Play at bar 9, a seek, every pass of a
      loop and a bounce agree, and the curve ticket 22 draws is the one heard.
      *Open:* while the rate is constant and the tempo is not set by hand during
      playback (see the limits below); the curve's formula is in `docs/node-io.md`.
- [x] Its phase moves the wave along its cycle, from 0 up to a whole turn.

**Also**

- [x] The song bounces to the same bytes at every block size with an LFO in either mode,
      over a tempo lane too, and after save and reopen.
- [x] A project saved before this ticket opens, shows its LFO's length in the new words
      where one fits, and bounces the bytes it did.
- [x] Each new setting is one step of undo, a value change that builds no Engine, and is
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

**Decided by this ticket** (2026-12-18, with the user away; each is theirs to overturn)

- **The rate stays a control, and counts cycles in each length.** `<control>.mod<n>.rate`
  keeps its name, range (1/64 to 16) and resting value (1), and its units become `per
  length`. The length is a setting of the LFO node, as its wave is, so choosing a length
  does not set the rate. In beats the speed is the rate over the length in cycles per
  beat; in time, the rate times 1000 over the milliseconds in cycles per second. A lane or
  a modulator on the rate speeds the LFO up or slows it down by that factor, alike in both
  units, so a lane holds across a switch between them and nothing is read again in new
  units. *Why:* a rate in cycles per beat is exactly a rate in cycles a length of one beat,
  so every LFO saved before opens one beat long with its own rate and bounces the same
  bytes with no old reading kept in the node; and a factor never changes meaning between
  beats and time, where a rate in each unit's own terms would make a lane wrong after a
  switch. *Cost:* the rate is a second knob beside the length; `controls` shows it as
  `1 per length`.
- **The phase is a setting, not a control.** 0 to 360 degrees, `mod phase`; no lane. *Why:*
  the user asked to adjust it, not move it; a phase that moves is a change of speed,
  which the rate already gives, and ticket 22's curve stays a function of settings.
- **A rate off the list.** An old project's LFO opens one beat long, always on the list,
  and its old rate stays its rate, so `controls` shows `length 1 beat` and `rate 0.25 per
  length`. A rate from a lane is a factor, never a length. A length in beats off the list
  can only come from a file written elsewhere; it prints as its number of beats. *Why
  not turn a rate that fits, 0.25, into its length, 4 beats, when the project opens:*
  the file would then save other bytes than it opened with, which the older-project
  fixtures forbid, and the turn is exact to the bit only for straight and triplet
  lengths (a dotted length's rate is no exact float). The review read the ticket's "where
  one fits" as asking for it; this is the place to overturn.
- **Spelling.** `mod length <track> <control> <modulator> <length>`: in beats `1/8`,
  `1/4`, `1/2`, `1`, `2`, `4`, `8`, `16`, then `.` for dotted (`1/2.`) or `t` for triplet
  (`1/2t`); in time a plain decimal and `ms` (`350ms`), 10 to 60000. The unit of the
  word switches the LFO between the beat and time. `mod phase <track> <control>
  <modulator> <degrees>`, a plain decimal 0 to 360. Replies and `controls`: `length 1/2.
  beat`, `length 2 beats`, `length 350 ms`, `phase 270 degrees`.
- **The time since bar 1.** The transport anchor gains a fourth field, `seconds`, filling
  its 32 bytes (ADR-0006 records it): the timeline's time at the anchor. The timer says
  it (beat times frames per beat over the sample rate on a play-from, counted on by
  frames otherwise); the loop node says it through its tempo line wherever the line
  plays or the node counts a time of its own (`framesToBeat` over the sample rate, its
  walk charted between blocks every 1024 steps so a seek takes at most that many while
  playing, and the wrap's time cached); a follower counts on from a starting anchor by
  frames (`secondsAt`), so tempo anchors leave it alone. Play at bar 9, a seek and every
  pass of a loop thus start an LFO in milliseconds where the song from bar 1 has it, to
  within a frame and the tempo grid's rounding. *Limits:* with a lane or a modulator on
  the rate, Play starts the wave at the time times the rate there, as an LFO in beats
  always has, not at the sum of the rates since bar 1; and a tempo set by hand while
  playing changes the song from bar 1 without moving the LFO until the next Play.
- **Smaller choices.** A length change while playing keeps the place in the wave and
  changes the speed, as a rate step does; a phase change moves the wave at once. The
  node takes 1/16 to 64 beats and 10 to 60000 ms; the list falls inside. An LFO one beat long at
  phase 0 saves `modular.lfo/1`, the old bytes; any other `modular.lfo/2`. The window
  is unchanged: its rate slider reads `rate 1 per length`, and length and phase are set
  only by typing `mod length` and `mod phase` in its console until ticket 22.

**How other instruments do it.** Steinberg's Retrologue switches its LFO between a speed
in Hz and note values, and its HALion adds dotted and triplet values. Apple's Logic
effects free the rate or tie it to the tempo. (From summaries of their manuals, not the
pages themselves.) None of them showed milliseconds; the user asked for them.

**Proof**

- [x] Node tests and session tests for each point above, frames worked out by the test.
- [x] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.
- [x] Test data is made up.

## Delivery record

**2026-12-18 — built**, on branch `claude/auto-21-lfo-length-f1bb35` from `origin/main`
at `ab4d9b3`, with the user away; the hub session picked the ticket under their go-ahead.

- *The older project.* Before any source changed, `daw_cli` built at `ab4d9b3` made
  `tests/fixtures/before-lfo-length/` from a made-up script: four LFOs, one with a lane
  on its rate and one on another's rate, under a tempo lane. Run twice, it wrote the same
  bytes. The session opens it, shows each LFO one beat long, bounces those bytes and
  saves those bytes again.
- *Red, then green.* The node tests of the length, the time and the phase did not compile
  against the old node; they pass. The DAW's tests failed first on the wording alone, and
  every bounce in them still matched. A line switched off before it sent a tempo of its
  own, found by the review, failed first with the old pass-through condition and passes
  with the fix.
- *Checks*, on Windows with `scripts/build_windows.ps1` (Debug, every target built):
  `ctest -LE desktop`, 37 of 37 passed, and `ctest -L desktop`, 2 of 2. Also
  `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
  `git diff --check`. Not run here: the `web` build, which CI runs; no test target was
  added, so its link options are unchanged.
- *By hand.* Nobody has tried it in the window; ticket 22 brings it there.

**2026-12-18 — the web job.** CI's `web` job failed to compile: clang refuses a nested
struct's member defaults in its enclosing class's own declarations, as
`Length length = {}` in `LfoNode`'s constructor. `LfoLength` now sits beside the LFO
and `LfoNode::Length` names it. emsdk 6.0.13's `em++`, the version CI pins, reproduced
the error and then compiled every source this branch changes and every DAW source.
`origin/main` was merged (PR 122). Native Debug, every target: `ctest -LE desktop` 37 of
37. The `web` preset built every target here; its tests ran 21 of 33 passing, and every
failure, in `authoring_tests` and the older-fixture tests as in this ticket's, is an
open or save of a project whose linked soundfont is not found: a Windows host's paths
under Node's raw file system, which CI's Linux host does not have.

## Review

**2026-12-18, `/code-review`** over `origin/main...HEAD`, Standards and Spec in parallel
sub-agents.

*Standards.* Fixed: ADR-0006 said the anchor used well under its 32 bytes, and now
records the fourth field; a seek through a long tempo ramp walked the line from beat 0
on the audio thread, and now resumes a walk charted between blocks, at most 1024 steps;
a line switched off before it sent a tempo of its own let the timer's time through
again; a second decimal reader, a second length text, a twice-written loop over the
list, three setters of one shape, the units' words spelled in four places, a flag
argument in the codec, and three unclear names. Declined: an `LfoNode::Length` in the
view data, which the window may not name (ADR-0009's source check).

*Spec.* Fixed: Play, a seek and a loop over a tempo lane had node tests only, and now
have a session test; a stale example in `Views.h`; the off-list word documented as one
`mod length` refuses. Recorded rather than changed: "where one fits" (see the decisions);
an LFO in milliseconds agrees with bar 1 only while its rate is constant and the tempo
is not set by hand while playing; the ms range at rate 16 runs past the 1 ms grid and
aliases, the user's choice to make. Left for ticket 22, so this branch stays out of the
files other sessions are changing in the window: the comment in
`apps/daw_gui/ModulatorEdits.h` and two window unit tests that feed `per beat` to pure
functions. `.scratch/automation/spec.md` keeps ticket 07's rate in cycles per beat as the
claim's agreed history.
