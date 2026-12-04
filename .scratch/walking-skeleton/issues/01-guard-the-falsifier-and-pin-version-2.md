# 01: Guard the falsifier and pin version 2

**What to build:** the two guards the rest of the walking skeleton needs before it starts.

**Project owner.** If anyone spells a DAW word such as "track" or "clip" in the workspace,
the build fails, as it already does for the kernel. That is the first of the two checks of
the claim's falsifier in the [spec](../spec.md).

**User.** A graph file written by today's Save is kept in the repository as a fixture, so
that every later version of the file format can be shown to open it.

This is prefactoring: it changes no behaviour.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

- [ ] A fixture written by the current Save, in `MODULAR_GRAPH 2`, is committed beside the
      version 1 fixture. It was produced by the real Save, not typed by hand, and it holds
      at least two wired nodes with positions.
- [ ] A test opens the version 2 fixture and checks every node, port, wire and position
      against literal values, as the version 1 fixture's test does.
- [ ] The media-word check covers the workspace as well as the kernel, with the same word
      list.
- [ ] The check matches whole words, so "temporary" no longer counts as "tempo". The
      kernel's result is unchanged by this: it still passes, and a planted media word in
      either layer still fails it.
- [ ] The check still strips comments before matching, as today.
- [ ] The docs that describe the purity check say it covers both layers.
- [ ] The full suite passes on Windows, and the web presets' CI job is unaffected.
