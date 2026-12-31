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

**Status:** done

**Suggested model:** Opus.

**Files:** `workspace/include/modular/GraphExecution.h`, `workspace/src/GraphExecution.cpp`,
`apps/graph_editor/PrimitivePalette.{h,cpp}`, `apps/graph_editor/EditorWindow.{h,cpp}`,
`apps/graph_editor/PluginPicker.{h,cpp}` (new), the editor's codec list,
`tests/test_graph_execution.cpp` (or the nearest existing execution tests),
`CMakeLists.txt` (the editor's sources and the test target only),
`docs/graph-editor.md`.

- [x] `GraphExecution` builds the Engine on the caller's thread, hands it to the worker
      for `process()` only, and releases it on the caller's thread once the worker has
      ended, at the client's next poll (the editor's 30 ms timer). PR 57's D4.
- [x] A **Plugin** palette entry opens a picker over the plugin list; the node's ports
      come from the plugin.
- [x] The plugin's window (05) in Edit and in Run; a knob turned during Run marks the file
      unsaved. No journal, so no lines.
- [x] **Add param input** puts a chosen param on the node as a value input, the last
      touched offered first.
- [x] Save and Open through `modular.plugin/1`; a missing plugin shows its name and plays
      silence (or passes audio, as an effect).
- [x] The editor's thread pumps the plugins' messages (it runs a message loop already).

**Proof**

- [x] `GraphExecution` tests: prepare and release run on the caller's thread, with a test
      node that records its threads.
- [x] A saved graph with Test Synth reopens and renders the same; with it missing, the
      bytes save back unchanged.
- [x] `docs/graph-editor.md` follows.

## Evidence

Implemented on `claude/plugin-12-graph-editor-362e44`, 2026-12-31, from `main` at
`155ce4b` (ticket 05 merged), by a session the user authorized ("Start ticket 12",
relayed by the hub). `GraphExecution` moved into `workspace/src/GraphExecution.cpp`. The
editor's plugin code is `apps/graph_editor/PluginHosting.{h,cpp}` (portable: the codecs,
the param choices, what the inspector says), `PluginPicker.{h,cpp}` (the list kept and
scanned, and the picker; with `MODULAR_VST3` alone) and its window's code. Its tests are
`tests/test_graph_execution.cpp` (`graph_execution_tests`, 18 cases, the editor's code
compiled in) and a `--plugins` mode of `tests/test_graph_editor_app.cpp`
(`graph_editor_plugins`, labelled `desktop`); the quoted names below are their cases.

- **`GraphExecution` on the caller's thread (PR 57's D4):** "a run prepares and releases
  its nodes on the client's thread, which polls" (a node that records its threads:
  prepared before `start()` returns, processed on one other thread, released only at
  the client's `poll()` after the worker has ended); "a prepare that throws leaves the run
  Failed, each prepared node released"; "a worker's processing failure is released at the
  client's poll, Failed"; "a run is polled and recompiled only on the thread that started
  it"; "a run destroyed while going releases its nodes on the destroying thread"; and the
  two cases moved from `authoring_tests`, which now poll. The editor polls at its 30 ms
  timer. **Red first:** with the Engine built on the worker again, the first case and
  "Test Synth plays on the worker, prepared and released on the client's" failed (Test
  Synth refused as prepared on another thread).
- **A restart answered in Run:** `GraphExecution::recompile(edit)` holds the worker
  between two blocks, runs the edit on the client's thread and compiles from the running
  Engine (ADR-0011): "a recompile runs its edit between blocks, preparing and releasing
  here" (no block during the edit; a node added prepared here, the running one carried,
  a node removed released here), "a recompile that fails leaves the worker on the Engine
  it had", "a recompile does nothing once the worker has ended, and needs a run". The
  editor answers a plugin's restart request at its next poll (`answerRestarts()` in
  `PluginHosting`): "a plugin that asks to be set up again is, in Run between blocks and
  in Edit" (Test Delay's Long moved in a window, its request arriving from its timer as
  this thread pumps: in Run its latency becomes 101 with the run going on and nothing
  prepared again; a run that is ending is left alone, and the request answered once it
  is released). Red: with the Run branch removed, that case failed.
- **The Plugin palette entry and its picker:** the palette's eleventh entry with plugin
  hosting. The editor keeps the plugin list and scans it at start on a thread of its own
  (`PluginCatalog`); a drop on the canvas opens the picker: a filter by name and vendor,
  the plugins by name, what the scan skipped and why, Rescan, Place and Cancel. In
  `graph_editor_plugins`: the entry's help reads `6 plugins listed, 1 skipped.`; Cancel
  places nothing; the picker lists the six fixtures and NotAPlugin's reason, `SYNTH test`
  finds Test Synth alone, Place puts it on the canvas, titled by the plugin, its help
  naming it and its ports (`midi`, the seven controls, `out`). A listed plugin that will
  not load is not placed and the status says why.
