# Modular foundations

This document holds project decisions and implementation conventions that do not need to
load at agent startup. Read the relevant sections before proposing changes to the kernel,
workspace, nodes or apps. The domain glossary is `CONTEXT.md`; decisions with their own
trade-off records are under `docs/adr/`. The agreed Windows GUI scope is in
`.scratch/graph-editor/spec.md` for the graph editor and `.scratch/daw-gui/spec.md` for
the DAW's window, not here.

## Purpose and layers

The experiment is whether a DAW can *emerge* from a minimal graph language instead of
being hardcoded into its kernel. A traditional DAW is one possible client; speech,
transcription, podcast and offline-render workflows are also targets. Test each proposal:
does the capability arise from the graph model, or is it inherited from DAW tradition?

- `kernel/` (`modular_kernel`): graph, typed ports, connections, compile and block loop.
  Framework-free and media-agnostic. `Supernode.h` holds composition; private
  `kernel/src/Flatten.h` and `.cpp` erase it at compile.
- `nodes/`: user-space primitive nodes, outside the kernel. `Payloads.h` declares media
  payloads. `BasicNodes.h` stays medium-neutral; `MidiNodes.h` knows about notes and
  `TimelineNodes.h` about beats and the tempo. The line, modulator and controller nodes
  follow that timeline and write steps on value wires; `ValueNodes.h` combines them.
  Compiled adapters include MIDI-file parsing, the SoundFont 2 instrument
  (`modular_soundfont`) and Windows audio output.
- `workspace/`: GUI-independent authored Graph ownership, annotations, and the edit
  calls with their journal: atomic batches, undo and redo for any app (ADR-0010,
  `docs/graph-persistence.md`). Policy and media-specific content remain with clients.
