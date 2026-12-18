# 07: Plugin instruments on tracks

**What to build:** a DAW track plays a plugin instrument, named by name, never by path:
added with the track, swapped for a soundfont and back, saved, reopened, missing. The
plugin commands' family lands, with the plugin list at start. See the
[spec](../spec.md): "Roles, chains and tracks in the DAW", "Commands" and "The saved form".

**Musician.** `plugins` lists Test Synth. `track add Keys plugin "Test Synth"` makes a
track that plays it; `track plugin Bass "Test Synth"` swaps Bass's soundfont for it and
keeps its clips, fader and lanes; I save, reopen, and it sounds the same.

**Blocked by:** 03 (The plugin list and its scan), 04 (The saved form, the sound sheet
and missing plugins), 06 (The engine runs while stopped).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/PluginCommands.{h,cpp}` and `apps/daw/PluginInstrument.{h,cpp}`
(new; the latter from PR 62), `apps/daw/Project.{h,cpp}`, `apps/daw/Edits.{h,cpp}`
(PR 62's `replaceInstrument`), `apps/daw/ProjectFile.{h,cpp}` (the codec),
`apps/daw/Session.{h,cpp}` (routing the plugin family, the pump, the list at start),
`apps/daw/Rules.cpp`, `apps/daw/Views.cpp`, `apps/daw/ViewData.{h,cpp}`, the `daw_cli`
program's start, `CMakeLists.txt` (`modular_daw`'s sources and the test target),
`tests/test_daw_plugin.cpp` (new, from PR 62's), `docs/daw.md`, `docs/web.md`.

- [ ] `plugins [instruments|effects]` and `plugins rescan`; the list scanned at start.
- [ ] `track add <name> plugin <plugin> [vendor …] [format …]` and `track plugin <track>
      <plugin> …`; `track sound` swaps back. A plugin instrument is a supernode with the
      Instrument role whose face has the seven control inputs, so automation's instrument
      rows find them. The Instrument check accepts it. A swap keeps the clips, strip,
      controls and their lanes.
- [ ] `PluginCommands` is routed from the session once, for the whole family (`plugins`,
      `track plugin`, `effect`, `effects`, `params`, `preset`, `plugin`), so later tickets
      add commands there without touching the session's dispatch.
- [ ] `tracks`, `arrangement` and the view data name the plugin and say when it is missing.
- [ ] Save and Open through `modular.plugin/1`, the list as resolver; a missing plugin
      opens as 04 says and `problems` names it.
- [ ] The session's thread pumps the plugins' messages between commands and while waiting
      for input; a restart request is answered with a recompile between commands (N13).
- [ ] Edits while playing are taken between blocks; PR 62's refusal while playing goes.
- [ ] Under `web` (no format) a project with a plugin track opens with it missing and saves
      it back unchanged.
- [ ] A track may no longer be named `song`, which 08 gives the song's chain; an older
      project's track of that name is a problem `problems` names.

**Proof**

- [ ] `daw_plugin_tests`: each command; a bounce of a Test Synth track equals the
      fixture's formula; a swap and back keeps lanes on volume; save and reopen sound the
      same; a missing plugin's bytes saved back; a load error names the plugin.
