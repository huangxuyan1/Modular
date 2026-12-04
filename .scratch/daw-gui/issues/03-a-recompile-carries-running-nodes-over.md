# 03: A recompile carries running nodes over

**What to build:** the kernel contract that lets a graph be edited while it runs. See the
[spec](../spec.md): "Recompile carries running nodes over", and
[ADR-0011](../../../docs/adr/0011-a-recompile-carries-running-nodes-over.md). The
[realtime probe](../../roadmap/issues/08-realtime-callback-probe.md) describes a
probe-only Engine that did this bit-exactly.

**App author.** I edit a graph between two blocks and build the next Engine from the
edited graph and the running one. Nodes in both keep their state and get no call. The
sound goes on as if nothing had been rebuilt.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Behaviour**

- [ ] An Engine can be built from a graph and a running Engine. A node in both is carried
      over: not prepared again and not released by either Engine.
- [ ] A node only in the new graph is prepared once before its first block. A node only in
      the old one is released once.
- [ ] The stream clock continues from the running Engine's count.
- [ ] A carried node whose own ports changed is told so before its next block. The shape
      of that call is this ticket's to fix; no shipped node needs it yet.
- [ ] Building an Engine with no running Engine behaves as today: every node is prepared,
      and teardown releases every node.
- [ ] The node contract's comment on `prepare` and `release` says once per running life.
      The kernel names no media concept.

**Proof**

- [ ] Kernel tests with helper nodes that count calls and hold state: a carried node sees
      no prepare and no release and keeps its state; a new node is prepared once; a
      removed node is released once.
- [ ] A render with a recompile in the middle (a node added elsewhere, then removed)
      equals an uninterrupted render sample for sample, at several block sizes with odd or
      prime frame offsets.
- [ ] A node that fires at stream frame zero does not fire again after the swap.
- [ ] The existing kernel, node, authoring and app suites pass untouched, and the graph
      editor's Run and Return to Edit behave as before.
- [ ] `docs/project-foundations.md` states the recompile rule in the kernel contract in
      place of "remains open".
