# 08: The tempo lane

**What to build:** a song that speeds up and slows down, from the command line. See the
[spec](../spec.md): "Tempo and time signature", "Override" and "Commands", and
[ADR-0012](../../../docs/adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md).

**Musician.** `lane add tempo` opens a tempo lane at the song's tempo of 120.
`point add tempo 9 120` and `point add tempo 17 90` slow the song from bar 9 to bar 17,
and every note stays on its beat. `tempo 100` overrides the lane until
`lane enable tempo`.

**Blocked by:** 06 (Lanes and overrides), for the point shapes and the lane and point
commands.

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] The tempo points sit in the loop node, which knows the beat heard; the timer keeps
      the hand-set tempo and the time signatures (spec, S1). A tempo point holds beats per
      minute, from 1 to 1000, and a segment shape, as a lane's point does, with 06's
      shapes and formula.
- [x] The loop node plays the tempo lane as tempo steps, each one an ordinary tempo
      anchor: every point on its own beat's frame, and a straight or curved segment on the
      grid (01), counted from the anchor that started the node following. There is no
      slope on the anchor and no change to the nodes that follow the beat. With no tempo
      lane and the loop off, it passes every anchor unchanged, as today.
- [x] A loop over a tempo change plays every pass at the tempo the lane gives there. A
      seek lands at the lane's tempo.
- [x] `lane add tempo`, `lane remove tempo`, `points tempo` and the four `point` commands
      on `tempo` work as on a control's lane. A new tempo lane starts at the hand-set
      tempo, so nothing heard changes.
- [x] `tempo <bpm>` sets the hand-set tempo and, with a tempo lane present, overrides it,
      as a hand-moved control does, until `lane enable tempo` or `lane enable all`. Play
      does not re-enable it. `tempo` with no number keeps printing as today.
- [x] A project whose transport is a bare timer gets the transport supernode at its first
      tempo-lane command, in that batch, as at its first `loop`.
- [x] Seconds follow the tempo lane: the views' seconds and the bounce's length are
      worked out by the same steps the transport plays.
- [x] Tempo points and the override are value changes, set between two blocks and never
      recompiling; the transport finds its value again at its next block.
- [x] The view data carries the tempo lane's points, their shapes and whether it is
      overridden, on the transport; `view` prints them as new records.
- [x] The loop node's codec gains a version for the tempo lane and its override.
      `modular.loop/1` opens with no tempo lane, and malformed content is refused.

**Proof**

- [x] Session tests: a tempo ramp landing each note on the frame the steps put it, worked
      out by the test, at several block sizes, odd and prime among them; held and curved
      segments; `tempo` overriding the lane and `lane enable` playing it again; a loop
      over a tempo change playing each pass alike, sample for sample; a seek into a ramp;
      the bounce's length and the views' seconds through the lane; a bare-timer project
      upgraded at its first tempo-lane command and restored by one `undo`; refusals, undo
      and redo; save and reopen.
- [x] Editing while playing: a tempo point edit builds no Engine.
- [x] The older-project fixture (01) opens with no tempo lane and bounces the bytes it
      did.
- [x] Node tests: the loop node's tempo anchors on their frames, its codec's round trip,
      every malformed-content refusal and `/1` opening.
- [x] The fresh-process comparison of `view` covers the tempo lane.
- [x] `docs/daw.md`, `docs/node-io.md`, `docs/graph-persistence.md` and ADR-0006's
      consequences (tempo steps as anchors) follow.

**Shared files.** The timeline nodes' header, where 03 and 04 changed the timer and the
clip before this ticket. The lane and point commands (06), the transport's helpers, the
bounce, the view data and the text views.

## Decided here

The ticket and the spec left these to this ticket, or did not say.

- **Names below the DAW.** The loop node holds a *tempo line* and its *switch*
  (`tempoLine`, `tempoLineOn`); the words lane and override are spelled in the DAW only.
  `TempoSteps` and `framesToBeats` in `TimelineNodes.h` work the steps out for the loop
  node and for the app's seconds alike.
- **A point's step anchors at the point's beat exactly**, on its rounded frame, so a note
  on that beat lands on that frame and the sub-frame remainder is dropped there. A grid
  step anchors at the beat its frame falls on. A point wins a frame it shares with the
  grid.
- **A segment between two equal tempos steps only on its points**, as a held one does:
  `point add tempo 9 120` on a lane at 120 sends nothing before bar 9, so those bars are
  the hand-set tempo's to the sample.
- **The node takes any finite, positive tempo**, as the timer does; the commands keep to
  1–1000. A walk of the steps (`framesToBeats`) stops at a step that does not move the
  beat and past 2^30 frames, so a file holding a tempo too slow for a frame to count
  cannot hang the views or the bounce.
- **An edit while playing** (points, the lane added or removed, the override) sends a
  tempo anchor on the next block's first frame, after the timer's anchors there, only
  when the tempo at the beat heard changed or a step the edit made would fall before
  that frame. So `tempo 90` with a lane on sends the timer's anchor alone, and a point
  added ahead sends nothing until it is reached.
- **Adding or removing the tempo lane is a value change**, not a structural edit: by
  the user's S1 the lane is a setting of the loop node, which is already there. Only the
  upgrade of a bare timer at `lane add tempo` builds an Engine. The spec's "Editing while
  playing" calls adding a lane structural; this reads it as meaning a lane node.
- **The word `tempo` always names the tempo lane** in the lane and point commands, so a
  track named `tempo` is named there by its number or its id.
