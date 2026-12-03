# Probe: does the block loop survive a real driver callback and a mid-stream recompile?

Type: prototype
Status: resolved
Blocked by: 07

## Question

Everything built so far is offline — the render CLI, and every invariant test that compares
sample vectors byte-for-byte. Three expensive-class unknowns are currently theoretical
because nothing has ever run under a real callback: non-static latency, thread safety
between audio and editing, and recompiling without a dropout.

This is a **spike**, and deliberately not the device-IO work — that lands much later, with
JUCE. No JUCE commitment here; throwaway code.

- Drive the existing block loop from a real hardware callback (WASAPI directly is enough
  on this Windows platform; the WinMM `waveOut` sink in
  [node I/O](../../../docs/node-io.md) waits on a buffer queue rather than serving a
  callback) with genuinely unstable block sizes.
- Force one recompile mid-stream — the simplest structural edit available — and measure
  whether audio glitches, drops, or survives.
- Report numbers, not opinions: what was the callback deadline, what did the compile cost,
  where did allocation happen. The kernel's rule is no allocation in the block loop, with
  `EventBuffer::push` a documented exception — does that hold under a real callback?
- Note whether any of this contradicts the settled device-boundary decisions (block size
  never the time unit, device-ness in the boundary node).

Outcome: converts three speculative unknowns into measurements, and tells the ordering
whether live editing is a near or far claim. Depends on ticket 07 because "the simplest
structural edit" needs to be a defined operation first.

## Answer

**The block loop survives a real callback; the recompile does not, and every reason is the
Engine's lifecycle.** Driven from a WASAPI callback at up to 438 distinct block sizes, the
output equals the offline render bit for bit, and the slowest callback used 1.3% of its period.
A swap after one added node restarts the song from its top with a click. It drops to silence
for as long as the old Engine outlives the new one's `prepare()`. A probe-only Engine that
does not re-prepare or release the nodes it carries over, and that carries the stream clock
across, swaps with no audible trace: its output is bit-identical to a render that was never
interrupted. Live editing reads as a near claim, gated by ticket 10.

**Ran before its blocker.** The user chose on 2026-11-28 to run this probe before map ticket
07. Ticket 07 has not defined an edit, so the probe measures the simplest structural edit the
authoring API has today. It calls `Graph::addNode` for one *unwired* node, builds a new
`Engine` from the edited graph on the editing thread, and swaps it in at a block boundary.
That limits the answer, as the last section says.

**Probe:** branch `prototype/realtime-callback-probe` (commit `48326b9`; the run used
`a9b4639`, which differs from it only in a comment), directory
`.scratch/roadmap/prototypes/08-realtime-callback/`, one command `run.ps1` (Windows, MSVC,
Release-equivalent `/O2 /DNDEBUG`). It compiles the shipped `kernel/src` with the probe, and
the raw output of the run cited here is `results-2026-11-28.txt` beside it. The branch gets no
implementation PR. Setup:

- **Device:** the default output device, **WASAPI shared mode, event-driven**: the audio
  engine signals once per period and the thread fills what the buffer has room for. Its mix
  format was 48 kHz, 8 channels, float32, with a 10 ms period and a 1056-frame (22 ms) buffer.
  Exclusive mode was not run, so the device stayed open to other applications and no setting
  changed.
- **Graph:** 19 primitives from `nodes/` plus a user-space boundary node, so 21 nodes once the
  edit adds one. A held chord plays
  through a voice allocator, sine synths and mixes at about −32 dBFS. An arpeggio behind a
  zero gain keeps events flowing every 125 ms. The boundary node owns nothing of the device:
  the callback hands it the device buffer before each `process()`.
- **Yardstick:** the same graph built fresh and rendered offline in 480-frame blocks. An
  allocation hook replaces `operator new` and records every audio-thread allocation with its
  stack.
- **Runs:** four, each about 6 s with the edit at 3 s:
  - the device's own blocks;
  - a 22050 Hz stream, which the 10 ms period does not divide;
  - each callback split into random sub-blocks, as a host splitting at automation points
    does;
  - a swap published three callbacks after the compile.

  Each run went through two builds: the shipped kernel, and a **control** whose `patched/`
  copy of `Engine.h`/`.cpp` removes the three lifecycle effects named below. The control is
  measurement, not a proposed API.

