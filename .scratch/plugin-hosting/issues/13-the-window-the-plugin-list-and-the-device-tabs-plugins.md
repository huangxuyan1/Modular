# 13: The window: the plugin list and the Device tab's plugins

**What to build:** the DAW's window shows plugins where automation's ticket 23 put the
chain. The Device tab draws a track's chain, or the song's, instrument, effects, then
fader; plugins are added, switched, reordered and removed there; each plugin shows its
used params and the last touched. The mixer strips list their effects' names. A plugin
list panel finds plugins. See the [spec](../spec.md): "The Device tab and the mixer".

**Musician.** I drag Test Delay from the plugin list into the Drums chain, switch it off
and on, drag it after the gain, right-click its Time param and give it a lane. In the
mixer, Drums lists "Test Delay"; a click shows it in the Device tab.

**Blocked by:** 09 (A plugin's params, and an effect's on/off, as controls), and
automation's ticket 23 (the Device tab), which settles the tab's name and layout.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** the Device tab's files from automation's ticket 23 in `apps/daw_gui/`,
`apps/daw_gui/PluginPanel.{h,cpp}` (new), `apps/daw_gui/MixerView.{h,cpp}`,
`apps/daw_gui/Window.cpp` (the panel's place only), `tests/test_daw_gui_devices.cpp`
(new, or ticket 23's), `CMakeLists.txt` (the window's sources and test only),
`docs/daw-gui.md`.

- [ ] The chain drawn left to right: instrument, effects in order, fader; the song's
      chain when the song's strip is chosen.
- [ ] Add from the panel, on/off, drag to reorder, remove: each gesture one command line
      of 07, 08 or 09, written with the format.
- [ ] A plugin's device: name, on/off, the params the project uses and the last touched,
      each with a right-click that adds a lane, and buttons for its own window and the
      generic one (wired in 14). A missing plugin shows as missing.
- [ ] Each mixer strip lists its effects' names; a click opens the Device tab at that
      effect; the song's strip likewise.
- [ ] The plugin list panel: one row per plugin, its other formats in the row's menu.
- [ ] Only `Session.h` and `ViewData.h` included; the build check passes.

**Proof**

- [ ] Plain C++ gesture tests, each gesture one line; the view data drawn for a chain of
      three with one missing.
- [ ] `docs/daw-gui.md` follows.
