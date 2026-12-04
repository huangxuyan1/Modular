# What does `prepare()` mean when a node is rewired, not restarted?

Type: grilling
Status: resolved

## Question

Found while resolving ticket 02. This is a concrete contradiction in code today, not a
speculation.

`Engine.cpp:198` calls `prepare` on every node at every Engine construction:

```cpp
for (const ResolvedNode& r : impl_->nodes) r.node->prepare(info);
```

`Node.h:86` documents `prepare` as called once. Both were written when an Engine was
built once per render, so the two readings never collided.

They collide the moment a recompile happens mid-stream. Ticket 02 established that node
state lives in the **Graph**, not the Engine — `Graph` owns nodes as
`std::vector<std::unique_ptr<Node>>` (`Graph.h:52`), while `Engine::Impl` owns only wiring
tables and storage (`Engine.cpp:40-42`) and holds raw `Node*`. So recompiling the same
Graph and swapping engines preserves filter state, oscillator phase and voice assignments
for free — *unless* `prepare` is the conventional "clear your buffers", in which case every
recompile wipes exactly the state the swap just preserved.

Decide the contract:

- Is there one `prepare` with a flag/reason, or two distinct calls — "the rate or block
  size changed, resize and clear" versus "you are being rewired, keep everything"?
- What must a node do on each? Reallocation is legal on the editing thread; clearing state
  is the thing at issue.
- What happens to a node **newly added** by the edit — it has no state to keep, so it takes
  the cold path. Does that fall out of the contract, or need saying?
- Does the answer change `PrepareInfo`, and is that an interface change (expensive-class,
  the whole node library churns) or additive?

Cheap to settle now and expensive later: every node written under today's reading raises
the cost of the fix, which is the same argument the ticket-01 research made about the
16-byte event payload.

Related but separate: PDC delay lines are Engine-owned storage, so a latency change
discards their contents mid-stream even when node state survives. That is ticket 08's
probe, not this ticket.

## Answer

*Grilled 2026-12-04, inside the DAW GUI grilling; spec at
[`.scratch/daw-gui/spec.md`](../../daw-gui/spec.md), decision in
[ADR-0011](../../../docs/adr/0011-a-recompile-carries-running-nodes-over.md).*

**Neither a flag nor two calls: a running node gets no call at all.** A node is prepared
once when it starts running and released once when it stops. A recompile builds the next
Engine from the edited graph and the running Engine.

- **A node in both** is carried over: not prepared again, not released, state kept.
- **A newly added node** takes the cold path: prepared once, before its first block.
- **A removed node** is released once, after its last block. That is the handover the
  ticket-08 note asked for: a continuing node is released by neither Engine.
- **A node whose own ports changed** is told so before its next block, so it can size
  per-port storage and keep the rest. The call's shape is left to the implementing
  ticket.
- **The stream clock** carries across.
- **`PrepareInfo`** is unchanged, so the node library does not churn.
- **The thread question** is answered by where the swap happens: between two blocks, by
  whoever runs the block loop, so no prepare runs beside `process()`. The DAW's play loop
  is a buffered worker, and the user accepted about a tenth of a second for a structural
  edit. A lock-free swap under a device callback is a later claim that keeps this
  contract.

Left open: allocations on a new Engine's first blocks and the quadratic flatten, both
from ticket 08's probe, and PDC delay lines, which do not exist yet.

## Comments

**Sharpened by ticket 03 (2026-08-07).** Two of the options above are now closed, and the
question is narrower than when it was written.

Ports became mutable while a node sits in a graph, and deletion landed with them, so the node
object is now genuinely shared between an *editable* graph and a *running* compiled snapshot —
it is no longer only rate and block size that can change under a node. That makes two things
requirements rather than preferences:

- **Recompile must re-`prepare()` every node.** A node caches nothing about its ports for the
  block loop, but anything it sized or resolved at prepare time can now be invalidated by an
  edit rather than only by a restart.
- **Recompile must preserve node state.** Non-negotiable now: ticket 03 exists to let a wired
  plugin gain and lose ports *without churning its DSP state*, so a recompile that clears state
  would defeat the ruling that motivated it.

So "one `prepare` that clears" is ruled out; what remains is the shape — a reason flag on one
call, or two distinct calls. Add a third trigger to the list alongside rate/block-size change
and rewiring: **the node's own port set changed**, which is the case where a node may need to
resize per-port storage while keeping everything else. The newly-added-node cold path is
unchanged by ticket 03.

See ADR-0004.

**Sharpened by ticket 08 (2026-11-28).** The realtime probe ran a recompile under a real WASAPI
callback. It confirmed this ticket's premise: with the shipped Engine, the swap restarts the
song, because every running node is re-prepared. It also found that the question is wider than
the shape of `prepare()`.

- **Re-prepare runs concurrently with `process()`.** The new Engine is built on the editing
  thread while the old one is still processing the same node objects. A re-prepare that writes
  anything `process()` reads is therefore a data race, whichever shape this ticket picks. A swap
  delayed by 30 ms produced exactly 30 ms of silence: the old Engine ran on the state the new
  one had just reset. So a keep-state prepare must either touch nothing `process()` reads, or
  split into off-thread preparation plus an allocation-free commit at the swap, on the audio
  thread.
- **`release()` has the mirror problem.** The outgoing Engine's teardown releases every node,
  including those the incoming Engine now runs. `WavRecorderNode` would drop its take and
  `AudioOutputNode` would close its device; that comes from reading the code, not from a run.
  The contract needs a handover, so that a node continuing into the new Engine is released by
  neither.
- **The stream clock must carry across a swap.** A new Engine starts at frame zero
  (`Engine.h:38`), so `TriggerAtNode(0)` fires again, which contradicts "the stream clock
  never jumps". The fix is kernel-internal, but it lands with whatever lifecycle this ticket
  settles.
- **A new Engine allocates on the audio thread.** Its event and value storage starts empty, so
  with the shipped Engine every recompile repeated the probe's 11 start-up allocations. Nine
  were in `EventBuffer::push`, the documented exception. Two were in `ValueSlot::set`, on a
  slot's first write, which the kernel contract does not name. With the probe-only Engine below,
  some landed blocks after the swap. That is not this ticket's question, but a recompile
  without a dropout has to answer it too.

A probe-only Engine that skipped re-prepare and release for the nodes it carried over, and
carried the clock across, swapped bit-exactly. So for nodes that size nothing per port, those
three changes are enough. The third trigger above, a node resizing per-port storage, was not
exercised. Nor were the PDC delay lines the body hands to ticket 08: PDC does not exist yet.
The probe shows only that all Engine-owned storage starts fresh in every Engine.

See ticket 08's [Answer](08-realtime-callback-probe.md#answer). The probe is on branch
`prototype/realtime-callback-probe`, under `.scratch/roadmap/prototypes/08-realtime-callback/`.
