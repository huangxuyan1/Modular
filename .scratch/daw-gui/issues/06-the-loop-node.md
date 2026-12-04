# 06: The loop node

**What to build:** a node that sends the timeline round a range. See the [spec](../spec.md): "The loop and
the transport". The user accepted this design as one that "might work".

**App author.** I wire the timer into the loop node and the loop node into clips. With
the loop off, every anchor passes through unchanged. With it on, when the position
reaches the range's end the node sends "play from the range's start" on that exact
frame.

**Blocked by:** None (can start immediately).

**Status:** done

**Behaviour**

- [x] A primitive with one transport input and one transport output. It holds a range in
      beats and whether it is on.
- [x] Off, it passes every anchor through unchanged.
- [x] On, it sends a play-from anchor to the range's start on the exact frame the position
      reaches the range's end, at any tempo, including after a tempo anchor and after a
      seek inside the range.
- [x] A position that starts beyond the range's end plays on without looping.
- [x] It publishes the position that is heard, readable between blocks, since the timer
      counts straight on.
- [x] A range has a smallest length, fixed here so the wrap stays exact when several wraps
      would fall in one block, or so that they cannot.
- [x] A codec saves the range and the on flag.

**Stop and ask**

- [x] If exact wraps cannot be had without a cycle or a kernel change, stop and report to
      the user. Do not swap in another design.

**Proof**

- [x] Timeline node tests: a clip behind the loop node lands its notes on the exact frames
      across several wraps, at several block sizes and tempos, with ranges that need
      rounding.
- [x] Held notes are released at the wrap. No note is sent twice or lost at a wrap, a
      tempo change or a seek.
- [x] With the loop off, a render is byte-identical to the same graph with no loop node.
- [x] `docs/node-io.md` describes the node.

## Comments

**2026-12-04 — implemented.** Branch `claude/gui-06-loop-node-8c5474`, cut from
`origin/main` at `de7eaed`.

- *Where it lives.* `LoopNode` in `nodes/include/modular/nodes/TimelineNodes.h`,
  header-only beside the timer and the clip. Its codec `modular.loop/1` joins
  `timelineCodecs()` in `nodes/src/PrimitivePersistence.cpp`. No kernel, workspace or
  app file changed, and no wire runs back to the timer: the design held, so nothing
  went back to the user under "Stop and ask".
- *How the wrap is exact.* The node keeps its last anchor out (F, B, tempo). The wrap
  is at `F + round((end − B) × frames per beat)`, the frame on which a clip would send a
  note at the end's beat, and each wrap becomes the next anchor out. So every pass at
  one tempo is the same whole number of frames, nothing is added up block by block, and
  wraps do not depend on block size. Several wraps in one block are each sent at their
  frame.
- *Decided here* (node policy):
  - the range is half-open: a message at the end's beat, or one that rounds onto the
    wrap's frame, is not sent (a note-on there would be released on the same frame);
  - a position at or beyond the end plays on, and so does one the range was moved
    behind or that lay beyond the end when the loop was switched on; a position before
    the start plays into the range and loops;
  - the shortest range is 1/16 beat (a 64th note). Exactness does not need it, since
    several wraps per block are exact; it keeps ranges musical. A pass is at least one
    frame whatever the tempo, so the node always moves on; that floor only matters for
    a range shorter than a frame;
  - until the first wrap after the timer's last `PlayFrom`, every anchor passes through
    as the same event, on or off. After a wrap the timer's `Tempo` and `Stop` anchors
    are re-sent at the beat heard, so a tempo change keeps the music in place and
    switching the loop off goes on from what is heard with no jump. The next `PlayFrom`
    from the timer brings them back together;
  - `position()` is the beat heard at the end of the last block, or the beat the last
    stop left; a wrap due on the next block's first frame counts, so a stop there finds
    the same beat. It outlasts an Engine; a new Engine starts following afresh;
  - the range and the switch are plain settings set between blocks, as the spec's one
    lock gives; `position()` is atomic, as the timer's is;
  - `modular.loop/1` stores `start end on` in CONTENT, like the clip, so no shared
    reader changed; the heard position is not saved.
- *Red.* The node tests were written first and `node_tests` failed to compile on the
  missing `LoopNode`. With the wraps switched off, the wrap, tempo, seek, position and
  switching cases failed and the pass-through and plays-on cases passed. One refusal
  case was the test's own arithmetic (`1 + nextafter(1/16, 0)` rounds back to 1.0625)
  and was corrected. The codec tests failed on `save: unsupported node kind` before the
  codec. The beside-the-wrap property case passed on its first run.
- *Evidence by item.* Ports, range and switch: "a loop node has one transport input and
  output…", "…refuses a range it cannot loop". Off: "off, a loop node passes every
  anchor through unchanged" and "with the loop off, a render is identical to the same
  graph with no loop" (sine synth samples, blocks 7, 331, 4096). Exact wraps at tempos
  133 and 97, a range that needs rounding, several passes and the clip's notes: "on,
  the loop jumps to its start on the frame the position reaches its end" (blocks 1, 7,
  64, 331, 4096). Tempo, seek, stop: "the loop follows a tempo change and a seek, and
  stops where it is heard". Plays on: "a position that starts at or beyond the end…".
  Heard position: "a loop node publishes the beat heard…". Switching: "switching the
  loop between blocks never jumps what is heard". Shortest range: "the shortest range
  wraps several times in one block, exactly". Stuck and doubled notes: "no note sticks
  or sounds twice when a change lands beside a wrap" (a tempo change, a seek just
  before and at the end, switching off and moving the range behind, on each of seven
  frames around a wrap, at blocks 7 to 4096). A seek on a wrap's own frame: "a seek
  on a wrap's own frame is sent alone". Codec: four cases in
  `test_timeline_persistence.cpp`. Docs: `docs/node-io.md#loopnode` and the timeline
  representation in `docs/graph-persistence.md`.

**2026-12-04 — review.** `/mattpocock-skills:code-review` over `git diff
origin/main...HEAD` at `d00e585`, Standards and Spec in parallel.

- *Standards.* No hard violation; `process()` never throws, authoring errors do, and
  every timing case runs over the block sizes. Fixed: a 140-column line and a short
  wrap in `docs/graph-persistence.md`; `beatAt` now uses the cached frames per beat
  (the same value the timer's formula gives); a comment that called the stream fields
  "the last anchor out"; the test rig's `looping` parameter is now `on`. Declined: a
  shared anchor struct for the timer, the clip and the loop, which would touch the two
  existing nodes for no behaviour of this ticket. Noted: an unusable tempo anchor
  after a wrap passes through with the timer's beat; no timer sends one and a clip
  ignores it.
- *Spec.* Nothing missing and no scope creep. Fixed: a timer seek landing on a wrap's
  own frame was sent after a redundant wrap on that frame. The clip already sent no
  extra note there (a note at the start is due on the anchor's own frame, which a
  following play-from does not send), but the wrap is now dropped and a test covers it
  (red first). Noted for the user: after a wrap, until the timer's next play-from, a
  loop switched off still re-sends the timer's tempo and stop anchors at the heard
  beat, so "off passes every anchor through unchanged" holds from the last play-from
  on, not across a switch-off mid-run. That is the price of switching off without a
  jump; the byte-identity proof covers a loop that never wrapped.
- The beside-the-wrap property case now runs at blocks 7 to 4096; with block 1 it made
  `node_tests` take about a minute in Debug, and block 1 stays in every exact case.
