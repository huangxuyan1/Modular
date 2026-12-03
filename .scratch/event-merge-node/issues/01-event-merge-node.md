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

**Status:** done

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

- [x] `EventMergeNode` in `nodes/include/modular/nodes/BasicNodes.h`: inputs and output
      all `event(subtype)`, starting with two inputs; `in(i)`, `out()`, `inputCount()`,
      `eventSubtype()`.
- [x] `appendInput()` mints a new input at the end; `graph.removePort` removes any
      input, wired ones refused; zero inputs is a valid, silent node.
- [x] Each block, the output holds every input's events in offset order, ties by input
      order then arrival order.
- [x] `process()` allocates nothing of the node's own; cursors are sized in `prepare()`
      and reset before it returns, so no view outlives the call.

**Tests, behavioral and red first**

- [x] Two inputs with interleaved offsets come out in order.
- [x] Ties are stable: input order first, then arrival order within an input.
- [x] An unconnected input adds nothing.
- [x] The output is the same with 64-frame and 512-frame blocks (and 37).
- [x] Save and Open round-trip the node with its inputs and their port ids, and it renders
      the same afterwards (at 64, 512 and 17 frames).
- [x] Every event of a crowded block comes out (D4); input edits keep order and ids, a
      merge input refuses another subtype, and a merge with no inputs is silent (D2).
- [x] Corrupt saved content fails Open without replacing the graph, the primitive codecs
      alone refuse the node, and the codec saves only an exact node with its own ports.

**Documentation**

- [x] `docs/node-io.md` records D1 to D6.
- [x] `docs/graph-persistence.md` lists the codec and its representation.
- [x] `docs/graph-editor.md` names the kind among those the editor's Open refuses, and
      `docs/project-foundations.md` points from the fan-in rule to both merge nodes.

**Close**

- [x] `git diff --stat origin/main` shows nothing under `kernel/` or `workspace/`.
- [x] Debug and Release suites pass.
- [x] `/mattpocock-skills:code-review` over the diff from `origin/main`, recorded below.
- [x] Public-content check, push, PR to `main`. Not merged: merging is the user's.

## Comments

**2026-11-28 — implemented.** Branch `claude/event-merge-node-2dbd93`, cut from a
freshly fetched `origin/main` at `e316d3b`. Checkpoint `0a2410d` holds the node, its
codec, the tests, the documentation and this ticket; `1eda1d9` brings the new test lines
within 90 columns; `44f77c4` applies the review findings below.

- *Baseline.* Before any change, the Debug headless suite passed, 10 of 10.
- *Red.* A stub node declared the ports, `appendInput()` and the input bookkeeping, with
  an empty `process()`, and `eventMergeCodecs()` returned no codec. The stub was built
  and run but never committed, so the red run is recorded here rather than in history. All six new node
  cases failed on their output: empty where events were expected (for example
  `CHECK( 0 == 16 )` in the block-size case and `CHECK( 0 == 1200 )` in the crowded
  block). All five new authoring cases failed: Save with
  `save: unsupported node kind; graph was not saved`, and every Open case with
  `open: unsupported node kind modular.event-merge/1`.
- *Green.* With the merge and the codec in place, `node_tests` and `authoring_tests`
  passed.
- *Falsification.* With the tie comparison flipped from `<` to `<=`, so a tie went to
  the later input, four of the six node cases failed: the tie case, the unconnected
  input, the crowded block and the edited inputs. The interleaving and block-size
  cases still passed, as they should, since any fixed tie rule is block-size
  invariant. The header was restored from a saved copy.
- *No kernel change.* Merging needed none: `EventBuffer`, `removePort` and
  `portRemoved` already gave the node what it needs.
- *Mechanical checks.* `check_line_length.py`, `check_public_content.py`,
  `check_docs.py` and `git diff --check` pass over `origin/main...HEAD`.

**2026-11-28 — review.** `/mattpocock-skills:code-review` over
`git diff origin/main...HEAD` at `1eda1d9`, with a clean tree, on its two axes.

- *Standards.* No breach in the node or codec. Fixed in `44f77c4`:
  - the cursors kept pointers into input buffers after `process()` returned, against
    "never keep views after the call"; they are now reset before it returns;
  - two even frame offsets (500, 300) became odd (503, 307);
  - one test re-rendered an edited graph and checked several invariants; it is now
    three cases, each on a fresh graph;
  - a test heading used "fan-in", which `CONTEXT.md` avoids;
  - `TaggedEvents` had a subtype parameter no caller passed;
  - the corrupt-content test repeated one check outside its loop;
  - `appendInput()`'s reserve-first now says why.
  Declined, as judgement calls the repo's own precedent answers: the merge codec has the
  mix codec's shape, as every codec in `PrimitivePersistence.cpp` is self-contained; and
  `renderMerge(..., const MergeGraph& ids, ...)` follows `renderSoundFont`'s signature.
- *Spec.* Every requirement met; no scope creep; no kernel or workspace file changed.
  Fixed in `44f77c4`:
  - the reopened zero-input merge was only run, not listened to; it now logs its
    output and checks it is silent;
  - growth after Open also checks the new id is above the last saved input's;
  - `docs/graph-editor.md` named only the soundfont kind among those its Open refuses.
  The reviewer also asked for the red run to be recorded; it is above.
  Not changed: the graph also lets a caller remove the node's *output* port, after which
  running it would read a port that is gone. `MixNode` and every other node share this,
  the codec already refuses to save such a node, and guarding it is not this ticket's.

**2026-11-28 — suites.** On `44f77c4`, `scripts/build_windows.ps1` passes in Debug and
in Release, desktop editor tests included, 12 of 12 each: `node_tests` 25 cases and
`authoring_tests` 37. Before the review fixes, at `1eda1d9`, both configurations had also
passed 12 of 12.
