# Third-party notices

Third-party code that Modular builds with. Code committed into the repository keeps
its own notice beside it, as [doctest](third_party/doctest/README.md) does; this file
lists what the build fetches instead of committing.

## VST 3 SDK

VST3 instrument hosting (the `MODULAR_VST3` build option, see
[windows.md](docs/windows.md#vst3-instrument-hosting)) fetches three repositories of
Steinberg's VST 3 SDK at configure time, `vst3_pluginterfaces`, `vst3_base` and
`vst3_public_sdk`, at tag `v3.8.1_build_84`, and compiles some of their files into
the host library and the test fixture plugins. No SDK source is committed. Each
repository carries this licence as `LICENSE.txt`:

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

VST is a registered trademark of Steinberg Media Technologies GmbH. Modular describes
the feature as "VST3 instrument hosting" and uses the name in no product or app name.
