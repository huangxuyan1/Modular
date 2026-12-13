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

- [x] A value wire carries, for each block, the value it holds from the block's first
      frame and any steps inside the block, each at its frame: "from this frame on, the
      value is these bytes". The bytes stay opaque and nothing in the kernel interpolates.
      *`ValueSlot` in `Buffers.h` and `kernel/src/Buffers.cpp`; the kernel copies the
      bytes and compares them for equality, nothing else.*
- [x] `valueAt(offset)` returns the value in force at that frame. Its signature does not
      change and `Node` does not change.
      *`kernel_tests`: "a value step inside a block is read from its own frame".
      `git diff origin/main -- kernel/include/modular/Node.h` is empty.*
- [x] A node that drives a value wire still writes it every block (ADR-0011), and writes
      its steps beside that, in frame order. A writer that writes only its value, as every
      node does today, makes a block with no steps, read exactly as today.
      *`set()` is a step on frame 0 and `step(offset, value)` adds one. `kernel_tests`:
      "a writer that writes only its value makes a block with no step".*
- [x] Steps belong to the block they are written in. The next block holds the last step's
      value from its first frame until its writer writes. Several steps on one frame: the
      last written holds. A step out of frame order is an assertion, since process paths
      do not throw.
      *`kernel_tests`: "a step belongs to its block, and the next block holds its value
      from the first frame" and "of several steps on one frame the last written holds".
      The two assertions are in `ValueSlot::stepBytes`; no test runs into them, since an
      assertion ends the program.*
- [x] A reader can find a block's steps without asking every frame, to work in runs
      between them. How it finds them is this ticket's to choose and to document in the
      kernel contract.
      *`ValueView::nextStep(offset)`: see "Decided here". `kernel_tests`: "a reader finds
      a block's steps without asking every frame". Documented in `Buffers.h` and in
      `docs/project-foundations.md`.*
- [x] An unconnected value input still reads zero. Storage an Engine owns starts empty in
      the next one (ADR-0011); every writer writes each block, so nothing depends on a
      step surviving a recompile.
      *`kernel_tests`: "an unconnected value input reads zero at every frame and has no
      step" and "a step written in one Engine is not held by the next".*
- [x] Writes may still allocate, the realtime probe's open finding; nothing here claims
      otherwise.
      *A write may grow the slot's vectors. The Engine's own part, a block's start, does
      not allocate: it moves the last step's bytes within the storage the slot holds.*

**The readers**

- [ ] Every node that reads a control reads the steps from their frames; none stays
      block-latched. The gain and the pan node start their 5 ms ramp on a step's frame.
      The mute-solo gate and the any-set node write their output's steps on the frames
      their inputs step. Ticket 01's select passes its chosen input's steps, its sum
      steps wherever an input steps, and its decibels-to-gain node turns each step.
      *Done for the gain, the pan node, the mute-solo gate and the any-set node, each
      through `forEachRun` (`ValueRuns.h`). **Open:** the select, the sum and the
      decibels-to-gain node are ticket 01's, which had not merged when this was written
      (PR 100). They are extended here once it has.*
- [x] A render with no step inside a block is unchanged bit for bit.
      *Every suite that compares renders passes unchanged; see "Checks".*

**The falsifying diff**

- [x] A kernel change that makes `valueAt` ignore its offset again, kept as a diff beside
      the spec. Applied, the step tests below fail. Ticket 15 runs the claim's demo
      against it once; it is not part of any build.
      *[`block-latched-kernel.diff`](../block-latched-kernel.diff); see "The falsifying
      diff, applied" below.*

**Proof**

- [x] Kernel tests with helper nodes: a writer's steps at odd frames read by `valueAt` at
      every frame; values held across blocks; several steps on one frame; steps through
      supernode boundaries and fan-out; a writer that writes only its value reading as
      today, bit for bit; a new Engine starting empty; an unconnected input reading zero;
      a render with steps the same at several block sizes, 1 and an odd prime among them.
      *Eleven new cases at the end of `tests/test_kernel.cpp`; block sizes 1, 7, 61, 127,
      480, 4096 and 5000.*
