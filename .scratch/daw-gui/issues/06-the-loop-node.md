# 06: The loop node

**What to build:** a node that sends the timeline round a range. See the [spec](../spec.md): "The loop and
the transport". The user accepted this design as one that "might work".

**App author.** I wire the timer into the loop node and the loop node into clips. With
the loop off, every anchor passes through unchanged. With it on, when the position
reaches the range's end the node sends "play from the range's start" on that exact
frame.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Behaviour**

- [ ] A primitive with one transport input and one transport output. It holds a range in
      beats and whether it is on.
- [ ] Off, it passes every anchor through unchanged.
- [ ] On, it sends a play-from anchor to the range's start on the exact frame the position
      reaches the range's end, at any tempo, including after a tempo anchor and after a
      seek inside the range.
- [ ] A position that starts beyond the range's end plays on without looping.
- [ ] It publishes the position that is heard, readable between blocks, since the timer
      counts straight on.
- [ ] A range has a smallest length, fixed here so the wrap stays exact when several wraps
      would fall in one block, or so that they cannot.
- [ ] A codec saves the range and the on flag.

**Stop and ask**

- [ ] If exact wraps cannot be had without a cycle or a kernel change, stop and report to
      the user. Do not swap in another design.

**Proof**

- [ ] Timeline node tests: a clip behind the loop node lands its notes on the exact frames
      across several wraps, at several block sizes and tempos, with ranges that need
      rounding.
- [ ] Held notes are released at the wrap. No note is sent twice or lost at a wrap, a
      tempo change or a seek.
- [ ] With the loop off, a render is byte-identical to the same graph with no loop node.
- [ ] `docs/node-io.md` describes the node.
