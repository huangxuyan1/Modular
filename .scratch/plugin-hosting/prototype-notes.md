# Prototype: a VST3 instrument as a Modular node

Type: prototype notes
Date: 2026-12-04
Status: evidence only; decides none of D1 to D7 in [research.md](research.md#open-decisions)

The question: can Modular host a VST3 instrument as a node today, with the SDK fetched
the way [research.md §1.2](research.md#12-how-a-host-fetches-and-builds-it-on-windows)
recommends? **Yes.** A throwaway `Vst3InstrumentNode` loads a fixture instrument built in
Modular's own CMake, renders the exact expected samples through a real `Engine` at six
block-size patterns, and runs under `GraphExecution`. The proof also found three things
the research did not say, one of them a concrete failure under today's threading (§Q4).

The prototype is a technical proof, not one of the prototype skill's two shapes (a logic
page or UI variants): the question is whether a build and an ABI work, so the artifact is
a console driver that prints every check. It lives on branch
`claude/prototype-vst3-instrument-node-0010c0`, under `prototypes/vst3/`, behind the
CMake option `MODULAR_PROTOTYPE_VST3` (OFF, and Windows-only). Nothing of it belongs on
`main` as is.

## How to run it

```
cmake -S . -B build/vst3proto -G "Visual Studio 17 2022" -A x64 -DMODULAR_PROTOTYPE_VST3=ON
cmake --build build/vst3proto --config Debug --target vst3_prototype --parallel
build/vst3proto/prototypes/vst3/Debug/vst3_prototype.exe
```

It prints each check as `[ok]` or `[FAIL]` and exits 0 only when all hold. On this run,
all 25 held in Debug and in Release.

With the option OFF (the default), `scripts/build_windows.ps1 -ExcludeDesktop` configures
with no fetch (no `_deps` folder), builds, and passes 11 of 11 tests, as before.

## What was built

| piece | file | what it is |
| --- | --- | --- |
| SDK fetch | `prototypes/vst3/CMakeLists.txt` | `FetchContent` of `vst3_pluginterfaces`, `vst3_base`, `vst3_public_sdk` at tag `v3.8.1_build_84`, shallow, into one `vst3sdk/` root laid out as the superproject lays it out |
| `vst3_proto_base` | same | 11 files from pluginterfaces and base, shared by host and fixture |
| `vst3_proto_hosting` | same | 13 host files (list below) |
| fixture | `prototypes/vst3/fixture/SinePlugin.cpp` | `ModularTestSine.vst3`: a sine per held note, separate processor and controller, no GUI, no params |
| bad fixtures | same file, and `not_a_plugin.cpp` | `ModularTestEffect.vst3` (only an `Fx` class), `NotAPlugin.vst3` (a DLL that exports nothing) |
| node | `prototypes/vst3/Vst3InstrumentNode.{h,cpp}` | `event<midi>` in, `audio<2>` out, `load(path)`, no editor, no state, no CC |
| driver | `prototypes/vst3/main.cpp` | the checks below |

The node's lifecycle is research §2.1's table as written: `load()` on the authoring
thread does module, factory, `PlugProvider` (create, initialize, connect), bus
arrangement and bus activation; `prepare()` does `canProcessSampleSize`,
`setupProcessing`, `setActive(true)`, `setProcessing(true)`, latency; `release()` undoes
the last two; the destructor terminates and unloads. `process()` translates note-on and
note-off `MidiMsg` events to `IEventList` events at the same sample offsets and points
the plugin's output bus straight at Modular's planar output buffers (no copy:
`HostProcessData::prepare(component, 0, kSample32)` allocates only the pointer arrays).

## Q1. The three-repository fetch, compiled in Modular's CMake

**It works on Windows with MSVC 19.43 and the Visual Studio 2022 generator.** The
installed CMake here is 4.0; no 3.20 binary was run. The prototype uses only commands
that exist in 3.20: `FetchContent_MakeAvailable` (3.14), `SOURCE_SUBDIR` (3.18),
`GIT_SHALLOW`, and a generator expression in `LIBRARY_OUTPUT_DIRECTORY`. Modular's root
`cmake_minimum_required(VERSION 3.20)` is unchanged.

**Files compiled for the host** (24 in all, with the shared base):

- pluginterfaces/base: `coreiids.cpp`, `funknown.cpp`, `ustring.cpp`, `conststringtable.cpp`
- base/source: `baseiids.cpp`, `fobject.cpp`, `fstring.cpp`, `fdebug.cpp`, `fbuffer.cpp`,
  `updatehandler.cpp`; base/thread/source: `flock.cpp`
- public.sdk/source/vst/hosting: `module.cpp`, `module_win32.cpp`, `hostclasses.cpp`,
  `plugprovider.cpp`, `connectionproxy.cpp`, `eventlist.cpp`, `parameterchanges.cpp`,
  `processdata.cpp`, `pluginterfacesupport.cpp`
- public.sdk/source: `vst/utility/stringconvert.cpp`, `common/commonstringconvert.cpp`,
  `common/threadchecker_win32.cpp`, `vst/vstinitiids.cpp`

The fixture adds 13: `main/pluginfactory.cpp`, `main/dllmain.cpp`, `vst/vstaudioeffect.cpp`,
`vst/vstcomponent.cpp`, `vst/vstcomponentbase.cpp`, `vst/vstbus.cpp`,
`vst/vsteditcontroller.cpp`, `vst/vstparameters.cpp`, `vst/vstinitiids.cpp`,
`common/pluginview.cpp`, `common/commoniids.cpp`, `base/source/timer.cpp`, and its own
source.

**What the superproject's CMake would have set, found by building:**

- `/Zc:__cplusplus`. The SDK detects C++20 through `__cplusplus`, which MSVC reports as
  `199711L` without this flag. `module_win32.cpp` then takes its pre-C++20 branch and
  fails to compile under Modular's C++20 (a `std::u8string` passed as `std::string`).
  It must be a PUBLIC option on the SDK target, since the node includes SDK headers too.
- `UNICODE` and `_UNICODE`, for the SDK's Win32 calls through the generic macros.
- `DEVELOPMENT=1` in Debug, `RELEASE=1` otherwise, for its debug helpers.
- The CRT needed nothing: both sides default to `/MD` (`/MDd` in Debug).

**Numbers** (this machine, parallel MSBuild, warm compiler; one run each):

| measure | result |
| --- | --- |
| fresh configure, option OFF | 2.3 s |
| fresh configure, option ON (includes the three shallow clones) | 11.9 s, so the fetch costs about 9.6 s |
| reconfigure, option ON, already fetched | 4.3 s (FetchContent re-runs three sub-builds to check; about 2 s) |
| on disk after the fetch | 35 MB: checkouts 23 MB (public.sdk 22 MB, of which `samples/` is 20 MB), `.git` about 13 MB |
| clean build, fixture with the shared base (Debug) | 6.1 s |
| clean build, host library (Debug) | 4.9 s |
| clean build, rest of the prototype: kernel, node, driver, second fixture (Debug) | 8.4 s |
| clean build of everything above (Release) | 14.8 s |
| no-change rebuild | 0.5 s |
| rebuild after touching the node | 1.8 s |
| rebuild after touching the fixture | 1.0 s |
| compiler warnings at Modular's warning level | 0 |

## Q2. The fixture without the admin-only symlink step

**Yes.** The fixture is a CMake `MODULE` library with suffix `.vst3`, written straight into
`fixtures/<config>/ModularTestSine.vst3/Contents/x86_64-win/`, the bundle layout of
research §1.4. No `vst3_cmake`, no `smtg_add_vst3plugin`, no symlink, no admin rights,
no install. It builds in **6.1 s** clean (with the shared base), **1.0 s** incremental.
`Module::create` accepts the bundle folder and finds the DLL inside it. No
`moduleinfo.json` was written, and none was needed to load it.

The fixture's sample *n* of a note is `velocity * 0.25 * sin(2π f n / rate)` from the
integer *n*, so it is block-size invariant by construction. The SDK's validator was not
run on it (that needs `vst3_cmake` and the validator's sources; see "Not tested").

## Q3. Load, prepare, events, render through a real Engine

**Yes, exactly.** The graph is `TriggerAtNode → MidiBlockNode → Vst3InstrumentNode →
CaptureSinkNode(2)`, six notes over 6000 frames at 48 kHz, including a note-off and a
note-on at the same frame. Each case builds a fresh `Engine` on the same graph, so the
plugin goes through `setupProcessing`/`setActive` again with a different
`maxSamplesPerBlock` each time.

| block pattern (max block) | max abs difference from the formula | equal to block 1 bit for bit |
| --- | --- | --- |
| 1 (1) | 0 | yes |
| 7 (7) | 0 | yes |
| 64 (64) | 0 | yes |
| 512 (512) | 0 | yes |
| 6000 (6000) | 0 | yes |
| 1, 7, 64, 512, 100, 3, 333 repeating (512) | 0 | yes |

The output is silent before the note-on at frame 100 and nonzero from frame 101 (the
sine's sample 0 is 0). No events were dropped (event list capacity 512, not the SDK's
default 50) and no `process()` call returned an error. Load took 14 ms in Debug.
`getLatencySamples()` read 0.

So the *host* is block-size invariant: it forwards sample offsets and buffers unchanged.
Whether a third-party plugin's output is invariant stays decision D3.

## Q4. Threads, and what breaks with `prepare()` on the worker

Each host-to-plugin call, with the thread it ran on:

| call | offline `Engine` on the caller's thread | under `GraphExecution` |
| --- | --- | --- |
| `Module::create` (LoadLibrary, `InitDll`, `GetPluginFactory`) | authoring | authoring (in `load()`) |
| `PlugProvider::initialize` (create, `initialize`, connect) | authoring | authoring (in `load()`) |
| `setBusArrangements`, `activateBus` | authoring | authoring (in `load()`) |
| `canProcessSampleSize`, `setupProcessing`, `setActive(true)`, `setProcessing(true)`, `getLatencySamples`, `getTailSamples` | authoring | **worker** |
| `process` | authoring | worker |
| `setProcessing(false)`, `setActive(false)` | authoring | **worker** |
| destructor: `terminate`, disconnect, `ExitDll`, `FreeLibrary` | authoring | authoring |

**Something does fail, and it is the SDK's own host code, not a plugin.** `PlugProvider`
connects processor and controller through `Steinberg::Vst::ConnectionProxy`, which
captures the thread it was created on and, in `notify()`, *discards every message sent
from any other thread*, returning `kResultFalse` (`connectionproxy.cpp`: "We discard the
message if we are not in the UI main thread"). The fixture sends its controller one
message from `setActive(true)`, as real plugins commonly do, and reports the result
through `getTailSamples()`:

- Engine on the authoring thread: delivered.
- Under `GraphExecution`: **refused**. The plugin keeps playing (peak 0.374 over about
  14,000 frames, clean stop to `Idle`, no error), but its controller never hears that
  the processor activated. With a real plugin that is a silently stale controller state
  or editor, not a crash.

This turns research §2.4's "many plugins tolerate it" into a concrete, reproducible
failure in Steinberg's own hosting helper, and strengthens the case for D4 option (b).
No other call misbehaved with this fixture; a plugin that checks its own thread would
fail further, which only real plugins can show.

## Q5. Bad inputs

Each gives a `std::runtime_error` from `load()` with a `vst3:` message, and no crash:

| input | message (paths shortened here) |
| --- | --- |
| a path that does not exist | `vst3: cannot load Missing.vst3: LoadLibraryW failed for path <absolute path>\Missing.vst3: <system text>` |
| a text file named `Text.vst3` | `vst3: cannot load Text.vst3: LoadLibraryW failed with error number: 193 for path <absolute path>` |
| an empty `Empty.vst3` folder | `vst3: cannot load Empty.vst3: LoadLibraryW failed for path <absolute path>\Empty.vst3\Contents\x86_64-win\Empty.vst3: <system text>` |
| a DLL with no exports | `vst3: cannot load NotAPlugin.vst3: The dll does not export the required 'GetPluginFactory' function` |
| a module whose only class is an effect | `vst3: ModularTestEffect.vst3 holds no instrument class` |

A node never loaded still prepares, renders silence and says `vst3: no plugin loaded`
in `warnings()`, and the rest of the graph runs.

Two problems with the SDK's error text:

- **It embeds the absolute path**, user folder included. Research §2.6 suggests passing
  `Module::create`'s `errorDescription` into a warning; ADR-0007 keeps user names out of
  project files, and a warning listing could carry them to the screen or a log. The real
  node should word its own message from the bundle name and keep the SDK's text out of
  anything saved.
- **The system text is in the ANSI code page, not UTF-8.** `FormatMessage` output came
  through as mojibake on this non-English Windows. A real node should use the error
  number, or convert the text itself.

## Q6. What the research got wrong or left out

1. **`SOURCE_SUBDIR` is unnecessary**: none of the three repositories has a top-level
   `CMakeLists.txt` (their CMake lists live in the superproject and `vst3_cmake`), so
   `FetchContent_MakeAvailable` has nothing to run. Harmless to keep.
2. **The compile settings** (§Q1): `/Zc:__cplusplus` is required under C++20 with MSVC,
   plus `UNICODE` and `DEVELOPMENT`/`RELEASE`. The research mentioned only the CRT.
3. **The host file list** needs `common/threadchecker_win32.cpp` (`ConnectionProxy` uses
   it) and `common/commonstringconvert.cpp` beyond the research's list. The fixture,
   with no editor, still needs `common/pluginview.cpp` and `common/commoniids.cpp`,
   because `EditController` references `EditorView`.
4. **Thread affinity is enforced by the SDK's own hosting code** (§Q4), not only by some
   plugins.
5. **`errorDescription` is not fit for a warning as is** (§Q5).
6. **`PlugProvider` is built around globals**: the host context comes from a
   process-wide singleton (`PluginContextFactory`), and its errors go only to a
   process-wide `std::ostream*` set by a static `setErrorStream`. Neither is
   thread-safe, and errors are not returned. It works for one authoring thread; the real
   ticket may prefer its own small create-initialize-connect function (about 60 lines in
   `plugprovider.cpp`) that returns its errors.
7. **Fetch size**: research §1.3 estimated 18.4 MB of repository history. A shallow fetch
   at the tag left about 13 MB of `.git` and 23 MB of checkout, 35 MB on disk, most of it
   `public.sdk/samples/`, which a host never compiles.
8. **The SDK offers no MIDI-to-event helper for hosts.** `utility/midiconvert.h` only
   converts value ranges; the translation in research §2.2 is Modular's to write, as the
   research assumed. It does ship `utility/processdataslicer.h`, a candidate for the
   re-blocking option of D3 (not read closely here).

Everything else checked held as the research said: the bundle layout, `Module::create`
handling the folder, `InitDll`/`ExitDll`, the category and subcategory test for an
instrument, `HostProcessData`, `EventList` capacity, `setBusArrangements` then reading
the arrangement back, and the lifecycle mapping onto `prepare`/`process`/`release`. The
first node needed no kernel or workspace change.

## What the real tickets should do differently

- **Ticket 1 (load by path):** take the file list above, not research §1.2's; set
  `/Zc:__cplusplus`, `UNICODE` and `DEVELOPMENT`/`RELEASE` on the SDK target as PUBLIC
  usage requirements; drop `SOURCE_SUBDIR`; write the fixture straight into a bundle
  folder as here. Word load errors from the bundle name, never from `errorDescription`.
  Consider writing the provider instead of using `PlugProvider`'s globals. Expect about
  10 s of fetch on a clean configure and about 20 s of clean build; cache `_deps` in CI
  keyed on the tag.
- **Ticket 2 (plays notes):** the render and block-size checks here are the tests to
  keep. Size the `EventList` in `prepare()` (512 worked); keep the zero-copy output.
- **Ticket 3 (`GraphExecution` threading):** now has a failing case to test against. A
  fixture that sends a message from `setActive` and reports delivery shows the bug under
  today's `GraphExecution` and its fix. The probe here abuses `getTailSamples()` for
  that; the real fixture should report through its state chunk or a param.
- **A real fixture** should add what this one lacks: a param mapped to CC 7, a state
  chunk, a settable latency and tail, and a refusable sample rate (research §4.1).

## Not tested

- **CMake 3.20 itself**: only 4.0 is installed here. The commands used exist in 3.20.
- **The `windows-2022` CI runner**: all numbers are from this machine.
- **The SDK validator** on the fixture.
- **Any third-party plugin**, by rule. So no plugin that checks its thread, needs a COM
  apartment, has a single-component controller, or refuses stereo was seen.
- **CC, pitch bend, program change through `IMidiMapping`**, state chunks, Save/Open,
  latency reporting, and a plugin that refuses `setupProcessing`: none is in this slice.
- **The web presets**: the option is guarded by `WIN32 AND NOT EMSCRIPTEN`, but no web
  configure was run.
