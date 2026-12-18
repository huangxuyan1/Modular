# 01: The plugin node plays fixture plugins

**What to build:** one node class that hosts a plugin of any format, with VST3 behind a
format seam, playing Modular's fixture plugins: notes in, sound out, params stepped on
their frames, state read and written, latency reported, a missing or failing plugin
silent with a warning. See the [spec](../spec.md): "The plugin node", "What the tickets
reuse from PRs 57 and 62" and "Testing Decisions".

**Musician.** Nothing yet in the DAW. A test loads Test Synth by its class id, plays a
chord and hears the formula; loads Test Delay and hears its input 37 frames later.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `cmake/PluginSdk.cmake` (new, from PR 57), `CMakeLists.txt` (the option, the
SDK, the node library and its test target only), `CMakePresets.json` (`windows` turns
`MODULAR_VST3` on), `THIRD_PARTY_NOTICES.md`, `nodes/include/modular/nodes/PluginNode.h`,
`nodes/include/modular/nodes/PluginFormat.h`, `nodes/src/PluginNode.cpp`,
`nodes/src/Vst3Format.{h,cpp}` (all new), `tests/fixtures/plugins/` (new, from PR 57's
`tests/fixtures/vst3/`), `tests/test_plugin_node.cpp` (new), `docs/node-io.md` (a new
section), `docs/windows.md` (the build's cost).

**The build**

- [ ] The SDK comes as PR 57 fetches it: three Steinberg repositories by `FetchContent` at
      `v3.8.1_build_84`, compiled from a chosen file list, never committed. `MODULAR_VST3`
      is on in the `windows` preset and absent from `web`; every plugin target and test is
      registered only when it is on. The user approved fetching `steinbergmedia`'s
      repositories from GitHub as a build dependency on 2026-12-04.
- [ ] The fixture plugins of the spec's Testing Decisions that this ticket's tests need,
      grown from PR 57's: Test Synth, Test Delay, Test Gain, Test Mono, Not a plugin. Each
      documented beside it; built into the build folder, never installed.

**The node**

- [ ] One node class for every format (N4). It holds a reference (format, class id, bundle
      name, name, vendor, version) and is built by asking a resolver for the installed
      class; the format seam hides everything VST3 does differently, including opening
      an editor into a native window handle (05 uses it). A test resolver reads the
      fixture folder.
- [ ] Ports from the plugin's buses: an instrument has a MIDI input and an audio output,
      an effect an audio input and output. The width rule (N10): a plugin that refuses the
      track's width gets mono input as the average and its mono output on both sides. A
      side-chain bus gets silence and no port; extra outputs and MIDI out are unused.
- [ ] The seven instrument control inputs (sustain, mod-wheel, volume, pan, expression,
      pitch-bend, pressure) on an instrument, through the plugin's own MIDI mapping. CCs on
      the MIDI input are ignored (N6), which changes PR 57.
- [ ] The params: id, name, default, value 0–1 and the plugin's text for a value. A value
      input for a chosen param is added and removed while authoring; a step at frame k is
      sent as the old value at k − 1 and the new at k, a step on frame 0 as the new value
      only. A param with no input keeps the value last set, sent between blocks. The last
      param the plugin reports touched is readable.
- [ ] State read and written as the processor and controller chunks in the `.vstpreset`
      layout (N5).
- [ ] Latency and bypass reported; a restart request (new latency, params or buses) sets
      a flag the node reports between blocks (N13).
- [ ] A class the resolver cannot find makes a missing node: it keeps its reference, its
      state and the ports it was given, raises `cannot find Synth (Vendor 1.2)`, plays
      silence as an instrument and passes its input through as an effect. A plugin whose
      processing fails does the same with its own warning, and the run continues (N9). A
      load error names the plugin, never a path (N7). An older installed version warns
      with both versions (N12); a class that replaces the saved id is accepted.
- [ ] Every call but `process()` on the thread that made the plugin, and a function that
      pumps that thread's window messages (N13).

**The open fact**

- [ ] Build the SDK's own example plugins (an instrument and an effect, such as
      `note_expression_synth` and `again`, without their editors if those cost too much),
      run each through the node by hand, and record in this ticket what they did and
      their state sizes (N18). If the examples will not build in reason, say why and
      record the fixtures' sizes instead.

**Proof**

- [ ] `plugin_node_tests`: PR 57's 16 cases ported to the new node, and cases for each
      item above, every sound case at block sizes 1, 7, 64, 97, 509 and 512.
- [ ] `docs/node-io.md` describes the node.
