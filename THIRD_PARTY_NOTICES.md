# Third-party notices

Third-party code that Modular builds with. Code committed into the repository keeps
its own notice beside it, as [doctest](third_party/doctest/README.md) does; this file
lists what the build fetches instead of committing.

## Dear ImGui

The DAW's window, `daw_gui` (see [daw-gui.md](docs/daw-gui.md)), is drawn with
Dear ImGui. On Windows, CMake fetches Dear ImGui release v1.93.1 at configure time, as
the archive of commit `1ddd7ee13d12cf2663ca175141e38398fab39711` checked against its
SHA-256 (`cmake/DearImGui.cmake`), and compiles its core, its `std::string` helper and
its Win32, Direct3D 11 and null backends into `daw_gui` and its tests. No Dear ImGui
source is committed. The repository carries this licence as `LICENSE.txt`:

```
The MIT License (MIT)

Copyright (c) 2014-2026 Omar Cornut

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

Dear ImGui's test engine, a separate repository under its own licence, is not fetched
or used.

## VST 3 SDK

VST3 plugin hosting (the `MODULAR_VST3` build option, see
[windows.md](docs/windows.md#vst3-plugin-hosting)) is built with three repositories of
Steinberg's VST 3 SDK, `vst3_pluginterfaces`, `vst3_base` and `vst3_public_sdk`, at the
tag `v3.8.1_build_84`. On Windows, CMake fetches each at configure time as the archive of
the commit the tag names, checked against its SHA-256 (`cmake/PluginSdk.cmake`), and
compiles some of their files into the plugin node's host library and the test fixture
plugins. No SDK source is committed. Each repository carries this licence as
`LICENSE.txt`:

```
MIT License

Copyright (c) 2026, Steinberg Media Technologies GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

The SDK's `moduleinfo.json` reader, compiled into the host library, includes `json.h` by
Neil Henning (https://github.com/sheredom/json.h), shipped in `vst3_public_sdk`, whose
header dedicates it to the public domain under the Unlicense.

VST is a registered trademark of Steinberg Media Technologies GmbH. Modular describes
the feature as "VST3 plugin hosting" and uses the name in no product or app name. No
third-party plugin is fetched or used; the tests load Modular's own fixture plugins.
