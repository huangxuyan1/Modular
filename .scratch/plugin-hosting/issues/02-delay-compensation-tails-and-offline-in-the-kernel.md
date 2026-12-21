# 02: Delay compensation, tails and offline in the kernel

**What to build:** the kernel's three media-free changes. The Engine lines up every node's
inputs whatever the nodes before it delay, in all three domains; a node can report a tail;
`PrepareInfo` says whether a run is offline. No plugin is involved. See the
[spec](../spec.md): "The kernel".

**Musician.** Nothing visible yet. A test graph with a node that delays by 37 frames on
one branch and none on the other mixes the two exactly in line, at every block size.

**Blocked by:** None (can start immediately).

**Status:** done

**Suggested model:** Fable: the kernel's compile, three domains and the carry-over of
ADR-0011 meet here, and a mistake reaches every node.

**Files:** `kernel/include/modular/Node.h` (`tailSamples()`, `PrepareInfo::offline`),
`kernel/include/modular/Engine.h`, `kernel/src/Engine.cpp`, `kernel/src/` (a new private
file for the delays, if wanted), `tests/test_delay_compensation.cpp` (new),
`scripts/check_kernel_purity.cmake`, `tests/test_purity_check.cmake`,
`docs/project-foundations.md`, `CMakeLists.txt` (the test target only).

- [x] Compile reads every primitive's `latencySamples()`, works out each node's path
      latencies and adds a delay on each input whose path is shorter than the node's
      longest. Audio is delayed per channel; events move their frames forward across
      blocks in their order; values delay the value and its steps (ADR-0012).
      *`Engine::Impl::compile` sums latencies in topological order and puts an
      `AudioDelay`, `EventDelay` or `ValueDelay` (`kernel/src/Delays.{h,cpp}`) on each
      input that needs one. Tests: "two branches, one through a node that delays 37
      frames, meet in line" (two channels), "marks on a shorter path move forward across
      blocks, in their order", "a level's steps on a shorter path arrive on the frame the
      audio does".*
- [x] The delays are the Engine's own buffers, allocated at compile on the compiling thread;
      `process()` allocates nothing new for them.
      *Each input's delay is held in the Engine's wiring for that node and built in
      `compile()`. An audio delay never allocates in `process()`. An event or value delay
      allocates only past the room its compile made; see "Decided here", room for events
      and values.*
- [x] The Engine reports the path latency into any node, and the longest sum of tails
      along a path into any node.
      *`Engine::pathLatency(const Node&)` and `Engine::pathTail(const Node&)`. Both throw
      for a node the Engine does not run, a supernode among them.*
- [x] A path latency past the bound this ticket sets (at least 10 s at the rate) is a
      compile error naming the node.
      *Ten seconds at the rate. Test: "a path latency past ten seconds at the rate is
      refused, naming the node", flat, as a sum of two, and inside a supernode.*
- [x] A recompile (ADR-0011) after a node's latency changed carries every node over; the
      changed delays start empty.
      *Test: "a recompile after a latency changed carries every node, and only the changed
      delay starts empty". Delays that did not change go on; see "Decided here".*
- [x] `Node::tailSamples()`, defaulted to 0; `PrepareInfo::offline`, defaulted to false and
      passed through on a recompile as the client set it.
      *A new `Engine(Graph&, const PrepareInfo&)` takes it; the old constructor builds a
      run that is not offline. Test: "a run is offline only when its client says so, and a
      recompile keeps that".*
- [x] The purity word list gains `plugin`, `vst`, `vst3`, `clap` and `steinberg` (spec),
      unless a word already in kernel or workspace code forces a narrower one, which the
      ticket reports.
      *No word forced a narrower one: the kernel and the workspace name these words only
      in comments. `vst3` is caught as `vst`, since the check splits words at digits; the
      list says so and the self-test plants `vst3` and `Vst3Module`.*

**Proof**

- [x] Kernel tests with plain test nodes, at block sizes 1, 7, 64, 97, 509 and 512: two
      branches, one delayed by a prime number of frames, mix in line; an event and a value
      step on a delayed path arrive on the frame the audio does; a chain of two delaying
      nodes adds; a node fed by three paths of three latencies; a recompile that changes a
      latency; a tail summed along a path.
      *`tests/test_delay_compensation.cpp`, target `delay_compensation_tests`, 13 cases.
      Every sound case runs at the six sizes; one also changes the size from block to
      block, and one puts the delaying node inside a supernode.*
- [x] A test of the purity check's new words.
      *`tests/test_purity_check.cmake`: each new word alone, `Vst3Module`, `clapHost`,
      `plugins` and `"Steinberg"` fail; `clapper`, `pluggable` and `vstack` pass.*
