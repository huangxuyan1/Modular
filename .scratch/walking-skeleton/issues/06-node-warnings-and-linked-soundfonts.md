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

**Status:** done

**Node warnings**

- [x] The kernel's `Node` has one call that returns its warnings as text, returning none
      by default. The kernel never calls it, and the kernel purity check passes.
- [x] It is documented as read on the authoring thread, never from `process()`, and as
      reading only authored state that stays stable while processing.
- [x] The workspace query returns each warning with its graph path and node id. A test
      node's warning inside a supernode two levels down is found.

**Linked soundfont**

- [x] A new codec kind saves a soundfont node as its file's relative path, its preset and
      its voice limit, with no stored bytes. The whole-file kind is unchanged and still
      opens.
- [x] The link codec is built with a loader the caller supplies: the bytes for a relative
      path, or nothing. The loader's shape does not assume a soundfont.
- [x] Save writes the path relative to the destination file, with forward slashes, and
      never an absolute path. Where no relative path exists it refuses and names the file.
- [x] With the file present, a reopened linked node renders the same samples as a node
      saved whole, at two sample rates and several block sizes.
- [x] With the file missing or unreadable, Open succeeds, the node prepares, renders
      silence and returns one warning naming the file. Saving again writes the same link
      and preset.
- [x] A soundfont node that was never given a file still refuses to prepare, as today.
- [x] A linked file that no longer parses, or lacks the saved preset, opens as a missing
      file does: silence and a warning that says why.
- [x] Malformed or trailing settings fail Open with an explicit error, and the caller's
      graph stays as it was.

**Docs**

- [x] The persistence doc states the rule: authored data lives in the project and source
      material is linked. The node I/O doc describes the linked soundfont and the warning.
- [x] The full suite passes on Windows.

## Decisions made while building

The ticket and the spec left these to the implementer.

- **A codec may hold state.** `NodeCodec`'s three functions were function pointers,
  which cannot carry a loader. They are now `std::function`
  (`workspace/include/modular/GraphPersistence.h`); every existing codec compiles
  unchanged. The container still knows nothing of links.
- **`LinkedFiles`.** The link codec is built with a folder and a loader:
  `soundFontLinkCodecs({folder, load})`. The folder is the graph file's; the loader
  returns the bytes for a relative path, or nothing. Neither names a soundfont.
  `linkedFilesBeside(graphFile)` is the disk version, so ticket 07 need not write one.
  A client builds the codec again for each Save or Open, since the folder belongs to
  that file, and passes it instead of `soundFontCodecs()`: both match the node.
- **The node holds a path, the file holds a relative one.** The node remembers where
  its file is as it was told (`linkedFile()`). Save writes the path from the folder
  to it, after making both absolute as text, with no file access. Open sets the
  node's file to the folder plus the saved path.
- **Two ways to link.** `loadLinked(file, bytes)` is strict, for an edit: bad bytes
  throw and nothing changes. `restoreLink(file, bytes or nothing, bank, program)` is
  tolerant, for Open: it never fails for the file's sake. The node never opens a
  file itself.
- **The record.** Kind `modular.soundfont-link/1`; SETTINGS
  `linked "path" bank program voiceLimit`, or `empty voiceLimit`; CONTENT empty.
- **A saved link's form is checked the same on every platform:** not empty, no
  backslash, no leading slash, no drive. Anything else fails Open.
- **Warning texts.** `soundfont: cannot find <file>` and
  `soundfont: cannot use <file>: <reason>`, where `<file>` is the node's path.
- **The query.** `nodeWarnings(graph)` in `workspace/include/modular/NodeWarnings.h`,
  header-only. A graph path is the ids of the enclosing supernodes, outermost first,
  as a `std::vector<NodeId>`. Ticket 03's annotations key on a graph path too and
  may want to share this shape.
- **The whole-file codec refuses a linked node whose file cannot be played**
  (`save: linked soundfont file cannot be played`). Unchanged, it would have written
  `empty` and silently dropped the link. Its format and every other behaviour are
  as before.

