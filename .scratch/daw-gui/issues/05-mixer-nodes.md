# 05: Mixer nodes

**What to build:** the small primitives a track's strip is made of. See the [spec](../spec.md): "The
mixer". No DAW word is needed here: these are nodes-layer primitives.

**App author.** I can wire a value source into a gain, a pan node and a gate, feed
several flags into a node that says whether any is set, and read a level meter between
blocks.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Behaviour**

- [ ] A value source: one value output holding a number set between blocks, written every
      block.
- [ ] The gain node smooths a change of its gain over a few milliseconds, defined in time,
      so the result does not depend on the block size. A render starts at its value with
      no ramp. Existing renders through a constant gain are unchanged.
- [ ] A pan node: stereo in, stereo out, a balance from full left to full right on a value
      input, smoothed like the gain.
- [ ] The pieces of the gate: a node whose output says whether any of its value inputs is
      set, with variable arity as the mix node has; and a node that works out "sounds"
      from mute, solo and any-solo and feeds a gain.
- [ ] A level meter: audio through unchanged, and the peak since it was last read,
      readable between blocks.
- [ ] Each has a codec: round trip and every malformed-content refusal.

**Proof**

- [ ] Node tests: gain and pan by samples; the smoothing identical at four block sizes
      with odd or prime change frames; the gate's truth table by samples; the any-set node
      at several arities; the meter's peak.
- [ ] The milestone, grouped and nested renders and the existing node tests are unchanged.
- [ ] `docs/node-io.md` and `docs/graph-persistence.md` describe the new nodes and codecs.
