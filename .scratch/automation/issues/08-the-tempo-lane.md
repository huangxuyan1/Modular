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

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] The tempo points sit in the loop node, which knows the beat heard; the timer keeps
      the hand-set tempo and the time signatures (spec, S1). A tempo point holds beats per
      minute, from 1 to 1000, and a segment shape, as a lane's point does, with 06's
      shapes and formula.
- [ ] The loop node plays the tempo lane as tempo steps, each one an ordinary tempo
      anchor: every point on its own beat's frame, and a straight or curved segment on the
      grid (01), counted from the anchor that started the node following. There is no
      slope on the anchor and no change to the nodes that follow the beat. With no tempo
      lane and the loop off, it passes every anchor unchanged, as today.
- [ ] A loop over a tempo change plays every pass at the tempo the lane gives there. A
      seek lands at the lane's tempo.
- [ ] `lane add tempo`, `lane remove tempo`, `points tempo` and the four `point` commands
      on `tempo` work as on a control's lane. A new tempo lane starts at the hand-set
      tempo, so nothing heard changes.
- [ ] `tempo <bpm>` sets the hand-set tempo and, with a tempo lane present, overrides it,
      as a hand-moved control does, until `lane enable tempo` or `lane enable all`. Play
      does not re-enable it. `tempo` with no number keeps printing as today.
- [ ] A project whose transport is a bare timer gets the transport supernode at its first
      tempo-lane command, in that batch, as at its first `loop`.
- [ ] Seconds follow the tempo lane: the views' seconds and the bounce's length are
      worked out by the same steps the transport plays.
- [ ] Tempo points and the override are value changes, set between two blocks and never
      recompiling; the transport finds its value again at its next block.
- [ ] The view data carries the tempo lane's points, their shapes and whether it is
      overridden, on the transport; `view` prints them as new records.
- [ ] The loop node's codec gains a version for the tempo lane and its override.
      `modular.loop/1` opens with no tempo lane, and malformed content is refused.

**Proof**

- [ ] Session tests: a tempo ramp landing each note on the frame the steps put it, worked
      out by the test, at several block sizes, odd and prime among them; held and curved
      segments; `tempo` overriding the lane and `lane enable` playing it again; a loop
      over a tempo change playing each pass alike, sample for sample; a seek into a ramp;
      the bounce's length and the views' seconds through the lane; a bare-timer project
      upgraded at its first tempo-lane command and restored by one `undo`; refusals, undo
      and redo; save and reopen.
- [ ] Editing while playing: a tempo point edit builds no Engine.
- [ ] The older-project fixture (01) opens with no tempo lane and bounces the bytes it
      did.
- [ ] Node tests: the loop node's tempo anchors on their frames, its codec's round trip,
      every malformed-content refusal and `/1` opening.
- [ ] The fresh-process comparison of `view` covers the tempo lane.
- [ ] `docs/daw.md`, `docs/node-io.md`, `docs/graph-persistence.md` and ADR-0006's
      consequences (tempo steps as anchors) follow.

**Shared files.** The timeline nodes' header, where 03 and 04 changed the timer and the
clip before this ticket. The lane and point commands (06), the transport's helpers, the
bounce, the view data and the text views.
