# 06: Lanes and overrides

**What to build:** automation lanes from the command line, and a hand on a control that
overrides its lane. See the [spec](../spec.md): "Lanes", "Override", "Commands" and
"Editing while playing".

**Musician.** `lane add Keys volume` opens a volume lane at the fader's level, and
`point add Keys volume 5 -12` fades Keys from there down to -12 dB at bar 5.
`track volume Keys -3` overrides the lane until `lane enable Keys volume`, and
`controls Keys` shows which lanes are overridden.

**Blocked by:** 01 (Controls), 02 (Value steps in the kernel).

**Status:** done

**Suggested model:** Opus.

**The lane node**

- [x] A lane is one node in its track, following the track's transport input as clips do
      (01's helper), so the loop, a seek and a tempo change reach it with no extra wiring.
      It holds the points as its setting and writes steps on its value output.
      *`LineNode` (`nodes/include/modular/nodes/LineNode.h`): a `TransportFollower`, the
      points as its setting, `out` a float value output. `addLane` wires it from the
      track's transport input boundary. `line_node_tests`: "a seek into a ramp...", "every
      pass of a loop steps alike...", "a tempo change moves the points...". Below the DAW
      library it is a "line": the spec keeps the word lane above the nodes.*
- [x] Points are in beats, each with a value and the shape of the segment that leaves it:
      straight by default, held, or one curve with a tension from -1 to 1, 0 being the
      straight line. The curve's formula is this ticket's to choose and document in
      `docs/node-io.md`. The tempo lane (08) plays the same shapes and the window (10, 14)
      draws them, so write them to be shared.
      *`nodes/include/modular/nodes/Line.h`, header-only and including nothing of the
      timeline nodes: `LinePoint`, `LineShape`, `curveShare`, `segmentValue`,
      `lineValueAt`, `checkLine`. The formula is under "Decided here" and in
      `docs/node-io.md`, "The line node". The view data's `laneValueAt` uses it for the
      window. `line_node_tests`: "a curve's tension bends the segment by its formula...".*
- [x] A lane holds at least one point. Before its first point it holds the first point's
      value; after its last, the last one's.
      *`checkLine` refuses no point; `point remove` naming every point is refused.
      `line_node_tests`: "a line holds its first point's value before it...", "checkLine
      refuses what makes no line".*
- [x] Every point's value is a step on its own beat's frame. Between two points a straight
      or curved segment adds a step at each frame of the grid (01), counted from the
      anchor that started the node following; a held segment adds none. A play and a
      bounce from the same start step alike, as does every pass of a loop, whatever the
      block size.
      *`line_node_tests`, each at block sizes 1, 7, 64, 97, 509 and 512, the frames worked
      out by the test from the tempo: "every point's value is a step on its own beat's
      frame...", "a straight segment steps on the grid...", "a curved segment...", "a seek
      into a ramp...", "every pass of a loop...". `daw_lanes_tests`: "a song with lanes
      played from its start is heard as it bounces, sample for sample".*
- [x] Editing points is a value change and never recompiles: the lane is set between two
      blocks and finds its value again at its next block.
      *`setLanePoints` is one `changeSetting`. `daw_lanes_tests`: "while playing, a lane
      added builds one Engine..." counts Engines across `point shape`, `point add`,
      `point remove`, `set` and `lane enable`. `line_node_tests`: "points set between two
      blocks are found again at the next block, from the same anchor".*
- [x] A codec saves the points and their shapes, never the steps, and refuses malformed
      content.
      *`modular.line/1` in `lineCodecs()`, registered in `ProjectFile.cpp`.
      `line_node_tests`: "the line node saves its floor and its points as drawn...", "the
      line codec refuses malformed content and changes nothing" (19 refusals), "the line
      node saves only through lineCodecs". `docs/graph-persistence.md`, "Line
      representation".*

**Lanes in the DAW**

- [x] `lane add <track> <control>` adds a lane, building the control's chain (01) in the
      same batch if it has none: a structural edit. A new lane has one point at bar 1
      holding the control's hand-set value, and its select switches to it, so nothing
      heard changes. `lane remove <track> <control>` switches the select back to the
      hand-set value; removing the last lane leaves the chain.
      *`addLane` and `removeLane` in `apps/daw/Lanes.cpp`. `daw_lanes_tests`: "lane add
      opens a lane on any control at its hand-set value, and no sample changes" (volume
      at -4.5 dB and at `-inf`, pan, mute, at five block sizes), "lane remove gives the
      control its hand-set value back and leaves the chain".*