- **`tempo <bpm>` overrides even when the tempo equals the hand-set one**, as `set` to the
  value a control holds still overrides its lane. `tempo` alone, `status` and the
  `tempo` record of `view` print the hand-set tempo.
- **Replies and views.** "added a lane to the tempo", "the tempo lane on", a value as
  `120 bpm`; `view` prints `tempo-lane state on|overridden` after the time signatures,
  and its points indented by two spaces, with no floor, which a tempo never needs.
- **Seconds at 48 kHz.** `secondsAt` and the bounce's length walk the steps at the
  bounce's rate. Play at another rate steps on its own grid, about a millisecond, so a
  printed second can differ from what such a device plays by less than a millisecond.
- **After the node has sent a tempo of its own**, the timer's stop and place anchors go
  out at the beat heard and at the node's tempo, so a track that joins late follows the
  tempo heard.
- **A pass lasts at least one frame after its wrap** whatever tempo anchors fall in it,
  where before a timer's tempo anchor on the wrap's frame could let a second wrap fall
  on the same frame. No loop without a tempo line changes otherwise.

## Delivery record

**Built.** Branch `claude/auto-08-tempo-lane-74bdc5`, from `origin/main` at `a52a02f`
(tickets 01–07).

- *Nodes.* `TimelineNodes.h` includes `Line.h` and gains `TempoSteps`,
  `framesToBeats`/`framesToBeat` and the loop node's tempo line; `PrimitivePersistence.cpp`
  gains `modular.loop/2`, and the line node's and the loop node's codecs share their
  point reading and writing.
- *DAW library.* `TempoLane.h/.cpp` are new. `LaneCommands.h/.cpp` name the tempo lane by
  the word `tempo`. Added lines in `Session.cpp` (an include, three help lines, the
  override in `tempo`; `parseTempo` reads its range from `tempoKind`), `ViewData.h/.cpp`
  (`TransportView::tempoLane`, `secondsAt`, the `tempo-lane` records), `Views.cpp`
  (`arrangement`'s seconds), `Bounce.cpp` (the song's length) and `CMakeLists.txt`.
- *Tests.* `tests/test_daw_tempo_lane.cpp` is new (18 cases); `tests/test_nodes.cpp` gains
  11 tempo-line cases and `tests/test_timeline_persistence.cpp` 4 codec cases;
  `tests/test_daw_cli.cpp`'s fresh-process case grows by four script lines and a check.
- *Docs.* `docs/daw.md` ("The tempo lane" and the places it touches), `docs/node-io.md`,
  `docs/graph-persistence.md`, `docs/windows.md` and ADR-0006's consequences.

**Red and green.** The loop node was written before its tests, which then passed at
once. To show they hold, the node was changed three ways: a wrap at the tempo in force
rather than the line's, the grid winning a frame it shares with a point, and an edit
re-anchoring only on a changed tempo. Only the first failed a test, so two cases were
added (a point on a grid frame, a point added behind the beat heard); with them all three
changes fail, and the restored node passes. The codec's tests ran red (3 of 21 failing)
before the codec, then green. The session tests were first run with the DAW code in
place: 14 of 17 passed, and the three failures were the tests' own log nodes, which
broke the save each command makes; no red run of the session behaviour was seen.

**Checks.** On the final tree, every target built in Debug and the whole suite run
(`ctest --preset windows`): 35 of 36 passed. The one failure is the `desktop` test
`graph_editor_app`, which fails on this machine's narrow remote desktop on plain `main`
too; the other `desktop` test, `graph_editor_gesture`, passed. Also passing:
`check_docs.py`, `git diff --check`, `check_line_length.py origin/main HEAD` and
`check_public_content.py`.

**Not run here.** The `web` build, which CI's `web` job runs; Release. Nothing was
listened to: the proof is in frames and samples compared.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No breach of a documented rule: no DAW word in `nodes/` code, the kernel
and workspace untouched, refusals as `invalid_argument`, nothing thrown from
`process()`, block-size-invariant steps. Fixed:
- A file holding a subnormal tempo made `framesToBeat` loop for ever; the walk now ends
  (above), and a test opens such a line.
- `usageFor` would throw on a usage without `<track> <control>`; it no longer can.
- A step could be clamped into a block of no frames after an edit; an edit now holds the
  line's steps until it is taken, and the clamp is an assertion.
- `arrangement` walked the steps from beat 0 for every clip; it walks them once.
- The point reading and writing the line codec and the loop codec share, one floor
  constant, one refusal for a missing tempo lane, and clearer names (`diverged_`,
  `timer_tempo_`, `LoopNode::framesToBeat`, `setLine`).

Declined, as judgement calls: `TempoSteps` repeats `TransportFollower`'s grid arithmetic,
since `TransportFollower.h` includes `TimelineNodes.h` and not the other way; the tempo
branch (`target.tempo()`) and the word-count prologue in each lane command, kept beside
the control lane's code rather than behind an interface for two kinds; the tempo lane's
view and records beside the control lane's, whose shared files 10 and 13 edit; a
refusal from `checkLine` reading `line:`, as the control lanes' does, which no command
can reach.

*Spec.* Every Behaviour and Proof item is covered. Fixed: a seek into a ramp is now also
a session test through the `seek` command, by the beat heard; the fresh-process `view`
carries the override; `help` says `tempo` overrides a tempo lane; `tempo` while playing
over a lane sends one anchor, not two. Reported for the user under "Decided here": the
tempo lane added or removed as a value change; `tempo` always naming the tempo lane;
seconds at 48 kHz; the node taking any positive tempo; a pass's one frame counted from
its wrap.
