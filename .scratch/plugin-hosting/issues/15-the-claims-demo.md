# 15: The claim's demo

**What to build:** the claim's demo as a test that runs on every build, and the same node
in the graph editor. See the [spec](../spec.md): the claim and its falsifiers.

**Musician.** The test song: Test Synth on Keys with a lane on Level, Test Delay on
Drums, Test Gain on the song. It lines up, bounces the same twice and after Save and Open,
plays its other tracks with Test Synth missing and saves its state back unchanged, and
its window session replays.

**Blocked by:** 12 (The graph editor hosts plugins), 14 (The window: plugin windows and
their gestures).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `tests/test_plugin_claim.cpp` (new), `tests/test_daw_gui_window.cpp` (the
replay song), `CMakeLists.txt` (the test target only), `docs/daw.md` (the claim's
section).

- [ ] The song is built by command text alone, every name made up.
- [ ] Lined up exactly: the Drums' first hit on the frame it lands without Test Delay, at
      the block sizes of 01.
- [ ] Two bounces equal; a bounce after Save and Open equal.
- [ ] With Test Synth missing: the other tracks' samples unchanged, the warning, and its
      reference and state saved back byte for byte.
- [ ] The window session, replayed by the real `daw_cli --script`, gives the same project
      file and bounce.
- [ ] The same Test Synth node plays in a graph the editor's code saves and reopens.
- [ ] The purity check passes with the plugin words; no project file holds a path to a
      plugin.
- [ ] Each falsifier is shown to bite: a kernel that skips compensation fails the line-up
      check; a codec that rewrites a missing plugin's state fails the byte check.
