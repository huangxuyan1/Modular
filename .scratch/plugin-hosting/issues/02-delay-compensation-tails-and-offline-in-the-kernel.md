# 02: Delay compensation, tails and offline in the kernel

**What to build:** the kernel's three media-free changes. The Engine lines up every node's
inputs whatever the nodes before it delay, in all three domains; a node can report a tail;
`PrepareInfo` says whether a run is offline. No plugin is involved. See the
[spec](../spec.md): "The kernel".

**Musician.** Nothing visible yet. A test graph with a node that delays by 37 frames on
one branch and none on the other mixes the two exactly in line, at every block size.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Suggested model:** Fable: the kernel's compile, three domains and the carry-over of
ADR-0011 meet here, and a mistake reaches every node.

**Files:** `kernel/include/modular/Node.h` (`tailSamples()`, `PrepareInfo::offline`),
`kernel/include/modular/Engine.h`, `kernel/src/Engine.cpp`, `kernel/src/` (a new private
file for the delays, if wanted), `tests/test_delay_compensation.cpp` (new),
`scripts/check_kernel_purity.cmake`, `tests/test_purity_check.cmake`,
`docs/project-foundations.md`, `CMakeLists.txt` (the test target only).

- [ ] Compile reads every primitive's `latencySamples()`, works out each node's path
      latencies and adds a delay on each input whose path is shorter than the node's
      longest. Audio is delayed per channel; events move their frames forward across
      blocks in their order; values delay the value and its steps (ADR-0012).
- [ ] The delays are the Engine's own buffers, allocated at compile on the compiling thread;
      `process()` allocates nothing new for them.
- [ ] The Engine reports the path latency into any node, and the longest sum of tails
      along a path into any node.
- [ ] A path latency past the bound this ticket sets (at least 10 s at the rate) is a
      compile error naming the node.
- [ ] A recompile (ADR-0011) after a node's latency changed carries every node over; the
      changed delays start empty.
- [ ] `Node::tailSamples()`, defaulted to 0; `PrepareInfo::offline`, defaulted to false and
      passed through on a recompile as the client set it.
- [ ] The purity word list gains `plugin`, `vst`, `vst3`, `clap` and `steinberg` (spec),
      unless a word already in kernel or workspace code forces a narrower one, which the
      ticket reports.

**Proof**

- [ ] Kernel tests with plain test nodes, at block sizes 1, 7, 64, 97, 509 and 512: two
      branches, one delayed by a prime number of frames, mix in line; an event and a value
      step on a delayed path arrive on the frame the audio does; a chain of two delaying
      nodes adds; a node fed by three paths of three latencies; a recompile that changes a
      latency; a tail summed along a path.
- [ ] A test of the purity check's new words.
- [ ] `docs/project-foundations.md`'s kernel contract names the three changes.
