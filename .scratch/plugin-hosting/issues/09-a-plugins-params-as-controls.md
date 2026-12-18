# 09: A plugin's params, and an effect's on/off, as controls

**What to build:** every automatable param of a plugin can take a lane, a modulator or
`set`, by the name `"Synth:Cutoff"`, through the same code as the fader; an effect's
on/off is a control too. See the [spec](../spec.md): "Params as controls".

**Musician.** `params Keys Synth cut` shows Cutoff at "1.2 kHz". `lane add Keys
"Synth:Cutoff"` and two points open the filter over four bars, heard on their frames.
`mod add` puts an LFO on it. `lane add Drums "Test Delay:on"` switches the effect off for
the bridge.

**Blocked by:** 08 (Effect chains on tracks and on the song).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/Controls.{h,cpp}` (per-instance rows), `apps/daw/ControlCommands.{h,cpp}`,
`apps/daw/Lanes.cpp`, `apps/daw/Modulators.cpp`, `apps/daw/PluginCommands.{h,cpp}`
(`params`), `apps/daw/ViewData.{h,cpp}`, `apps/daw/Views.cpp`,
`tests/test_daw_plugin_controls.cpp` (new), `CMakeLists.txt` (the test target only),
`docs/daw.md` ("Controls", "Lanes", "Modulators").

- [ ] `params <track|song> <plugin> [text]` lists every automatable param: number, name,
      value 0–1, the plugin's text, and which are used and which was touched last.
- [ ] Per-instance rows: the control table takes a plugin's used params from its node, and
      every path (lane, modulator, override, `set`, `controls`, view data) takes them
      through the code the fixed rows use. No param needs code of its own.
- [ ] A param becomes a control when `set`, a lane or a modulator first uses it, named
      `"<plugin>:<param>"`, values 0 to 1 shown in the plugin's text. `set` with no wire is
      a value change (no recompile); `lane add` or `mod add` adds the param's value input
      and its chain in one batch, the hand-set value becoming the lane's first point.
- [ ] `"<effect>:on"` is a flag control like mute; `effect on|off` moves it.
- [ ] A `set` on an automated param overrides its lane until `lane enable` (R2 Q9).
- [ ] Removing or swapping a plugin removes the lanes and modulators on its own params in
      the same undo step; the seven instrument controls keep theirs (N16).

**Proof**

- [ ] Automation's falsifier for params: a test puts a lane and a modulator on every
      control the views list, Test Synth's params among them, through the same commands.
- [ ] A lane on Test Synth's `Level` heard on its frames at the block sizes of 01; the same
      bounce after save and reopen.
- [ ] Override and re-enable; undo of a removal brings the lanes back.