- [x] `points <lane>` lists the lane's points by number. `point add <lane> <position>
      <value> [straight|hold|curve [tension]]` adds one; `point move <lane> <points>
      <position> [value]` moves them together, as `note move` does; `point shape <lane>
      <points> straight|hold|curve [tension]` sets the segments leaving them;
      `point remove <lane> <points>` removes them, and the last one stays. Here `<lane>`
      is `<track> <control>`; 08 adds `tempo`.
      *`apps/daw/LaneCommands.cpp`; one function, `laneTarget`, reads `<track>
      <control>`, where 08 adds `tempo`. Positions are typed and printed through the
      time signatures (03). `daw_lanes_tests`: "point add, move, shape and remove edit
      the lane's points by number", "points are typed and printed in bars through the
      time signatures, and a signature moves no point".*
- [x] A flag control's lane has points that are `on` or `off` and only held segments; a
      straight or curved segment is refused for it. A volume lane is drawn in decibels,
      so a ramp is straight in decibels; a point may be `-inf`, which counts as -96 dB
      inside a segment and is silence at the point itself.
      *`daw_lanes_tests`: "a flag's lane takes on and off and only held segments", "a
      straight segment of a volume lane steps in decibels on the grid...", "a volume
      lane's point at -inf is silence on its own frame and counts as -96 dB inside a
      ramp"; the last two match, sample for sample, the same levels set between blocks of
      the grid's size.*
- [x] Every control the table lists takes a lane the same way; nothing knows a control by
      kind beyond the table.
      *`daw_lanes_tests`: "every control the table lists takes a lane and its points
      through the same commands" loops over `controlTable()`, choosing values from the
      row alone. `laneFloor` reads the row's range.*
- [x] Each command is one batch, refuses what it cannot do and changes nothing then, and
      is no step of undo when it changes nothing. `help` lists them.
      *`daw_lanes_tests`: "the lane and point commands refuse what they cannot do and
      change nothing" (40 refusals, each against a snapshot), "each lane and point
      command is one step of undo and redo, and one that changes nothing is none", "help
      lists the lane and point commands". `daw_tests`' help case runs every help line's
      command.*

**Override**

- [x] Moving a control by hand (`set`, `track volume`, `track pan`, `track mute`) sets
      its value source and the select's switch in one batch, a value change, and so
      overrides its lane: the lane is off until re-enabled. Play does not re-enable.
      *Ticket 01's `setControl` already switched the select to the hand-set value; this
      ticket gives the switch its meaning. `daw_lanes_tests`: "moving a control by hand
      overrides its lane until it is enabled again" (all four commands), "Play does not
      enable an overridden lane again".*
- [x] `lane enable <track> <control>` re-enables one lane; `lane enable all` re-enables
      every overridden lane (08 adds the tempo lane to it).
      *`enableLane`, `enableAllLanes` (walks `controlsOf`, so controls 07 lists there are
      covered). Same test.*
- [x] An override is saved and undone like any edit. With every annotation stripped the
      bounce is the same, overrides included.
      *`daw_lanes_tests`: "lanes and an override survive save and reopen, and play the
      same with every annotation stripped"; the undo case includes `set` and
      `track pan` over a lane.*

**Views**

- [x] `controls` shows each control's lane: none, on or overridden, with its count of
      points. The view data gains each lane's points, their shapes and whether it is
      overridden; `view` prints them as new records. `mixer` prints hand-set values.
      *`laneText` and `pointsView` in `Views.cpp`; `LaneView`, `LanePointView` and
      `laneValueAt` in `ViewData.h`; `lane` and `point` records after each control.
      `daw_lanes_tests`: "view prints each lane and its points as new records...", and
      the override case checks `mixer`.*

**Proof**

- [x] Session tests: a point's step heard from its beat's frame, the frame worked out by
      the test from the tempo, not by the code under test; a straight segment stepping on
      the grid; held and curved segments; flag lanes and volume lanes, `-inf` included;
      adding a lane changing no sample; each command's refusals, undo and redo; save and
      reopen. All at several block sizes, odd and prime among them.
      *`tests/test_daw_lanes.cpp`, 21 cases, at block sizes 17, 64, 97, 509 and 512.*
- [x] Override: moving a control overrides its lane, re-enabling plays it again, Play
      does not re-enable, and an override survives save and reopen.
      *The three override cases above.*
- [x] Editing while playing: a point edit builds no Engine; a lane added builds one, and
      untouched tracks play on sample for sample.
      *`daw_lanes_tests`: "while playing, a lane added builds one Engine and changes no
      sample, and a point edit builds none and is heard from its beat".*
- [x] The older-project fixture (01) gains a chain at its first lane, bounces the same
      bytes until a point changes, and saves its own bytes again after `undo`.
      *`daw_lanes_tests`: "the project saved before automation gains a chain at its first
      lane...".*
- [x] Node tests: the lane's steps on the grid, each shape and the codec.
      *`tests/test_line_node.cpp`, 17 cases; target `line_node_tests`.*
- [x] The fresh-process comparison of `view` covers lanes and overrides.
      *`daw_cli_tests`: "the view data a script prints is printed again, byte for byte, by
      a fresh daw_cli..." now adds three lanes and an override, and checks their
      records.*
- [x] `docs/daw.md`, `docs/node-io.md` and `docs/graph-persistence.md` follow.
      *`daw.md`: the command table, Controls, a new Lanes section with Override, View
      data, Editing while playing. `node-io.md`: "The line node". `graph-persistence.md`:
      "Line representation". `docs/windows.md` lists the two new test targets.*

**Shared files.** 01's control table and the `controls` listing, which 07 extends beside
this ticket with modulators: keep the lane's part of each to its own functions. The
mixer's commands (the override). The position parser's callers (03). The session's
dispatch and `help`, the view data, the text views and codec registration.

## Decided here

The ticket and the spec left these to this ticket, or did not say.

- **Names below the DAW.** The spec spells lane, control and override only in the DAW
  library and above, so the node is the *line node* and its header `LineNode.h`; the
  shared shapes are in `Line.h`. The codec is `modular.line/1`.
- **The curve.** `share(x) = (1 - e^(-k x)) / (1 - e^(-k))` with `k = 6 · tension`, and
  `x` for a tension of 0. A positive tension moves fast first, a negative one slowly
  first; `t` and `-t` mirror each other about the middle; at the middle a tension of 1
  gives about 0.95. Chosen because it is symmetric under a sign change, exact at both
  ends, and exponential, as a fade is heard.
- **A curve typed with no tension** takes 0.5, since 0 would be the straight line.
- **The floor is a setting of the line node**, saved and printed in the view data: -96 dB
  for a volume lane and the bottom of the range for any other, which no other control's
  points reach. The node needs it to play a ramp to `-inf`, and the window needs it to
  draw one (`laneValueAt`).
- **Several points may share a beat.** The last on a frame holds, and its segment leaves
  from there, so a vertical jump is two points on one beat. `point add` puts a new point
  after those on its beat; `point move` puts moved points after the unmoved ones on a
  beat they share.
- **`point move` with a value**, as `note move` keeps its notes' intervals: each other
  point keeps its distance from the first in the control's units; a distance in decibels
  counts `-inf` as the floor, and a point at `-inf` stays there; a flag's points equal to
  the first stay equal and the others stay different. A value past the range is refused.
- **`point remove` naming every point is refused**, rather than keeping one of them.
- **`lane enable` on a lane already on** replies as for one it enabled and records
  nothing. `lane enable all` with nothing overridden says `no lane is overridden`.
- **A lane is read strictly**: the select's second input unwired is no lane, and fed by
  one line node that feeds nothing else is the lane; anything else makes the control one
  the DAW cannot read, so `lane remove` never takes another tool's wire with it. A switch
  left on the unwired second input, as ticket 01's test leaves one, still reads as no
  lane, and a hand moving the control puts the switch back.
- **Stopped, or before Play**, the line node holds the line's value at the beat its
  follower stands at.
- **A tempo anchor between grid frames**, a `tempo` typed while playing, re-reads a ramp
  there under the new tempo, a step off the grid. Tempo steps made on the grid (08) land
  on grid frames, so a tempo lane makes none.

## Delivery record

**Built.** Branch `claude/auto-06-lanes-33ba54`, from `origin/main` at `d6715b9`
(tickets 01 and 02), with `origin/main` at `90621a5` (tickets 03 and 04) merged in.
After the merge the lane and point commands read and print positions through
`barsOf(project)` and `points` through `barsOf(view)`, as 03 asks of every caller.

- *Nodes.* `Line.h` and `LineNode.h` are new; `lineCodecs()` in
  `PrimitivePersistence.h/.cpp`, placed before `valueCodecs()`.
- *DAW library.* `Lanes.h/.cpp` and `LaneCommands.h/.cpp` are new. Added lines only in
  `Session.cpp` (an include, nine help lines, three dispatch lines), `ProjectFile.cpp`
  (the codec registration) and `CMakeLists.txt`. `Controls.h` gains `Control::lane`;
  `readChain` calls `readLane`. `ViewData.h/.cpp` gain the lane's types, records and
  `laneValueAt`; `Views.h/.cpp` gain `laneText` and `pointsView`, and `controlsView`
  prints the lane where it printed `lane none`.
- *Tests.* `tests/test_line_node.cpp` and `tests/test_daw_lanes.cpp` are new;
  `tests/test_daw_cli.cpp`'s fresh-process case grows by eight script lines and three
  checks.

**Red and green.** The line node was written before its tests, and its tests then
passed but for one expectation of an odd frame the test itself had wrong. The session
tests were written before `Lanes.cpp` and `LaneCommands.cpp`, and first run with them in
place, all passing; no red run of them was seen. To show they hold the claim, the line
node was made block-latched (no step inside a block) on the final tree: 9 of the 17 node
cases and 9 of the 20 session cases then failed, every one that checks a step's frame, a
ramp or a block size; the node was restored and both suites passed again. That run was
before the merge of 03 and 04, which added the signature case.

**Checks.** On the final tree, `scripts/build_windows.ps1` in Debug, every target and
every test, the `desktop` ones included: 31 of 31 before the merge of 03 and 04, and 33
of 33 after it. Also passing: `check_docs.py`,
`git diff --check`, `check_line_length.py origin/main HEAD` and
`check_public_content.py`.

**Not run here.** The `web` build, which CI's `web` job runs; Release. Nothing was
listened to: the proof is in samples compared.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD` at `57f504d`, Standards
and Spec in parallel sub-agents.

