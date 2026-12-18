# 10: Bounce: offline, the tails rung out, and a range

**What to build:** a bounce prepares every node offline, rings out the longest tail a
plugin reports, starts bar 1 on the file's first frame whatever the plugins delay, and
can cover a range. The window's Bounce offers the whole song or the loop range. See the
[spec](../spec.md): "Bounce".

**Musician.** `bounce verse.wav 9 17` writes bars 9 to 17 with the reverb ringing out
after; `exact` cuts at bar 17. A song with a lookahead limiter starts on the file's first
frame.

**Blocked by:** 02 (Delay compensation, tails and offline in the kernel), 07 (Plugin
instruments on tracks).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/Bounce.{h,cpp}`, `apps/daw/Session.cpp` (the bounce line and its
usage only), `nodes/src/PluginNode.cpp` and `nodes/src/Vst3Format.cpp` (the tail and the
offline mode), `apps/daw_gui/FileMenu.{h,cpp}`, `tests/test_daw_bounce.cpp` (or the
nearest existing bounce tests), `tests/test_plugin_node.cpp` (the tail and offline cases),
`docs/daw.md` ("Bounce"), `docs/daw-gui.md` ("The File menu").

- [ ] `bounce <file> [<start> <end>] [exact]`; a range starts as Play from `start` does.
- [ ] Every node prepared with `offline` set; the plugin node reports its tail and runs its
      plugin in offline mode then. Blocks are cut as today.
- [ ] The ring-out after the end: at least 2 s, up to the longest path tail into the main
      output, at most 30 s, trimmed below −80 dBFS; `exact` cuts at the end.
- [ ] The main output's path latency dropped from the front (N25).
- [ ] The window's Bounce offers the whole song or the loop range, as one command line.

**Proof**

- [ ] A bounce with Test Delay starts its first note on the frame a bounce without it does.
- [ ] Test Delay's 480-frame tail with a long test tail node: the ring-out follows the
      longer, capped at 30 s.
- [ ] A range, with and without `exact`; two bounces equal; the window's gesture line.
