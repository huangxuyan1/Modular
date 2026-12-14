# 17: A follower's attack and release by command

**What to build:** commands that set an envelope follower's attack and release, which
ticket 07 left as settings no command could reach. See the [spec](../spec.md):
"Modulators", "The envelope follower" and "Commands".

**Musician.** `mod add Keys volume follower` makes Keys duck with its own playing over
10 ms and recover over 150 ms. `mod attack Keys volume 1 2` makes it duck at once, and
`mod release Keys volume 1 800` lets it come back slowly between phrases.

**Blocked by:** 07 (Modulators).

**Builds on it:** 14 (Modulators in the window) draws the two times in the follower's
row.

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-13, answering ticket 07's question: "yes to
attack/release".

**Behaviour**

- [x] `mod attack <track> <control> <modulator> <milliseconds>` sets a follower's
      attack, and `mod release <track> <control> <modulator> <milliseconds>` its
      release. Each replies with what the follower now holds.
- [x] A time is a number of milliseconds from 0 to 10000, as the node takes (0 takes
      the envelope to a sample at once); anything else is refused, saying what it
      takes.
- [x] Each is a value change: taken while playing from the next block, building no
      Engine; one step of undo; no step when the follower already holds that time.
- [x] Refused, changing nothing: a modulator that is an LFO, a modulator the control
      does not have, a control the track does not have or the DAW cannot read.
- [x] `controls` and `view` show the times (07 already prints them); the follower's
      codec saves them (07's `modular.envelope-follower/1`).
- [x] `help` lists both commands.

**Proof**

- [x] Session tests: an attack of 0 ducks a note at once where the default 10 ms
      rises; a long release keeps a follower ducked through a gap between two notes
      where a release of 0 lets the second note start at full level; both the same at
      several block sizes, odd and prime among them; refusals changing nothing; undo
      and redo; a change while playing building no Engine; save and reopen.
- [x] `docs/daw.md` and `docs/node-io.md` follow.
- [x] Test data is made up.

## Decided here (node and app policy)

- **The range** is the node's own, from 0 to 10000 milliseconds (07's
  `EnvelopeFollowerNode::kLongest`), any decimal in it; 0 takes the envelope to each
  sample at once. A time is typed as a plain decimal number of milliseconds, digits
  first and no exponent, so `-1`, `inf`, `nan`, `5ms`, `1e3` and a number too large for
  a double are refused: `mod: attack is from 0 to 10000 ms: 5ms`.
- **Settings, not controls.** The two times stay settings of the follower, as the spec
  calls them, set by command like an LFO's wave: they take no lane and no modulator.
  Controls would give the follower two more value inputs, a new codec version and a
  chain each, for a need no one has named; a later ticket can make them controls if one
  appears.
- **The command's shape** follows `mod wave`: one modulator by its number, and the
  reply says what the follower now holds, `Keys volume.mod1 attack 2 ms`. Refusals: an
  LFO, `mod: Keys pan.mod1 is an lfo, which has no attack`; a modulator the control
  lacks, as `mod wave` says it; a time out of range, above.
- **While playing** the time is a setting changed between blocks, so the envelope moves
  at the new speed from the next block's first frame and no Engine is built.

## Delivery record

**Built.** Branch `claude/auto-17-follower-times`, from `origin/main` at `a52a02f`
(ticket 07 merged as `180d039`). `Modulators.h/.cpp` gain `FollowerTime`,
`followerTimeName` and `setFollowerTime`; `ModulatorCommands.h/.cpp` gain `mod attack`
and `mod release` (`kModUsage` now lists them); `Session.cpp` gains two help lines. The
view data, `controls`, `view` and the codec needed nothing: ticket 07 already carried
the times. Docs: `docs/daw.md` (the command table, Modulators, editing while playing)
and `docs/node-io.md` (Modulator nodes).

**Red and green.** The tests went green on their first run. They are the red side for a
command that reached nothing: an attack of 0 must duck the note at once where the
default 10 ms has come about half way, and a release of 10000 ms must keep the follower
ducked through a beat of silence where 0 lets the next note start at full level; a
command that changed nothing fails both.

**Review.** `/code-review` in one sub-agent over both axes (the diff is small). Fixed: a
time too large for a double, `1e400`, was read as 0 and taken, since the parse did not
check `from_chars`'s error; it now does, and reads plain decimals only, so `1e3` is
refused too. The range's end is printed with `formatNumber`, as the DAW's other ranges
are. Added the proof the review found missing: a control the track does not have, and a
change made while playing heard from the next block (two plays the same up to the
change and apart after it). Declined: the reply prints the time to a thousandth, as
`controls` and every other reply do, while `view` prints it exactly; the library's
`setFollowerTime` keeps its own range check beside the command's, since it refuses a
caller that is not the command; the digits-first parse is the session's pattern and
stays local to its command, as ticket 07's review left `decimal` and `parseTempo`.

**Checks.** `scripts/build_windows.ps1` (Debug, every target, the desktop tests
included): 34 of 35, before the review fixes and after them. The one failure is
`graph_editor_app`, a desktop test that drives the Windows graph editor by clicks; it
fails the same way on this machine built at plain `origin/main` and at `d6715b9`
(ticket 07's record), and hosted CI leaves desktop tests out. Two runs before that
stopped at link errors, `LNK1236` (a corrupt section) in `modular_soundfont.lib`, on a
few targets one time and others the next; rebuilding the object and linking again
cleared them, so they were this machine's, not the code's. `check_docs.py`,
`check_line_length.py`, `check_public_content.py` and `git diff --check` are clean. Not
run here: the `web` build, which CI runs, and Release.
