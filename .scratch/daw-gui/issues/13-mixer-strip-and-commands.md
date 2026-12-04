# 13: Mixer strip and commands

**What to build:** volume, pan, mute and solo from the command line. See the [spec](../spec.md): "The
mixer".

**Musician.** `track volume Keys -6` pulls Keys down. `track pan`, `track mute` and
`track solo` do what they say, and `mixer` prints every strip. Solo on one track silences
the others without touching their mute. The bounce uses the mix.

**Blocked by:** 05 (Mixer nodes), 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** done

**Behaviour**

- [x] A track's strip sits between its instrument and its audio output: gain, pan and
      gate, each fed down a value wire from a value source inside the track. A new track
      is built with it.
- [x] Solo is in the graph: each track sends its solo flag to one top-level node that says
      whether any track is soloed, whose value comes back into every track's gate. Adding
      and removing tracks keeps that node's inputs in step, as the mix node's are.
- [x] The four commands and the mixer text view. Volume is typed in decibels from silence
      to +6 dB; pan from full left to full right. The view data carries the four values
      per track.
- [x] A value change is one batch and does not rebuild the Engine while playing.
      *Open:* it changes no node, wire or port, so nothing recompiles; but while
      playing it still answers `stop before editing` until ticket 09's lock lands.
- [x] Commands from one fader gesture can carry a merge key so they undo as one step. How
      a client names the gesture on the command line is this ticket's to spell.
- [x] A track made before this work has no strip: it plays as it did, the views show the
      defaults, and the first mixer command on it adds the strip in the same batch.
- [x] The transport status carries each track's meter level and the song's while playing.
- [x] The Track rule still checks only the transport input and the audio output.

**Proof**

- [x] Session tests: -6 dB halves the samples; pan, mute and solo by samples; solo leaves
      mute settings alone; the mix survives save and reopen; bounce uses it.
- [x] A project saved before this work bounces the bytes it did, and gains a strip at its
      first mixer command.
- [x] A run of volume commands with one merge key is one `undo`.
- [x] Stripping every annotation still leaves the bounce identical, mix included.
- [x] `docs/daw.md` follows.

## Comments

**2026-12-04 — implemented.** Branch `claude/gui-13-mixer-strip-and-commands-97f23e`, cut
from `origin/main` at `a440f19`. New logic is in `apps/daw/Mixer.h`/`.cpp` and the tests
in `tests/test_daw_mixer.cpp` (`daw_mixer_tests`); the shared files carry small hooks.

Decisions made here, as the ticket delegates them:

- *The strip* inside a track: instrument → volume gain → pan → gate gain → level meter →
  audio out. Value sources (`ConstFloatNode`) feed the volume gain (linear gain, 1 for
  0 dB, 0 for silence), the pan node, and the gate's mute and solo inputs. The gate's
  any-solo input comes from a new `any solo` value input on the track's face; the solo
  source also feeds a new `solo` value output. At its defaults the strip is bit-for-bit
  transparent.
- *The strip is recognized by its chain of wires alone*, read upstream from the audio
  output (`stripOf`); nothing annotates it, so stripping annotations keeps the mix.
- *The solo node* is the one top-level `AnySetNode`. `makeTrack` adds it with the first
  strip and an input per strip; `removeTrack` takes the track's input off it and the
  node itself once it has no wire left, so a project emptied of tracks is three nodes
  again. More than one any-set node at the top level refuses a new strip.
- *Older projects.* A track without a strip plays as before and reads as the defaults.
  The first mixer command on any track gives **every** strip-less track a strip in the
  same batch, not only the named one, so solo reaches every track. A track whose stereo
  output is not fed by one wire is left without (a command naming it says it has no
  strip), so one odd track never blocks the others.
- *Typing.* `track volume <track> <dB>` up to +6, or `-inf`; `track pan <track> <-1..1>`;
  `track mute|solo <track> [on|off]`, `on` by default; `mixer` prints every strip. The
  reply reads back the stored value. Numbers must start with a digit or a minus and a
  digit (no `nan`, `inf`, `+1`).
