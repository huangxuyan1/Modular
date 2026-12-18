# 04: The saved form, the sound sheet and missing plugins

**What to build:** a plugin node saves and reopens with its state, and a project whose
plugin is not installed keeps everything about it byte for byte. Every save writes a
readable sound sheet beside the state. A build with no format, `web`, opens every plugin
as missing. See the [spec](../spec.md): "The saved form" and "The plugin node".

**Musician.** I open a friend's project without their synth: it says which plugin is
missing, the other tracks play, `plugin sheet` tells me its preset and the knobs it
moved, and when I save and send it back their synth sounds as before.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** done

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginPersistence.h`,
`nodes/src/PluginPersistence.cpp` (new), `workspace/src/GraphPersistence.cpp` (the size
message), `tests/test_plugin_persistence.cpp` (new), `tests/fixtures/plugins/` (Test Big
State), `CMakeLists.txt` (the test target only), `docs/graph-persistence.md` (a new
representation).

- [x] `modular.plugin/1`: the reference, the state as stored bytes, the params that have a
      value input (id and port name), the params' hand-set values, and the sound sheet.
      Restored through a resolver, as the soundfont's link codec is through its loader.
- [x] The sound sheet: the preset's name when the plugin reports it, and every param moved
      from its default with its name, value and the plugin's text (R4 Q19a), written at
      every save from the plugin's current state (N14).
- [x] A missing plugin restores as 01's missing node and saves its reference, state, ports,
      values and sheet back byte for byte (ADR-0013, N15).
- [x] The codec refuses malformed content (a bad id, a short state, an unknown format, a
      port named twice) and changes nothing.
- [x] Save past the 256 MiB cap fails naming the largest node and its size, in media-free
      words (N18).
- [x] With `MODULAR_VST3` off, as in `web`, the node and the codec still build and every
      plugin is missing (N19).

**Proof**

- [x] Round trips of Test Synth and Test Delay with params set and inputs added: the same
      samples after reopen, at the block sizes of 01.
- [x] A project saved with Test Synth, reopened by a resolver that lacks it: silence, the
      warning, and the saved bytes equal to the first save's.
- [x] Each refusal; the size message with Test Big State; a test in a build with no
      format, run by the `web` job.

## Evidence

Implemented on `claude/plugin-04-saved-form`, stacked on ticket 01's branch (PR 128),
2026-12-18, by a session the user authorized ("when it is done run to ticket and start
implement as well", relayed by the hub). The tests are `plugin_persistence_tests`
(`tests/test_plugin_persistence.cpp`); the names below are its test cases. Its first
five cases need no format and run in every build; the rest run with `MODULAR_VST3`, on
the fixture plugins. Every sound case runs at block sizes 1, 7, 64, 97, 509 and 512, at
odd or prime frames.

- **`modular.plugin/1`** (`nodes/src/PluginPersistence.cpp`, `pluginCodecs(resolver)` in
  the new library `modular_plugin_persistence`): "a missing plugin saves what it was
  given and reopens with it, byte for byte" checks the whole record against literal
  text; "Test Synth reopens with its value set and its inputs, and plays the same" (one
  synth with `Level` set by hand and an unwired input, one whose input follows a value's
  steps) and "Test Delay reopens with its value set and its input, and delays the same"
  (101 frames) check the reopened nodes against the fixtures' documented output.
- **The sound sheet** (`PluginNode::sheet()`, `SoundSheet`): "the sound sheet lists each
  param moved from its default in its own words" (Test Gain after a value set and after
  a knob turned in its own window, which no value set records) and "the sound sheet
  names the preset when the plugin reports one" (Test Big State's program list).
- **A missing plugin, byte for byte:** "a project whose synth is not installed plays the
  rest, saved back unchanged" saves Test Synth's project, opens it with a resolver that
  lacks it (silent, `cannot find Test Synth (Modular Tests 1.0.0)`, the sibling plays
  on), saves the first save's bytes, and opened again where Test Synth is installed
  sounds as before. "a missing effect reopens as an effect and passes its input
  through" does the same for an effect, with no format.
- **Refusals:** "Open refuses a malformed plugin record before it asks for the plugin"
  (eighteen cases, each by its message, and the resolver never asked) and "Save refuses
  a plugin node whose ports or reference it cannot write".
- **The size message** (`workspace/src/GraphPersistence.cpp`): "Save past the 256 MiB
  limit names the largest node and its size", with Test Big State at 10 MiB, 120 MiB
  inside a supernode and 1 MiB: `save: graph exceeds 256 MiB format limit; its largest
  node is node 3 in supernode 4, at 240.0 MiB` (ids as the test builds them). Then at
  2 MiB inside, it saves and reopens with its state.
- **No format** (N19): `modular_plugin` (the node and its seam) and
  `modular_plugin_persistence` build outside `if(MODULAR_VST3)`; `plugin_persistence_tests`
  is registered in every build, the `web` build's with `-sALLOW_MEMORY_GROWTH=1
  -sNODERAWFS=1`. "a project saved with Test Synth opens where it is not, saved back
  unchanged" opens `tests/fixtures/plugin-project.modular`, which this Save wrote with
  Test Synth, and "a build with no format has none" checks `pluginFormats()` is empty.
  Run here in a `-DMODULAR_VST3=OFF` build (MSVC), and by the `web` job in CI.
- **Checks** at `9015fe9`, after the review: `scripts/build_windows.ps1`, Debug with
  the `desktop` tests, 41 of 41; Release with `-ExcludeDesktop`, 39 of 39;
  `plugin_persistence_tests` 12 cases (180,207 assertions) with the VST3 format and 6
  (36,120) in a `-DMODULAR_VST3=OFF` build. On PR 130's CI run the `web` job (34 of 34,
  `plugin_persistence_tests` among them), both Windows jobs and the gate passed.
- **Red first.** The codec landed whole in the first slice, so its later cases went
  green at once; mutations stood in, each reverted: values not restored (6 cases red), a
  missing node's sheet not kept (3), any format accepted (2), every listed param on the
  sheet (2), no preset name (1), the state's size unchecked (1), and the last node named
  instead of the largest (1, after the case was made to put the largest neither first
  nor last, which the first version of the case did not). The sheet, preset, size and
  stale-value cases were seen failing before their code.

## Decided here

Policy the ticket leaves open, for the user's review:

- **Readable settings, the state alone in CONTENT.** The reference, the state's size, the
  param inputs, the values and the sheet are lines of text in SETTINGS, so a person
  reads the sound sheet in the project file itself; CONTENT is the state, as hex.
- **Kind and width are read from the saved ports**, not saved twice: an instrument's
  inputs begin with `midi`, an effect's with `in`, and the output's width is the node's.
- **"Id and port name":** the settings hold each param input's id in port order; its name
  and id are the saved port list's, which a restore keeps (ticket 01).
- **A `state <bytes>` line** makes "a short state" a format-neutral check: CONTENT of
  another size is refused.
- **Formats are known by name in the saved form**, VST3 alone with 32 hex digits,
  whether or not the build can load them, so a build with no format opens a VST3
  project with its plugins missing. An unknown format is refused, as the ticket asks;
  a later format adds its name and id shape.
- **"A port named twice"** is read as one param given two inputs. The same is refused for
  two values of one param and two sheet lines for one param. Two param inputs that
  share a name (two params of one name) are allowed, as plugins have such params.
- **Values are saved as the plugin holds them now.** Each param set by hand
  (`setValues()`) is saved at the plugin's current value for it, so a knob turned in its
  own window, or a state set, after the value is what reopens: "a value set by hand
  reopens as the plugin holds it, after a knob or a state", found by the review. A
  missing node saves what it was given. On Open the values are set after the state; one
  for a param the installed plugin no longer has is dropped with the param.
- **The sheet lists the params `params()` lists** (automatable and not hidden), in the
  plugin's order, each whose value is not exactly its default.
- **The preset's name** comes from a new seam call, `PluginInstance::presetName()`; VST3
  reports it through `IUnitInfo`: the root unit's program list and the root unit's
  program change param, its program read by the param's steps (or one per program).
- **A missing node keeps its sheet** in the node: `PluginSetup::sheet` and
  `PluginNode::sheet()`, which works the sheet out from the plugin once loaded.
- **The size message** names the node by id and the supernodes holding it, innermost
  first, and the size of its record in the file in MiB to one place, the share that
  counts against the limit (a 120 MiB state is 240.0 MiB of hex). It stays text: no
  exception type exists in the codebase to carry the node, and a client finds it from
  the words or by asking its own nodes. Save counts each record before writing it and
  stops writing once past the limit, so a graph too large is never encoded whole; hex is
  written a chunk at a time, the same bytes as before.
- **Test Big State** (class number 0x42, out of the way of other fixtures): its controls
  keep the state, from 0 to 255 MiB as its `Size` param says, so a test needs no block to
  size it; it also names its preset (`Init`, `Bright`), the one fixture with a program
  list. **The committed project** is `tests/fixtures/plugin-project.modular`, at the top
  of the fixtures so `.gitattributes` keeps its bytes, with test-only nodes saved by kind.
- **Files beyond the ticket's list,** each needed by an item: `CMakeLists.txt` beyond the
  test target (the move out of `if(MODULAR_VST3)`, which ticket 01 left here, and the
  codec's library); `PluginNode.{h,cpp}` (the sheet), `PluginFormat.h` and
  `Vst3Format.cpp` (the preset's name); `docs/node-io.md`, `docs/windows.md`,
  `docs/web.md`, `tests/fixtures/README.md` and the committed project.

## Review

**2026-12-18, `/code-review`** over `git diff 1d59b08...HEAD`, ticket 01's head, since
this branch is stacked on it; Standards and Spec in parallel sub-agents, each reading
only.

*Spec.* Fixed:
- **A value set by hand outlived a later knob or state** and overrode it on Open. Values
  are now saved as the plugin holds them; a case was seen failing first.
- **No effect was opened with no format.** "a missing effect reopens as an effect and
  passes its input through".
- **The ticket was not updated**; this record.

Explained, not changed: the size counts the record, not the state (above); the reading
of "a port named twice" (above); the files beyond the list (above), of which
`Vst3Format.cpp` may meet ticket 05's edits in a merge.

*Standards.* Fixed:
- `PluginSheet` is now `SoundSheet`, the glossary's word.
- `presetName()` is pure, like the rest of the seam.
- The program index is read by the param's steps, not `normalizedParamToPlain`, which a
  plain param answers with its value.
- `Saved` became `Record`, `isValue` `isNormalized`, `twice` `namesTwice`; kind and width
  travel as a `Layout`, and the largest record as one field.
- Unused includes were dropped, and Test Big State's two scales are explained.
- **A check that could not fail** ("the caller keeps its graph": a throwing Open never
  assigns) is now that a refused record never asks the resolver for its plugin.

Declined:
- **The settings reader repeats `PrimitivePersistence.cpp`'s.** That one is private to
  another library; sharing it means changing that file, outside this ticket.
- **The size message is longer than "short".** It names what the ticket asks.
- **Exact comparison with a param's default** for the sheet. A tolerance would hide a
  real small move.

## Left for later tickets

- **A knob turned in a plugin's own window while no Engine runs, on a param never set by
  hand,** reaches the state only once a block has run; Save before then keeps it on the
  sheet but not in the state. Ticket 14 makes such a turn a `set` line in the DAW, and
  ticket 06 keeps the DAW's Engine running; the graph editor (ticket 12) may want VST3's
  flush, a process call of no frames, before it saves.
- **07:** the DAW passes `pluginCodecs(list)` beside its codecs and words the size
  message with the plugin's name; `plugin sheet` prints `PluginNode::sheet()`.
- **12:** the editor passes the codec with the plugin list as resolver.

## Not checked

- The `web` job compiles with clang under Emscripten, which is not installed here; its
  result is the PR's CI run.
- No third-party plugin, by rule: `presetName()` was run only on Test Big State's
  program list, built with the SDK's own classes.
