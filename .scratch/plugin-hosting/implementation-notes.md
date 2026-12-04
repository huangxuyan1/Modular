# VST3 instrument node: implementation notes

Type: implementation notes for tickets 1 and 2 of [research.md §6](research.md#6-proposed-ticket-cut)
Date: 2026-12-04
Status: draft; every decision below is provisional until the user rules on it

What was built: the `MODULAR_VST3` build option and the SDK fetch, Modular's own fixture
plugins, `Vst3InstrumentNode` in `nodes/`, its tests and its docs
([node-io.md](../../docs/node-io.md#vst3instrumentnode),
[windows.md](../../docs/windows.md#vst3-instrument-hosting),
[THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)). It follows
[prototype-notes.md](prototype-notes.md#what-the-real-tickets-should-do-differently).
The kernel, `workspace/` and `apps/` are untouched.

The throwaway prototype under `prototypes/vst3/` is removed from this branch, since the
node, the fixtures and the tests cover all it showed except the thread probe (below).
It stays on its own branch, `claude/prototype-vst3-instrument-node-0010c0`.

## Decisions taken provisionally

The user's decisions ([research.md, Open decisions](research.md#open-decisions)), each
taken as the research recommends, none settled:

- **D2, how the build takes the SDK:** three repositories (`vst3_pluginterfaces`,
  `vst3_base`, `vst3_public_sdk`) at the pinned tag `v3.8.1_build_84`, shallow, compiled
  by Modular's own CMake (`cmake/PluginSdk.cmake`). ON in the `windows` preset, absent
  under Emscripten and on other platforms.
- **D3, block-size invariance:** hosted plugins are outside the contract. The node
  forwards the Engine's blocks unchanged; its output is invariant exactly when the
  plugin's is. The invariance tests run on Modular's fixture. Not yet written into
  `docs/project-foundations.md`, which is the user's to change once D3 is ruled.
- **D5, in-process hosting:** yes, stated in the node's header and docs. A crashing
  plugin takes the app down.
- **D6, the fixture:** Modular's own, `tests/fixtures/vst3/TestInstrument.cpp`, built as
  three bundles plus a non-plugin DLL. The SDK's sample instruments are not built.
- **D7, the name:** the docs say "VST3 instrument hosting". The only names carrying VST
  are the node's class (`Vst3InstrumentNode`, its files), the option `MODULAR_VST3`, the
  fixture folder `tests/fixtures/vst3/` the brief named and the test source
  `test_vst3_instrument.cpp`. Targets are `modular_plugin_sdk`, `modular_plugin_host`,
  `modular_plugin_instrument`, `plugin_instrument_tests`.

Not taken, and so not built: **D1** (how a project names a plugin: no Save or Open) and
**D4** (`prepare()`/`release()` on the authoring thread: `GraphExecution` unchanged; the
node's docs say what that costs today).

Node-level choices made here, as AGENTS.md lets a phase decide node policy:

1. **Modular loads the library itself** (`LoadLibraryExW`, `GetPluginFactory`,
   `InitDll`/`ExitDll`) instead of the SDK's `VST3::Hosting::Module`. Each failure then
   has its own wording and Windows' error number, and nothing of the SDK's
   `errorDescription` (absolute paths, ANSI text) can reach a message. It also searches
   the library's own folder for its dependencies (`LOAD_WITH_ALTERED_SEARCH_PATH`).
2. **Its own create-initialize-connect** (about 50 lines, `Plugin::start`) instead of
   `PlugProvider`: one host context per node, no process-wide error stream, errors
   thrown. It runs PlugProvider's sequence: create and initialize the component, create
   and initialize the controller from its class id (or use the component when it is
   both), connect them, hand the controller the component's state.
3. **Processor and controller are connected directly**, not through the SDK's
   `ConnectionProxy`, which drops messages sent from a thread other than its creator's
   (prototype Q4). Under today's `GraphExecution` such a message now arrives, on the
   worker thread, instead of vanishing. That is still a thread-rule breach; D4 is the fix.
4. **Its own bus buffers** instead of `HostProcessData`: the main output points at the
   node's port (no copy), every audio input reads a silent buffer and every other
   output writes to a discard buffer, all sized in `prepare()`. `HostProcessData` with no
   buffers would hand a plugin with an audio input null channel pointers.
   So the compiled host files are `hostclasses`, `eventlist`, `parameterchanges`,
   `pluginterfacesupport`, `stringconvert`, `commonstringconvert`, `memorystream` and
   `vstinitiids`, not the prototype's 13: `module`, `module_win32`, `plugprovider`,
   `connectionproxy`, `processdata` and `threadchecker_win32` are left out.
5. **A CC step is the old value at k - 1 and the new value at k.** Research §2.2 said to
   send both at k; the SDK's `ParameterValueQueue::addPoint` replaces a point at an
   equal offset, so that collapses to a ramp from the block's start. The fixture reads
   points as the headers say (a line from the previous point), so the test "a CC 7 step
   lands on its frame" fails for a host that ramps; it was checked to fail with the
   k - 1 point removed.
6. **Each run starts every mapped param at its load-time value**, sent at frame 0 of
   the first block when it differs, so a second Engine on the graph renders the same.
7. **Mapped controllers are found at load**: all 16 channels by CC 0 to 127, channel
   pressure and pitch bend, through `IMidiMapping` on bus 0. Values are data / 127,
   pitch bend 14-bit / 16383. Program change is dropped (no `kIsProgramChange` lookup
   yet). Poly pressure goes as an event.
8. **Capacities**: 512 events per block (`kEventCapacity`), the rest dropped and counted
   in `droppedEvents()`, not a warning (ADR-0008: warnings read authored state). One
   parameter queue per mapped param. The SDK's queue reserves only 5 points, so
   `prepare()` grows each queue to 1025 (two per possible event, plus the run's reset)
   and empties it, which keeps its capacity; a step that would pass that is dropped and
   counted. The memory is 16 bytes a point per mapped param, about 16 KB each.
9. **Errors** throw `std::invalid_argument` with `vst3:` messages, as the house rule for
   authoring errors asks. The brief asked for "the bundle's file name and an error
   number"; only a failed `LoadLibraryExW` has a number (Windows' own), so the other
   cases (missing, empty bundle, no factory, no instrument class) are told apart by
   their wording instead. A path ending in a separator names the bundle before it. Prepare-time refusals (32-bit samples, setup, activation) are
   a warning and silence. A `process()` error result is silence for that block and
   nothing else, as research §2.6 recommends.
10. **Thread-safety of warnings**: the refusal and the latency are atomics, since under
    `GraphExecution` `prepare()` writes them on the worker while `warnings()` and
    `latencySamples()` read them on the authoring thread.
11. **The fixture's latency and tail are compile-time variants** (`ModularTestLatent`:
    37 frames, which it really adds, and a 480-frame tail), not params: the node has no
    way to set a plugin param, and latency is read in `prepare()`. It refuses 11025 Hz
    always. The tail is reported but nothing reads it (no `Node::tailSamples()`, §2.5).

## What the tests cover

`plugin_instrument_tests`, 16 cases, Debug and Release:

- loading the fixture by bundle folder and reading its class name;
- the exact formula at six block patterns (1, 7, 64, 512, 6000, and 1, 7, 64, 512, 100,
  3, 333 repeating), bit for bit equal across them, notes at odd and prime frames, a
  note-off and a note-on on one frame;
- silence before the first note-on and after the last note-off;
- a CC 7 step at frames 0, 1, 1009 and 1024 under four block patterns, and two CC 7
  values on one frame; a sweep of 200 steps in one block; an unmapped CC, pitch bend
  and program change changing nothing;
- a second Engine rendering the same after a CC moved the volume;
- a node never loaded: silence, one warning, a sibling playing; a refused rate: silence,
  a warning, a sibling playing, and the warning gone once a later prepare succeeds;
- latency 0 before prepare, 37 after, and the latent fixture's output shifted by 37;
- a second load replacing the plugin; a failed load keeping it;
- each load error (missing, text file, empty bundle, no factory, effect only) and that
  none carries the folder.

Three mutations of the node (no k - 1 point, no reset at a run's start, ignoring a
refused setup) each turned the intended test red. The implementation was ported from
the prototype before most tests were written, so those checks stand in for red-first.

## Not tested

- **Any third-party plugin**, by rule: a single-component plugin, one with audio inputs,
  one that checks its thread, needs a COM apartment, or refuses stereo were not seen.
- **The SDK validator** on the fixture.
- **CMake 3.20**: only 4.0 is installed here. The commands used exist in 3.20.
- **The `windows-2022` runner's** fetch and build times. CI has no cache step, so none
  was added (`.github/` is outside this branch's own sections); each Windows job pays the
  fetch, about 10 s. A cache keyed on the tag is a small later change.
- **That `process()` allocates nothing** is argued from the SDK's source, not measured.
- **The web presets**: the option is never defined under Emscripten, but no web
  configure was run here (CI's `web` job runs one).
- **Under `GraphExecution`**: no test runs the node on its worker. The prototype's
  thread probe was not kept; ticket 3 (D4) should bring back a fixture that reports
  message delivery, through a param or its state rather than `getTailSamples()`.
- **Poly pressure, channel pressure and pitch bend**: translated, but the fixture maps
  only CC 7, so only an unmapped bend is tested.

## Ticket 5, provisional slice: a plugin on a DAW track

Built on this branch's node, before the user ruled on D1 to D7, so it is provisional
throughout: `track plugin <track> <VST3 plugin>` in `daw_cli`, `pluginInstrument` and
`replaceInstrument` in `apps/daw/`, `daw_plugin_tests`, a thread probe in the fixture,
[docs/daw.md, Plugin tracks](../../docs/daw.md#plugin-tracks) and the hand check
[try-it.md](try-it.md). Decided here, each the user's to overturn:

- **The command replaces an instrument**; a track still starts from `track add` with a
  soundfont, and `track sound` puts a soundfont back on a plugin track (preset 0:0).
- **The plugin's path lives in a `daw.plugin` annotation** on the instrument's
  supernode, as a whole path. Nothing saves it: it is only what the views and the
  unsaved-changes snapshot read. This does not settle D1.
- **Save refuses any project with a plugin track** and names the tracks; no codec was
  added. The snapshot describes a plugin node by its class name only, so `quit`, `new`
  and `open` still notice unsaved changes.
- **Latency is not compensated**, in play or bounce.
- **Threads (the D4 question, for the DAW only).** `Playback::start` already builds the
  play loop's Engine on the command thread and `stop` destroys it there, so
  `prepare()`/`release()` (setupProcessing, setActive) run on the command thread and
  only `process()` on the play thread. The fixture's probe shows it, and shows the
  processor's activation message reaching the controller on the command thread. The
  Q4 loss does not happen here, and nothing in `kernel/` or `workspace/` changed.
  `GraphExecution`, which the GUI uses, is unchanged and still has the problem.
- **The fixture gained a thread probe** (an exported `ModularFixtureThreads`), and
  sends its controller one text message on activation. Its sound is unchanged.

Not tested: any third-party plugin (none may be fetched), whether the sound is right on
a real device (no one listened), a plugin that needs a window message loop on the
command thread, and a plugin whose load or processing takes long enough to matter.
