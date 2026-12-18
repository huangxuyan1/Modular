# 01: The plugin node plays fixture plugins

**What to build:** one node class that hosts a plugin of any format, with VST3 behind a
format seam, playing Modular's fixture plugins: notes in, sound out, params stepped on
their frames, state read and written, latency reported, a missing or failing plugin
silent with a warning. See the [spec](../spec.md): "The plugin node", "What the tickets
reuse from PRs 57 and 62" and "Testing Decisions".

**Musician.** Nothing yet in the DAW. A test loads Test Synth by its class id, plays a
chord and hears the formula; loads Test Delay and hears its input 37 frames later.

**Blocked by:** None (can start immediately).

**Status:** done

**Suggested model:** Opus.

**Files:** `cmake/PluginSdk.cmake` (new, from PR 57), `CMakeLists.txt` (the option, the
SDK, the node library and its test target only), `CMakePresets.json` (`windows` turns
`MODULAR_VST3` on), `THIRD_PARTY_NOTICES.md`, `nodes/include/modular/nodes/PluginNode.h`,
`nodes/include/modular/nodes/PluginFormat.h`, `nodes/src/PluginNode.cpp`,
`nodes/src/Vst3Format.{h,cpp}` (all new), `tests/fixtures/plugins/` (new, from PR 57's
`tests/fixtures/vst3/`), `tests/test_plugin_node.cpp` (new), `docs/node-io.md` (a new
section), `docs/windows.md` (the build's cost).

**The build**

- [x] The SDK comes as PR 57 fetches it: three Steinberg repositories by `FetchContent` at
      `v3.8.1_build_84`, compiled from a chosen file list, never committed. `MODULAR_VST3`
      is on in the `windows` preset and absent from `web`; every plugin target and test is
      registered only when it is on. The user approved fetching `steinbergmedia`'s
      repositories from GitHub as a build dependency on 2026-12-04.
- [x] The fixture plugins of the spec's Testing Decisions that this ticket's tests need,
      grown from PR 57's: Test Synth, Test Delay, Test Gain, Test Mono, Not a plugin. Each
      documented beside it; built into the build folder, never installed.

**The node**

- [x] One node class for every format (N4). It holds a reference (format, class id, bundle
      name, name, vendor, version) and is built by asking a resolver for the installed
      class; the format seam hides everything VST3 does differently, including opening
      an editor into a native window handle (05 uses it). A test resolver reads the
      fixture folder.
- [x] Ports from the plugin's buses: an instrument has a MIDI input and an audio output,
      an effect an audio input and output. The width rule (N10): a plugin that refuses the
      track's width gets mono input as the average and its mono output on both sides. A
      side-chain bus gets silence and no port; extra outputs and MIDI out are unused.
- [x] The seven instrument control inputs (sustain, mod-wheel, volume, pan, expression,
      pitch-bend, pressure) on an instrument, through the plugin's own MIDI mapping. CCs on
      the MIDI input are ignored (N6), which changes PR 57.
- [x] The params: id, name, default, value 0–1 and the plugin's text for a value. A value
      input for a chosen param is added and removed while authoring; a step at frame k is
      sent as the old value at k − 1 and the new at k, a step on frame 0 as the new value
      only. A param with no input keeps the value last set, sent between blocks. The last
      param the plugin reports touched is readable.
- [x] State read and written as the processor and controller chunks in the `.vstpreset`
      layout (N5).
- [x] Latency and bypass reported; a restart request (new latency, params or buses) sets
      a flag the node reports between blocks (N13).
- [x] A class the resolver cannot find makes a missing node: it keeps its reference, its
      state and the ports it was given, raises `cannot find Synth (Vendor 1.2)`, plays
      silence as an instrument and passes its input through as an effect. A plugin whose
      processing fails does the same with its own warning, and the run continues (N9). A
      load error names the plugin, never a path (N7). An older installed version warns
      with both versions (N12); a class that replaces the saved id is accepted.
- [x] Every call but `process()` on the thread that made the plugin, and a function that
      pumps that thread's window messages (N13).

**The open fact**

- [x] Build the SDK's own example plugins (an instrument and an effect, such as
      `note_expression_synth` and `again`, without their editors if those cost too much),
      run each through the node by hand, and record in this ticket what they did and
      their state sizes (N18). If the examples will not build in reason, say why and
      record the fixtures' sizes instead.

