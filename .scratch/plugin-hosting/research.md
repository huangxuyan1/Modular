# Hosting external plugins, starting with a VST3 instrument node

Type: research
Date: 2026-12-04
Status: needs the user's decisions (see [Open decisions](#open-decisions))

The question: how can Modular host external audio plugins, starting with a VST3 instrument
as a node? The user's aim, relayed by the planning hub: a node that supports external
plugins, starting with VST3 instruments, as "a very, very huge step toward a usable DAW".

This builds on [roadmap research 01](../roadmap/research/01-plugin-host-obligations.md),
which lists the *host obligations* of VST3, AU and CLAP and checks them against the kernel.
That checklist is not repeated here. This file covers what it left out: the SDK as a
dependency, the first node's design against today's code, saving, testing, a ticket cut
and the decisions that belong to the user. Nothing was downloaded, vendored or built.
Every SDK claim was read on the web from Steinberg's or the CLAP project's own pages and
repositories.

## Sources

Tags used below. Full URLs: the portal pages are under
`https://steinbergmedia.github.io/vst3_dev_portal/pages/`. The repository files are under
`https://raw.githubusercontent.com/steinbergmedia/<repo>/master/`.

| tag | source |
| --- | --- |
| `[versions]` | portal `Versions/Index.html` and `Versions/Version+3.8.1.html` |
| `[licence]` | portal `VST+3+Licensing/Index.html`, `…/Which+files+fall+under+which+license.html`, `…/Usage+guidelines.html`, `FAQ/Licensing.html`; `vst3sdk/LICENSE.txt`, `vst3sdk/README.md` |
| `[sdk-cmake]` | `vst3sdk/CMakeLists.txt`, `vst3sdk/.gitmodules`; `vst3_cmake/modules/SMTG_VST3_SDK.cmake`, `SMTG_AddCommonOptions.cmake`, `SMTG_SetupVST3LibraryDefaultPath.cmake`; portal `Tutorials/Using+cmake+for+building+plug-ins.html`, `Tutorials/Creating+a+plug-in+from+scratch.html` |
| `[platforms]` | `vst3sdk/README.md`; portal `What+is+the+VST+3+SDK/Index.html` |
| `[sizes]` | GitHub API `https://api.github.com/repos/steinbergmedia/<repo>`, field `size` (KB) |
| `[module]` | `vst3_public_sdk/source/vst/hosting/module.h`, `module_win32.cpp`, `plugprovider.cpp`, `hostclasses.h`, `processdata.h`, `eventlist.h`, `parameterchanges.h` |
| `[layout]` | portal `Technical+Documentation/VST+Module+Architecture/Index.html`, `…/Locations+Format/Plugin+Format.html`, `…/Locations+Format/Plugin+Locations.html`, `…/Change+History/3.7.5/ModuleInfo.html` |
| `[hdr]` | `vst3_pluginterfaces`: `base/ipluginbase.h`, `vst/ivstcomponent.h`, `vst/ivstaudioprocessor.h`, `vst/ivsteditcontroller.h`, `vst/ivstevents.h`, `vst/ivstparameterchanges.h`, `vst/ivstprocesscontext.h`, `vst/ivsthostapplication.h` |
| `[api]` | portal `Technical+Documentation/API+Documentation/Index.html` |
| `[seq]` | portal `Technical+Documentation/Workflow+Diagrams/Audio+Processor+Call+Sequence.html`, `…/Edit+Controller+Call+Sequence.html`, `…/Get+Latency+Call+Sequence.html` |
| `[host-req]` | portal `Technical+Documentation/Change+History/3.0.0/Host+Interfaces.html`, `…/Host+Requirements/Index.html` |
| `[midi]` | portal `Technical+Documentation/About+MIDI/Index.html`, `…/Change+History/3.0.1/IMidiMapping.html` |
| `[preset]` | portal `Technical+Documentation/Locations+Format/Preset+Format.html`; `vst3_public_sdk/source/vst/vstpresetfile.cpp` |
| `[samples]` | portal `What+is+the+VST+3+SDK/Plug-in+Examples.html`, `…/Validator.html`, `…/AudioHost.html`, `…/EditorHost.html`; GitHub API listing of `vst3_public_sdk/contents/samples/vst`; `vst3_public_sdk/samples/vst-hosting/validator/source/validator.cpp` |
| `[clap]` | `https://raw.githubusercontent.com/free-audio/clap/main/`: `LICENSE`, `README.md`, `CMakeLists.txt`, `include/clap/{version,entry,plugin,host,process,events}.h`, `include/clap/factory/plugin-factory.h`, `include/clap/ext/{note-ports,audio-ports,state,params,latency,tail,thread-check}.h` |
| `[repo]` | this repository, at the commit this file was written on |

## Summary

- **The licence no longer blocks anything.** Since 3.8 the VST 3 SDK is MIT `[licence]`. A
  public repository may fetch it or include it, provided the MIT notice goes with copies.
  The old GPLv3 / proprietary dual licence is gone `[licence]`. The VST *name and logo* are
  optional, and if used they carry trademark rules (see §1.1).
- **The SDK cannot be taken whole.** The superproject needs CMake 3.25 and Modular declares
  3.20 `[sdk-cmake]` `[repo]`. Its doc submodule is about 263 MB `[sizes]`, and it builds
  examples, VSTGUI and a validator by default. Plugin builds try to make admin-only symlinks
  `[sdk-cmake]`. Recommended: fetch the three source repos a host needs at a pinned tag and
  compile the few hosting files in Modular's own CMake (§1.2).
- **The first node needs no kernel change.** A `Vst3InstrumentNode` with one `event<midi>`
  input and one `audio<2>` output fits `prepare()`/`process()`/`release()` and the event
  offsets as they are. The kernel stays media-free (§2).
- **Four places in Modular do not fit as they stand:**
  - *Threads.* VST3 wants setup and teardown on one "UI" thread. `GraphExecution` builds
    the `Engine` (so runs `prepare()`) on its worker thread `[repo]`. The fix is a
    workspace change, not a kernel one (§2.4).
  - *Block-size invariance.* A third-party plugin cannot be made to promise it, and the
    bounce test requires "the same bytes at different engine block sizes" `[repo]` (§2.3).
  - *The linked-file rule (ADR-0007).* A plugin is installed software in a system folder,
    not source material beside the project. The relative path ADR-0007 requires is often
    impossible or meaningless (§3.1).
  - *The link loader.* It hands a node *bytes*. A plugin must be loaded from a *path*
    (§3.1).
- **Testing needs no third-party plugin.** Build a tiny deterministic instrument fixture of
  Modular's own against the MIT SDK. The SDK's own samples are optional second fixtures
  (§4).
- **CLAP would be cheaper to host, but it is not the better first target.** VST3 is what
  the user asked for and what installed instruments actually ship as. Keep the first slice
  from locking CLAP out (§5.8).
