# 02: Annotations and file format version 3

**What to build:** the app part of the project file, as ADR-0005 and the
[spec](../spec.md) settle it, for graphs without supernodes.

**App author.** An app can keep entries on a node or a port: a key prefixed by the app's
name, and a value the workspace never reads. The workspace keeps them beside the graph,
drops a node's entries when the node is deleted, and keeps entries written by apps it does
not know.

**User.** Save writes `MODULAR_GRAPH 3`, which has a graph part and an app part. Every
version 1 and version 2 file still opens. Node positions in the Windows editor are now
graph-editor annotations in the app part; the editor looks and behaves exactly as before.

Version 3 still refuses a graph that holds supernodes or boundary nodes. Ticket 03 lifts
that. A file written after this ticket stays valid after ticket 03.

**Blocked by:** 01 (Guard the falsifier and pin version 2).

**Status:** done

**Workspace**

- [x] The workspace holds annotations on nodes and ports: set, read, remove, and list by
      node. A key carries its app's prefix. A value is opaque text.
- [x] Deleting a node drops its annotations and those of its ports in the same edit.
      Removing a port drops that port's annotations.
- [x] Node positions are annotations under the graph editor's prefix. The workspace keeps
      no separate position store.
- [x] Nothing in the workspace names a media or DAW concept; ticket 01's check passes.

**File format**

- [x] Save writes version 3: the graph part as before without positions in it, then the
      app part holding every annotation.
- [x] Open reads versions 1, 2 and 3. A version 1 or 2 file's positions become the
      graph editor's annotations. Opening never rewrites the file.
- [x] Annotations with an unknown prefix survive Open and the next Save unchanged.
- [x] An annotation that names a node or port the graph part lacks, a malformed app part
      and trailing content each fail Open with an explicit error, and the caller's graph
      stays as it was.
- [x] The format stays text, inspectable, classic-locale and within the 256 MiB limit.
- [x] A graph with a supernode or boundary node is still refused by Save, with today's
      message.

**Windows editor**

- [x] The editor reads and writes positions through annotations. Its existing app tests
      pass unchanged in what they observe: layout restored after Open, Save As, unsaved
      prompts.
- [x] The editor opens the version 1 and version 2 fixtures and shows their saved layout.

**Tests and docs**

- [x] Workspace tests cover the round trip, both older fixtures, drop-with-node,
      unknown-app survival and every Open failure above.
- [x] The persistence doc describes version 3 and how versions 1 and 2 are read. The
      foundations doc's note on annotations matches what was built.
- [x] The full suite passes on Windows.

## Evidence

**2026-12-04 — implementation.**

- *Workspace.* `Workspace` (`workspace/include/modular/Workspace.h`,
  `workspace/src/Workspace.cpp`) holds entries keyed by node, port (0 for the node itself)
  and key: `setAnnotation`, `annotation`, `removeAnnotation`, `annotations(node)`. A key is
  `prefix.name` with both sides non-empty; a value is any text. `position()`,
  `setPosition()` and `NodePosition` left the workspace.
- *Dropping.* `deleteNodeWithConnections` erases a node's entries and its ports' in the
  same edit. A port is removed by `Graph::removePort`, which node code calls and the
  workspace cannot intercept, and a node can be removed by `Graph::removeNode` directly. So
  every read, list and Save resolves against the graph: an entry whose node or port has
  gone cannot be read, listed or saved. It stays in memory, out of reach, until the
  workspace goes. Tests remove a port through `MixNode::configure` and a node through
  `Graph::removeNode` and check that nothing of either reaches a file.
- *Record shape, decided here as the spec left it to this ticket.* After the wires:
  `ANNOTATIONS n`, then `ANNOTATION depth supernode... node port "key" "value"`. `depth` is
  always 0 today; the path slot is what ticket 03 fills, so a file written now stays
  valid. Naming both node and port keeps a supernode's face port, whose id comes from the
  inner graph, apart from an outer node with the same number. Save orders entries by node
  order, then port id, then key, so saving twice gives the same bytes.
