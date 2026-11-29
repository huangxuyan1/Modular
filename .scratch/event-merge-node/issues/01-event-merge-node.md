# 01: Event-merge node

**What to build:** a primitive node under `nodes/` with N event inputs of one event
subtype and one event output. Each block, the output carries every input's events in
sample-offset order.

**Why.** Roadmap ticket 06's grilling settled on 2026-11-28 that a track is a supernode
holding one clip node per clip, directly inside it, and that the clips' event streams
merge before the instrument. Nothing merges event streams today: `MixNode` sums audio
only, and an input takes one wire (`docs/project-foundations.md`, one connection per
input). This node is that merge. The timeline-aware clip node is a separate, later
piece and is not built here.

**Route.** A small agreed task, straight from grilling to implementation, a route
`AGENTS.md` allows when the user selects it. The user gave the go-ahead in the planning
hub on 2026-11-28 ("Start both"). There is no spec; this ticket holds the decisions.
The user delegated the node policy to this session; the decisions are below and in
`docs/node-io.md`.

**Blocked by:** none. Builds on `origin/main` at `e316d3b` (audio subtype, PR 45).

**Status:** ready-for-agent

## Decisions

- **D1 — Event subtype.** Fixed at construction and shared by every input and the
  output: each declares `event(subtype)`. There is no setter, since changing it would
  retype every wired port; a different subtype is a new node. The node never reads a
  payload byte, so it accepts any subtype id and lives in the medium-neutral
  `BasicNodes.h`, beside `MixNode`.
- **D2 — Arity.** Variable (ADR-0004). `EventMergeNode(graph, subtype, inputCount = 2)`
  starts with two inputs, the fewest for which merging does anything. Zero is allowed:
  a merge with no inputs emits nothing, the state a track reaches when its last clip is
  deleted, so the constructor, removal and Save/Open all accept it. `appendInput()`
  adds one input at the end of the order with a freshly minted id.
  `graph.removePort(self, port)` removes any input, a middle one included, under
  RESTRICT; the node forgets it through `portRemoved`. The order is the node's own
  vector: the order inputs were added in, less the removed ones. Every input is named
  `in`: a position in a name (`in2`) goes stale the moment a middle input is removed,
  and a view that wants to show the inputs as one port group reads their order.
- **D3 — Ordering.** By sample offset. Ties are stable: input order first, then arrival
  order within an input. Offsets and payloads pass through unchanged. The node walks
  its inputs with one cursor each, so it appends to the output in final order and
  `EventBuffer::push` never has to insert in the middle.
- **D4 — Capacity.** The node never drops, truncates or delays an event. A dropped event
  cannot be recovered downstream (a lost release is a held sound) and a delayed one
  changes timing with block size. The output is an `EventBuffer`, which has no fixed
  capacity: a block's merged events, at most the sum of its inputs', all fit. Growing
  the output is the block loop's documented exception, `EventBuffer::push`; the engine
  clears each buffer before a block and keeps its storage, so it grows only in a block
  that carries more events than any before. The node itself allocates nothing in
  `process()`: its cursors are sized in `prepare()`, and arity cannot change while an
  Engine borrows the graph. A preallocated, bounded event buffer for a realtime engine
  is the kernel's decision when it comes; the merge pushes like every other producer
  and needs no change of its own for it.
- **D5 — Save and Open.** Codec `modular.event-merge/1`. SETTINGS is the subtype in
  classic-locale decimal; CONTENT is empty. The saved input list supplies the arity,
  the order, and each input's id and name, as the mixer's does. Open fails, leaving the
  caller's graph as it was, on malformed or trailing settings, stored content, or a
  port whose saved type is not `event(subtype)`. Save refuses a node whose ports no
  longer match that declaration. Exact concrete-type matching, like every codec.
- **D6 — A separate accessor.** The codec is reached through `eventMergeCodecs()`, not
  `primitiveCodecs()`, for the reason the soundfont codec is: the Windows editor, which
  passes only `primitiveCodecs()`, has no presentation for the node and would fail
  drawing it after Open. So it refuses such a graph with the ordinary
  `open: unsupported node kind modular.event-merge/1`. Giving the editor the node is a
  later, separate ticket.

## Checklist

**Node**

- [ ] `EventMergeNode` in `nodes/include/modular/nodes/BasicNodes.h`: inputs and output
      all `event(subtype)`, starting with two inputs; `in(i)`, `out()`, `inputCount()`,
      `eventSubtype()`.
- [ ] `appendInput()` mints a new input at the end; `graph.removePort` removes any
      input, wired ones refused; zero inputs is a valid, silent node.
- [ ] Each block, the output holds every input's events in offset order, ties by input
      order then arrival order.
- [ ] `process()` allocates nothing of the node's own; cursors are sized in `prepare()`.

**Tests, behavioral and red first**

- [ ] Two inputs with interleaved offsets come out in order.
- [ ] Ties are stable: input order first, then arrival order within an input.
- [ ] An unconnected input adds nothing.
- [ ] The output is the same with 64-frame and 512-frame blocks.
- [ ] Save and Open round-trip the node with its inputs and their port ids, and it renders
      the same afterwards.
- [ ] Every event of a crowded block comes out (D4), and input edits keep order and ids
      (D2).
- [ ] Corrupt saved content fails Open without replacing the graph, the primitive codecs
      alone refuse the node, and the codec saves only an exact node with its own ports.

**Documentation**

- [ ] `docs/node-io.md` records D1 to D6.
- [ ] `docs/graph-persistence.md` lists the codec and its representation.

**Close**

- [ ] `git diff --stat origin/main` shows nothing under `kernel/` or `workspace/`.
- [ ] Debug and Release suites pass.
- [ ] `/mattpocock-skills:code-review` over the diff from `origin/main`, recorded below.
- [ ] Public-content check, push, PR to `main`. Not merged.

## Comments