- [x] `docs/project-foundations.md`'s kernel contract names the three changes.
      *Under the delay compensation bullet: Delays, Tails, Offline; the carry-over bullet
      and the no-allocation convention follow.*

## Decided here

Nobody could be asked while this was built (the user's word of 2026-12-18). Each choice
below is the ticket's, for the user's review.

- **The bound is ten seconds at the rate**, the least the spec allows: 480000 frames at
  48 kHz. It bounds what one delayed input can allocate (about 1.9 MB a channel at
  48 kHz). Plugin latencies are milliseconds to a second or so, so a longer bound buys
  nothing but memory a broken plugin can claim. A rate of 0 or less has a bound of 0.
- **The error names the node whose own latency takes a path past the bound**, not the
  node the path reaches: that is the node to change. It is checked on the path coming
  out of every node, so a last node that reports more than ten seconds is refused even
  though nothing after it needs a delay. The kernel has no names, so it names the node
  by its id in its own graph and by each supernode around it:
  `engine: node 3 in supernode 1 makes a path latency of 480001 frames, past the 480000
  (10 s) allowed at this rate`. A client can map that to its own names.
- **A delay that did not change goes on through a recompile.** The ticket says the
  changed delays start empty. Starting every delay empty would drop a delayed path's
  sound for the delay's length at every edit, so an edit made while playing would be
  heard as a gap on every track lined up with a latent one. A delay is the same when it is
  on the same input of a carried node, fed by the same output, with the same type and
  length; its content is handed over at the swap, which cannot fail. Matching the source
  too means an input moved to another output starts empty, as a wire does, rather than
  playing out what the old one sent. ADR-0011 gains a dated line saying so.
- **Tails are read when asked, latencies at compile.** A latency sizes the delays, so the
  compile reads it once and a change needs a recompile. A tail sizes nothing; reading it
  when a client asks (between blocks, on the thread that runs them) counts a tail that
  grew since the compile, such as a longer reverb set while playing.
- **A path's tail does not include the node's own**, and a latency is no tail: a client
  adds the path latency itself when it rings out a bounce.
- **Room for events and values.** Events and values have no bound the kernel knows: any
  number of events can share a frame, and a value is size-free. Room is made at compile
  and reused. An event delay holds 256 events before its ring grows. A value delay's
  changes in flight are on different frames within its length, because a change to the
  bytes already kept is no change and a change due within the block goes straight out.
  So a ring as long as the delay never grows, and the ring is that long up to 1024 frames.
  Each change reserves 16 bytes. Past that room the ring doubles on the block loop, which
  `docs/project-foundations.md` now lists beside `EventBuffer::push()` and a value's
  writes. A ramp drawn on automation's 1 ms grid fills that room only behind a delay of
  about a second.
- **A delay starts empty.** For its length an audio delay plays silence, an event delay
  sends nothing and a value delay reads as an empty value, zero. This is also so when
  nothing ran before it, at the start of a run.
- **An unfed input is never delayed:** a default delayed is the same default.
- **`Buffers.h` befriends the value delay**, so that the delay can begin each block of the
  delayed wire as the Engine does for every other value wire. The file is not in this
  ticket's list; no other plugin-hosting ticket lists it either.
- **The glossary** gains "Path latency" and "Tail", and its "Compile" entry names delay
  compensation. The cycle error no longer says that cycles need delay compensation, which
  is now built; it says breaking one with a delay is not.
- **The new test target links Node's raw file system and memory growth in the `web`
  build**, as the newer test targets do; its longest delays need the memory.

## Delivery record

**Built.** Branch `claude/plugin-02-kernel-pdc`, from `origin/main` at `0d4d2ea`.

- *The kernel.* `kernel/src/Delays.{h,cpp}` (new) hold the three delays, a ring queue
  and the audio storage they share with the Engine. `Engine.cpp` sums the latencies,
  checks the bound, builds the delays, runs each just before its node, hands unchanged
  ones over at a recompile, and answers `pathLatency` and `pathTail`. `Engine.h` gains
  the `PrepareInfo` constructor and the two queries. `Node.h` gains `tailSamples()` and
  `PrepareInfo::offline`. `Buffers.h` befriends the value delay. The cycle error's
  wording changed in `Engine.cpp` and `Flatten.cpp`.
- *Purity.* `scripts/check_kernel_purity.cmake` and `tests/test_purity_check.cmake`.
- *Docs.* `docs/project-foundations.md` (the kernel contract, the carry-over and the
  no-allocation convention), ADR-0011's dated line, and `CONTEXT.md`.
- *Tests.* `tests/test_delay_compensation.cpp` and its target `delay_compensation_tests`
  in `CMakeLists.txt`, with `kernel/src/Delays.cpp` added to `modular_kernel`.

**Red and green.** Each test was written before the code it needed, at the Engine's
public seam with plain test nodes.

- The two branches met out of line (the direct one 37 frames early) until the compile
  added audio delays. The chain's test did not compile until `pathLatency` existed;
  the three paths passed once it did.
- The marks arrived on their sent frames, and the level's steps on theirs, until the
  event and the value delays existed.
- The bound's four cases and the refused recompile failed (the last crashed, as the
  spent Engine processed) until the compile checked the bound.
