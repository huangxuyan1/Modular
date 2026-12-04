# 06: Node warnings and linked soundfonts

**What to build:** a way for any node to warn about itself, and its first user: a
soundfont node that is linked to its file and not stored with it. See the
[spec](../spec.md): "Node warnings" and "Linked files".

**App author.** Every node can be asked for its warnings, and answers with none unless it
has something to say. One workspace query returns every warning in a project, including
those of nodes inside supernodes, with where each node is. A warning is derived, never
saved, and does not stop anything running.

**User.** A graph file names a soundfont file by a path relative to itself and holds no
soundfont bytes. If the file is missing when the graph opens, the graph still opens, the
node plays silence and warns that it cannot find its file, and Save keeps the link.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Node warnings**

- [ ] The kernel's `Node` has one call that returns its warnings as text, returning none
      by default. The kernel never calls it, and the kernel purity check passes.
- [ ] It is documented as read on the authoring thread, never from `process()`, and as
      reading only authored state that stays stable while processing.
- [ ] The workspace query returns each warning with its graph path and node id. A test
      node's warning inside a supernode two levels down is found.

**Linked soundfont**

- [ ] A new codec kind saves a soundfont node as its file's relative path, its preset and
      its voice limit, with no stored bytes. The whole-file kind is unchanged and still
      opens.
- [ ] The link codec is built with a loader the caller supplies: the bytes for a relative
      path, or nothing. The loader's shape does not assume a soundfont.
- [ ] Save writes the path relative to the destination file, with forward slashes, and
      never an absolute path. Where no relative path exists it refuses and names the file.
- [ ] With the file present, a reopened linked node renders the same samples as a node
      saved whole, at two sample rates and several block sizes.
- [ ] With the file missing or unreadable, Open succeeds, the node prepares, renders
      silence and returns one warning naming the file. Saving again writes the same link
      and preset.
- [ ] A soundfont node that was never given a file still refuses to prepare, as today.
- [ ] A linked file that no longer parses, or lacks the saved preset, opens as a missing
      file does: silence and a warning that says why.
- [ ] Malformed or trailing settings fail Open with an explicit error, and the caller's
      graph stays as it was.

**Docs**

- [ ] The persistence doc states the rule: authored data lives in the project and source
      material is linked. The node I/O doc describes the linked soundfont and the warning.
- [ ] The full suite passes on Windows.
