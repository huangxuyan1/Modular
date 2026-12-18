# 08: Effect chains on tracks and on the song

**What to build:** each track has an ordered effect chain before its fader, and the song
has one before the main output. Effects are added, moved, swapped, switched and removed by
command, and every path is lined up whatever an effect delays. See the
[spec](../spec.md): "Roles, chains and tracks in the DAW" and "Commands".

**Musician.** `effect add Drums "Test Delay"` puts a 37-frame lookahead on the drums and
they still land with the bass. `effect add song "Test Gain"` turns the whole song down.
`effect remove` and one undo bring it back with its state.

**Blocked by:** 02 (Delay compensation, tails and offline in the kernel), 07 (Plugin
instruments on tracks).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/PluginEffects.{h,cpp}` (new), `apps/daw/PluginCommands.{h,cpp}`,
`apps/daw/Project.{h,cpp}`, `apps/daw/Mixer.{h,cpp}`, `apps/daw/Edits.{h,cpp}`,
`apps/daw/ViewData.{h,cpp}`, `apps/daw/Rules.cpp`, `apps/daw/Views.cpp`,
`tests/test_daw_effects.cpp` (new), `CMakeLists.txt` (the test target only),
`docs/daw.md`.

- [ ] **Prefactor first:** the song's mix is found by one query by role, not as the node
      that feeds the main output (`mixOf()`, the edit at `Edits.cpp`, the view data's
      known nodes, the rules and `LevelMeters::find` today), so a song chain breaks none.
- [ ] The Effect role: one audio input, one audio output, a plugin node inside, an on/off.
- [ ] A track's chain between its instrument and its strip; the song's between the mix and
      the main output; order as an annotation on each effect (ADR-0005).
- [ ] `effects`, `effect add … [at <place>]`, `effect move`, `effect swap`,
      `effect remove`, `effect on|off`, with `song` naming the song's chain. Each a
      structural edit taken between blocks; `effect remove` removes the effect's own lanes
      and modulators in the same undo step (N16).
- [ ] Naming by plugin name, `Reverb 2` for the second (N17).
- [ ] On/off uses the plugin's bypass param when it has one, else passes the input through
      delayed by the plugin's latency; switching never recompiles.
- [ ] A missing effect passes its input through (spec; ADR-0013 as amended).
- [ ] The width rule and the side-chain's silence hold in a chain (N10, N20).

**Proof**

- [ ] With Test Delay on one track and none on another, a bounce has both lined up to the
      frame, at the block sizes of 01; moving the effect to the song's chain keeps them in
      line.
- [ ] Each command's effect on the bounce and the views; undo of a remove; a missing
      effect passes audio; Test Mono on a stereo track.