**Proof**

- [x] `plugin_node_tests`: PR 57's 16 cases ported to the new node, and cases for each
      item above, every sound case at block sizes 1, 7, 64, 97, 509 and 512.
- [x] `docs/node-io.md` describes the node.

## Evidence

Implemented on `claude/plugin-01-node`, 2026-12-18, by a session the user authorized ("when
it is done run to ticket and start implement as well", relayed by the hub). Tests are in
`tests/test_plugin_node.cpp`; the names below are its test cases. Every sound case runs at
block sizes 1, 7, 64, 97, 509 and 512, at odd or prime frames.

- **The build:** `cmake/PluginSdk.cmake` fetches `vst3_pluginterfaces`, `vst3_base` and
  `vst3_public_sdk` at `v3.8.1_build_84`, each as the archive of the commit the tag names,
  checked against its SHA-256, and compiles `modular_plugin_sdk` and `modular_plugin_host`
  from a file list. `CMakePresets.json` turns `MODULAR_VST3` on in `windows` alone; the
  option is declared only `WIN32 AND NOT EMSCRIPTEN`, and the SDK, the fixtures,
  `modular_plugin` and `plugin_node_tests` exist only inside `if(MODULAR_VST3)`.
- **Fixtures** (`tests/fixtures/plugins/`, each documented in its source, the set in its
  `CMakeLists.txt`): Test Synth, Test Delay, Test Gain, Test Mono, Not a plugin, built as
  bundles under `build/windows/tests/fixtures/plugins/<config>/`. `Fixture.h` holds what
  they share: the reading of a param's points, and hooks a test calls in place of a person
  at the plugin's own window (fail, turn a knob, change something that is no param).
- **One node class, a reference, a resolver:** "Test Synth loads by its class id and plays
  its formula at every block size"; `tests/PluginFixtures.h` is the resolver over the
  fixture folder. The seam (`PluginFormat.h`) names no SDK type.
- **Ports:** "an instrument's ports are notes, the seven controls and its sound", "an
  effect's ports are its sound in and out, with no side-chain port". **Width:** "a mono
  plugin on a stereo node hears the average and is heard on both sides". **Side-chain:**
  "a side-chain bus hears silence and the gain applies to the input alone". **Extra
  outputs:** Test Synth has an auxiliary output, which every Test Synth case leaves unused.
- **Notes and controls:** "the output is silent before the first note-on and after the
  last note-off", "controllers, pressure, the bend and program changes in its MIDI do
  nothing", "each instrument control reaches the param the plugin maps its controller to"
  (each of the six, the bend's ends and centre), "the sustain control holds note-offs
  until it goes off", "a volume step lands on its frame with the old volume up to the
  frame before", "of two steps on one frame the later holds and earlier frames keep
  theirs", "every step of a sweep within one block lands on its frame".
- **Params:** "the params are the automatable ones, with their defaults, values and
  text", "a param input steps its param on its frame, at frame 0 the new value alone",
  "a param input with nothing wired leaves its param as it is", "param inputs are added
  and removed while authoring, and a removal undone", "a param with no input keeps the
  value set, heard from the next block" (set before a run, and between two blocks), "the
  plugin's own edits are reported, the last touched kept and heard".
- **State:** "the state is the processor's and the controls' chunks in a .vstpreset", "a
  state read from one node plays the same in a new one", "a state that is not the
  plugin's is refused and changes nothing".
- **Latency, bypass, restart:** "Test Delay hears its input 37 frames later and says so";
  the bypass in the params case; "a restart a plugin posts to itself arrives once its
  thread pumps messages" (Test Delay's controller asks from a Windows timer, so the
  request arrives only through `pumpPluginMessages()`), "a restart while running sets the
  plugin up again with its new latency", "a value set before a restart reaches the plugin
  after it".
- **Missing and failing:** "a plugin not installed makes a missing instrument that keeps
  what it was given", "a missing effect passes its input through", "a missing plugin
  cannot be laid out without its kind", "a plugin that refuses its saved state is
  missing, and keeps the state", "a plugin failing while it processes goes silent with a
  warning, and the run goes on", "a failing effect passes its input through", "a plugin
  refusing the sample rate is silent with a warning as siblings play", "each load failure
  names the plugin and why, never a folder", "a bundle named with a trailing separator
  loads the same bundle", "an older installed version warns with both, a newer one loads
  silently", "a class that replaces the saved one is accepted and named from then on".
- **Threads:** "a node prepared off the thread that made it is silent with a warning";
  the pump in the restart case; "two plugin nodes play side by side, each its own".
- **Red first.** The node was ported from PR 57 ahead of most cases, as PR 57's was, so
  nine mutations of the node stand in for red-first; each turned at least one case red
  and was reverted: no k − 1 point (7 cases red), an unwired input read as zero (19),
  a mono plugin hearing channel 0 (1), a missing effect silent (2), a failure ignored
  (2), versions always equal (1), set values never handed over (8), any thread preparing
  (1), a restart keeping the old latency (1).

### PR 57's 16 cases

| PR 57 | here |
| --- | --- |
| loads from its bundle folder and names its class | loads by its class id, the reference from the plugin |
| the formula whatever blocks the Engine uses | the same, at the six block sizes |
| silent before the first note-on and after the last note-off | the same |
| a CC 7 step lands on its frame | a volume control step (N6: the control input, not a CC) |
| of two CC 7 values on one frame the later holds | two steps of the volume input on one frame |
| every CC 7 step of a sweep in one block | the same, on the volume input |
| a control the plugin maps to nothing changes nothing | controllers in the MIDI do nothing (N6). Every fixture instrument maps all seven controls, so the unmapped path has no case of its own |
| a second Engine starts the volume where loading left it | a second Engine renders what the first did |
| a node never loaded renders silence and one warning | a missing instrument: a node is never empty now |
| a plugin refusing the sample rate | the same |
| latency once prepared, added by the fixture | Test Delay's 37 frames, now an effect |
| a second load replaces the plugin | gone: the node has no `load()`; a swap is a new node (ticket 07). In its place, two nodes side by side |
| a failed load names the file and keeps the plugin | each load failure names the plugin and why; "keeps the plugin" went with `load()` |
| a bundle path ending in a separator | the same, through the resolver |
| each kind of file that is not an instrument | each load failure; an effect-only class is no failure now |
| a load error never carries the folder | inside each load failure |

### The open fact: the SDK's own example plugins

Run by hand on 2026-12-18, outside the repository: a scratch CMake project took this
branch as a subdirectory, built two of the fetched SDK's examples against the same SDK
without their editors, and a probe ran each through `PluginNode` at 48 kHz for 2 s, with
a chord (an instrument) or an impulse (an effect).

- **`again` was not built.** Its controller, and `againsimple`, are written on VSTGUI, a
  separate repository and toolkit; built without it they need their sources patched. The
  effect taken is **ADelay**, the SDK's example effect with no editor of its own.
- **Note Expression Synth** (instrument; its own factory registers a VSTGUI class beside
  the plain one, so a factory of the plain classes alone was written): loads by its class
  id, vendor Steinberg Media Technologies, version 3.8.1.84; an instrument's ports; 15
  automatable params with their text ("80.0", "0.025"), no bypass, latency 0. It plays
  the chord from the note-on's frame through its release. Its output differs with the
  block cut (by up to 0.00083 between 512 and 97) and, with its default noise on, from
  run to run; with the noise off two runs are the same bits. **State 211 bytes**: the
  processor's chunk 115, the controls' 0. Master Volume set to 0.25 changes the state,
  and a new node made with it reads 0.25 and plays it.
- **ADelay** (effect): an effect's ports, two params, Bypass reported as the bypass
  param, latency 0. The impulse comes out 48,000 frames (its default 1 s) later, the same
  bits at both block sizes and in both runs. **State 104 bytes**: the processor's chunk
  8. Delay set to 0.25 moves the impulse to 12,000 frames later, through a new node made
  with the state.
- **So:** both examples' states are hundreds of bytes, nowhere near the tens of MiB that
  would reopen how state is stored (N18); real plugins are the user's tries to measure.

## Decided here

Node and build policy the ticket leaves open, for the user's review:

- **The SDK as checked archives.** Each repository is fetched as the archive of the
  commit `v3.8.1_build_84` names, checked against its SHA-256, as `cmake/DearImGui.cmake`
  fetches Dear ImGui, rather than PR 57's shallow clone: a moved tag cannot change what is
  built, and no Git is needed at configure.
- **Names:** `modular_plugin` (node, seam, VST3 format), `modular_plugin_sdk`,
  `modular_plugin_host`, `plugin_node_tests`; bundles `TestSynth.vst3` and so on, classes
  "Test Synth" and so on, vendor "Modular Tests", version 1.0.0. The seam's free
  functions (`describe`, `pluginFormats`, `pumpPluginMessages`) are in a file of their
  own, `nodes/src/PluginFormat.cpp`; the resolver over the fixtures is a test header,
  `tests/PluginFixtures.h`, so tickets 04, 05 and 10 share it. Neither was in the
  ticket's file list.
- **The seam** (`PluginFormat.h`): a format lists a bundle's classes and loads one; an
  instance does the rest; the instance tells its node its news through `PluginHost`
  (edits, restart requests); a resolver answers a reference with an installed class. The
  plugin's own window is `openOwnWindow`/`PluginOwnWindow`, not "editor", which the
  glossary avoids; it reports its size, takes a resize and hands on the plugin's own
  resize requests, and it keeps the plugin's library loaded while open. Nothing of it is
  tested until ticket 05's Test Synth window.
- **The kind** comes from the class's category ("Instrument" among its subcategories)
  unless the setup gives one; a plugin not found needs it given, which ticket 04 can read
  from the saved ports (an event input means an instrument).
- **An input with nothing wired carries no value**, so its param keeps what it has,
  where a soundfont's unwired volume is silence: a plugin in the graph editor with its
  controls unwired sounds as its maker set it.
- **Controls** go to every param the plugin maps that controller to on any of the 16
  channels, as a soundfont's controls reach every channel. Poly pressure passes as a
  note event; CCs, channel pressure, the bend and program changes in the MIDI do not.
- **Set values and the plugin's own edits** reach the processor at the next block's
  first frame through a lock-free table; read before a block has run, `state()` holds the
  processor's own, so ticket 04 saves the set values beside the state.
- **A plugin that refuses its saved state** is missing, with the state kept, rather than
  loaded with its defaults and the user's sound lost.
- **A failure** (a process result other than OK, or a C++ exception from the plugin)
  makes the rest of the run silent or a pass-through; the next run tries again.
- **Prepared off its thread**, the node refuses, silent with a warning, rather than call
  the plugin from the wrong thread. `GraphExecution` prepares on its worker, so the graph
  editor cannot host plugins until ticket 12 changes that.
- **Restart requests** are VST3's latency, buses, param titles, reload and MIDI mapping
  changes. `restart()` sets the plugin up again between blocks, running or not; a run
  whose plugin reports another latency than at load also sets the request.
- **Versions** compare dotted parts as numbers, else as text. Once loaded, the reference
  is the installed class's own (a newer or older version, or a class replacing the saved
  one), so a Save names what is installed; a missing node's stays as given.
