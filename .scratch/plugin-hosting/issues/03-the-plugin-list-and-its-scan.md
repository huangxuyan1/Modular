# 03: The plugin list and its scan

**What to build:** Modular finds installed plugins by itself. A helper program scans one
bundle per run into a list kept outside any project; a plugin that crashes or hangs the
scan is skipped and named. The list resolves a saved reference to an installed class. See
the [spec](../spec.md): "The plugin list and the scan".

**Musician.** At start, Modular scans the two plugins I installed since last time and
lists them; the one that crashed its scan shows as skipped until I rescan.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginList.h`, `nodes/src/PluginList.cpp`,
`apps/plugin_scan/` (the helper program; all new), `tests/fixtures/plugins/` (the
crash-on-scan and hang-on-scan bundles), `tests/test_plugin_list.cpp` (new),
`CMakeLists.txt` (the helper's and the test's targets only), `docs/node-io.md` (the
list's section).

- [ ] An entry is one class: format, class id, kind (instrument or effect from its
      category), name, vendor, version, bundle, the ids it replaces (from
      `moduleinfo.json`), whether it has an editor.
- [ ] The list is kept in the user's local application data folder, shared by every app
      and project; two environment variables, for tests and scripts only and documented
      as such, replace the folders scanned and the list's file.
- [ ] The standard VST3 folders only (R2 Q11).
- [ ] The helper scans one bundle per run. A start scans only new or changed bundles (by
      modified time and size); a rescan scans all. A helper that crashes, fails or runs
      past 10 s marks the bundle skipped with its reason until a rescan.
- [ ] The list is the resolver 01's node asks: by class id, accepting a class that lists
      the saved id among those it replaces; by name, with vendor and format to choose
      between equals, formats in their fixed order, VST3 first (R4 Q16).
- [ ] Portable C++ apart from what loading a bundle needs (N8).

**Proof**

- [ ] Tests run the real helper over a fixture folder: every fixture listed with its
      fields; Not a plugin, Crashes on scan and Hangs on scan skipped with their reasons;
      a second start scans nothing; a touched bundle is scanned again; a rescan retries the
      skipped; lookup by id, by replaced id and by name and vendor.
