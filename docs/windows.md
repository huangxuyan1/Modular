# Windows development

Use native Windows with CMake 3.20+ and Visual Studio 2022 Build Tools, including
the C++ workload and a Windows SDK. No WSL or Bash is needed for the build or tests.

From the repository root in PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build_windows.ps1
```

This configures the `windows` preset, builds Debug, and runs the full CTest suite.
The headless tests cover the kernel, nodes, authoring, MIDI files, soundfonts and
web render core with its golden clips (`web_core_tests`), the main output node
(`main_output_tests`) and the command-line DAW's session (`daw_tests`), project file
(`daw_project_tests`) and program (`daw_cli_tests`), plus the CLI smoke tests
(`midi_cli_smoke`, `daw_cli_open`),
the soundfont extract tool (`soundfont_extract`), the purity check of the kernel and
the workspace (`kernel_purity`, with its self-test `purity_check`) and the soundfont
node's portable-maths check (`soundfont_portable_maths`). The `desktop` label
covers the graph-editor app check (`graph_editor_app`) and the focused gesture
regression (`graph_editor_gesture`). The extract tool's test runs
`scripts/soundfont_extract.py` with the Python 3 (3.8 or later) that CMake finds
when it configures; with none found, that test fails and says so. The portable-maths
check, like the purity check, reads the source: it fails when a soundfont node source other than
`nodes/src/SoundFontMaths.h` calls a maths-library transcendental such as `std::sin`
or `exp2` (see [node-io.md](node-io.md#soundfontnode)).
Any failed step stops the script. The execution-policy option applies only to
this PowerShell process; it allows the local script without changing the
machine's policy.

The `desktop` tests launch the real editor on a private Win32 desktop that the
test creates. The editor's window, file choosers and dialogs open there, so
nothing appears on the screen or takes focus, and the editor is killed with the
test, even when a CTest timeout ends it. They add about 20 seconds per
configuration. Append `-ExcludeDesktop` to run only the headless tests.

For an optimized build, append `-Configuration Release`. Executables are under
`build/windows/Debug/` or `build/windows/Release/`.

For a MIDI-file-to-speakers/WAV example, see [node-io.md](node-io.md).
For the flat graph editor, launch `build/windows/Debug/graph_editor.exe` and see
[graph-editor.md](graph-editor.md) for gestures, settings and verification.

For a focused build/check, the script accepts `-Target` and `-TestRegex`; for
example, `-Target authoring_tests -TestRegex '^authoring_tests$'`. With neither
option, it builds all targets and runs the full suite.

The equivalent individual commands are:

```powershell
cmake --preset windows
cmake --build --preset windows
ctest --preset windows
```

Run `ctest --preset windows -N` after configuring to list the registered tests.
`ctest --preset windows -LE desktop` (`--label-exclude`) runs only the headless
tests, the same selection hosted CI runs; `-L desktop` runs only the editor
tests. Append `--build-config Release` for Release.

Prefer the script in agent shells: it normalizes duplicate `Path`/`PATH`
environment entries that otherwise cause MSBuild error MSB6001 before compilation.
It changes only the current process environment. MSVC compiles sources as UTF-8,
so non-ASCII comments work regardless of the Windows display language.

## VST3 instrument hosting

The CMake option `MODULAR_VST3` builds
[`Vst3InstrumentNode`](node-io.md#vst3instrumentnode), its host library and the
fixture plugins its tests load. The `windows` preset turns it on, so the script, the
individual commands above and CI all build it; it exists only on Windows and never
under Emscripten, so the `web` presets fetch and build nothing of it. Its decisions
are provisional ([implementation notes](../.scratch/plugin-hosting/implementation-notes.md)).

With it on, configuring fetches three repositories of Steinberg's VST 3 SDK
(`vst3_pluginterfaces`, `vst3_base`, `vst3_public_sdk`) from GitHub at the tag
`v3.8.1_build_84`, shallow, into `build/windows/_deps/vst3sdk/`; the first configure
needs the network. No SDK source is committed; its MIT notice is in
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md). The build adds:

- `modular_plugin_sdk` and `modular_plugin_host`: the SDK files a host compiles, with
  `/Zc:__cplusplus`, `UNICODE`, `_UNICODE` and `DEVELOPMENT=1` (Debug) or `RELEASE=1`
  as public usage requirements;
- `modular_plugin_instrument`: the node;
- the fixture plugins, as bundle folders under `build/windows/tests/fixtures/vst3/<config>/`
  with no install, symlink or admin rights (`tests/fixtures/vst3/`);
- `plugin_instrument_tests`, a headless doctest suite in the CTest run.

What it costs, measured once on a developer machine (MSVC 19.43, parallel MSBuild):

| step | time |
| --- | --- |
| fresh configure with the fetch | 11.6 s, against about 2.3 s with the option off |
| configure again, already fetched | 4.3 s |
| clean build of the fixture plugins, SDK base included (Debug) | 7.0 s |
| clean build of the host library, node and tests (Debug) | 5.9 s |
| clean build of all of it, kernel included (Release) | 14.0 s |
| `plugin_instrument_tests` (Debug) | 0.2 s |
| disk, `_deps/` | 36 MB, most of it the SDK's samples, which are not compiled |

CI caches nothing: each of its Windows jobs fetches the SDK again, about 10 s, which a
cache keyed on the tag could save later. The `windows-2022` runner's own numbers are
not measured yet.

To build without it, as before the option existed, configure with it off into another
folder:

```powershell
cmake -S . -B build/no-plugins -G "Visual Studio 17 2022" -A x64 -DMODULAR_VST3=OFF
cmake --build build/no-plugins --config Debug --parallel
ctest --test-dir build/no-plugins --build-config Debug --label-exclude desktop
```

## Continuous integration

GitHub Actions runs `.github/workflows/ci.yml` on every pull request and every
push to `main`, and again when a pull request's base branch changes. Its **CI gate**
job is the one check for branch protection to require. It always reports, and it
passes only if every job the change needs has passed; a skipped or cancelled job
makes it fail rather than pass.

- **Changed-file scope:** a change is documentation-only when every changed path
  ends in `.md` and none is under `.github/`. Anything else, including CI changes,
  build files, an empty diff or a base commit CI cannot find, takes the build path.
- **Every change:** `python scripts/check_docs.py` (Python 3, also runnable
  locally) checks that each repository-internal Markdown link reaches a tracked
  file and, for Markdown targets, an existing heading, and that `CLAUDE.md` imports
  `AGENTS.md` (a line reading `@AGENTS.md`). When the base commit is available,
  `git diff --check` rejects whitespace errors and conflict markers,
  [`check_public_content.py`](../scripts/check_public_content.py) checks added lines
  for home paths and emails and checks commit email metadata, and
  [`check_line_length.py`](../scripts/check_line_length.py) enforces 90 columns on
  added C++, CMake, Python and JavaScript lines. The docs job also tests the
  Claude Code Git guard. No Markdown style linter runs.
- **Build path:** on the `windows-2022` image (Visual Studio 2022, the preset's
  generator), Debug and Release each configure the `windows` preset, build every
  target and run CTest with `--label-exclude desktop`: the kernel, node, authoring,
  MIDI-file, soundfont and web render core tests, the golden clips among them, the
  CLI smoke test, the soundfont extract tool's test, kernel purity and the soundfont
  portable-maths check. The golden clips pass with the same values here and in the
  `web` job ([web.md](web.md#golden-clips)).
- **Build path, web:** on `ubuntu-24.04`, a `web` job installs the pinned Emscripten,
  builds with the `web` presets, runs the web build's tests under Node and
  uploads the built module as an artifact, and the browser check page as another.
  [web.md](web.md#continuous-integration) describes it, and
  [what the web build covers](web.md#what-the-web-build-covers).

CI does not cover:

- the `desktop`-labelled tests, `graph_editor_app` and `graph_editor_gesture`,
  which drive the real graph-editor window. The local script runs them by
  default (or use `ctest --preset windows -L desktop`); when a change affects the
  graph editor, record that local result as the ticket's GUI evidence;
- whether external links resolve, audible playback through an audio device, or native
  builds on other platforms, such as macOS or Linux; the web build is the `web` job's;
- any browser: the `web` job runs the module under Node, and a browser is checked by hand
  on the [check page](web.md#checking-a-browser-by-hand);
- releases or deployment; nothing merges automatically.

## Moving between machines

Keep a separate build directory for each platform. The copied root `build/`
contains the Mac cache; the Windows preset creates its own cache underneath it.
Source changes are shared; generated caches and executables are machine-specific.

If moving a checkout from a filesystem without Unix executable bits, a local
`core.filemode=false` setting can avoid spurious mode changes. `.gitattributes`
keeps shell scripts on LF line endings; tracked executable bits remain in Git's
index.

If compiler detection fails and leaves a partial Windows cache, fix the reported
cause, then reconfigure with `cmake --fresh --preset windows` (CMake 3.24+).
Run this in an environment with a single `Path` entry, as established by the script.

## VS Code

Use Microsoft's C/C++ and CMake Tools extensions. Select the `windows` configure
preset in CMake Tools, and use `ms-vscode.cmake-tools` as the C/C++ configuration
provider. A local, ignored `.vscode/c_cpp_properties.json` may contain machine-specific
Windows and Mac configurations; it is not part of the source tree.

The Visual Studio generator does not produce `compile_commands.json`; use the
CMake Tools provider for include paths and compiler flags. A copied root
`compile_commands.json` may be a placeholder rather than a usable compilation
database; the Windows configuration does not reference it.

## Agent context

`AGENTS.md` holds the self-contained startup rules every agent shares. `CLAUDE.md`
imports it with `@AGENTS.md`, which Claude Code inlines at startup, and adds only
Claude Code context. Put shared rules in `AGENTS.md`. Detailed
layer decisions and coding conventions are in `docs/project-foundations.md`; read
that file when working in those areas. Domain vocabulary, ADRs and local tickets
remain in `CONTEXT.md`, `docs/adr/` and `.scratch/`.

The committed [Claude Code settings](../.claude/settings.json) run a Git guard
before Bash and PowerShell tool calls. It blocks direct force-push commands and
`git -C` paths outside `CLAUDE_PROJECT_DIR`, while allowing worktrees inside it.
The hook runs through Git Bash on Windows and uses `python3` or `python`. It is a
command guardrail, not a shell sandbox.

Codex discovers project `AGENTS.md` instructions when a run starts. Its documented
default combined limit is 32 KiB; keep the root file within that budget and account
for any additional instruction files. Editing a file does not prove that an already
running session reloaded it. See the [official instruction-discovery documentation](https://learn.chatgpt.com/docs/agent-configuration/agents-md).
