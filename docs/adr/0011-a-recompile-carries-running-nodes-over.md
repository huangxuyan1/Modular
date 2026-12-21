# A recompile carries running nodes over

A node is prepared once when it starts running and released once when it stops. When a
graph is recompiled while it runs, the next Engine is built from the edited graph and the
running Engine:

```
in both graphs      carried over: not prepared again, not released, state kept
only in the new     prepared once, before its first block
only in the old     released once, after its last block
the stream clock    goes on counting
```

The swap happens between two blocks, made by whoever runs the block loop. A carried node
whose own ports changed is told so before its next block. Storage the Engine owns starts
fresh in the new Engine.

This answers map ticket 10. The node contract said `prepare` is called once, while the
Engine prepared every node at every build; the two readings met when a graph was
recompiled mid-stream. The realtime probe (map ticket 08) showed the shipped swap
restarts the song, and that an Engine which carries nodes and the clock over swaps
bit-exactly.

## Considered Options

- **One `prepare` on every node at every recompile, with a reason.** Rejected. A
  keep-state prepare would run on nodes that are being processed, so it must touch
  nothing `process()` reads, on every node ever written. The probe found that race in
  the shipped Engine.
- **Carry-over with a lock-free swap under a device callback, now.** Rejected for now.
  It needs a callback-driven backend, every node's setters made safe beside `process()`
  and Engine storage sized before the swap. The user accepted about a tenth of a second
  for a structural edit, which the buffered play loop already gives.
- **Carry-over, swapped between blocks.** Chosen. A later callback backend changes who
  makes the swap, not this contract.

## Consequences

- State across a recompile is kept by construction: filter state, held notes and a
  loaded plugin survive an edit elsewhere in the graph.
- *Amended 2026-12-18 by plugin-hosting ticket 02:* the delays the compile adds for
  delay compensation are Engine storage with one exception. A delay on the same input
  of a carried node, fed by the same output, with the same type and length, goes on
  with what it holds, so an edit that changed no latency interrupts no path. One whose
  length changed, as a node before it reported a new latency, or whose input is fed
  from elsewhere, starts empty: the brief interruption VST3 allows a latency change.
- A node may no longer rely on being prepared again to notice an edit. One whose
  authored settings changed while it runs reads them at its next block.
- An app that edits while playing applies each edit between two blocks, so no edit runs
  beside `process()` and nodes need no thread-safe setters for it. A value a user may
  change while playing travels on a value wire and never recompiles.
- A value held on a wire does not survive the swap; a node that drives a value wire
  writes it every block.
- Two of the probe's findings stay open: allocations on a new Engine's first blocks, and
  the quadratic cost of flattening.
- The milestone's bar of an edit heard within a few blocks at a 256-frame buffer is not
  met by this alone. It needs the callback-driven backend, a later claim.