- **The window in Edit and in Run, a knob marking the file unsaved:** in
  `graph_editor_plugins`, **Plugin window** opens Test Synth's own window, owned by the
  editor's; a press on its Level bar marks the saved file unsaved; asked again, the open
  window comes forward; in Run a press marks it unsaved again, and **Generic window**
  opens the generic one beside it. Deleting the node, New and Open close its windows.
  A value edit that no block will hear, made with no run or while one is ending, is kept
  as a value set by hand (`setParam` at the plugin's value) once no run holds the graph,
  since the processor's state never held it (ticket 04's "left for later"); in Run the
  next block hears it: "a value a window set that no block heard is kept as one set by
  hand" (`UnheardValues`). Red: kept only for edits made in Edit, that case failed. No
  journal, so no lines.
- **Add param input, the last touched first:** "Add param input offers each param with
  no input, the last touched first" (Test Gain: `Gain, Bypass`, then after a bypass edit
  `Bypass, Gain`, then `Gain` once Bypass has an input). In `graph_editor_plugins`, after
  the knob the list reads `Level (last touched)`; **Add param input** adds the `Level`
  input, and a constant is wired to it, the ninth input. "a constant wired to Test Synth's
  Level input drives it" (a quarter of the full output, exactly, at the six block
  sizes).
- **Save and Open through `modular.plugin/1`:** `editorCodecs(resolver)`, the
  primitives' codecs and the plugin's with the plugin list as resolver (no format: a
  resolver that finds nothing). "the editor's codecs reopen Test Synth with its value and
  input, and it plays the same" (the same bytes saved again; the same samples at block
  sizes 1, 7, 64, 97, 509 and 512, from the editor's own Start and MIDI block nodes);
  "with Test Synth missing, the editor's codecs save its bytes back unchanged" (missing
  by its resolver and with no format: its warning, the bytes, silence at the six block
  sizes); "with Test Gain missing, the editor's codecs open it passing its input on" (the
  same samples as the signal it hears, at the six block sizes); "the inspector names a
  plugin, its ports and, when missing, what it does". "Test Synth plays on the worker"
  runs in real time at one block size: what it proves is the thread, not the sound. In
  `graph_editor_plugins`: the saved file holds `modular.plugin/1` and no fixture folder;
  it reopens with Test Synth loaded; a second editor whose plugin folder is empty shows
  `Test Synth (missing)` with `cannot find Test Synth (Modular Tests 1.0.0)`, offers no
  window, runs, and saves the file back byte for byte.
- **The editor's thread pumps the plugins' messages:** its `GetMessage` loop dispatches
  every message of its thread, plugin windows' and the plugins' own included; Ctrl+N,
  Ctrl+O and Ctrl+S are now translated only for the editor's window and its controls,
  so a plugin window keeps its keys.
- **Checks, at `61b27f7`:** the full suite, Debug, `scripts/build_windows.ps1`, 46 of 46,
  the `desktop` tests included (2,152 s). The `MODULAR_VST3=OFF` configuration of
  `docs/windows.md` (`build/no-plugins`), 42 of 42 with the `desktop` tests, before the
  review's fixes; after them its editor, execution, authoring and purity tests again, 5
  of 5. `graph_execution_tests` 20 times and `graph_editor_plugins` 6 times in a row,
  none failing. `check_line_length.py`, `check_docs.py`, `check_public_content.py` and
  `git diff --check`: clean.
