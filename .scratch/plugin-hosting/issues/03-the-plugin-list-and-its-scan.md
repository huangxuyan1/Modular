# 03: The plugin list and its scan

**What to build:** Modular finds installed plugins by itself. A helper program scans one
bundle per run into a list kept outside any project; a plugin that crashes or hangs the
scan is skipped and named. The list resolves a saved reference to an installed class. See
the [spec](../spec.md): "The plugin list and the scan".

**Musician.** At start, Modular scans the two plugins I installed since last time and
lists them; the one that crashed its scan shows as skipped until I rescan.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** done

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginList.h`, `nodes/src/PluginList.cpp`,
`apps/plugin_scan/` (the helper program; all new), `tests/fixtures/plugins/` (the
crash-on-scan and hang-on-scan bundles), `tests/test_plugin_list.cpp` (new),
`CMakeLists.txt` (the helper's and the test's targets only), `docs/node-io.md` (the
list's section).

- [x] An entry is one class: format, class id, kind (instrument or effect from its
      category), name, vendor, version, bundle, the ids it replaces (from
      `moduleinfo.json`), whether it has an editor.
- [x] The list is kept in the user's local application data folder, shared by every app
      and project; two environment variables, for tests and scripts only and documented
      as such, replace the folders scanned and the list's file.
- [x] The standard VST3 folders only (R2 Q11).
- [x] The helper scans one bundle per run. A start scans only new or changed bundles (by
      modified time and size); a rescan scans all. A helper that crashes, fails or runs
      past 10 s marks the bundle skipped with its reason until a rescan.
- [x] The list is the resolver 01's node asks: by class id, accepting a class that lists
      the saved id among those it replaces; by name, with vendor and format to choose
      between equals, formats in their fixed order, VST3 first (R4 Q16).
- [x] Portable C++ apart from what loading a bundle needs (N8).

**Proof**

- [x] Tests run the real helper over a fixture folder: every fixture listed with its
      fields; Not a plugin, Crashes on scan and Hangs on scan skipped with their reasons;
      a second start scans nothing; a touched bundle is scanned again; a rescan retries the
      skipped; lookup by id, by replaced id and by name and vendor.

## Evidence

Implemented on `claude/plugin-03-list`, stacked on ticket 01's `claude/plugin-01-node`
(PR 128), 2026-12-18, by a session the user authorized ("when it is done run to ticket
and start implement as well", relayed by the hub). Tests are in
`tests/test_plugin_list.cpp` (`plugin_list_tests`); the names below are its cases. Each
case copies the fixture bundles it needs from the build into a folder of its own and runs
the real helper, `plugin_scan`, over it: no test scans or writes the user's folders.

- **An entry is one class:** "a start lists every class of the fixtures with its fields"
  checks each fixture's format, class id, kind, name, vendor, version, bundle name and
  path, and that Test Delay, Test Gain and Test Mono have no window of their own. The
  replaced ids are in "the list finds a saved class by its id or by an id it replaces":
  Test Gain's, from its `moduleinfo.json`, and Test Synth's, none.
- **Kept outside any project:** `pluginPlaces()` gives
  `%LOCALAPPDATA%\Modular\plugin-list.txt`, and `MODULAR_PLUGIN_FOLDERS` and
  `MODULAR_PLUGIN_LIST` replace the folders and the file: "the places are the standard
  folders and the local application data folder, unless the two variables name others".
  `docs/node-io.md` documents both variables as for tests and scripts only.
- **The standard VST3 folders only:** the same case checks the two, the user's
  `Programs\Common\VST3` and the shared `Common Files\VST3`, which the VST3 format now
  names (`PluginFormat::folders()`).
- **One bundle per run, new or changed at a start, all at a rescan, skipped with its
  reason:** "a bundle that is no plugin, crashes its scan or hangs it is skipped and
  named, and the rest are listed" (Not a plugin, Crashes on scan and Hangs on scan, with
  their reasons, the hang given 10 s and no more than 10 beyond); "a second start scans
  nothing, and lists and skips what the first found"; "a start scans the bundles
  installed or changed since the last, and forgets those removed" (the musician's two
  new plugins, one in a vendor's folder, an updated one, a removed one); "a skipped
  bundle stays skipped until a rescan, which scans every bundle again"; "a file that is
  no list is read as an empty one, and a helper that will not start changes nothing".
- **The resolver:** "the list finds a saved class by its id or by an id it replaces, and
  a node loads what it finds" (by id, by a lower-case replaced id, not in another
  format, and a `PluginNode` built with the list as its resolver loads Test Gain from
  the older id); "a name finds its class, a vendor or a format choosing between plugins
  of one name" (over a list file of made-up plugins: two vendors of one name, a vendor
  choosing, a format this build lacks listed first, two bundles of one class).
- **Portable C++:** `nodes/src/PluginList.cpp` and `nodes/src/TimedRun.cpp` have a
  Windows branch and a POSIX one; only `Vst3Format.cpp` loads bundles. No build compiles
  the POSIX branch, so it was checked by hand on 2026-12-18 in WSL's Ubuntu: g++ 13 and
  clang compiled `PluginList.cpp`, `TimedRun.cpp` and the helper's `main.cpp` with
  `-Wall -Wextra` and no warning, and a throwaway program ran `runTimed()` on a program
  that exits 0, one that exits 1, one past its limit (ended at 504 ms of 500), one
  that kills itself with SIGSEGV (`signal 11`), one that is not there (did not start)
  and one that writes to both outputs (nothing seen), and read both variables and the
  XDG folder.
- **Red first.** Each case was seen failing before its code, except three that the
  code of an earlier case already passed ("a start scans the bundles installed or
  changed…", "a skipped bundle stays skipped…" and "a file that is no list…"). For the
  first two, a mutation that kept every known bundle, changed or not, turned both red,
  and was reverted. The test's update of a plugin puts its library back with an
  older time, which the first full suite showed the signature then missed.
- **Not a plugin, Crashes on scan, Hangs on scan:** `NotAPlugin.vst3` is ticket 01's;
  `CrashesOnScan.vst3` and `HangsOnScan.vst3` are new, each documented in its source.

## Decided here

The ticket's open policy, decided for the user's review, each with its reason:

- **Instantiated to ask for its own window.** VST3 has no flag for it, so the helper
  loads each class and asks its controls for a view, put away unopened
  (`PluginInstance::hasOwnWindow()`). A scan therefore runs each class's start-up
  code, which is where a crash or a hang is caught. The 10 s are for the whole
  bundle, so a shell bundle of hundreds of classes may run past them; if the user's
  tries find one, the limit becomes per class.
- **The seam grew four members** (`PluginFormat.h`, ticket 01's file, outside this
  ticket's list): a format's `folders()` and `isBundle()`, since where a format's
  bundles live and what they are named is what a format does differently; a class's
  `replaces`, read by `classes()` from VST3's `moduleinfo.json`; and an instance's
  `hasOwnWindow()`. `Vst3Format.cpp` implements them; `cmake/PluginSdk.cmake` compiles
  the SDK's `moduleinfoparser.cpp`, which brings the public-domain `json.h`, now named
  in `THIRD_PARTY_NOTICES.md`. Tickets 02 and 04, running beside this one, touch none of
  these files.
- **The replaced ids come from `moduleinfo.json` only**, as the ticket says, not also
  from the factory's `IPluginCompatibility`; a file that will not parse gives none,
  rather than skipping a plugin that loads.
- **The folders:** VST3's two 64-bit folders, the user's first, as the SDK's own host
  searches them (`FOLDERID_UserProgramFilesCommon`, then
  `FOLDERID_ProgramFilesCommon`), searched eight folders deep, following folder links.
  Not the app's own `VST3` folder: Modular installs no plugin.
- **The file:** `%LOCALAPPDATA%\Modular\plugin-list.txt` (on a Mac `~/Library/Application
  Support/Modular/`, elsewhere `$XDG_DATA_HOME` or `~/.local/share`), a versioned text
  file of tab-separated lines (`docs/node-io.md`), written under a name of its own and
  moved into place. A file that is no such list is read as empty and rewritten, since
  it only saves scanning.
- **The variables:** `MODULAR_PLUGIN_FOLDERS`, separated as `PATH` is, and
  `MODULAR_PLUGIN_LIST`; set to nothing, each counts as unset.
- **What changed:** a digest of each file's modified time and place in the bundle, and
  the files' sizes together, each read from the file itself. Not the latest time alone:
  the first full suite found that a library put back with an older time than the
  bundle's folders went unseen, as an installer may put one back ("a start scans the
  bundles installed or changed…" now does that, red on the old signature). Read from the
  file, since Windows' folder listing lagged until a scan opened the library (a second
  start rescanned two bundles until this was found).
- **A skipped bundle that changes is scanned at the next start.** The ticket says
  skipped "until a rescan"; its spec also says a start scans "new or changed bundles",
  and a crashing plugin the user updates should not need a rescan. An unchanged skipped
  bundle stays skipped until a rescan, as the musician's story has it.
- **A class that will not load** is skipped by itself (`Synth would not load: …`) and the
  bundle's other classes are listed.
- **The reasons** name the bundle by its file name: `… crashed its scan (exception
  0xC0000005)` (a Windows exit code with both top bits set, or a POSIX signal), `…
  failed its scan (exit code 3)`, `… took longer than 10 s to scan`, `… ended its scan
  before it finished`, or the format's own. The helper's own codes are 64 and 65, apart
  from the 3 of the C runtime's `abort()`.
- **The helper** is `plugin_scan <format> <bundle> <out>`, run with no window
  (`CREATE_NO_WINDOW`; on POSIX its output goes to `/dev/null`), and it turns off
  Windows' crash dialogs and the debug runtime's, so a crash ends it at once. It starts
  COM on its thread, as some plugins expect. A helper that will not start throws
  (`plugin list: the scan helper will not start`) and changes nothing; the apps ship it
  beside them (ticket 07 says where the list finds it).
- **Finding a class:** ids compared in either case; of two bundles holding one class, the
  first listed, so the user's folder wins; a format not in this build finds nothing.
  `named()` matches the name exactly; plugins of one name by two vendors with none given
  throw `plugin list: plugins by more than one vendor are named Echo (Acme, Beta): name
  the vendor`, which ticket 07's commands can print as their error.
- **Names:** `PluginList`, `PluginListEntry`, `SkippedBundle` (a bundle or a class of
  it), `PluginPlaces`, `pluginPlaces()`, `kPluginScanLimit`, `scanPluginBundle()`; the
  library `modular_plugin_list`, the program `plugin_scan`, the test `plugin_list_tests`;
  the fixtures' folder `MODULAR_PLUGIN_SCAN_FIXTURES`. The timed run is a private file,
  `nodes/src/TimedRun.{h,cpp}`. `docs/windows.md` names the new targets.
- **Scanning one bundle at a time**, not several helpers at once: the 10 s are then the
  plugin's own, not shared with other scans on a busy machine.

## Review

**2026-12-18, `/code-review`** over `git diff 1d59b08...HEAD` (this branch's own commits
on top of PR 128's head), Standards and Spec in parallel sub-agents, each reading only.

*Standards.* One rule broken, fixed: the scan's comment said a helper that will not
start leaves the list as the scan's, where it leaves it as it was. Fixed besides:
- running the helper moved to `nodes/src/TimedRun.{h,cpp}`, out of the list's file;
- one reader of `class` and `skipped` lines serves the list's file and the helper's,
  and one word, *skipped*, replaces *refusals*;
- the list's file is written under a name of its own, since two apps may start at once,
  and the error names the file alone;
- the helper's exit codes are named and apart from `abort()`'s, and anything a plugin
  throws is worded by the helper;
- a run ended at its limit waits 5 s for the process to go, not for ever;
- `hasOwnWindow()` and `openOwnWindow()` make the view in one place;
- the test's variables are put back by a destructor, and its helper's name no longer
  echoes `named()`.

Declined, as judgement calls: `utf8()` in a fifth file (each file keeps its own, as
before); `sameId` as VST3 knowledge in the list (the comparison ignores case for any
format, and its comment no longer names VST3); `SkippedBundle` for a skipped class too
(it is still reported with its bundle).

*Spec.* Every item and the Proof are met. Recorded above rather than changed: the files
outside the ticket's list, the error for a name two vendors share, a class skipped by
itself, and a changed skipped bundle scanned at a start. Left open: the `true` side of
the own-window flag and the POSIX branch in a build (below).

## Left for later tickets

- **05:** Test Synth's own window. Then `plugin_list_tests` should check that its entry
  says it has one (the case names it); no fixture has one yet, so only the `false` side
  is tested. 05's own-window work in `Vst3Format.cpp` sits beside the new `ownView()`.
- **07:** where an app finds `plugin_scan` (beside its own program), the scan at start,
  `plugins` and `plugins rescan` printing `entries()` and `skipped()`, and the replay
  test's `MODULAR_PLUGIN_FOLDERS` and `MODULAR_PLUGIN_LIST`.
- **A Mac build:** the POSIX branch was compiled and run by hand only; a Mac VST3 format
  names its own folders.

## Not checked

- No third-party plugin, by rule; a shell bundle's time against the 10 s is the user's
  tries to find.
- A helper that fails without crashing, or ends early, has no fixture: those two reasons
  are untested.
- Two apps scanning at once, and a list file that cannot be written.
- The `windows-2022` runner, until this branch's CI run.
