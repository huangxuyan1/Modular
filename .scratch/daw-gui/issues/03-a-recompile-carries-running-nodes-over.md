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

**Status:** done

**Behaviour**

- [x] An Engine can be built from a graph and a running Engine. A node in both is carried
      over: not prepared again and not released by either Engine.
- [x] A node only in the new graph is prepared once before its first block. A node only in
      the old one is released once.
- [x] The stream clock continues from the running Engine's count.
- [x] A carried node whose own ports changed is told so before its next block. The shape
      of that call is this ticket's to fix; no shipped node needs it yet.
- [x] Building an Engine with no running Engine behaves as today: every node is prepared,
      and teardown releases every node.
- [x] The node contract's comment on `prepare` and `release` says once per running life.
      The kernel names no media concept.

**Proof**

- [x] Kernel tests with helper nodes that count calls and hold state: a carried node sees
      no prepare and no release and keeps its state; a new node is prepared once; a
      removed node is released once.
- [x] A render with a recompile in the middle (a node added elsewhere, then removed)
      equals an uninterrupted render sample for sample, at several block sizes with odd or
      prime frame offsets.
- [x] A node that fires at stream frame zero does not fire again after the swap.
- [x] The existing kernel, node, authoring and app suites pass untouched, and the graph
      editor's Run and Return to Edit behave as before.
- [x] `docs/project-foundations.md` states the recompile rule in the kernel contract in
      place of "remains open".

## Delivery

**The contract, as built**

```cpp
Engine(Graph& graph, double sampleRate, std::uint32_t maxBlockFrames); // unchanged
Engine(Graph& graph, Engine&& running);                                // the recompile
virtual void Node::portsChanged(const PrepareInfo&) {}                  // new, default empty
```

Between two blocks the app edits the graph, builds the next Engine from it and the
running one, and drops the old one, which is spent and releases nothing.

**Decisions made here** (implementation details; none goes beyond ADR-0011)

- *The Engine shares each node it runs with the graph.* `Graph::removeNode` destroys a
  node at once, so "released once, after its last block" could not be kept for a node the
  edit removed, nor for nodes inside a removed supernode. `Graph` now holds its nodes by
  `std::shared_ptr`, and only the compile takes a second share. A removed node lives until
  the recompile has released it. This also makes the node object a safe identity for "in
  both": an address cannot be reused while the running Engine holds it. `Graph`'s public
  API is unchanged.
- *The recompile takes the rate and the largest block from the running Engine.* A node is
  told them once per running life; changing either means stopping and building afresh.
- *`portsChanged(const PrepareInfo&)`.* Called on a carried node whose input or output
  list differs in id, type or order from the one it last ran with; a name is display only.
  It may allocate and may throw. It is never called for a first prepare.
- *A recompile that throws leaves the running Engine whole.* New nodes are prepared before
  removed ones are released, and nothing is released until nothing more can fail. Nodes the
  failed recompile prepared are released. What each carried node was told about its ports
  is recorded as it is told, so after a failure and the edit taken back, the next
  recompile tells it again. The running Engine must not process the edited graph; the app
  takes the edit back and recompiles, or destroys it. Ticket 09's edits need this: a new
  node whose `prepare` fails must not stop the song for good.
- *Two mistakes are refused.* A recompile from a spent Engine, or from one built on another
  graph, throws `std::invalid_argument` and touches nothing; either would prepare every
  running node a second time. `process()` on a spent Engine asserts.
- *Glossary.* `CONTEXT.md` gains **Recompile** and **Running life**.

**Nodes touched, and why.** The ticket says no shipped node needs the port call yet. Two
would index out of range once ticket 09 carries them over with their ports changed, so
they are fixed here, each with a test:

- `EventMergeNode`: its per-input cursors were sized only in `prepare()`. The DAW appends
  an input when a clip is added and removes one when a clip is removed. It now sizes
  them in `portsChanged()` too.
- `VoiceAllocatorNode`: removing a middle output left its per-voice state one slot longer
  than its outputs until the next `prepare()`. `portRemoved()` now drops that slot, so the
  remaining voices keep the pitches they hold. The DAW does not edit this node; the graph
  editor does, and does not recompile while running, so this one is a guard.

No other node changed. What each remaining node does in `prepare()` that a recompile no
longer repeats is listed for ticket 09 in the hand-over note
`gui-03-carry-over-contract.md` in the sessions' shared notes.

**Evidence**

- *Red, then green.* The first ten new kernel cases were written first against a recompile
  constructor that only built a fresh Engine: the first case crashed releasing a node the
  graph had destroyed. With the carry-over in, all pass. The merge case failed on the
  node's own assert `cursors_.size() == ins_.size()` before its fix. The allocator case was
  not seen red on its own, because the merge case aborted the run first. The two refusal
  cases and the held-value case were added after review, with their code.
- *Kernel tests* (`tests/test_kernel.cpp`): a kept node sees one prepare and no release
  across the swap and its count runs 0 to 97; a new node is prepared once; a removed node
  and the nodes of a removed supernode are released once; stream time goes 180 to 187
  across a swap; a trigger at frame zero is seen once; a render of the grouped milestone
  graph with a node added at frame 3001 and removed at 7919 equals the uninterrupted
  render, for trigger frames 0 and 1234 and blocks of 1, 61, 127, 480 and 4096; the port
  call arrives once per port edit with the life's `PrepareInfo`; a failed prepare, a cycle
  and a failed port call each leave the running Engine whole; a held value reads zero in
  the next Engine; a build with no running Engine prepares and releases every node.
- *Checks, on the final tree.* `scripts/build_windows.ps1`: Debug 20/20 and Release 20/20
  CTest entries, the two `desktop` tests (the graph editor's Run and Return to Edit)
  included; `kernel_tests` 62 cases, `node_tests` 41. `python scripts/check_docs.py`: 0
  problems. `check_line_length.py`, `check_public_content.py` and `git diff --check`:
  clean. The `web` preset was not run locally; CI runs it.
- *Review.* `/code-review` ran on both axes over `git diff origin/main...HEAD` at `a894fe2`.
  - Standards: no hard violation. Fixed: the two unchecked preconditions above; a stray
    blank line. Kept, as judgement calls: the names `Running`/`running`; the `recompile`
    helper repeated in the two test files, which share no header; `EventMergeNode`'s two
    one-line bodies; the empty `PortKey` separating inputs from outputs; the `sharedNode`
    friend in `Graph.h`, which a client could redeclare; "the swap", which is ADR-0011's
    own word (the glossary avoids "hot swap"); block-aligned sizes in the cases that
    count calls, where the render case carries the odd and prime offsets.
  - Spec: nothing missing or wrong. Added: a test that Engine-owned storage starts fresh.
    Noted as beyond the ticket's letter: the `VoiceAllocatorNode` guard, the
    `EventMergeNode` change (it contradicts "no node in this spec needs it") and the
    failure contract, each explained above.

**Left open**

- A node from a removed supernode outlives the inner graph that minted its ids; it is
  only released and destroyed after that, and `Node.h` says `release()` declares no port.
- `AudioOutputNode` and `WavRecorderNode` open for a channel count in `prepare()` and do
  not override `portsChanged()`. Neither is in the DAW.
- From ADR-0011, unchanged: allocations on a new Engine's first blocks, the quadratic
  flatten, and a swap under a device callback.
