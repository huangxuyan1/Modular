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