- **Widths** are 1 or 2. A mono plugin hears the average and is heard on every channel;
  other mismatches go channel by channel, extra channels silent. Side-chain inputs read
  silence and extra outputs write where nothing reads; buses the plugin leaves inactive
  stay so.
- **Time:** the plugin is told it is playing, at the stream frame, with no tempo, until
  a transport reaches it.
- **Capacities:** 512 events a block (`kPluginEventCapacity`), the rest dropped and
  counted; 16 param queues with room for a step on every frame of a block; a block that
  moves more params allocates.
- **Words:** `cannot find Synth (Vendor 1.2)`; `cannot load Synth (Vendor 1.2): <why>`;
  `Synth is version 1.1 here, older than the 1.2 it was saved with`; `Synth refused the
  sample rate or block size`, `failed while processing` or `was prepared on another
  thread than the one that made it`, then `; it is silent` or `; its input passes
  through`. A missing node's param input it cannot name is `param <id>` (a restore keeps
  the saved names).
- **The bypass** is reported (`bypassParam()`); switching an effect off is ticket 08's,
  whose pass-through fallback for a plugin with no bypass param may need the node.
- **Test Synth's seven controller params** are hidden and not automatable, as real
  plugins keep their MIDI controllers' params, so `params()` lists only `Level`.
