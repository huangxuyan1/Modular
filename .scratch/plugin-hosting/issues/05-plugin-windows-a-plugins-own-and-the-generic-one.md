# 05: Plugin windows: a plugin's own and the generic one

**What to build:** the window code both apps share. A plugin's own editor opens in a
floating window of its own; a plugin with none, or any on request, gets a generic window
of sliders, one per param, with a box that filters by name. Edits made there reach the
caller as events: a param's begin, value and end, and "the plugin changed something else".
See the [spec](../spec.md): "A plugin's own window, and its edits as lines".

**Musician.** Nothing in an app yet. A test opens Test Synth's own window and Test Gain's
generic one, moves a slider, and sees one begin, the values and one end.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginWindow.h`, `nodes/src/PluginWindowWin32.cpp`
(new; a Windows-only library), `tests/fixtures/plugins/` (Test Synth's minimal editor),
`tests/test_plugin_window.cpp` (new, Windows only), `CMakeLists.txt` (the library and the
test target only), `docs/node-io.md` (the windows' section).

- [ ] One floating window per plugin, owned by the thread that made the plugin, with the
      plugin's name in its title; resizing as the plugin asks; closing it does not touch
      the plugin.
- [ ] The generic window: every automatable param as a labelled slider showing the
      plugin's text, a filter box, scrolling for 1,800 params; plain Win32 so either app can
      use it (N21).
- [ ] Edits reach the caller as events: begin, value, end per param (the plugin's
      `performEdit` bracketed by its begin and end) and "changed" for anything else (the
      plugin's dirty flag), so the apps can turn them into lines.
- [ ] A plugin whose editor fails to open is reported by name and offered the generic
      window.
- [ ] Whether a window is open is nobody's saved state (R1 Q3).

**Proof**

- [ ] Window tests on the fixtures, run on Windows: each window opens and closes; a slider
      drag gives begin, values, end; Test Synth's editor reports a changed state; the
      filter shows only matching params.