- The latency-change recompile failed only on the delays that had not changed (silence
  from frame 1009, a mark and a step lost in flight) until they were handed over.
- The tail and the offline tests did not compile until `tailSamples()`, `pathTail()` and
  `PrepareInfo::offline` existed. The tail test's own expected value was wrong once
  (2007 for 2000) and was corrected.
- The purity self-test failed on the new words until the list had them.
- After review, the moved-input test failed (the old source heard from frame 1009) with
  the source left out of the match, and passed with it.
- The supernode, mixed-size and past-the-room cases passed when written: they hold the
  rest in place.

**Review** (`/code-review` over `origin/main...HEAD`, two independent reviewers).

- *Standards.* No breach of naming, indent, error form, purity or test conventions.
  Acted on:
  - "Allocates nothing" overstated the event and value delays; the comments now say
    when they may allocate.
  - ADR-0011 still said Engine storage starts fresh; it gained a dated line.
  - The stale cycle message, `compile()` comment and glossary entry were updated.
  - The "(10 s)" literal now comes from the constant, the uint32 clamp went, and
    `kMost` is renamed.
  - The CMake comment now explains the `web` link options.

  Left as they are, as judgement calls:
  - `nameOf` walks the hierarchy again only on the error path, rather than every
    compile keeping a path per node.
  - The three domain cases share the `delayed` helper and differ only in their storage
    types.
  - The tests spell out their graphs.
  - `AudioStorage` lives beside the delays, which read and own it.
- *Spec.* Every Proof item has a test, the API serves tickets 06, 08 and 10, and the
  open choices fit the spec. Acted on:
  - Carry-over matched no source, so a moved input would play out its old source; it
    now matches the feeding output too, with a test.
  - A value delay's room was a fixed 64; it is now its length up to 1024, which never
    grows below that, as "Decided here" explains.

  Recorded rather than changed:
  - `Buffers.h` lies outside the Files list (no other ticket lists it).
  - The bound is checked on the path out of every node.
  - A rate of 0 has a bound of 0.

**CI's `web` job, first run.** `web_smoke` failed its memory check: "rendering a clip
again and again does not grow the module memory". It requires the heap in use after each
of 21 renders to stay within 8 bytes. It ranged from 346400 to 346416 bytes, where `main`
holds 346400 after every render. Nothing of the change outlives a render: the web
instrument builds an Engine per render, and its graph needs no delay. The cause was the
compile's two new per-node vectors of latencies, one freed with the compile and one with
the Engine. They left small free chunks where later allocations that outlive the render
landed, with remainders the allocator cannot split. The latencies now live on the
resolved nodes the compile already allocates, so a compile that needs no delay allocates
nothing new for compensation. Locally, with emsdk 6.0.13 and the `web` preset, the heap
after each of 21 renders is 346400 bytes on `main`, varied 346400–346416 before the fix,
and is 346400 after it.

**Checks.** On the final tree, with `origin/main` at `63e2c57` (automation 23, PR 125)
merged in:

- `scripts/build_windows.ps1` in Debug built every target and ran 40 of 40 tests, the
  `desktop` ones included. That covers the milestone, grouped and nested renders and
  ADR-0011's carry-over (`kernel_tests`, 78 cases, 16733 assertions), the node, mixer,
  value and modulator suites, the DAW's and the window's suites, the web render core's
  golden clips and both purity tests.
- `delay_compensation_tests`: 14 cases, 296 assertions.
- Before the merge, in Release: `kernel_tests` and `delay_compensation_tests` pass.
- The `web` preset, built locally with emsdk 6.0.13 for every target: under Node, 22 of
  34 tests pass, `kernel_tests`, `delay_compensation_tests`, `web_core_tests` and
  `web_smoke` among them.
  - The 12 that fail are `authoring_tests` and eleven DAW suites. They fail on this
    Windows host only, because Node joins a Windows drive path as a relative one, so a
    test's files are not found.
  - CI's `web` job, on Linux, passed every one of them on this branch before the fix.
- Also passing: `check_docs.py`, `git diff --check`,
  `check_line_length.py origin/main HEAD` and `check_public_content.py origin/main
  HEAD`.

**Not run here.** The `web` suite's 12 file-using tests, on a Linux host, which CI's
`web` job runs. Release in full, which CI's build job runs. Nothing was listened to:
no plugin is involved, and the claim's sound tests come with later tickets.