- `apps/render_cli/`, `apps/midi_cli/`, `apps/graph_editor/`: offline render, MIDI-file
  render/playback and the Windows editor respectively. `apps/daw/` (`modular_daw`,
  `daw_cli`) is the command-line DAW: its roles, templates, views, bounce and session,
  the table of a track's controls, the lanes and modulators that move them, the tempo
  lane and the bars its time signatures make are app policy over an authored graph, and
  the kernel and the workspace learn none of its words. `apps/daw_gui/` (`daw_gui`,
  Windows) is the DAW's window, which reaches the project only through the session's
  command text (ADR-0009) and draws only the session's view data: its console log,
  replayed by `daw_cli --script`, gives the same project file and bounce
  ([daw-gui.md](daw-gui.md#the-claim)). `apps/web/` (`modular_web_core`)
  holds the web render surface's C++ core, which builds and is tested on every platform,
  and, under Emscripten only, the web module (`modular_web`), its loader and declarations.
- `tests/`: doctest suites for kernel, nodes, authoring, MIDI files, soundfonts, the web
  render core, the DAW session and the real editor app, the DAW window's drawing code on
  Dear ImGui's null backend, and the web module's Node smoke test.
  `scripts/check_kernel_purity.cmake` enforces media-free kernel and workspace code, and
  `scripts/check_daw_gui_sources.cmake` keeps the DAW window to the session.

Everything commonly called a DAW feature—tracks, mixers, buses, clips, transport,
playhead and arrangements—is user-space node wiring or a view of the authored graph,
not a kernel concept. Views do not become separate sources of truth. JUCE, if used,
is an implementation dependency, not part of the graph/compile/runtime/serialization
contracts. The provisional Windows output backend uses the Windows SDK; its choice was
not settled by the feature spec.

## Kernel contract

- Three port domains are distinguished by *when* they have a value: `audio` is dense
  per sample; `value` is held and readable at any time, persists across blocks and
  needs a per-type default; `event` exists only at instants. MIDI and triggers are
  event subtypes, not domains. A hardware boundary node marshals device data;
  device-ness is not part of a port type.
- Every event is `(intra-block sample offset, payload)`. The stream clock is a
  monotonic, engine-owned frame counter and never jumps: a recompile carries it on.
  Timeline position, seeking,
  looping and the draggable playhead are user-space projections, never kernel time.
  Hardware callback buffer sizes vary; neither block number nor per-sample graph
  evaluation is the time model. A compiled per-sample supernode domain remains a
  possible future escape hatch for sub-block feedback.
- The kernel owns latency/delay compensation: nodes report latency, and cycle breaking
  and compensation are the same mechanism. Compilation is necessary because the
  executed graph differs from the authored graph. Latency is structural rather than
  signal-dependent; runtime switching chooses between statically aligned paths.
  Compensation is built; cycle breaking is not, and a cycle is still refused.
  - **Delays.** At compile the `Engine` reads every primitive's `latencySamples()`,
    takes a path's latency as the sum along it, and puts a delay on each input whose
    path is shorter than its node's longest, so every node hears its inputs lined up.
    Audio is delayed per channel; an event moves forward to its frame, across blocks,
    in its order; a value is delayed with its steps (ADR-0012). The delays are the
    `Engine`'s own storage, allocated at compile on the thread that compiles, never
    nodes and never saved. `Engine::pathLatency(node)` says how late a node hears its
    inputs, so a client knows what the node it hears lags behind the stream. A path
    latency past ten seconds at the rate is a compile error naming the node, by its id
    and the supernodes around it. A latency is read at compile only: a node whose
    latency changes asks its client for a recompile, where a delay whose length or
    source changed starts empty and one whose did not goes on (ADR-0011).
  - **Tails.** `Node::tailSamples()`, 0 by default, is how long a node sounds after its
    input falls silent. `Engine::pathTail(node)` reports the longest sum of tails along
    a path into a node, reading them when asked, between blocks.
  - **Offline.** `PrepareInfo::offline` says the blocks run as fast as they are
    computed rather than in time with a device, as a render to a file does, so a node
    may take its best quality. It is false unless the client builds the `Engine` with
    it, and a recompile passes it on.
- A recompile carries running nodes over (ADR-0011). A node is prepared once when it
  starts running and released once when it stops: its running life. To edit a graph
  while it runs, whoever runs the block loop edits it between two blocks and builds
  the next `Engine` from the edited graph and the running one. A node in both is
  carried over: not prepared again, not released, its state kept. A node only in the
  edited graph is prepared once before its first block. A node only in the running
  Engine is released once, and lives until then even though the graph has dropped it.
  The stream clock goes on counting, and the sample rate, largest block and offline
  field stay as they were. A carried node whose own ports changed gets
  `Node::portsChanged()` before its next block. A recompile that throws leaves the
  running Engine holding its nodes. Storage an Engine owns (wire buffers, held values,
  events) starts empty in the next one, so a node driving a value wire writes it every
  block; a compensation delay on the same input of a carried node, fed by the same
  output, with the same type and length, goes on with what it holds. An Engine built
  with no running Engine
  prepares every node and starts the clock at zero. Still open:
  allocations on a new Engine's first blocks, the quadratic cost of flattening, and a
  swap made under a device callback.
- A graph runs at one global sample rate: every node is prepared with it and processes
  the same block. Oversampling happens inside nodes, as polyphase channels between an
  upsampling and a downsampling node or in a node that owns a faster `Engine`; it is
  never a per-port rate. A stateful node in a polyphase section steps through its
  phases in time order, and an oversampled section's total latency must be a whole
  number of base-rate frames. See map ticket 04
  (`.scratch/roadmap/issues/04-rate-probe-oversampling.md`).
- Port types have `{domain, sub, channels}`. `sub` is opaque to the kernel in every
  domain; only audio's `channels` is interpreted there. Speaker layout belongs in a
  nodes-layer subtype. Audio subtype 0 is a concrete unspecified subtype, not a
  wildcard. See ADR-0003.
- A value wire carries steps (ADR-0012). For each block it holds the value in force
  from the block's first frame and any steps inside the block, each at its frame: "from
  this frame on, the value is these bytes". `valueAt(offset)` returns the value in force
  at that frame. The bytes stay opaque: the kernel copies them and compares them for
  equality, and nothing in it interpolates. Values are size-free, steps included, with
  an empty slot reading as zero at every frame.
  - **Writing.** The node that drives the wire writes it every block: `set()` for the
    value the block starts with, then `step(offset, value)` for each change inside the
    block, in frame order. `set()` is a step on frame 0, so a writer that only sets its
    value makes a block with no step, read as before steps existed. Steps belong to the
    block they are written in; the next block starts with the value the last one left,
    until its writer writes. Of several steps on one frame the last written holds. A
    step to the bytes already in force is no step. A step before one already written,
    or past the block's last frame, is an assertion.
  - **Reading.** `nextStep(offset)` is the frame of the first step after `offset`, or
    the block's frame count when there is none, so a reader finds the steps without
    asking every frame and works in runs between them; with several inputs a run ends
    at the smallest of their `nextStep`. A reader acts on the value in force, never on
    the fact of a step: one change is a step inside one block and the first frame of
    another, as the frames happen to be cut, and a block's first frame carries no mark
    of a change. A reader that asks only `valueAt(0)` is block-latched, and what it
    does depends on the block size once its input steps.
- Events use a fixed 32-byte inline payload, copyable as a
  value; overflow remains a `static_assert`. An event carries no musical position:
  a node that needs the beat follows the transport's anchors on an event input
  (ADR-0006). `EventBuffer` iteration is forward-only.
  Event-path PDC or unbounded words may require revisiting the stride; out-of-line
  handles are deferred. See ADR-0002.
- Ports may be added or removed while authoring, including on wired-in nodes, but
  a compiled form is an immutable snapshot. Ports and nodes have graph-minted ids;
  identity is never a display position. Graph construction mints ids before a node
  caches its own private port ids (for example, `graph.addNode<GainNode>(1)`).
  `IdSource` lives per graph, separately allocated so moving a Graph cannot dangle
  a node's source; its high-water mark survives persistence so ids cannot be
  resurrected after reload. The journal's undo is the one exception to both rules:
  it puts back the object that held an id, and sets the counter back so that the
  graph is the graph it was (ADR-0010). A supernode's exposed port id is its boundary node's
  port id. Params inside a plugin are not necessarily ports. Deleting a port, node
  or boundary node that carries a wire in its own graph throws (RESTRICT);
  an explicit shared operation may unwire then delete, while media-specific cascades
  remain client policy. RESTRICT cannot see a boundary node's outer wires: removing
  them with the inner edit is the workspace's job, done by its `removeNode`, and a
  wire left on a vanished outer port by a direct graph edit fails at compile. See ADR-0004 and
  `docs/graph-persistence.md`.
- One connection per input, unlimited fan-out. A node implements fan-in with variable
  arity; the kernel must not decide how to sum audio, order events or arbitrate
  values from multiple incoming wires. `MixNode`, `EventMergeNode` and `SumNode` are
  those nodes for audio, events and values (`docs/node-io.md`). A visual multi-input
  port is a
  presentation-level group over individual ports. The runtime never changes arity
  within an executed graph.
- An externally writable value source is needed for UI/configuration input, without
  adding transport concepts to the kernel. Subtype registration/checking policy,
  push vs pull evaluation and per-sink latency compensation policy remain open.
  App data and app rules are settled (ADR-0005): the workspace holds each app's
  annotations beside the graph, in the project file's app part, and runs the app's
  constraint checks; neither touches the kernel or changes what is heard.
  Annotations are built: prefixed keys with opaque text values on nodes and ports,
  saved by format version 3 and dropped with their node or port
  (`docs/graph-persistence.md`). Node positions are the graph editor's. Constraint
  checks are built too: `checkConstraints()` in `modular/Constraints.h` runs the
  checks an app supplies over the whole project and returns violations naming the
  nodes concerned. The DAW's four rules are the first (`docs/daw.md`).
- Two more decisions are built. Source material such as a
  soundfont is a linked file named by a relative path, while what the user authors is
  stored in the project (ADR-0007); the soundfont node's link codec is the first use
  (`docs/graph-persistence.md`). A node reports warnings about itself through one
  call on `Node`, `warnings()`, that the kernel never reads (ADR-0008); the workspace's
  `nodeWarnings()` collects them.

A MIDI clip demonstrates the distinction: a clip node keeps its start and its notes in
beats, follows the anchors a timer node sends on one event wire ("at this frame the
timeline is at beat B and moves at tempo T"), and emits its notes at the right frames.
Map ticket 06 made a clip one primitive node rather than a supernode. Seek and
tempo-follow are more anchors on the same wire; no kernel transport is needed. See
ADR-0006. The timer, the clip and the loop node between them are in `TimelineNodes.h`
(`docs/node-io.md`). A lane and a modulator follow the same anchors and write their
control as steps on its value wire, so every change is heard on its own frame and a
song with automation renders the same at every block size (ADR-0012, `docs/daw.md`).

## Supernodes and history

A supernode owns its embedded graph *by value*: placing it snapshots it. Its boundary
nodes determine its outer face on demand. During compilation the engine recursively
resolves connections through the boundaries and enumerates primitives; it does not
materialize a second flat Graph. Supernodes and boundaries do not execute. Running
each supernode as a mini-engine was rejected because of per-level copies and per-path
latency at the wrong abstraction. See ADR-0001.

Sprint 1 (2026-07-27) delivered the kernel, offline CLI and block-processing
contract: `Node` exposes ports, `prepare`, `process` and `latencySamples`, while
`ProcessContext` supplies frame count, block start, audio/event views and `valueAt`.
Values were corrected from fixed-size to size-free. Sprint 2 (2026-07-30) proved
the milestone graph is bit-identical flat, in a supernode and nested one level
deeper, and independent of block size. These are historical results, not current
test counts. Definition/instance propagation and supernode import are deferred;
Save/Open of an ordinary graph prepares for later reuse without implementing import.

Sprint 2 did not deliver outer-port rename/reorder or shared definition-to-instance
propagation. Later identity work settled stale-exposure semantics with ids and
RESTRICT; do not treat the older index-based fragility as an open constraint.

## Implementation conventions

- C++20, two-space indent and a 90-column limit, enforced on added and changed
  lines by [`check_line_length.py`](../scripts/check_line_length.py). One class per
  concern; `PascalCase` types, `camelCase` methods, trailing-underscore private members,
  `kPascalCase` constants, not SCREAMING names. Header declarations use
  `#pragma once`; kernel implementation belongs in `kernel/src/`. Use fixed-width
  integers for contractual frames, ports and ids, `std::size_t` for indices,
  floats for samples and doubles for phase/time math.
- Floating-point flags: the root `CMakeLists.txt` passes `-ffp-contract=off` to GCC and
  Clang, Emscripten's and clang-cl included, and MSVC keeps its default `/fp:precise`, so
  no build fuses operations and arithmetic gives the same bits in every build. Never fast
  maths (`-ffast-math`, `/fp:fast`), relaxed SIMD or flush-to-zero.
- Kernel code never names or interprets a media concept. Subtype ids are opaque
  `uint32` values; connection checking compares them for equality. Typed payload
  access uses `memcpy` and requires trivially copyable types, never aliasing casts.
- A new primitive subclasses `Node`, declares ports with `addInput`/`addOutput` and
  implements `process()`. Node-owned changes to ports are allowed while authoring;
  constructors are not the only declaration opportunity. Nodes write all outputs
  each block and never keep views after the call. Block size is dispatch granularity,
  not behavior: timing and output must not change with block size. Two kinds of node
  fall outside this: one that reads only `valueAt(0)` (above, ADR-0012), and a hosted
  plugin, whose sound may depend on where the blocks are cut and on its own randomness,
  as in every host. The nodes around a plugin keep the rule, and a bounce always cuts
  the same blocks, so a plugin with no randomness of its own bounces alike on any
  machine (`.scratch/plugin-hosting/grilling.md`, R2 Q1).
- Authoring/compile errors throw `std::invalid_argument` with short lowercase
  `"context: what went wrong"` messages. Processing asserts instead of throwing;
  the kernel block loop does not allocate (the documented v1 `EventBuffer::push`
  exception remains, with a value's writes and an event or value delay that holds
  more in flight, or a bigger value, than its compile made room for). Comments explain
  why and state invariants rather than restating code.
- Test observable invariants with doctest, one layer per test file; name tests as
  sentences stating those invariants. Use odd or prime frame offsets that cannot
  accidentally align with blocks. Keep helper nodes in test files. Build fresh
  graphs for independent renders: nodes hold state. The purity test (`kernel_purity`)
  covers the kernel and the workspace with one word list. It strips comments, splits
  code into whole words at punctuation, digits and camelCase boundaries, and fails on
  a listed word or its plural: `MidiBlock` fails, `temporary` does not. The
  `purity_check` test runs it on planted sources in both layers.

## Related contracts

- `docs/graph-editor.md`: editor interactions, node settings and execution contracts.
- `docs/node-io.md`: what each node does: MIDI files, the timeline, the soundfont, the
  mixer, value, line, modulator and controller nodes, and the device nodes.
- `docs/graph-persistence.md`: Save/Open, id restoration and content codecs.
- `docs/daw.md`: the command-line DAW: project shape, commands, views and bounce.
- `docs/daw-gui.md`: the DAW's window, its layers and its build check.
- `docs/windows.md`: native Windows build, tests and editor setup.
- `docs/web.md`: the web build, the render surface a page calls, its version and
  manifest, its CI job and its local build.
- `.scratch/graph-editor/planning.md`: ticket links and recorded verification evidence.