- **Proposed cut:** five vertical tickets (§6). Seven decisions belong to the user, each
  with a recommendation ([Open decisions](#open-decisions)).

## Where roadmap research 01 is now out of date

Research 01 was written before ADR-0002, 0003, 0004, 0007 and 0008. Its own preface calls
its Modular snapshots historical. The places a reader would now be misled:

- **§5.3, the 16-byte event payload.** Resolved by ADR-0002: the payload is 32 bytes, which
  holds VST3's 20-byte `NoteOnEvent`. Modular's MIDI payload is still the 3-byte `MidiMsg`
  (`nodes/include/modular/nodes/Payloads.h`), and the plugin node translates it.
- **§4.2, `audio<N>` as a count only.** Resolved by ADR-0003: `PortType` has an opaque
  `sub` plus `channels`. A stereo instrument output is `audio(2)` with subtype 0.
- **§3.1 and contradiction 6, "hundreds of ports".** Settled by ADR-0004 and the glossary's
  **Param**: params are not ports. Exposing a param as a port is a variable-arity edit,
  and ports are mutable in a graph.
- **§6.1 and contradiction 5, "no serialization exists".** Save/Open exists
  (`docs/graph-persistence.md`). ADR-0007 already splits *authored* data (stored) from
  *source material* (linked), which is most of the wording fix research 01 asked for. A
  plugin's state chunk is authored data in that sense. The plugin binary is neither (§3.1).
- **The "Not consulted … VST3 licence text was not read" line.** Now read. The licence is
  MIT (§1.1).
- **Still true and still open:** `Node::prepare` says "Called once by the engine at compile
  time" (`kernel/include/modular/Node.h`), which is roadmap ticket 10. `Node` has no
  `tailSamples()` (research 01 §7.3). There is no PDC, so `latencySamples()` is still read by
  nothing.

---

# 1. The VST 3 SDK today

### 1.1 Version and licence

- **Version.** The current SDK is 3.8.1, released 2026/08/11. Earlier releases were 3.8.0
  (2025/10/20) and 3.7.14 (2025/06/23) `[versions]`. The root `CMakeLists.txt` declares
  `VERSION 3.8.1` `[sdk-cmake]`.
- **Licence.** `LICENSE.txt` is the plain MIT licence `[licence]`. The portal says "Since
  version 3.8 VST 3 is licensed under MIT license". The README says licensing under GPLv3
  and the Steinberg proprietary licence "is no longer available" `[licence]`.
- **Not every file is MIT** `[licence]`:
  - pluginterfaces, base and public.sdk are MIT;
  - VSTGUI is under a BSD-style licence;
  - `mda-vst3` samples are BSD-style.

  A host that uses only pluginterfaces, base and public.sdk's hosting code is MIT
  throughout.
- **Public repositories are expressly allowed.** The licensing FAQ says a host's source may
  be shared on GitHub "including or referencing the SDK". The MIT copyright and licence
  text must accompany copies `[licence]`.
- **What this means for Modular.** Fetching the SDK at build time puts no SDK file in the
  repository, so no notice is needed in the repo. A binary release that includes SDK code
  would need the MIT notice in its credits. That is a distribution chore, not a blocker.
- **VST 2 is a different licence.** It remains under the separate proprietary VST 2
  agreement, which Steinberg stopped accepting in October 2018 `[licence]`. The FAQ also
  says VST 2 sources must not include `aeffect.h`/`aeffectx.h` `[licence]`.
- **Trademark and logo.** These are optional under MIT. If the VST name or logo is used,
  it "must comply with Steinberg's official trademark rules" `[licence]`. The rules
  `[licence]`:
  - the logo is used unaltered;
  - "VST" appears in no company or product name, nor variants like "VSTi";
  - the first use of "VST" carries ®, and the credits carry the registered-trademark line;
  - where VST is used, the logo appears on promoting web pages, in documentation and in
    the About box;
  - a compatibility claim needs a product built with the SDK and the logo near the claim.

  No signed agreement is mentioned `[licence]`. For Modular the safe path is to name the
  feature plainly ("VST3 instrument") in docs and never in a product name, and to defer
  the logo until a released app needs it. A node class called `Vst3InstrumentNode` is an
  identifier, not a product name. The README's prohibition reads as aimed at product and
  company names, but that reading is mine, not Steinberg's.

### 1.2 How a host fetches and builds it on Windows

**What Steinberg documents.**

- `vst3sdk` is a superproject with 7 git submodules (base, cmake, doc, pluginterfaces,
  public.sdk, tutorials, vstgui4), each with a *relative* URL. The README builds with
  `git clone --recursive` `[sdk-cmake]`.
- The root file needs `cmake_minimum_required (VERSION 3.25.0)` `[sdk-cmake]`. Modular's
  root needs 3.20 `[repo]`, so `add_subdirectory` on the superproject would raise
  Modular's minimum. The from-scratch tutorial still shows 3.15, but the root file is the
  real floor `[sdk-cmake]`.
- **Defaults are ON:** plugin examples, hosting examples, VSTGUI support, the validator run
  after each plugin build, and `SMTG_CREATE_PLUGIN_LINK` `[sdk-cmake]`. The plugin-link
  option is described as "Create symbolic link for each Plug-in (you need to have the
  Administrator right on Windows!". The README says to build with
  `SMTG_CREATE_PLUGIN_LINK=0` to avoid it `[sdk-cmake]`.
- The documented way to consume it from another project is `add_subdirectory` plus
  `smtg_enable_vst3_sdk()` `[sdk-cmake]`. **No primary source mentions `FetchContent`**,
  and the tutorial for using the SDK as an external project does not show its CMake
  wiring `[sdk-cmake]`.
- **Hosting library.** The SDK's `sdk_hosting` static library compiles these hosting
  files: connectionproxy, eventlist, hostclasses, module, parameterchanges,
  pluginterfacesupport and processdata. It also compiles stringconvert and vstinitiids,
  and links `sdk_common` (base, pluginterfaces, vstpresetfile) `[sdk-cmake]`.
  `plugprovider.cpp`, the helper that creates and connects component and controller, is
  *not* in `sdk_hosting` `[sdk-cmake]`.
- **The CRT.** `SMTG_USE_STATIC_CRT` defaults OFF, so the SDK uses /MD `[sdk-cmake]`. This
  must match Modular's runtime library choice for the same configuration.

**Supported platforms** `[platforms]`:

- Windows 11 on x86, x86_64, arm64 and arm64EC, with MSVC 2022 or 2026;
- Windows 8.1/10 on x86 and x86_64, with MSVC 2019 or 2022;
- macOS 10.14 to 26;
- iOS 13 to 26;
- Linux (Ubuntu 24.04, GCC 13.3+).

Modular's Windows CI image is `windows-2022` with Visual Studio 2022 `[repo]`, which is
supported.

**Emscripten.** Neither the README nor the platform list mentions WebAssembly
`[platforms]`. There is also a reason no statement is needed: a VST3 plugin is a native
DLL loaded with `LoadLibrary` (or `dlopen`) `[module]`, and a browser cannot load native
code. So the node, its codec and the SDK fetch must be absent from the `web` presets.
`docs/web.md` and the root `CMakeLists.txt` already gate on `EMSCRIPTEN` the same way
`[repo]`. Like the Windows-only `AudioOutputNode` codec, the VST3 codec should be
unavailable off its platforms, with the normal unsupported-kind error on Open
(`docs/graph-persistence.md`). Linux and macOS hosting are technically supported by the
SDK `[platforms]` `[layout]`, but Modular's GUI and device work is Windows-only today, so
the first slice should be Windows-only and leave the other two possible.

**Recommendation: do not use the superproject.**

1. Fetch only `vst3_pluginterfaces`, `vst3_base` and `vst3_public_sdk` at one pinned SDK
   tag, with CMake's `FetchContent` (`FetchContent_Populate` or `SOURCE_SUBDIR` pointing
   nowhere, so their own CMake never runs).
2. Compile the hosting sources listed above, plus `plugprovider.cpp` if used, as a Modular
   static library under `nodes/`, guarded by `if(WIN32 AND NOT EMSCRIPTEN)` and a
   `MODULAR_VST3` option.

This:

- keeps Modular's CMake minimum;
- skips the doc (about 263 MB), vstgui (15.7 MB) and tutorials repositories `[sizes]`;
- builds no examples and makes no symlinks;
- leaves the exact file list under Modular's control.

The cost: Modular must update that file list when it moves the pinned tag. That is the
same discipline as any pinned dependency. This is an inference from `[sdk-cmake]`. I did
not try it, because building was out of scope. The first ticket proves it.

### 1.3 Size

GitHub's `size` field is the git repository size in KB, not the checkout size `[sizes]`:

| repository | KB | needed by a host? |
| --- | --- | --- |
| vst3sdk (superproject only) | 2,746 | no, under the recommendation |
| vst3_pluginterfaces | 261 | yes: the interfaces |
| vst3_base | 568 | yes: `FUnknown`, strings, `FUID` |
| vst3_public_sdk | 17,610 | yes: hosting helpers; also holds every sample |
| vst3_cmake | 349 | only for building SDK sample plugins |
| vst3_doc | 269,681 | no |
| vstgui | 15,694 | no (editors and some samples only) |

A host-only fetch is about 18.4 MB of repository. A shallow clone at a tag will be
smaller. That figure is not measured.

### 1.4 The minimum hosting surface

Each item is what the first node must do, in call order.

1. **Find and load the module** `[module]` `[layout]`.
   - On Windows a plugin is a `Name.vst3` folder, with the DLL at
     `Contents/x86_64-win/Name.vst3` and resources and `moduleinfo.json` in
     `Contents/Resources/`. The single-DLL layout has been deprecated since 3.6.10 but is
     still loaded `[layout]`.
   - The SDK's `VST3::Hosting::Module::create(path, errorDescription)` handles both
     layouts and picks the architecture folder. It calls the optional `InitDll`, takes the
     required `GetPluginFactory`, and calls `ExitDll` before `FreeLibrary` `[module]`.
2. **Find the instrument class** `[hdr]` `[module]`.
   - `IPluginFactory::countClasses`/`getClassInfo`, extended by `IPluginFactory2`
     (subcategories, vendor, version) and `IPluginFactory3` (`setHostContext`).
   - An audio processor has category `"Audio Module Class"`, and an instrument's
     subcategories contain `"Instrument"`, for example `"Instrument"` or
     `"Fx|Instrument"` `[hdr]`.
   - The class id (`PClassInfo::cid`, 16 bytes) is the plugin's identity `[hdr]`.
3. **Create and initialize** `[module]` `[api]`.
   - `createInstance(cid)` gives the component (`IComponent` + `IAudioProcessor`), which
     is then `initialize(hostContext)`-ed with an `IHostApplication`.
   - Then the controller: query the component for `IEditController` (a single-component
     plugin), else create `getControllerClassId()` and initialize it.
   - Connect both ways with `IConnectionPoint`, which is what `PlugProvider` does
     `[module]`.
   - Processor and controller are normally separate. A plugin "CANNOT rely" on the
     connection being direct, and "should process without its controller" `[api]`.
4. **Arrange buses** `[hdr]`.
   - `getBusCount`/`getBusInfo` for `kAudio` and `kEvent`. Then `setBusArrangements` with
     `kStereo` on the main output; the plugin may answer `kResultFalse` and adapt, after
     which the host re-reads the arrangement (research 01 §4.2).
   - Then `activateBus` on the main audio output and the first event input. Buses start
     inactive, and the host activates them `[hdr]`.
5. **Set up processing** `[hdr]`.
   - `canProcessSampleSize(kSample32)`.
   - `setupProcessing({processMode, kSample32, maxSamplesPerBlock, sampleRate})`.
   - `setActive(true)`, then `setProcessing(true)`.
6. **Process** `[hdr]` `[api]`. Fill `ProcessData`:
   - `numSamples`;
   - one output `AudioBusBuffers` with `channelBuffers32` pointing at the two output
     planes;
   - `inputEvents` (an `IEventList` of `NoteOnEvent`/`NoteOffEvent`, each with
     `sampleOffset`);
   - `inputParameterChanges` (may be empty, but supply it: research 01 §5.6);
   - a `ProcessContext` with at least `sampleRate` and `projectTimeSamples`, the only two
     fields "always valid" `[hdr]`.

   The SDK supplies `EventList` (fixed capacity, default 50), `ParameterChanges` and
   `HostProcessData` `[module]`. Note `ParameterChanges` is marked "not threadsave!" and
   grows a `std::vector` `[module]`, so it must be sized before processing.
7. **State**: `IComponent::getState`/`setState`, then `IEditController::setComponentState`
   and the controller's own `getState`/`setState` (§3.2).
8. **Teardown**: `setProcessing(false)`, `setActive(false)`, disconnect, `terminate` the
   component, then the controller `[seq]` `[module]`. Release the objects, then the module.

**The host must also implement interfaces.** The 3.0.0 page lists these as mandatory to
implement: `IHostApplication`, `IComponentHandler`, `IEventList`, `IParameterChanges`,
`IParamValueQueue`, `IMessage`, `IAttributeList` and `IPlugFrame` `[host-req]`. The SDK's
`hostclasses.h` provides `HostApplication`, `HostMessage` and `HostAttributeList`
`[module]`. `IPlugFrame` belongs to editors, so the first slice can omit it (no
`createView`).

The host-requirements page adds two more obligations `[host-req]`:

- a host must support `IPlugInterfaceSupport`;
- a host that supports MIDI must support MIDI Learn.

The first is in `sdk_hosting` `[sdk-cmake]`. The second is UI behaviour that a host with
no editor cannot show; a conformant-in-full host owes it later.

**MIDI is not part of VST 3** `[midi]`:

- Note on, note off and poly pressure become events.
- CC, channel pressure and pitch bend become *parameter changes*. The host maps them by
  asking the controller's `IMidiMapping::getMidiControllerAssignment(bus, channel, cc)`
  for a `ParamID` `[midi]`.
- Program change maps to the parameter flagged `kIsProgramChange` `[midi]` `[hdr]`.

So translating a MIDI stream is real work in the node, not a byte copy.

---

# 2. The smallest honest slice

```
Vst3InstrumentNode  (nodes/, Windows only)
  in   midi   event(subtype::Midi)      MidiMsg payloads, sample offsets
  out  out    audio(2)                  planar float stereo
  authored    bundle path, class id, component chunk, controller chunk
  no editor, no audio input, no params as ports, no tempo input
```

It has the same face as `SoundFontNode` (`event<midi>` in, `audio<2>` out, `[repo]`). The
walking skeleton's Instrument role is "anything that turns MIDI events into audio", so
it slots in without a track change. The walking-skeleton spec says so in its user story 69
`[repo]`.

### 2.1 Lifecycle mapped onto `Node`

| VST3 obligation | where it goes in Modular | kernel change? |
| --- | --- | --- |
| Load module, enumerate factory, create and initialize component and controller, connect (UI thread) `[seq]` | An edit-only `load(path)` on the node, called by the app on the authoring thread, as `SoundFontNode::load` is. Not in `prepare()`. | no |
| `setBusArrangements`, `activateBus` (UI thread, Initialized or Setup Done) `[seq]` | At load, once the main output is known to be stereo. A plugin that will not give stereo is a load error (§2.6). | no |
| `setupProcessing(rate, maxBlock)`, `setActive(true)` (UI thread) `[seq]` | `prepare(PrepareInfo{sampleRate, maxBlockFrames})`. `PrepareInfo` carries exactly these two values `[repo]`. `processMode` = `kRealtime` for Play and `kOffline` for Bounce would need a third field (research 01 §1.5), so the first slice can use `kRealtime` for both. | no (optional `PrepareInfo` field later) |
| `setProcessing(true)` (UI or audio thread) `[hdr]` | First `process()` call, or end of `prepare()` | no |
| `process(ProcessData)` (audio thread) | `process(ProcessContext&)` | no |
| `setProcessing(false)`, `setActive(false)` | `release()`, which is "paired with every attempted prepare, including one that throws" `[repo]` | no |
| `terminate`, free module | Node destructor, on the authoring thread | no |

`prepare()` must allocate everything `process()` touches:

- the `EventList` capacity;
- the `ParameterChanges` queues for MIDI-mapped CCs;
- the `ProcessData` arrays.

Ticket 08 already found an Engine's start-up allocations on the audio thread
(`.scratch/roadmap/issues/08-realtime-callback-probe.md`). This node must not add to them.

### 2.2 Events: `MidiMsg` at an offset to `IEventList`

For each `Event` in `ctx.eventsIn(midi)`, read `MidiMsg` (`Payloads.h`) and translate it.
`sampleOffset = event.offset`, which already lies in `[0, numFrames)` and is sorted
`[repo]`. Research 01 §5.2 found no VST3 rule that events be sorted. CLAP requires it
`[clap]`, and Modular sorts anyway.

| MIDI | VST3 `[midi]` `[hdr]` |
| --- | --- |
| `0x9n` note on, velocity > 0 | `NoteOnEvent{channel n, pitch, tuning 0, velocity v/127, length 0, noteId -1}` |
| `0x8n`, or `0x9n` velocity 0 | `NoteOffEvent{channel, pitch, velocity, noteId -1}` |
| `0xAn` poly pressure | `PolyPressureEvent` |
| `0xBn` CC, `0xDn` channel pressure, `0xEn` pitch bend | `IMidiMapping` → `ParamID` → one point in that param's `IParamValueQueue` at `sampleOffset`; dropped if the plugin maps nothing |
| `0xCn` program change | the `kIsProgramChange` param, else dropped |

Rules that come with it:

- **The step trap.** A CC point at offset *k* > 0 is read by a spec-following plugin as a
  ramp from the previous block's value, not a step (research 01 §3.2) `[hdr]`. To step
  exactly, the host sends two points: the old value at *k*, then the new value at *k*.
  The SDK's own `ParameterChanges` allows this.
- **One queue per param per block** `[api]`.
- **Capacity.** The event list has a fixed capacity set at `prepare()`. If a block brings
  more events than that, the node drops the rest and counts them. The count is a
  candidate warning, but note ADR-0008's rule that warnings read authored state (§2.6).
- **No `ppqPosition`.** ADR-0002 already decided a Modular event carries no musical
  position. The node writes 0 until a tempo input exists (§5.3).

### 2.3 Block sizes, and the invariance a plugin cannot promise

**What VST3 asks for.**

- `ProcessSetup.maxSamplesPerBlock` is fixed while active.
- `ProcessData.numSamples` "must be a value between 1 and" it, and smaller blocks are
  normal `[api]`.
- A zero-sample call is a parameter flush `[api]`.
- The validator tests variable block sizes and parameter flushes `[samples]`.

Modular's Engine passes `numFrames <= maxBlockFrames` and varies it per call `[repo]`. So
`prepare()` hands `maxBlockFrames` to `setupProcessing`, and `process()` hands `numFrames`
through. The output planes are planar `float` and need no copy: `AudioView` channel
pointers become `channelBuffers32` directly. The first slice never sends a flush,
because nothing sends params while stopped.

**The real problem: block-size invariance.** Modular promises "block-size-invariant
processing" (AGENTS.md), and its tests compare output across block sizes. The walking
skeleton's bounce test wants "the same bytes at different engine block sizes" `[repo]`.

The VST3 sources I read state no invariance obligation; I found none `[api]` `[hdr]`.
Many plugins compute control-rate values once per block, so their output depends on
block boundaries. A host cannot repair that without re-blocking: feeding the plugin a
fixed internal block, which adds a block of latency and still breaks if the plugin has
internal state tied to call count.

So the node can promise only this: *it forwards the engine's blocks unchanged; its output
is block-size-invariant exactly when the plugin's is.* This is a contract exception the
user should rule on ([decision D3](#open-decisions)).

Testing can still assert invariance on Modular's own fixture plugin (§4), which can be
written to be invariant. That makes the test check the *host*, the thing Modular owns.

### 2.4 Threads, against what Modular does today

**What VST3 says.**

- Every audio-processor call except `process` is on the UI thread, and `setProcessing`
  may be on either `[seq]` `[hdr]`.
- "All Edit Controller methods must be called from the UI Thread" `[seq]`.
- Initialization runs on the UI thread, and so does every host function the plugin calls
  `[api]`.
- `restartComponent` "must be called in the UI-Thread context!" `[hdr]`.
- CLAP is stricter in words: the main thread is "the same OS thread throughout the
  lifetime of the plug-in" `[clap]`.

**What Modular does.**

- `GraphExecution::start` constructs the `Engine` *inside its worker `jthread`*. The
  Engine's constructor runs every node's `prepare()`, and its destructor runs `release()`,
  on the same worker thread that then calls `process()` `[repo]`
  (`workspace/include/modular/GraphExecution.h`).
- Edits and Save run on the caller's thread.

So with today's workspace, `setupProcessing`/`setActive` would run on the audio worker
while `initialize`, state calls and the destructor run on the authoring thread. That
breaks the "one UI thread" rule.

**What it would cost.** Many plugins tolerate it, because the calls never overlap. But a
plugin that checks its thread, or creates thread-affine objects (COM apartments, window
timers) in `setActive`, would misbehave. That is common in commercial instruments with
editors, and it is not a cost to discover by ear.

**Options:**

- **(a) Accept it in the first slice.** Note it in the node's header and the known-issues
  list. Zero code.
- **(b) Change `GraphExecution`.** Build the `Engine` on the calling thread (which is
  `prepare()`), hand it to the worker to run `process()`, and destroy it back on the
  calling thread after the worker stops (which is `release()`).

Option (b) is a **workspace** change; the kernel is unaffected. It is also the shape
ticket 08 found a recompile wants anyway: "off-thread preparation plus an allocation-free
commit at the swap" (`.scratch/roadmap/issues/10-prepare-on-recompile.md`). So the change
is not plugin-specific.

The cost of (b): `stop()` is nonblocking today ("the client remains responsive"), so a
caller-thread release needs a join point. That point could be the next edit, which
already waits for Idle.

Recommendation: (b), as its own small ticket before the node meets the DAW
([decision D4](#open-decisions)).

**The other direction: the plugin calls the host.** `IComponentHandler::restartComponent`,
`performEdit` and the `IConnectionPoint` messages must arrive on the UI thread `[hdr]`
`[api]`. In the first slice no editor exists, so a plugin calls back only in reaction to
host calls that are already on the authoring thread. The node records the restart flags
and does nothing else (§2.5).

### 2.5 Latency and tail

- **Latency.** `getLatencySamples()` may be read "[UI-thread & Setup Done]" `[hdr]`. The
  node reads it after `setupProcessing` and returns it from `Node::latencySamples()`.
  Nothing consumes that yet (no PDC, project-foundations). Instruments usually report 0,
  and for a lone instrument feeding a track, latency only offsets the whole track. A
  restart with `kLatencyChanged` means "The host has to deactivate and reactivate the
  plug-in" `[hdr]` `[seq]`. In Modular that is stop and Play again, which rebuilds the
  Engine. The first slice records the flag and needs no more.
- **Tail.** `getTailSamples()` `[hdr]` has no Modular consumer: `Node` has no
  `tailSamples()`, and roadmap research 01 §7.3 ranks adding one as "cheap now, expensive
  later". The walking skeleton's bounce keeps a ring-out of up to 2 seconds, cut where
  the sound falls below a level `[repo]`. That covers an instrument's release without
  asking the plugin. So the first slice needs no `tailSamples()`. A reverb-tailed
  instrument longer than 2 s is the trigger to add it, as a media-free kernel call that
  defaults to 0, like `latencySamples()`.

### 2.6 Failure modes

ADR-0007 and ADR-0008 already give the shape: a lost file means the project opens, the
node plays silence and says so in `warnings()`, and the other tracks play. ADR-0008
separates a *warning* (all still plays) from a *failure* (`errorMessage()`, the run
stops).

| failure | when seen | Modular behaviour (recommended) |
| --- | --- | --- |
| Bundle missing | load or Open | Node stays in the graph with its saved identity and chunks, `prepare()` succeeds, `process()` writes silence, warning `vst3: cannot find Name.vst3` |
| Wrong architecture (32-bit plugin, ARM-only), or `LoadLibrary` fails | load or Open | Same, with the loader's error text: `Module::create` returns an `errorDescription` `[module]` |
| No `GetPluginFactory`, or no class whose subcategories contain `Instrument`, or the saved class id is not in the factory | load or Open | Same, warning names the reason |
| Main output cannot be stereo, or no event input bus | load | A *direct* load (the user picking a plugin) throws, as `SoundFontNode::load` does on a bad file. On Open it becomes a warning and silence, so the project still opens |
| `setState` refuses the saved chunk | Open | Warning; keep the saved chunk unchanged so Save does not overwrite it with defaults (§3.2) |
| `canProcessSampleSize(kSample32)`, `setupProcessing` or `setActive` returns false, for example on an unsupported sample rate | `prepare()` | Silence plus a warning, not a throw, so one plugin cannot stop the other tracks. A throw from `prepare()` would stop Play for the whole project |
| `process()` returns an error result | `process()` | Write silence for that block and set an atomic flag. A per-block result is not authored state, so it is not a warning under ADR-0008's rule. Recommended: report it through `errorMessage()` only if it repeats, for example every block for a second. Otherwise ignore it. A user decision only if the user cares; the default is above |
| The plugin crashes (access violation), hangs or throws across the ABI | anywhere | **Not containable in-process.** An in-process host shares its address space with the plugin. A crash takes down `daw_cli` or the editor, and a hang in `process()` stalls `GraphExecution`. Only out-of-process hosting contains this (§5.5). The first slice should say so plainly rather than wrap calls in structured exception handlers, which cannot leave the plugin in a known state |

**One thread-safety point about warnings.** A refusal discovered in `prepare()` is not
"authored state". `warnings()` is read on the authoring thread, possibly while
processing, and must read only state "that stays stable then" (`Node.h`). A
prepare-time refusal written by the worker thread breaks that under today's
`GraphExecution`. Under option (b) in §2.4, `prepare()` runs on the authoring thread
and the problem disappears. That is a second reason for D4.

### 2.7 What needs a kernel, workspace, nodes or app change

| change | layer | needed for the first slice? |
| --- | --- | --- |
| `Vst3InstrumentNode`, module wrapper, MIDI → VST3 translation, host interfaces | `nodes/` (Windows only) | yes |
| A pinned SDK fetch and a host library, absent under Emscripten | build | yes |
| A codec for the node, with its plugin reference (§3) | `nodes/` codec plus `workspace/` link mechanism | yes, for Save/Open |
| Link resolution that yields a **path**, not bytes (§3.1) | `nodes/` `LinkedFiles` (it lives in `PrimitivePersistence.h`) | yes, or a plugin-specific resolver |
| `prepare()`/`release()` on the authoring thread (§2.4) | `workspace/` `GraphExecution` | recommended before the DAW ticket |
| An Instrument maker for a plugin, plus a CLI command | `apps/daw/` | yes, for the user to hear it |
| `Node::tailSamples()` | kernel, media-free | no; later (§2.5) |
| A `processMode` or offline flag on `PrepareInfo` | kernel, media-free | no; later |
| "prepare is called once" contract | kernel (roadmap ticket 10) | no: the first slice rebuilds the Engine on each Play, as today |

**The kernel needs nothing.** No kernel file has to name a plugin, a MIDI byte or a
speaker. The purity check is unaffected.

---

# 3. Saving

### 3.1 The plugin binary: a link, but not ADR-0007's link

ADR-0007 splits a node's data into *authored* data (stored in the project) and *source
material* (a "linked file", saved as "a path relative to the project file"). It says
"An absolute path is never written: it would put a user name into the file". And "Where
no relative path exists, Save refuses and names the file."

A plugin bundle is neither kind:

- **It is installed software, in system folders.** VST3 defines the Windows locations,
  in priority order `[layout]`:
  1. `%LOCALAPPDATA%/Programs/Common/VST3/` (per user);
  2. `/Program Files/Common Files/VST3/` (machine);
  3. the host's own `VST3/` folder.

  Hosts scan them recursively, and "the first plug-in found per Processor UID wins"
  `[layout]`.
- **A relative path is usually wrong.** From a project in a user's documents to
  `C:\Program Files\Common Files\VST3\Name.vst3` it is a long `../..` chain that encodes
  the user's folder depth and breaks on any other machine. To a project on another drive
  it does not exist, so Save would *refuse*. Under ADR-0007 the user could not save a
  project that uses an installed plugin, unless the project lived on the system drive.
- **An absolute path to the per-user folder contains the user name**, the exact thing
  ADR-0007 forbids.
- **VST3's own identity is the class id, not the path** `[hdr]` `[layout]` `[preset]`:
  - a `.vstpreset` stores the class id, not a path `[preset]`;
  - `moduleinfo.json` can declare that a new class id replaces old ones, so a plugin
    update can keep old projects working `[layout]`.

**Options for what the project stores:**

- **(A) ADR-0007 as written: a relative path.** Rejected for the reasons above.
- **(B) A plugin reference.** Store:
  - the class id (32 hex characters);
  - the bundle's file name (`Name.vst3`);
  - the class name, vendor and version, for messages only.

  Open resolves the reference by looking for `Name.vst3` in the VST3 locations above,
  plus the project folder. It loads the first match and checks that its factory holds
  the class id; failing that, it scans the locations for the class id. No path is
  written, so no user name. It keeps working when a plugin moves between the per-user
  and machine folders.
- **(C) (B) plus an optional relative path** for a plugin kept *beside* the project (a
  portable setup), tried first.

Recommendation: **(C)**. It is (B) with ADR-0007's rule kept for the one case it fits.
This is a new kind of external dependency (installed software) beside ADR-0007's two
kinds. ADR-0007 does not cover it, so it needs the user's ruling and probably its own
ADR ([decision D1](#open-decisions)).

**The loader shape.** `LinkedFiles::load` returns "the bytes of the file at a relative
path, or nothing" (`PrimitivePersistence.h`). A DLL cannot be loaded from bytes with
`LoadLibrary`, and a `.vst3` is a folder. The VST3 codec therefore needs a *resolver* that
returns a filesystem path (or nothing): "find the bundle for this reference". The app
supplies it, so the workspace stays ignorant of plugins, as ADR-0007 keeps it ignorant of
links. A test supplies a resolver pointing at the build folder's fixture. A web client
supplies none, and the codec does not exist there anyway.

**Scanning.** Resolution by class id when the file name fails means loading every bundle
in the VST3 folders. That is slow, and on a crash it is unsafe. Real hosts scan once and
cache. The first slice should resolve by file name only and warn otherwise; scanning is
§5.4.

### 3.2 The plugin's state: authored data, stored

What VST3 stores:

- Processor state comes from `IComponent::getState(IBStream*)`. The controller's
  `getState` holds controller-only (GUI) state `[hdr]`.
- On restore, the host passes the processor state to the controller's `setComponentState`
  `[api]`. The SDK's `loadPreset` order is: component `setState`, then the same bytes to
  the controller's `setComponentState`, then the controller's `setState` with its own
  chunk if present `[preset]`.
- Parameter values live *inside* those chunks. VST3 has no separate parameter-value save
  `[api]`. CLAP tells hosts not to "save and restore parameter values" outside the
  plugin's own state (research 01 §6.1).

So under ADR-0007 the node's **authored data** is:

- the plugin reference (§3.1);
- the **component chunk** and the **controller chunk**, as opaque bytes.

The codec writes them through `NodeContent`, which already "separates settings text from
opaque stored bytes" that "shared persistence never interprets" (`docs/graph-persistence.md`).
The settings line holds the reference; the content holds the two chunks with their
lengths.

**Format: the codec's own, or `.vstpreset`.** The `.vstpreset` layout is documented
`[preset]`: a 48-byte header with `'VST3'`, a version, the 32-character class id and the
chunk-list offset, then `'Comp'` and `'Cont'` chunks and a `'List'`. Storing the content
*as* a `.vstpreset` costs little and lets a later "export preset" be a byte copy. Storing
two length-prefixed blobs is simpler. Recommendation: `.vstpreset` layout for the
content, because Steinberg's own format already answers "how do I store both chunks and
the class id". This is a node-level choice that I recommend rather than ask about.

**When Save reads the chunks.** `getState` may run in any state from Initialized to
Processing, on the UI thread `[hdr]` `[seq]`. So Save can query a running plugin. But a
codec "may read only authored data that remains stable during processing"
(`docs/graph-persistence.md`), and a chunk read from a running plugin is not stable
data. The walking skeleton refuses edits while playing `[repo]`. The first slice should
read chunks at Save only while stopped. The node keeps the last chunks it set or read,
so a Save during Run writes those.

**A missing plugin keeps everything.** As ADR-0007 says of a linked node, the node
"remembers its link and its wanted settings while its file is missing, so Save writes
them back unchanged". The VST3 node keeps its reference and both chunks byte for byte
while unresolved. Returning the plugin repairs the project. The same holds when
`setState` refuses a chunk: keep the saved bytes rather than read back defaults.

**Size.** The graph file is capped at 256 MiB (`docs/graph-persistence.md`). Some
sample-based instruments write large chunks. That is a later problem with a known
answer: the content could become a linked preset file. Not needed now.

### 3.3 What a missing plugin does (ADR-0008)

- **Open succeeds.** The node is in the graph with its identity and chunks.
- **`warnings()` returns one line**, derived from authored state and never saved, for
  example `vst3: cannot find Name.vst3 (Vendor Name 1.2.0)`.
- **Play and Bounce run.** That node writes silence, and the other tracks sound.
- **The DAW's existing node-warning listing** prints it beside the track. The walking
  skeleton's ticket 06 built that for soundfonts, and ADR-0008 made it general so "every
  new instrument" needs no app-specific check.

---

# 4. Testing without shipping a third-party plugin

### 4.1 Fixtures

- **The SDK's own samples.** The SDK ships instrument samples: **Note Expression Synth**,
  **mda DX10**, **mda EPiano**, **mda JX10**, **mda Piano** and **PitchNames**, plus
  effects such as AGain and ADelay `[samples]`. They are source code, MIT or BSD-style
  `[licence]`, so CI can build them; no binary is shipped. Their costs:
  - building them needs the superproject's CMake, `vst3_cmake` and, for some, VSTGUI;
  - by default they run the validator after building and try to make admin-only symlinks
    `[sdk-cmake]`;
  - their output is not designed to be exact across block sizes or versions, so they
    suit "it makes sound" checks, not byte comparisons.
- **A fixture of Modular's own (recommended as the primary fixture).** A small test-only
  VST3 instrument, built in Modular's CMake against the same pinned SDK sources. It
  includes the plugin-side `sdk` files, which are MIT `[licence]`. It would:
  - play a sine per held note, from note on to note off, at a level set by velocity;
  - expose one param mapped to CC 7 through `IMidiMapping`;
  - save and restore that param in its state chunk;
  - report a fixed latency and tail settable by a test param;
  - optionally refuse a chosen sample rate, to test the failure path.

  Being Modular's own code, it can be made block-size invariant and exact, so tests can
  compare samples. It also tests the *host* against a plugin whose behaviour is known.
  It is built as a `.vst3` bundle folder in the build tree, so it needs no install, no
  symlink and no admin rights.
- **The validator** checks a *plugin*'s conformance `[samples]`, not a host's. It is worth
  running once on the fixture so the fixture itself is a correct VST3 plugin. It is not a
  test of Modular.

### 4.2 What the tests would cover

All offline, `ctest`, Windows only:

- **Load.** Load the fixture by path; the factory lists one instrument class; a wrong path
  or a non-plugin DLL gives the warning text.
- **Render.** A `MidiBlockNode` (or clip) drives note on at frame *k* and note off at *m*.
  The output is silent before *k*, sine from *k*, and release after *m*. It is equal
  across block sizes 1, 7, 64, 512 and the max (invariance of the *host*, §2.3).
- **CC.** A CC 7 event at offset *k* steps the level exactly at *k*. This checks the
  two-point rule of §2.2.
- **Failures.** The fixture refusing the rate gives silence plus a warning, and a
  sibling node still renders.
- **Save and Open.** Round-trip the node with a non-default param in its state: the same
  bytes on re-save, and the same render after Open. A resolver that finds nothing gives
  Open success, a warning, silence, and a Save that writes the original reference and
  chunks byte for byte.
- **Web.** The `web` presets configure and build with no VST3 sources and no SDK fetch.

### 4.3 Build-time cost

No primary source states how long the SDK or its samples take to build `[samples]`. I
did not measure it, because building was out of scope. What can be said from the file
lists:

- The host library is about a dozen `.cpp` files from public.sdk and base, plus headers
  `[sdk-cmake]`.
- The fixture plugin adds the plugin-side `sdk` files and one source file.
- The fetch is about 18 MB of git history across three repositories `[sizes]`; shallow
  at a tag, less.

Compared with Modular's own build this should be small, but the first ticket must measure
it on the `windows-2022` runner and record the numbers. If it proves large, the fetch can
be cached by key on the pinned tag.

### 4.4 What stays a hand check

- A real third-party instrument the user owns, loaded through the DAW CLI and played by
  ear, including:
  - one with a separate controller;
  - one heavy commercial synth, which is where thread rules and state size bite;
  - Save, Open, and Open with the plugin renamed away (warning and silence).
- That a plugin built for 32-bit fails with a clear warning, if the user has one.
- Thread-affinity misbehaviour (§2.4), which only real plugins show.

---

# 5. Deliberately later, and what the first slice must not lock out

### 5.1 Editor windows

`IEditController::createView` returns an `IPlugView` that attaches to a native window
`[hdr]`. Editor work needs an `IPlugFrame` from the host `[host-req]` and a UI message
loop. It is all UI-thread work `[seq]`. `daw_cli` has no window. The graph editor app does
(`apps/graph_editor`).

**Must not lock out:**

- Create and connect the controller in the first slice even though nothing shows it. A
  later editor then needs no change to how the node is built, and its state is already
  saved (the controller chunk).
- Keep every controller call on one thread, which D4 gives.
- Note the consequence once an editor exists. Edits made in the plugin's window arrive
  as `performEdit` on the UI thread `[hdr]`. They must reach `process()` as parameter
  changes through a lock-free transfer; the SDK has `ParameterChangeTransfer`, a ring
  buffer `[module]`. They must also mark the project dirty. That is the first runtime
  input the node gets from outside the graph. `GraphExecution` already allows
  "node-declared thread-safe runtime inputs" while active `[repo]`.

### 5.2 Effects and audio inputs

An effect needs audio input ports and bus-arrangement negotiation on inputs.
Side-chains are `kAux` buses `[hdr]`. Research 01 §4.1 and ADR-0003 already map buses to
ports, and arrangements to an audio *subtype* defined in `nodes/`.

**Must not lock out:**

- Build the node's port set from the plugin's buses through one function, even though
  the first slice declares the fixed `midi`/`out` pair. An effect is then the same class
  with more ports, or a sibling sharing the host code.
- Do not name the class or its persistence kind in a way that assumes "instrument"
  forever. Something like `modular.vst3/1`, with the role in settings, beats
  `modular.vst3-instrument/1`.

### 5.3 Parameter automation as ports, and tempo

ADR-0004 made ports mutable so a plugin node can expose chosen params as `value` ports.
Two known constraints carry forward:

- values are block-latched, so a block-latched host must send its point at offset 0
  (research 01 §3.2);
- an unconnected `value` reads zero, while an unmapped param must keep its current value
  (roadmap ticket 13, open).

Tempo, transport and musical position belong in `ProcessContext`'s optional fields
`[hdr]`. They should come from the timer node, as a transport `event` input
(`TransportAnchor` already exists in `Payloads.h`) or `value` inputs.

**Must not lock out:**

- The node's `ProcessData` setup must leave a place for parameter changes from sources
  other than MIDI CC. The first slice already builds `inputParameterChanges` for CC, so
  this is free if the queue builder takes `(ParamID, offset, value)` rather than MIDI.
- The `ProcessContext` it fills must be one struct the node owns, so tempo fields can be
  set later.

### 5.4 Plugin scanning

`moduleinfo.json` (since 3.7.5) describes a plugin's classes in its bundle `[layout]`. A
host could therefore list plugins without loading them, but the portal does not state that
outright, and older plugins lack the file `[layout]`. Real scanning loads every bundle,
ideally out of process, and caches the result.

**Must not lock out:** identify plugins by class id plus bundle name from day one (§3.1).
A later scan cache then just maps class id to path.

### 5.5 Sandboxing and out-of-process hosting

This is the only real defence against a crashing or hanging plugin (§2.6). It means a
child process per plugin (or per group), audio and events over shared memory, and a
per-block round trip that costs latency and complexity.

**Must not lock out:**

- Keep everything the plugin node does behind the node's own `prepare`/`process`/
  `release`/load and state calls. Do not let the DAW or workspace call SDK objects
  directly.
- Keep the saved form free of anything in-process, such as pointers or module handles.

A later out-of-process node can then present the same face and the same codec, and swap
the inside.

### 5.6 VST2

VST 2 is under a separate proprietary agreement that Steinberg stopped granting in 2018,
and its headers may not be included in a VST3-licensed source `[licence]`. A public MIT
repository cannot add VST2 hosting from Steinberg's SDK. **Nothing to keep open.**
Recommend: never. Note that some older instruments exist only as VST2. That is a real
user cost, but not one this project can address legally with Steinberg's headers.

### 5.7 AU and LV2

- **AU** is macOS only (research 01 used Apple's headers). Modular's apps are Windows-first,
  and the web build cannot host native code.
- **LV2** is the Linux-native standard. I did not read its sources for this file; its
  licence and API are unverified here.

**Must not lock out:** the same rule as §5.2 and §5.5. The DAW reaches every hosted
instrument only through the Instrument role and the node's face. An AU or LV2 instrument
node is then another node class beside this one.

### 5.8 CLAP, and whether it would be a cheaper first target

**Cheaper to host, yes** `[clap]`:

- it is MIT, header-only C (`add_library(clap INTERFACE)`) with CMake 3.17, so there is
  nothing to compile and no submodules;
- one plugin object, with no separate controller and no `IConnectionPoint`;
- parameter values are *plain* values that travel as events in the same sorted list as
  notes;
- raw MIDI 1, MPE and MIDI 2 pass straight through note ports, with no `IMidiMapping`
  layer;
- one state stream;
- explicit `[main-thread]`/`[audio-thread]` annotations on every call;
- its lifecycle maps onto `prepare` (`activate(sample_rate, min, max)`, `start_processing`)
  and `release` (`stop_processing`, `deactivate`) as directly as VST3's does.

The MIDI translation in §2.2 would mostly disappear.

**Not the better first target**, for three reasons:

- **The user asked for VST3** and named it.
- **Installed instruments.** The instruments a Windows musician owns are overwhelmingly
  VST3, and VST3 is the format the user can test by ear tonight. This is general
  knowledge, not a primary-source claim; I found no install-base figures in primary
  sources.
- **Harder first.** VST3's extra obligations are the ones Modular needs to meet anyway:
  separate controller state, MIDI-to-param mapping and UI-thread rules. A host that
  handles VST3 handles CLAP's subset easily. The reverse is not true.

**What not to lock out:**

- Keep the plugin reference's *format* tag in the codec (`vst3`), so a `clap` reference
  can sit beside it.
- Do not build a "plugin format abstraction" now. AGENTS.md says not to add abstractions
  beyond a concrete need, and a second format is that need.

---

# 6. Proposed ticket cut

These are vertical slices; each ends in something a test or a person can check. Windows
only, absent under Emscripten throughout.

1. **A VST3 instrument can be loaded by path.** Pin the SDK (three repositories, one tag);
   build the host library and Modular's fixture instrument in CMake; `MODULAR_VST3`
   option, ON for the `windows` preset, off for `web`. Add `Vst3InstrumentNode::load(path)`
   that loads the module, finds the instrument class, creates, initializes and connects
   component and controller, and arranges stereo. A test loads the fixture and reads its
   class name; bad paths give the warning text. Record CI build-time and fetch numbers.
   *Blocked by: nothing.* Decisions D2 and D6 settle its shape.
2. **The node plays notes.** `prepare`/`process`/`release` per §2.1, MIDI translation per
   §2.2 including CC through `IMidiMapping`, latency read through. Tests: render, block
   sizes, CC step, a sibling node unaffected by a refusing plugin.
   *Blocked by: 1.*
3. **Setup and teardown run on the authoring thread.** The `GraphExecution` change of
   §2.4(b): build the Engine on the caller's thread, run it on the worker, destroy it on
   the caller's thread. Tests: a node that records thread ids sees `prepare` and
   `release` on the caller's thread and `process` on the worker; existing execution tests
   still pass. *Blocked by: nothing.* It is independent of 1–2 and can run in parallel.
   Skip it if the user picks D4 (a).
4. **The node saves and opens, and a missing plugin is a warning and silence.** Codec
   `modular.vst3/1` per §3: reference in settings, `.vstpreset`-layout chunks in content,
   an app-supplied *path resolver* searching the VST3 locations and the project folder.
   Tests: round trip, missing-plugin round trip byte for byte, refused chunk kept.
   *Blocked by: 2, and by D1.*
5. **A DAW track plays a VST3 instrument.** In `apps/daw/`: an Instrument maker that
   wraps a `Vst3InstrumentNode`, a CLI command to set a track's instrument to a plugin
   path, listing and warnings as for soundfonts, and a hand-check ticket for the user
   with a real plugin (§4.4).
   *Blocked by: 4, 3 (unless D4 (a)), and the walking skeleton's tickets 07–11.*

Tickets 1, 2 and 4 are one person's sequence. Ticket 3 can run beside them. Ticket 5
waits for the walking skeleton to land.

---

# Open decisions

These are the user's, each with a recommendation. The rest of this file decides
node-level policy itself, as AGENTS.md allows, and says so where it does.

- **D1 [Modular]. How does a project name the plugin it uses?** ADR-0007 requires a
  relative path for linked files, and Save refuses when none exists. For a plugin in
  `Program Files` and a project on drive D, Save would refuse.
  ➡️ Recommend (C) in §3.1: store the class id, the bundle file name and display
  metadata. Open resolves it in the standard VST3 folders, trying a relative path first
  when the plugin sits beside the project. Never write an absolute path. Record it as an
  ADR beside 0007: installed software is a third kind, neither authored nor source
  material.
- **D2 [Modular]. How does the build take the SDK?** Options:
  - (a) the superproject with `add_subdirectory`: raises CMake to 3.25, pulls about
    263 MB of docs, builds examples unless switched off;
  - (b) three repositories at a pinned tag, compiled by Modular's own CMake;
  - (c) vendor the needed files into the repository: allowed by MIT, but it adds
    third-party code to the tree and its updates are manual.

  ➡️ Recommend (b), ON by default for the `windows` preset so CI builds it, absent for
  `web`.
- **D3 [Modular]. Does the block-size-invariance contract cover hosted plugins?**
  ➡️ Recommend: no. The node forwards the engine's blocks unchanged and states that its
  output is invariant exactly when the plugin's is. The invariance tests run on
  Modular's own fixture, and the bounce test stays exact for projects without plugins.
  Record this in `docs/project-foundations.md` beside the contract. A fixed internal
  block (re-blocking, at a block of latency) stays a later option.
- **D4 [Modular]. Should `prepare()` and `release()` run on the authoring thread?**
  VST3 requires setup on the UI thread. Options:
  - (a) accept the mismatch for now;
  - (b) change `GraphExecution` to build and destroy the Engine on the caller's thread
    (ticket 3).

  ➡️ Recommend (b). It is workspace-only, matches what ticket 08 found a recompile needs,
  and makes prepare-time warnings safe to read.
- **D5 [Modular]. Is in-process hosting acceptable, knowing a crashing plugin takes down
  the app?** ➡️ Recommend yes for the first slice, stated in the docs. Out-of-process
  hosting is a later, separate claim (§5.5), and the first slice is shaped not to lock
  it out.
- **D6 [Modular]. Which fixture do the tests use?** ➡️ Recommend Modular's own small
  test instrument, built against the MIT SDK, as the primary fixture. The SDK's
  Note Expression Synth or an mda instrument at most for a "makes sound" smoke test,
  only if it builds cheaply.
- **D7 [GUI app / Modular]. VST trademark use.** ➡️ Recommend: describe the feature as
  "VST3 instrument hosting" in docs, keep "VST" out of any product or app name, and
  leave the VST Compatible logo and credits line until a release ships a binary.
  Following the usage guidelines is then one release task.

## Points that stayed uncertain

- **FetchContent of the superproject.** Not documented by Steinberg `[sdk-cmake]`. The
  three-repository fetch in D2 (b) is my inference from the CMake sources, untested.
- **Build time** of the host library, the fixture and the SDK samples. Not stated in any
  primary source, and not measured.
- **Whether a `.vst3` with only `moduleinfo.json` can be listed without loading it.** The
  portal does not say so outright `[layout]`.
- **A VST3 rule for block-size invariance, or for sorted `IEventList` input.** None found;
  research 01 §5.2 found the same for sorting.
- **LV2.** Not read for this file.
- **Install base of VST3 vs CLAP instruments on Windows.** No primary-source figures; the
  claim in §5.8 is general knowledge and should be weighed as such.