- [ ] Node tests: the gain and pan ramps from a step's frame, the gate's and the any-set
      node's output steps, and the select, the sum and the decibels-to-gain node passing
      steps, each identical at several block sizes with odd and prime step frames.
      *Seven new cases in `tests/test_mixer_nodes.cpp`, at block sizes 1, 7, 64, 509 and
      4096. **Open:** the select, the sum and the decibels-to-gain node, as above.*
- [ ] The milestone, grouped and nested renders and the node, mixer, DAW and window
      suites pass unchanged.
- [ ] The kernel purity check passes.
- [ ] `docs/project-foundations.md`: the kernel contract's "block-latched" value line
      becomes "a value wire carries steps". `docs/node-io.md` says how the readers follow
      steps.

**Shared files.** The gain and the mixer nodes' header, which no other ticket touches
now; ticket 01's chain nodes, once it has merged.

## Decided here (the step interface)

The ticket left the reader's way to find steps to this ticket. These are the choices
made; the kernel contract in `docs/project-foundations.md` and the comment above
`ValueSlot` in `Buffers.h` state them for every later reader and writer.

- **Writing.** `ValueSlot::set(value)` is unchanged for every writer of today and now
  means a step on frame 0. `step(offset, value)` and `stepBytes(offset, data, size)` add a
  step, in frame order. So a writer has one idea to hold, a step, and `set` is its
  first-frame case.
- **Reading.** `ValueView::valueAt<T>(offset)` keeps its signature. `nextStep(offset)`
  returns the frame of the first step after `offset`, or the block's frame count when
  there is none. A reader works in runs: `[at, nextStep(at))` holds one value. With
  several inputs a run ends at the smallest of their `nextStep(at)`, which is why this
  was chosen over a list of steps to iterate: a node with several value inputs needs no
  merge of its own.
- **A step to the bytes already in force is no step.** The kernel compares the bytes for
  equality, as it compares subtype ids, and still never interprets them. Without this, a
  writer that writes the same value again would make a step inside one block and none
  where the same frame is a block's first, so a reader that counted steps would depend
  on the block size. With it, what a reader finds inside a block follows from the value
  at each frame alone.
- **A reader acts on the value, never on the fact of a step.** A block's first frame
  carries no mark of a change, since one change is a step inside one block and the first
  frame of another. A reader keeps what it last acted on, as `ValueRamp` does.
- **The Engine begins each value output's block.** Before any node runs, it folds the
  last block's final step into the value the block starts with and drops the steps, so
  a step belongs to its block. It also tells the slot the block's frame count, for the
  assertion on a step past the block's end. This does not allocate, so the kernel's
  block loop still allocates nothing of its own.
- **Assertions.** A step before one already written, and a step past the block's last
  frame, assert. Where asserts are compiled out, a step out of order holds from the
  latest frame written, and a step past the end is never read in its block and becomes
  the next block's first-frame value.
- **Size-free steps.** `ValueView::bytesAt(offset)` returns the bytes in force at a
  frame, and replaces `data()` and `size()`, which had no offset and so could only be
  block-latched. `getText` (`Payloads.h`), their one caller, takes the frame.
- **`forEachRun`** (`nodes/include/modular/nodes/ValueRuns.h`) cuts a block into runs
  over a node's value inputs. The four readers use it, and the three of ticket 01 will.
  A block of no frames gets one empty run, so a node that writes a value output in its
  runs still writes it every block, and the gain still takes its target then, as before.
- **The falsifying diff** latches `ValueView::bytesAt`, the one place a view reads its
  slot, so `valueAt` and `bytesAt` both ignore their offset. `nextStep` still reports
  steps there: a reader's runs then all read the block's first value, which is the
  block-latched kernel.

## Delivery record

**Built.** Branch `claude/auto-02-value-steps-144466`, from `origin/main` at `662646b`.

- *The kernel.* `ValueSlot` carries steps and `ValueView` reads them (`Buffers.h`,
  `kernel/src/Buffers.cpp`). `Engine::process` begins every value output's block.
  `ProcessContext::valueIn` hands the view the block's frame count. `Node.h` is
  untouched.
- *The nodes.* `ValueRuns.h` is new. `GainNode` (`BasicNodes.h`), `PanNode`,
  `AnySetNode` and `MuteSoloGateNode` (`MixerNodes.h`) read their value inputs in runs.
  `ValueRamp.h`'s comments say a target is taken on a run's first frame; its code is
  unchanged. `getText` takes a frame.
