# 02: Value steps in the kernel

**What to build:** value wires that carry steps, so a change inside a block is heard on
its own frame at every block size. See the [spec](../spec.md): "Value steps in the
kernel", and
[ADR-0012](../../../docs/adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md).

**Project owner.** A value that changes on frame 97 of a block reads as changed from
frame 97, and the gain and the pan start their ramp there, at every block size. `Node`
and `valueAt`'s signature are as they were, and the kernel learns no media word.

**Blocked by:** None (can start immediately). It delivers after 01 (Controls), whose
select, sum and decibels-to-gain node it makes carry steps with the other readers.

**Status:** ready-for-agent

**Suggested model:** Fable. This is the claim's premise, and every later reader and
writer builds on the step interface it chooses.

**The value slot**

- [ ] A value wire carries, for each block, the value it holds from the block's first
      frame and any steps inside the block, each at its frame: "from this frame on, the
      value is these bytes". The bytes stay opaque and nothing in the kernel interpolates.
- [ ] `valueAt(offset)` returns the value in force at that frame. Its signature does not
      change and `Node` does not change.
- [ ] A node that drives a value wire still writes it every block (ADR-0011), and writes
      its steps beside that, in frame order. A writer that writes only its value, as every
      node does today, makes a block with no steps, read exactly as today.
- [ ] Steps belong to the block they are written in. The next block holds the last step's
      value from its first frame until its writer writes. Several steps on one frame: the
      last written holds. A step out of frame order is an assertion, since process paths
      do not throw.
- [ ] A reader can find a block's steps without asking every frame, to work in runs
      between them. How it finds them is this ticket's to choose and to document in the
      kernel contract.
- [ ] An unconnected value input still reads zero. Storage an Engine owns starts empty in
      the next one (ADR-0011); every writer writes each block, so nothing depends on a
      step surviving a recompile.
- [ ] Writes may still allocate, the realtime probe's open finding; nothing here claims
      otherwise.

**The readers**

- [ ] Every node that reads a control reads the steps from their frames; none stays
      block-latched. The gain and the pan node start their 5 ms ramp on a step's frame.
      The mute-solo gate and the any-set node write their output's steps on the frames
      their inputs step. Ticket 01's select passes its chosen input's steps, its sum
      steps wherever an input steps, and its decibels-to-gain node turns each step.
- [ ] A render with no step inside a block is unchanged bit for bit.

**The falsifying diff**

- [ ] A kernel change that makes `valueAt` ignore its offset again, kept as a diff beside
      the spec. Applied, the step tests below fail. Ticket 15 runs the claim's demo
      against it once; it is not part of any build.

**Proof**

- [ ] Kernel tests with helper nodes: a writer's steps at odd frames read by `valueAt` at
      every frame; values held across blocks; several steps on one frame; steps through
      supernode boundaries and fan-out; a writer that writes only its value reading as
      today, bit for bit; a new Engine starting empty; an unconnected input reading zero;
      a render with steps the same at several block sizes, 1 and an odd prime among them.
- [ ] Node tests: the gain and pan ramps from a step's frame, the gate's and the any-set
      node's output steps, and the select, the sum and the decibels-to-gain node passing
      steps, each identical at several block sizes with odd and prime step frames.
- [ ] The milestone, grouped and nested renders and the node, mixer, DAW and window
      suites pass unchanged.
- [ ] The kernel purity check passes.
- [ ] `docs/project-foundations.md`: the kernel contract's "block-latched" value line
      becomes "a value wire carries steps". `docs/node-io.md` says how the readers follow
      steps.

**Shared files.** The gain and the mixer nodes' header, which no other ticket touches
now; ticket 01's chain nodes, once it has merged.
