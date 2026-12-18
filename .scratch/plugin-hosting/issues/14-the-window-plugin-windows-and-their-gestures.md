# 14: The window: plugin windows and their gestures

**What to build:** in the DAW, a plugin's own window or its generic one opens from the
Device tab, owned by the session's thread. A knob drag there becomes a gesture of `set`
lines, one undo step; a change that is not a param becomes one `plugin state` line; the
console runs and logs them, so the log replays. See the [spec](../spec.md): "A plugin's
own window, and its edits as lines".

**Musician.** I open Test Synth's window from its device, drag Level, and one undo puts
it back. I change something that is no param and undo puts that back too. My console log
replays through `daw_cli --script` to the same project.

**Blocked by:** 05 (Plugin windows), 10 (Bounce), 11 (Presets, and a plugin's own
changes as command lines), 13 (The window: the plugin list and the Device tab's plugins).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/PluginWindows.{h,cpp}` (new), `apps/daw/Session.{h,cpp}` (the
session calls that open and close a plugin's window, and the queue of lines its edits
make), `apps/daw_gui/Console.{h,cpp}` (running and logging the queued lines; a state line
shown shortened), the Device tab's buttons, `tests/test_daw_plugin_windows.cpp` (new),
`tests/test_daw_gui_window.cpp` (the replay test), `CMakeLists.txt` (sources and test
only), `docs/daw-gui.md` ("Slow commands" and a plugin windows section), `docs/daw.md`.

- [ ] The window asks the session to open or close a plugin's own or generic window by a
      session call, not a command line; nothing about it is saved or logged.
- [ ] The windows belong to the session's thread, the console's worker: they freeze while
      a command runs and the DAW's window does not (R2 Q7). The worker pumps their
      messages between commands.
- [ ] A param drag becomes `gesture <key> set <track> "<plugin>:<param>" <value>` lines,
      one undo step; on an automated param it overrides the lane (R2 Q9).
- [ ] A change that is not a param becomes one `plugin state` line once the plugin reports
      itself changed and no param edit is under way: one undo step.
- [ ] The session queues these lines; the console runs and logs them as it does its own;
      a state line shows shortened to its size in the console and whole in the log.
- [ ] The last param touched is what the Device tab and `params` offer first.

**Proof**

- [ ] Tests that drive Test Synth's window and Test Gain's generic one through the
      session: the lines queued, one undo step each.
- [ ] The replay test gains a plugin window gesture and a state change, and still gives
      the same project and bounce through `daw_cli --script`.