*Standards.* No breach of a documented rule: no DAW word in a `nodes/` identifier, a lane
found by node and wires, refusals as `invalid_argument`, a `process()` that cannot
throw, made-up test data. Fixed:
- `parseTension` ignored `from_chars`'s error, so `1e999` was taken as 0. It is refused.
- The line node cast a point's frame to an integer without a bound; a beat far enough
  off was undefined. Such a point is now never reached, and a test plays one.
- The codec wrote `LineShape`'s enumerator order; the values are pinned.
- The view data's point shape was a string; it is `LanePointView::Shape`, as
  `ProblemView::Kind` is, with `shapeWord` writing the word.

Declined, as judgement calls:
- Duplicated helpers (`expect`, the number-list parser beside `parseNoteNumbers`,
  `pickStep`, the control lookup by name): the ticket keeps the lane's code in its own
  files while 07 edits the same ones; a later ticket may gather them.
- `Lane` beside `LaneView` repeats three fields, as `Control` and `ControlView` do: one
  is read from the graph, the other drawn.
- `laneValueAt` has no caller but tests yet; the ticket asks for the shapes to be
  written for the window (10, 14), which draws a lane from the view data alone.

*Spec.* Everything checked matches. Fixed: `track volume` over a lane had no test, and a
play and a bounce were compared at the node only; both are now session tests. A line
node feeding more than its select now makes the control unreadable. Reported, for the
user:
- **Not asked for:** the lane's `floor` in the view data and `view`, and `laneValueAt`
  (both under "Decided here").
- **A tempo typed during a ramp** steps the ramp on the anchor's frame, off the grid
  ("Decided here").
- **Readings to confirm:** `lane enable` on a lane already on succeeds without a step of
  undo; `point remove` of every point refuses the whole command.