### Block sizes and the callback deadline

| run | block sizes seen | queued at wake (deadline) | `process()` per callback p50 / p99 / max |
|---|---|---|---|
| device blocks, 48 kHz | 480 (and one 960 after the prefill) | 12.0 ms | 23 / 35–39 / 120–127 µs |
| resampled, 22050 Hz | 220 and 221 alternating | 15.0 ms | 16 / 25–30 / 61–75 µs |
| host split, 48 kHz | 438 distinct, 1 to 480 frames | 12.0 ms | 26–27 / 44–57 / 70–88 µs |

- Shared mode at a rate the period divides delivers **constant** blocks. The driver only
  varies them when it resamples to a rate the period does not divide, and then by one frame.
  On this device, widely varying sizes came only from the host-style split: in shared mode
  they are a host's doing, not the driver's.
- The deadline at each wake is the queued audio: the 22 ms buffer minus the 10 ms the device
  had taken, so 12 ms at 48 kHz. The slowest whole callback across all eight runs took
  133 µs, 1.33% of a period.
- In 4,856 callbacks there were **0 underruns** (a wake with nothing queued) and 0 late wakes
  (more than 1.5 periods apart).
- **Block size is never the time unit, confirmed under a real callback.** Every run's capture
  before its swap is bit-identical to the 480-frame offline render. That includes the 220/221
  and random-split runs, whose block boundaries seldom fall where the render's do.

### What the compile cost

| step | time | allocation |
|---|---|---|
| `Graph::addNode` (the edit) | 7–16 µs | 4 allocations, 280 B |
| new `Engine` (flatten, order, wiring, `prepare`) | 55–142 µs | 460 allocations (470 in the control), 138 KB at 48 kHz |
| wait for the next block boundary | 8.6–9.7 ms | none |
| delete the old `Engine` | 19–38 µs | 291 frees (292 in the control) |

All of this ran on the editing thread, and no callback was inside `process()` while any
compile ran. Edit to audible is at most one period, almost all of it the wait for the boundary.

Offline, compile cost grows faster than the graph: a chain of gains costs 18 µs at 21 nodes,
0.31 ms at 210, 6.2 ms at 2,100 and 258 ms at 21,000. Each tenfold step cost 20 times and then
42 times more, because `flatten` scans every connection for every input
(`kernel/src/Flatten.cpp:95`), which is quadratic in graph size. Off the
audio thread this costs edit latency, not deadline. At 21,000 nodes the graph itself loads
the CPU to 69% of real time, so graphs that size have bigger problems.

### Glitches and dropouts

- **Shipped kernel: the swap restarts the song.** In all four runs the capture after the
  swap equals the offline render *restarted from frame 0*, bit for bit, for two reasons:
  - The new Engine's stream clock starts at 0 (`Engine.h:38`), so `TriggerAtNode(0)` fires
    again.
  - Its constructor re-`prepare()`s every node (`Engine.cpp:258`), which resets each MIDI
    block's cursor, each voice allocator and each synth's phase.

  The jump is a click. At 48 kHz the largest sample step near the swap is 0.0075, nine times
  the largest anywhere in the reference (0.0008). At 22050 Hz it is 0.0102 against 0.0018.
- **Shipped kernel, delayed swap: a 30 ms dropout.** The old Engine's last 1,440 frames are
  exact zeros, starting at the very frame where the compile finished. The new Engine's
  `prepare()` reset the nodes the old Engine was still processing, because both Engines share
  the graph's node objects. This is a data race between the editing thread's `prepare()` and
  the audio thread's `process()`. At normal timing it stayed hidden only because the prepare
  loop, the last few microseconds of a 0.1 ms compile, fell between two callbacks every time.
  A slow `prepare()`, such as one that opens a device, or a swap held for a boundary exposes
  it.
- **Control: no trace of the swap.** All four runs are bit-identical to the uninterrupted
  render, and the largest step near the swap is within the reference's. For this edit, three
  changes are enough for a recompile without a dropout:
  - no re-prepare of a node that is already running;
  - no `release()` by the outgoing Engine of a node the incoming one runs;
  - the stream clock carried across the swap.

  Nothing in the block loop, the node interface or the device boundary had to change.

### Allocation in the block loop

The no-allocation rule holds in steady state and breaks at every Engine's birth.