- *Gestures* are spelled `gesture <key> <command>`: the command's batch carries the key as
  its merge key and is labelled with the command alone. The key is letters, digits,
  `.`, `-`, `_`; any batched command may be carried; `new`, `open`, `save`, `quit`,
  `undo`, `redo` and `gesture` may not.
- *View data.* `TrackView` gains `volume` (dB, -inf for silence), `pan`, `mute`, `solo`;
  `TransportView` gains `level` (the song's) and `levels` (each strip's), set only while
  playing. The serialized form adds `volume … pan … mute on|off solo on|off` to each
  track record, ` level x` to the transport record and `meter track #id level x` records.
- *Meters.* A level is the largest sample magnitude of the last block played. Each
  track's comes from its strip's `LevelMeterNode`; the song's is read from the main
  output's own block rather than from a second meter node before the main output, so
  the top level and every saved project keep their shape. This differs from the spec's
  "one before the main output publishes the song's"; the reading is the same. Playback
  gained one hook, `afterBlock`, run on the loop's thread between blocks, where
  `LevelMeters::take` reads them.
- *While playing* the mixer commands answer `stop before editing`. Setting a node while
  the loop runs it needs ticket 09's lock (a first version allowed it and raced the play
  thread; the review caught it). Ticket 09 lifts this with the rest.
- The ids the views print shift once: a strip adds nodes and ports inside each track
  (clip ids +32) and the solo node adds three ids at the top level after the first
  track. Existing tests and `docs/daw.md` examples were updated; no assertion other than
  ids, the new view fields, the track's face and wire counts, and the project-file
  "no soundfont bytes" check (now a header search, since a project with strips is no
  longer smaller than the test font) changed.

Proof: `daw_mixer_tests` (18 cases): the strip's and the solo node's shape; solo inputs
kept in step; the commands, `mixer` and the view data; refusals changing nothing; -6 dB
halves the samples; pan, mute and solo by samples, solo leaving mute alone; the bounce
using the mix through Save and Open and with every annotation stripped; undo of each
command giving back the view, the saved bytes and the bounce; a value change leaving the
graph's shape alone; a `gesture` run as one undo; a project saved before strips (held in
the test as the bytes the pre-ticket `daw_cli` saved) bouncing the same bytes as the
song made today, gaining strips at its first mixer command and saving after `undo` the
bytes it saved as opened (once ticket 11 moved Save to format version 3, not the old
file's own bytes); a track that cannot take a strip; the refusal while playing; the meter
levels while playing and none stopped; `help`. Red first: the suite ran failing
(`unknown command: mixer`, usage errors) before the session code.

**2026-12-04 — review.** `/code-review` over `git diff origin/main...HEAD`, two separate
reviewers.

- Standards: hard — mixer commands while playing raced the play thread (fixed: refused
  until ticket 09); `ensureStrips` threw on one odd track and blocked every other track
  (fixed: such a track is left without); `joinSolo` repeated the any-set scan (fixed:
  one helper). Fixed also: `known()` asked for the solo node per node; the reply now
  reads back the stored value. Left: the four-way `sub` cascade in `trackMixer` (small,
  one function), `onOff` beside the inline on/off in `mixerView`, the two node-and-port
  pairs `buildStrip` takes, and any top-level `AnySetNode` being taken as the solo node
  (the DAW makes no other).
- Spec: the same race (fixed as above); the song level not from a meter node and the
  strip given to every strip-less track at once (both recorded above as decisions);
  `gesture` carrying any batched command (kept: a gesture is not mixer-specific).

**2026-12-04 — checks.** At the review fixes: `scripts/build_windows.ps1` full suite,
26/26 in Debug and 26/26 in Release, desktop tests included. `check_docs.py`,
`check_line_length.py`, `check_public_content.py` and `git diff --check` pass.

**Left open**

- Mixer commands while playing: refused until ticket 09's lock; ticket 09 then lifts
  them with every other edit, and a value change there must not rebuild the Engine.
- The song's level is read from the main output's block, not from a meter node before
  the main output as the spec words it (see the decision above).
- The session tests' ids change again once ticket 14's transport supernode lands; the
  later of the two merges renumbers.
