# macOS

The DAW's window, [`daw_gui`](daw-gui.md), also runs on a Mac, as `daw_gui.app`: the
same session, console, window and drawing code as on Windows, on a different program
layer. The macOS workflow (`.github/workflows/macos.yml`) builds it apart from the
Windows and web CI, whose gate does not wait for it.

## Getting the app

Every push that changes more than Markdown runs the **macOS** workflow on GitHub's
Apple silicon runner; it can also be started by hand from the Actions tab
(**Run workflow**). It builds every target, runs the test suite and uploads
`daw_gui-macos-<commit>`, holding `daw_gui-macos.zip`.

1. Download the artifact from the workflow run's **Artifacts** list and unzip it, then
   unzip `daw_gui-macos.zip` inside it, which gives `daw_gui.app`.
2. The app is signed ad hoc, not by a registered developer, so macOS keeps it from
   opening at first. Either right-click it, choose **Open** and confirm, or, on macOS
   15 and later, open it once, then allow it under **System Settings > Privacy &
   Security > Open Anyway**. Removing the quarantine mark does the same in one step:

   ```bash
   xattr -dr com.apple.quarantine daw_gui.app
   ```

3. Open it. It needs macOS 13.3 (Ventura) or later and runs natively on both Apple
   silicon and Intel Macs: the app is universal.

To open a project at start, run the program inside the bundle with its path:

```bash
daw_gui.app/Contents/MacOS/daw_gui song.modular
```

## What differs from Windows

- **Keys.** Dear ImGui swaps Command and Control on macOS, so every shortcut the menus
  and [daw-gui.md](daw-gui.md) name with Ctrl is pressed with Command: Command+S
  saves, Command+Z undoes, Command and the wheel zoom time. The menus still print
  "Ctrl". Command+Q, from the application menu, closes the window as its close button
  does, asking about unsaved changes first.
- **Sound.** Play, Stop and the auditioned keys go to the Mac's default output through
  Core Audio (`nodes/src/AudioOutputNodeMac.cpp`), with the same eight-block queue the
  Windows output keeps, so the playhead and Stop behave as they do there.
- **File choosers.** Open, Save, Bounce and a track's soundfont use the system's Open
  and Save panels.
- **Text.** The window is drawn in San Francisco, the system's interface font, with
  Hiragino Sans GB, Hiragino Kaku Gothic and Apple SD Gothic Neo behind it for
  Chinese, Japanese and Korean, read from `/System/Library/Fonts`. A Retina display
  draws it at its full density.
- **Graphics.** The window is a GLFW window drawn with OpenGL 3.2. Apple has deprecated
  OpenGL but still ships it on every Mac, Apple silicon included.
- **Not on macOS.** Opening a `.modular` file by double-clicking it in Finder; the
  graph editor (`graph_editor`), which is Win32 throughout; and `midi_cli`'s playback.

## Building on a Mac

With the Xcode command line tools and CMake 3.20 or later, from the repository root:

```bash
cmake -S . -B build/macos -DCMAKE_BUILD_TYPE=Release
```

```bash
cmake --build build/macos --parallel
```

```bash
ctest --test-dir build/macos --output-on-failure
```

```bash
open build/macos/daw_gui.app
```

CMake fetches Dear ImGui and GLFW at configure time (see
[THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md)). Add
`"-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64"` for a universal build, as the workflow does.

## Why these choices

- **macOS 13.3.** The project and the DAW write numbers with `std::to_chars` for
  `double`, which Apple's C++ library offers from macOS 13.3, so the build sets
  `CMAKE_OSX_DEPLOYMENT_TARGET` to it.
- **Reading numbers.** Apple's library has no `std::from_chars` for `float` and
  `double` on the macOS versions the app runs on. Every number the project file and
  the commands read goes through `modular::fromChars` (`workspace/include/modular/
  FromChars.h`), which is `std::from_chars` everywhere else and on macOS reads the same
  text to the same value with the C library's `strtod` in the "C" locale.
  `from_chars_tests` compares the two, bit for bit, wherever both exist.
- **`std::jthread`.** The authoring tests run a graph on a `std::jthread`, which some
  Xcode releases offer only with `-fexperimental-library`. CMake checks: it adds that
  option where it is needed and, where neither way builds, leaves `authoring_tests`
  out with a warning. The DAW does not use `std::jthread`.
- **GLFW and OpenGL.** One program layer, `apps/daw_gui/main_glfw.cpp`, builds on macOS
  and Linux, so it is tried on a Linux machine too, under X11, with
  `-DMODULAR_DAW_GUI_GLFW=ON`. There its file choosers are zenity's, when it is
  installed, and its fonts DejaVu Sans and Noto Sans CJK.