- *Docs.* The kernel contract's value line in `docs/project-foundations.md`; "Following
  steps", "Smoothing", "Any set" and "The gate" under the mixer nodes in
  `docs/node-io.md`.
- *The diff.* `.scratch/automation/block-latched-kernel.diff`.

**Red and green.** Each test was written before the code it needed.

- `kernel_tests`, in order: the step read from its frame did not compile, as `step` did
  not exist; with a slot that kept steps, it passed. "A step belongs to its block"
  then failed 158 assertions, the second block reading the first block's old value
  before frame 97; the Engine's block start made it pass. "A reader finds a block's
  steps" did not compile until `nextStep` existed. "A step to the value already in
  force is no step" failed until the slot compared bytes. The cases for one frame's
  several steps, size-free steps, a writer of its value only, an unconnected input, a
  new Engine, supernodes with fan-out and the block sizes passed when written: they
  hold the rest of the contract in place.
- `mixer_node_tests`: the two gain cases failed at every block size but 1, the two pan
  cases the same, then the any-set case and the gate case, each before its node read
  steps. The mute case, a gate feeding a gain, passed when written.
- Each node case compares a render whose changes arrive as steps inside blocks with the
  render the suite already trusted, the same changes set on a value source between two
  blocks cut at their frames, sample for sample, at block sizes 1, 7, 64, 509 and 4096.

**The falsifying diff, applied.** With `git apply
.scratch/automation/block-latched-kernel.diff`, `kernel_tests` fails 9 of its 78 cases
and `mixer_node_tests` 7 of its 34: every step case but "a writer that writes only its
value makes a block with no step" and "an unconnected value input reads zero at every
frame and has no step", which hold in a block-latched kernel too. Every case that
existed before this ticket passes there. The diff applies to a checkout with either
line ending and was taken back with `git apply -R`.

## Review

**2026-12-13, `/code-review`** over `git diff origin/main...HEAD` at `a3472eb`, Standards
and Spec in parallel sub-agents.

*Standards.* No hard breach of a documented rule and no bug found in the new kernel
code: `Node.h` and `valueAt`'s signature unchanged, the slot's code in `kernel/src/`,
typed access by `memcpy`, process paths asserting, no listed word in the kernel. Fixed:
- A block's start could allocate, copying the last step's bytes into the first-frame
  value, while the foundations doc says the kernel's block loop does not allocate. It
  now moves the bytes inside the storage the slot holds and swaps the two buffers.
- Two test lines of 91 columns are wrapped.
- `Step::begin`, an offset and no iterator, is `bytesBegin`.
- A comment says why a view keeps the block's frame count beside its slot's: the empty
  slot an unconnected input reads is shared and never begun.

Declined, as judgement calls:
- The gate and the any-set node share a shape, as the gain and the pan node do. Each is
  a few lines round `forEachRun`, which already holds what they share.
- `forEachRun` looks each port up once a run. A block has few runs, and the lookup is a
  search of a node's own ports; keeping views instead would need storage sized between
  blocks in every node with a varying count of inputs.
- A step past a block's end with asserts compiled out becomes the next block's first
  value. The contract calls it an assertion; "Decided here" says what happens then.

*Spec.* Nothing missing beyond the items held open for ticket 01, and no requirement
found wrongly built. Each line it was asked to check holds, and the falsifying diff was
confirmed to latch `valueAt`, to apply, and to be in no build. It reported, for the
user:
- **Not asked for by the spec:** a step to the bytes already in force is no step; and an
  assertion on a step past the block's last frame. Both are recorded under "Decided
  here".
- **Kernel surface changed beyond adding steps:** `ValueSlot::get`, `data` and `size`
  and `ValueView::data` and `size` are gone, `ValueView` is built from a slot and a
  frame count, and `getText` takes a frame. Nothing outside the changed files called
  them.
- **Held by reading, not by a test:** the two assertions, since an assertion ends the
  program.
- **"Bit for bit"** rests on the existing suites passing unchanged, not on a stored
  render from before this branch. Ticket 01's fixture, a bounce saved by the program
  built at `662646b`, gives that comparison once this branch is on top of it.