## Comments

**2026-12-04, implemented.** Branch `claude/skeleton-06-warnings-and-links-e05764`, cut
from `origin/main` at `d518526`. Checkpoint `ad38bdd` holds the kernel call, the
query, the node's link, the codec, the tests and the docs. `origin/main` at
`dbeca28` (ticket 01) was merged in as `877b578`; the review fixes follow it.

- *Red and green, honestly.* The tests were written first, but the first build
  already had the implementation, so no red run was seen then: all 11 new authoring
  cases passed at once. To show the tests can fail, three behaviours were then broken
  on purpose, built and run, and restored: Save writing the absolute path (8 of the
  11 cases failed), the query not entering inner graphs (the supernode case failed
  on `found.size() == 3`), and `prepare()` refusing a linked node whose file is lost
  (3 cases failed with `soundfont: load a soundfont first`).
- *Kernel.* `git diff origin/main -- kernel` is one virtual call and its comment on
  `Node.h`. Nothing in the kernel calls it. `kernel_purity`, which since ticket 01
  also covers `workspace/`, passes.
- *Docs.* Beside the two docs the ticket names, one bullet of
  `docs/project-foundations.md` said ADR-0007 and ADR-0008 were "not yet built".

**2026-12-04, review.** `/mattpocock-skills:code-review` over
`git diff origin/main...HEAD` at `ad38bdd`, clean tree, on its two axes.

- *Standards.* No breach of a documented standard. Fixed:
  - the disk loader could be asked to read a folder, which on some systems opens and
    reports a huge size; it now reads regular files only, with a test;
  - Save refused a file on `c:` against a folder on `C:`; the drive letter is now
    compared in one case, with a test;
  - the whole-file codec's refusal said the file "is missing" when it might be
    broken; it now says "cannot be played";
  - a test helper that only forwarded to `warnings()` is gone, and one test name
    called an unlinked node linked.
  Declined as judgement calls: the path-to-UTF-8 conversion appears once in the
  soundfont library and once in the persistence library, which do not share a
  private header; the two settings parsers share `SettingsReader` and differ in
  their fields; a type for a saved link, and `PresetNumber` in `restoreLink`'s
  signature, which follows `setPreset(bank, program)`; "folder" beside the older
  "directory", which is ADR-0007's word.
- *Spec.* Every criterion implemented and shown by a test. Noted as beyond the
  ticket's letter, and kept: the whole-file codec's refusal, `linkedFilesBeside`,
  the `std::function` change and the foundations bullet, each explained above.
  Fixed: "unreadable" now has its own test (a folder where the file should be).
  Left open, see below.

**Open, for later tickets.**

- A linked file swapped for one whose preset starts more voices per note than the
  saved voice limit opens ready and with no warning, and `prepare()` then throws
  `soundfont: voice limit is below the voices one note starts`, which stops Play.
  The ticket lists two ways a file can go bad, and this is a third. The owned form
  has the same behaviour for an authored limit. Deciding whether it is a warning is
  node policy for ticket 09 or 11.
- With `linkedFilesBeside`, the warning names the file by its absolute path. Nothing
  saves it, but ticket 09 prints it; it may prefer the path relative to the project.
- Folder names that differ only in letter case are different to Save on Windows, so
  the link gains needless `..` steps. It still resolves there.
- `docs/graph-editor.md` lists the kinds the Windows editor's Open refuses and does
  not yet name `modular.soundfont-link/1`.
- "No relative path" has a test on Windows only: other systems have one root.

**2026-12-04, suites.** On `855dc43`, which holds the merge of `origin/main` and the
review fixes, `scripts/build_windows.ps1` passes in Debug and in Release, desktop
editor tests included, 13 of 13 each: `authoring_tests` 49 cases, `soundfont_tests`
110. Before the merge and the fixes, at `ad38bdd`, both configurations had passed 12
of 12. `check_line_length.py`, `check_public_content.py`, `check_docs.py` and
`git diff --check` pass over `origin/main...HEAD`.
