# 04: The saved form, the sound sheet and missing plugins

**What to build:** a plugin node saves and reopens with its state, and a project whose
plugin is not installed keeps everything about it byte for byte. Every save writes a
readable sound sheet beside the state. A build with no format, `web`, opens every plugin
as missing. See the [spec](../spec.md): "The saved form" and "The plugin node".

**Musician.** I open a friend's project without their synth: it says which plugin is
missing, the other tracks play, `plugin sheet` tells me its preset and the knobs it
moved, and when I save and send it back their synth sounds as before.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginPersistence.h`,
`nodes/src/PluginPersistence.cpp` (new), `workspace/src/GraphPersistence.cpp` (the size
message), `tests/test_plugin_persistence.cpp` (new), `tests/fixtures/plugins/` (Test Big
State), `CMakeLists.txt` (the test target only), `docs/graph-persistence.md` (a new
representation).

- [ ] `modular.plugin/1`: the reference, the state as stored bytes, the params that have a
      value input (id and port name), the params' hand-set values, and the sound sheet.
      Restored through a resolver, as the soundfont's link codec is through its loader.
- [ ] The sound sheet: the preset's name when the plugin reports it, and every param moved
      from its default with its name, value and the plugin's text (R4 Q19a), written at
      every save from the plugin's current state (N14).
- [ ] A missing plugin restores as 01's missing node and saves its reference, state, ports,
      values and sheet back byte for byte (ADR-0013, N15).
- [ ] The codec refuses malformed content (a bad id, a short state, an unknown format, a
      port named twice) and changes nothing.
- [ ] Save past the 256 MiB cap fails naming the largest node and its size, in media-free
      words (N18).
- [ ] With `MODULAR_VST3` off, as in `web`, the node and the codec still build and every
      plugin is missing (N19).

**Proof**

- [ ] Round trips of Test Synth and Test Delay with params set and inputs added: the same
      samples after reopen, at the block sizes of 01.
- [ ] A project saved with Test Synth, reopened by a resolver that lacks it: silence, the
      warning, and the saved bytes equal to the first save's.
- [ ] Each refusal; the size message with Test Big State; a test in a build with no
      format, run by the `web` job.