- *Older versions.* Open turns each `POSITION x y` of a version 1 or 2 file into the
  node's `graph-editor.position` annotation, value `"x y"`. The key is named in
  `GraphPersistence.h` (`kGraphEditorPositionKey`) because the older-version read needs it.
- *Open failures.* A missing node, a port the node lacks, another node's port, a non-empty
  path, a duplicate entry, a key without a prefix, a missing or miscounted list, a missing
  number or quoted string, a `POSITION` record in a version 3 file, an `ANNOTATIONS` list
  in a version 1 file and trailing content each fail with their message and keep the
  caller's graph.
- *Editor.* `apps/graph_editor/NodeLayout.h` reads and writes the position annotation; an
  entry it cannot read draws at the origin. `graph_editor_app` gained a check that opens
  copies of both older fixtures in the real editor, selects nodes by clicking where the
  saved layout puts them, reads each label's coordinates, saves as version 3 and checks
  every position record in the saved bytes. Its earlier Save/Open, Save As, unsaved-prompt
  and layout checks are unchanged and pass.
- *Docs.* `docs/graph-persistence.md` (version 3, the app part, reading versions 1 and 2,
  versions, verification), `docs/graph-editor.md`, `docs/project-foundations.md`.
- *Order of work.* The store and the version 3 reader and writer were written before
  their tests compiled, so that first slice was not red-first. The locale fix below was:
  its test failed against the old writer and passes with the fix.

**2026-12-04 — review.** `/code-review` ran on both axes over `git diff origin/main...HEAD`
at `a9c7927`, with a clean working tree.

- Standards: no hard violation. Fixed: a throw caught three lines later in the version 3
  reader is now a plain check; the `Workspace.h` comment no longer claims an orphaned entry
  can never reattach, and says what a caller must not do; one continuation line realigned;
  the ordering's reliance on port id 0 is a `static_assert`.
- Standards, kept:
  - **possible Duplicated Code:** the `"x y"` position text is formatted in the workspace's
    older-version reader and in the editor's `setNodePosition`. Sharing it would put the
    editor's value format in the workspace's interface. The authoring tests pin the
    reader's text and the app test pins the editor's.
  - **layering:** the workspace names `graph-editor.position`. ADR-0005's "older files
    still open" needs it, and the header says why.
  - **possible Speculative Generality:** the annotation path is parsed and must be empty.
    It is what keeps today's files valid after ticket 03.
  - **possible Primitive Obsession:** the store's key is a tuple, private to one file.
- Spec, fixed: annotation records were written through a second stream that took the
  global locale, so a grouping locale wrote id 5001 as `5,001` and the file failed to
  reopen. Records now go to the classic-locale stream, with a test that saves under such a
  locale. Added tests: a node removed through `Graph::removeNode`; a version 1 file
  carrying an `ANNOTATIONS` list; another app's entries checked in the saved bytes.
- Spec, kept: dropping by unreachability, recorded above. `open: duplicate annotation` and
  the editor's origin fallback go slightly beyond the ticket's wording; both are documented
  and tested. Ticket 03's room in the record shape: confirmed by the reviewer.

**Left open.** `AGENTS.md` and `docs/roadmap.md` still say Save writes `MODULAR_GRAPH 2`
where they describe the audio-subtype claim; they are planning text and were not edited.

**2026-12-04 — checks after the review fixes.** `scripts/build_windows.ps1` passed 13/13
CTest entries in Debug and in Release at `2fdc58d`, `desktop` tests included
(`graph_editor_app`, `graph_editor_gesture`), with `kernel_purity` among them.
`python scripts/check_docs.py`: 0 problems. `python scripts/check_line_length.py` and
`git diff --check`: clean. One earlier Debug run at the same commit failed `soundfont_extract`,
a Python tool test this change does not touch; its output was not kept, it then passed
four times alone and in the full Debug run counted above. The web preset was not built locally; the PR's `web` CI job
builds the workspace and runs the authoring tests.