- In the shipped runs each Engine made **11 allocations on the audio thread**, all in its first
  block:
  - 9 in `EventBuffer::push`: 4 from `MidiBlockNode`, 4 from `VoiceAllocatorNode` and 1 from
    `TriggerAtNode`;
  - 2 in `ValueSlot::set` from `ConstFloatNode`.

  It also made 2 frees, of the storage a growing event buffer abandons. Between those first
  blocks, about 300 callbacks per Engine of steady event traffic allocated nothing.
- Every Engine starts with empty event and value storage, so **every recompile repeats the
  start-up allocations on the audio thread**. Not only in its first block: in two of the
  control runs, the arpeggio's first event after the swap allocated 7 and 9 blocks later. The
  `EventBuffer::push` exception is therefore not a start-up cost once recompiles are routine.
- **`ValueSlot::set` allocates too**, on a slot's first write. The kernel contract in
  `docs/project-foundations.md` names only the push exception. A comment in `Buffers.h:102`
  calls value writes a known question for a real-time engine.
- Engine construction and teardown allocated nothing on the audio thread, because the probe
  deletes the retired Engine on the editing thread. Deleting it on the audio thread would move
  its 291 frees there.

### The device-boundary decisions

No contradiction.

- **Block size never the time unit:** held, bit for bit, as above.
- **Device-ness in the boundary node:** held for the data. The probe's boundary node is
  user-space code and the kernel did not change. Under a callback, though, the node cannot
  own the device. Whoever owns the callback drives `Engine::process` and must outlive every
  swap, which is the plugin-guest shape the map already describes. The shipped
  `AudioOutputNode` closes any open device at the start of `prepare()` before opening a new
  one, and closes it again in `release()` (`AudioOutputNode.cpp:95`, `:78`). A recompile
  would therefore reopen it, and the old Engine's teardown would then close the device the new
  Engine is using. That comes from reading the code, not from a run.

One kernel-contract statement *is* contradicted: "the stream clock … never jumps"
(`project-foundations.md:48`). Every recompile jumps it back to zero.

### What this tells map ticket 10

The run makes ticket 10's premise audible: the shipped `prepare()` wipes state at every
recompile. It adds three things the ticket does not yet say.

1. **`prepare()` races `process()`.** The new Engine prepares on the editing thread while the
   old one is still processing the same node objects. A re-prepare that writes anything
   `process()` reads is a data race whichever shape ticket 10 picks, a reason flag or two
   calls; the delayed-swap run is what it sounds like. A keep-state prepare must either touch
   nothing `process()` reads, or split into off-thread preparation plus an allocation-free
   commit at the swap.
2. **`release()` has the same problem in the other direction.** The outgoing Engine releases
   every node, including the ones the incoming Engine runs. `WavRecorderNode::prepare()` calls
   `release()`, which drops the take buffer (`WavRecorderNode.cpp:111`), and `AudioOutputNode`
   closes its device. Ticket 10 names only `prepare()`.
3. **For nodes that size nothing per port, skipping both is enough.** The control proves
   that. Ticket 03's third trigger, a node whose own port set changed and that resizes
   per-port storage, was not exercised.

### What the measured edit limits

- **The edit:** it added one unwired node. It did not connect or disconnect a wire, delete
  anything, or change a port, so the edit itself changes no output. Ticket 07 may define edits
  as commands batched into one recompile, or as something finer than a whole-graph recompile.
  The swap measured here is the coarse whole-graph one.
- **Not measured:**
  - Latency that changes at runtime: PDC does not exist yet, so a latency change across a
    recompile was not measured and that unknown stays theoretical. The probe shows only that
    all Engine-owned storage is fresh in every Engine, which future delay lines would share
    unless handed over.
  - Value storage across a swap: a value output written only on change would read as zero
    after a swap. No node does that today: `ConstFloatNode`, the only value writer, writes
    every block.
- **Coverage:** one device and one machine, shared mode only. Exclusive mode, ASIO and a
  loaded system were not run.

**Ordering.** Live editing looks **near**, not far. The callback costs about 1% of a period.
Every defect of the recompile is either Engine-lifecycle work or ticket 10's contract, and none
is catastrophic-class. Ticket 10 becomes the gate for live editing, and its scope widens to
`release()` and the thread a re-prepare runs on. This answer does not change the order in
`docs/roadmap.md`.