- **Docs:** `docs/graph-editor.md` (Host a plugin; Run and Edit; Verification),
  `docs/node-io.md` (the node's threads, the list's and the windows' status),
  `docs/graph-persistence.md` (the editor's codecs) and `docs/windows.md` (the tests).

## Decided here

Editor policy the ticket leaves open, for the user's review:

- **The scan runs at start, on a thread of its own**, as the list's own rule says
  ("at start only new or changed bundles"); the window stays responsive and the picker
  shows a scan under way. A scan works on a copy of the list, which the window's thread
  takes when it ends; it loads no plugin in the editor. Its results show in the Plugin
  entry's help and the picker, never the status line, so nothing changes under a person
  mid-gesture.
- **A drop opens the picker** ("I drop a Plugin node, pick Test Synth"), after the mouse
  message is handled; Cancel places nothing. A plugin node is stereo: the editor has no
  width setting for it.
- **A value edit no block will hear becomes a value set by hand**, so Save holds what a
  person moved with no run, or while one was ending; ticket 04's alternative, VST3's
  flush (a process call of no frames), would need the format seam changed. So a param
  moved in Edit saves a `values` entry and one moved in Run does not, though both reopen
  the same; the DAW's `set` lines (ticket 14) do as the first. For the user's ruling.
- **Plugin windows are owned by the editor's window**, which ticket 05 allows on the
  same thread: they stay above it and go with it.
- **`GraphExecution::recompile()`** is new API in the workspace, media-free, for the
  restart the spec gives the editor ("the editor at its next poll"); other edits still
  wait for Edit. It returns false for a run that is ending, which poll() then releases.
- **The picker shows what the scan skipped and offers Rescan.** The editor has no other
  place to say why a plugin is not listed, or to scan again.
- **No Plugin entry without plugin hosting**: a build with no format opens plugin nodes
  missing, shows them by name and saves them back, but places none.
- **Files beyond the list:** `apps/graph_editor/PluginHosting.{h,cpp}` (new; the
  portable part, so the execution tests compile it); `tests/test_authoring.cpp`, whose
  two execution cases had to change with the API and moved to the new target, with
  their web exclusions in `CMakeLists.txt`; `tests/test_graph_editor_app.cpp` (the app
  test); the workspace library's source list in `CMakeLists.txt`, for the ticket's
  `GraphExecution.cpp`; and `docs/node-io.md`, `docs/graph-persistence.md` and
  `docs/windows.md`, whose lines this ticket made untrue. None is another open ticket's
  but the docs and `CMakeLists.txt`, which PR 133 also edits in other places.

## Left for later tickets

- **No LFO in the editor.** The musician's "an LFO drives it" needs a modulator in the
  palette, which needs a transport the editor lacks; a constant, or any value output,
  drives a param input here.
- **No way to remove a param input** in the editor but deleting the node.

## Review

**2026-12-31, `/code-review`** over `git diff origin/main...HEAD` (`origin/main` at
`e71e6dc`, merged in), Standards and Spec in parallel sub-agents, each reading only.

*Spec.* Fixed:
- **The editor's restart answer was untested.** It moved into `PluginHosting`
  (`answerRestarts()`) and is tested on Test Delay in Run and Edit, seen failing first.
- **A value moved while a run was ending was lost**: the editor kept a value as set by
  hand only with no run, and an ending run hears nothing. `UnheardValues` keeps it once
  the run is released; seen failing first.
- **One block size, and no missing effect.** The missing synth's silence runs at the six
  sizes; a missing Test Gain passes its input on, at the six sizes.
- **No check that a wired param drives the sound**: a constant on Level, exactly a
  quarter.

Explained, not changed: the files beyond the list and the value set by hand (Decided
here, for the user); `recompile()`, now tested through its client; the picker's skipped
list and Rescan (Decided here); the LFO (Left for later).

*Standards.* Fixed:
- **Glossary words.** "knob" (avoided for **Param**) left the code and the docs; the
  hold's guard is `Resume`, not `Release`, which the glossary keeps for a node's end.
- **`GraphExecution.h` named a client** (the editor's timer); it says "a timer" now, and
  that an edit must not call `poll()` or `recompile()`, which would wait on itself.
- **A recompile refused while a run ends** was an exception the editor caught and
  rethrew by the state, which could hide a compile error; `recompile()` now returns false
  for a run that is ending.
- **Lifetime.** The edits queue is declared before the graph, so a plugin reporting an
  edit as it goes still finds it. The picker's procedure ignores messages before
  `WM_INITDIALOG`.
- **Smells.** One no-plugin resolver; one sweep of closed windows; one Plugin-entry help;
  the shown params as one `ShownParams`; `scan()`/`rescan()` as the list has them;
  `closeAllPluginWindows()` instead of `kNoNode` for all; `ShownPluginWindow`,
  `showPlugins` and `kItemCount` for unclear names; one `kindName()`; the unused
  `trouble()` dropped; a quadratic lookup per poll removed; a shared wait in the tests.

Declined:
- **ADR-0010's journaled edit calls** for placing a plugin and adding an input: the
  editor keeps no journal and its palette uses the graph's calls already.
- **The inspector's literal coordinates** moved by a row: they are the file's own way,
  and the app test finds controls by id.
- **An owner passed to `PluginWindow`** instead of `SetWindowLongPtrW`: that is ticket
  05's API, which ticket 05 left the owner to the app for.
- **`answerRestarts`' name** beside the glossary's "Recompile" (_Avoid_ restart): it
  answers `PluginNode::restartWanted()`, the node's own word.

## Not checked

- **Restart in the app.** The editor's answer is checked in `graph_execution_tests`
  through the code the editor calls, not by a plugin asking in the running app: driving
  Test Delay's `Long` there needs the generic window's slider geometry from another
  process.
- **The `web` build** as a whole: `GraphExecution.cpp`, the one source of this ticket the
  web build compiles, compiles with the local em++ 6.0.13 (`-std=c++20
  -fwasm-exceptions -O2`), but the `web` presets' full build and their tests under Node
  are the PR's CI run. The execution tests are native only.
- **No third-party plugin**, by rule: the user's tries of real plugins in the editor are
  the claim's last step (ticket 16).
