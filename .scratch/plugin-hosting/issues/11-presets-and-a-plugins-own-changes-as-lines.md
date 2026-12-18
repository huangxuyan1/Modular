# 11: Presets, and a plugin's own changes as command lines

**What to build:** `.vstpreset` files load into a plugin and save from it, a plugin's whole
state can be set by one line, and the sound sheet can be printed. These are the lines a
plugin's own window sends in 14. See the [spec](../spec.md): "Commands" and "The saved
form".

**Musician.** `preset load Keys Synth pads.vstpreset` brings a sound in; `preset save`
writes mine out. `plugin sheet Keys Synth` shows the knobs I moved.

**Blocked by:** 09 (A plugin's params, and an effect's on/off, as controls).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/PluginCommands.{h,cpp}`, `apps/daw/PluginPresets.{h,cpp}` (new),
`tests/test_daw_presets.cpp` (new), `tests/fixtures/` (a made-up `.vstpreset` written by
the test), `CMakeLists.txt` (the test target only), `docs/daw.md`.

- [ ] `preset load <track|song> <plugin> <file>` reads the preset into the plugin's state:
      one undo step; the file is read, never linked.
- [ ] `preset save <track|song> <plugin> <file>` writes the state as a `.vstpreset`; it
      changes nothing in the project.
- [ ] `plugin state <track|song> <plugin> <hex>` sets the whole state: one undo step, the
      line a plugin's own change sends (R2 Q9).
- [ ] `plugin sheet <track|song> <plugin>` prints the sound sheet.
- [ ] A preset for another plugin is refused by name.

**Proof**

- [ ] A preset saved and loaded into a fresh Test Synth sounds the same; `plugin state`
      with the hex of a state gives the same bytes on save; undo of each; the refusal.
