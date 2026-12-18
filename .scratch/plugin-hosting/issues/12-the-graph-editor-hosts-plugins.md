# 12: The graph editor hosts plugins

**What to build:** the graph editor hosts the same node as the DAW: a Plugin palette entry
with a picker over the plugin list, the plugin's window in Edit and in Run, a param put on
the node as a value input, Save and Open, a missing plugin shown by name. Its execution
prepares and releases nodes on the window's thread. See the [spec](../spec.md): "The
graph editor".

**Musician.** I drop a Plugin node, pick Test Synth, wire a MIDI player into it and the
output to the speakers, press Run and turn its knob; the file is marked unsaved. Add
param input puts Level on the node, and an LFO drives it.

**Blocked by:** 03 (The plugin list and its scan), 04 (The saved form, the sound sheet
and missing plugins), 05 (Plugin windows).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `workspace/include/modular/GraphExecution.h`, `workspace/src/GraphExecution.cpp`,
`apps/graph_editor/PrimitivePalette.{h,cpp}`, `apps/graph_editor/EditorWindow.{h,cpp}`,
`apps/graph_editor/PluginPicker.{h,cpp}` (new), the editor's codec list,
`tests/test_graph_execution.cpp` (or the nearest existing execution tests),
`CMakeLists.txt` (the editor's sources and the test target only),
`docs/graph-editor.md`.

- [ ] `GraphExecution` builds the Engine on the caller's thread, hands it to the worker
      for `process()` only, and releases it on the caller's thread once the worker has
      ended, at the client's next poll (the editor's 30 ms timer). PR 57's D4.
- [ ] A **Plugin** palette entry opens a picker over the plugin list; the node's ports
      come from the plugin.
- [ ] The plugin's window (05) in Edit and in Run; a knob turned during Run marks the file
      unsaved. No journal, so no lines.
- [ ] **Add param input** puts a chosen param on the node as a value input, the last
      touched offered first.
- [ ] Save and Open through `modular.plugin/1`; a missing plugin shows its name and plays
      silence (or passes audio, as an effect).
- [ ] The editor's thread pumps the plugins' messages (it runs a message loop already).

**Proof**

- [ ] `GraphExecution` tests: prepare and release run on the caller's thread, with a test
      node that records its threads.
- [ ] A saved graph with Test Synth reopens and renders the same; with it missing, the
      bytes save back unchanged.
- [ ] `docs/graph-editor.md` follows.