- **`CONTEXT.md`'s "Plugin"** now says a missing effect passes its input through, as
  ADR-0013's amendment and the spec say.

## Review

**2026-12-18, `/code-review`** over `git diff origin/main...HEAD` at `b1829d5`, Standards
and Spec in parallel sub-agents, each reading only.

*Standards.* Three bugs and a wording rule broken, all fixed:
- **A plugin that loaded, then refused its state or its buses, with no kind given,**
  threw, though the node knew the kind from the plugin. It is now a missing node of the
  plugin's own kind with the state kept: "a plugin that refuses its saved state is
  missing, and keeps the state".
- **The own window could outlive its library**, whose unloading would leave its view's
  code gone. It now holds the library, and the docs say to close it before the node goes.
- **A comment claimed queues never allocate.** It now says that a block moving more than
  16 params allocates.
- **Error wording** (`docs/project-foundations.md`): `state()` now says `plugin: cannot
  read the state of …`; the format's reasons no longer repeat the plugin's name; a failed
  restart reads `Test Synth could not be set up again: it has no audio output; it is
  silent`.
- **Glossary.** "Editor", which `CONTEXT.md` avoids, became the own window
  (`openOwnWindow`, `PluginOwnWindow`), and `CONTEXT.md`'s "Plugin" entry gained the
  missing effect.
- **Smells fixed:**
  - The controls are tied to `SoundFontNode::Control` by `static_assert`s.
  - There is now one `kPluginEventCapacity`.
  - The average, the "has no param" throw and the "missing" throw are one helper each.
  - Renames: `setRefusal`, `createParts`/`releaseParts`, `pointBuses`, `keptState_`,
    `setValues_`. `found_` is now a local.
  - The seam's free functions moved to `PluginFormat.cpp`, with one switch name,
    `MODULAR_VST3`.
  - The host adapter now forwards to the node.
  - Fixed "block -size" in the docs.

Declined, as judgement calls:
- **The own window's `size`/`resize`/`onResize` as speculative.** The ticket puts an own
  window in the seam for 05, and 05's file list has no `Vst3Format.cpp`.
- **`pluginFormats()`'s branch for a build with no format.** Ticket 04 builds that.
- **`(frame, before, value)` as a data clump.** Three scalars over two calls; a struct
  adds a name, not clarity.
- **The control names and resting values, which copy `SoundFontNode.cpp`'s.** Sharing
  them means changing the soundfont node's files, outside this ticket; the
  `static_assert`s keep the order.

*Spec.* No kernel or workspace file touched, `web` untouched, every item with a case.
Fixed:
- **Block sizes.** Eleven sound cases ran at one or two sizes; all now run at the six.
- **PR 57's cases.** Three changed or were dropped without a word; the table above says
  why.
- **The own window.** That Test Gain has none is now checked; the attach path waits for
  05's fixture.
- **Recorded:** the test header, the archive fetch and the reference rewrite.

*After the review*, a reread found that `restart()` rebuilt the table of values waiting
for the processor, losing one set just before. The table now carries them over: "a value
set before a restart reaches the plugin after it", seen failing first.

Explained, not changed:
- **Port names.** A missing node's ports keep their saved names through `restoreNode`;
  only a node made without a restore names an unknown param `param <id>`.
- **Ticket 04's kind and CMake.** See "Left for later tickets".

## Left for later tickets

- **04:** `modular_plugin` exists only with `MODULAR_VST3`; building the node and codec
  with no format means moving `PluginNode.cpp` and `PluginFormat.cpp` out of that block
  (`pluginFormats()` is already empty there). A restore through `restoreNode` keeps the
  saved port names; the codec gives the kind.
- **05:** the own window's VST3 code is untested and may need fixing in
  `Vst3Format.cpp`, which 05's file list leaves out.
- **08:** the on/off's pass-through for a plugin with no bypass param.
- **10:** the tail and offline mode (`Node::tailSamples()` and `PrepareInfo::offline`
  arrive with ticket 02).
- **12:** `GraphExecution` building its Engine on the caller's thread.

## Not checked

- No third-party plugin, by rule; the SDK's examples stand in until the user's tries.
- The `windows-2022` runner's numbers, until this branch's CI run; the `web` job, which
  runs in CI only. CMake 3.20: only 4.0 is installed here.
- That `process()` allocates nothing within its capacities is argued from the code, not
  measured.
