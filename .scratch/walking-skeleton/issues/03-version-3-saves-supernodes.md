# 03: Version 3 saves supernodes

**What to build:** Save and Open for graphs that hold supernodes, to any depth, with
annotations on nodes at any depth. See the [spec](../spec.md), "The project file".

**App author.** A graph with a supernode inside a supernode saves and reopens the same:
every inner node, boundary node, port id, wire and setting, and the outer wires that land
on a supernode's exposed ports. An annotation on a node deep inside is keyed by its graph
path and id and comes back on the same node.

**User.** Nothing changes in the Windows editor. It still cannot show supernodes, so it
still refuses a file that holds one, with a clear message, and keeps the graph it had.

**Blocked by:** 02 (Annotations and file format version 3).

**Status:** done

- [x] Save writes a supernode with its inner graph, and each boundary node with its
      direction, type and name. Serialization never flattens.
- [x] Open rebuilds each inner graph with its own id history, so ids minted later inside a
      reopened supernode never reuse an old one.
- [x] A supernode's exposed port ids are its boundary nodes' port ids after reopening, so
      outer wires reconnect by id.
- [x] Annotations are keyed by graph path and id. One on a node two levels down round
      trips. Deleting a supernode drops every annotation under it.
- [x] A reopened graph with nested supernodes renders the same samples as the graph it was
      saved from, at several block sizes.
- [x] A file written by ticket 02's Save still opens.
- [x] Malformed nesting, a boundary node at the top level of a file, an annotation path
      that leads nowhere and an outer wire to a port no boundary node exposes each fail
      Open with an explicit error, and the caller's graph stays as it was.
- [x] The Windows editor refuses a file that holds a supernode and keeps its graph; an app
      test covers it.
- [x] The persistence doc describes the supernode and boundary records and the annotation
      paths.
- [x] The full suite passes on Windows.

## Evidence

**2026-12-04 — implementation.**

- *Fixture first.* `tests/fixtures/graph-version-3.modular` was written by ticket 02's
  Save at `cc57b3f` (the version 2 fixture reopened, with two unknown-app annotations, one
  on a port and one whose value holds quotes) and committed before the writer changed.
  A test opens it and saves the same 1,481 bytes.
- *Record shapes, decided here as the spec left them to this ticket.* A node list holds
  `NODE`, `SUPERNODE id` or `BOUNDARY id input|output` records. A supernode's record is its
  inner graph written as the top graph is (`NEXT`, `NODES`, records, `WIRES`), closed by
  `END_SUPERNODE`. A boundary record is followed by one `PORT` line, the exposed port in
  the existing port format. A supernode writes no port list: its face is derived from its
  boundary nodes, so outer wires name boundary port ids directly. The direction word is
  the kernel's `BoundaryDirection`, seen from outside. These records are valid in
  version 3 only; versions 1 and 2 still say `open: expected NODE`.
- *Restoring.* `Graph::restoreNode<Supernode>` claims the supernode's id with no ports;
  its inner graph is read into a separate `Graph` and moved in once every sibling is
  restored. The kernel's restore check counts each existing node's ports as this graph's
  ids, and a supernode's face ports are inner-graph ids that may legitimately repeat an
  outer id, so moving the inner graph in early would refuse valid files. No kernel file
  changed. Boundary nodes restore through their own constructor with the saved port.
- *Nesting limit.* Save and Open recurse once per level, so both refuse more than 64
  levels (`save:`/`open: supernodes nested too deeply`); a hand-made file cannot exhaust
  the stack. 64 levels round trip in a test. This is a format limit like the 256 MiB one,
  not a kernel rule. It was 256 at first; see the CI fix below.
- *Annotations by graph path.* `Workspace` keys entries by (path, node, port, key) and gains
  a path form of `setAnnotation`, `annotation`, `removeAnnotation` and `annotations`
  (`GraphPath`, a vector of supernode ids, outermost first, matching `NodeWarning::path`).
  The forms without a path are the top graph's. A path through a missing node or a
  primitive throws. `deleteNodeWithConnections` on a supernode erases every entry whose
  path starts with it. Save writes entries in graph order, an inner graph's after its
  supernode's own; Open resolves each path and maps any failure to
  `open: annotation names a missing node or port`.
- *Open failures, each checked by message with the caller's graph kept.* A missing or
  stray `END_SUPERNODE`, a count that runs into the next section, a missing inner `NEXT`,
  a boundary record in the top graph, an unknown direction, a zero-channel audio
  boundary, out-of-order or unreserved inner ids, a wire to a supernode port no boundary
  node exposes on that side (outer and inner graphs), annotation paths through a
  primitive, a boundary node or a missing node, and a face port that does not exist.
- *Rendering.* A test-only stored-audio source two supernodes down, a gain one level down
  whose level comes from a top-level constant through an exposed input, renders the same
  50 samples after reopening at block sizes 1, 5 and 64 as the authored graph at 7.
- *Editor.* `EditorWindow` refuses a reopened graph with a top-level supernode with
  `open: the graph editor cannot show supernodes` and keeps its graph; `graph_editor_app`
  opens such a file in the real editor and checks the status line, value and dirty state.
- *Docs.* `docs/graph-persistence.md`: the representation intro, a new "Supernodes and
  boundary nodes" section replacing the refusal paragraph, the app part's path wording,
  the version 3 fixture, the Versions paragraph and a Verification paragraph.
  `docs/graph-editor.md`: the editor's supernode refusal.
- *Order of work.* Tests were written first and failed to build against the old
  workspace (no path forms), then passed with the implementation; the editor's app test
  failed (`Graph opened in Edit.`) before its refusal was added. The versions 1 and 2
  record check passed on first run: it pins behaviour the record dispatch already had.

**Left open.**

- Deleting a node inside a supernode has no workspace call yet: `deleteNodeWithConnections`
  takes a top-graph node. A node removed from an inner graph directly leaves its entries
  unreachable, as ticket 02 documents for the top graph, and they never reach a file.
  Removing a boundary node's outer wires with it (ADR-0004) is also still the
  workspace's open job; neither is in this ticket.
- The 64-level nesting limit is this ticket's decision (stack safety for a hand-made
  file); the spec says "to any depth" and names only the 256 MiB limit. It is the user's
  to confirm or change.

## Review

**2026-12-04 — `/code-review` over `git diff origin/main...HEAD`.**

*Standards.* No hard violations: no media words in the workspace, every new error is
`open:`/`save:` and documented, Save still encodes whole before writing, Open still builds
a fresh workspace. Judgement calls: the supernode `dynamic_cast` walk recurs in five places
and `(path, node, port)` travels together through the workspace calls; both are left, as
each walk does something different and a node-address type would be a wider API change
than this ticket needs. Fixed: `unexposed` takes a `BoundaryDirection` instead of a bool,
`readGraph`'s pending list is `innerGraphs`, a comment says why old-version positions are
all top-graph ones, and `Workspace.h` now says a node removed from an inner graph directly
leaves its entries out of reach. The reviewer found no bug in the prefix erase or the
deferred inner-graph move.

*Spec.* Every checklist item has code and a test. Findings: deleting below the top graph
has no workspace call (left open above); the nesting limit is a decision for the user
(left open above); Save's refusal of a top-level boundary node had no test, now added;
version 3 files say `open: expected a node record` where versions 1 and 2 keep
`open: expected NODE`, documented and tested; the caller's-graph checks hold by
construction, since Open builds a separate workspace, as in earlier tickets.

*Checks.* Full Windows suite with the `desktop` label: 13 of 13 in Debug and 13 of 13 in
Release, before the review fixes; 13 of 13 in each again after them. After merging
`origin/main` at `9fb9246` (ticket 05), 14 of 14 in Debug and 14 of 14 in Release.
`check_docs.py`, `git diff --check` and `check_public_content.py` pass.

**2026-12-04 — CI fix.** PR 55's first `CI gate` failed twice:

- *Line length.* Nine added lines ran past 90 columns (`scripts/check_line_length.py`,
  which checks committed lines and was not in the local run). Wrapped; one test was
  renamed to fit ("a version 3 file saved before supernodes opens and saves the same
  bytes"), with the fixture README following.
- *Web `authoring_tests`.* Under Node the binary died with `RuntimeError: null function or
  function signature mismatch` in "supernodes nest to the format's depth limit and no
  further": a stack overflow in WebAssembly, whose default stack is 64 KiB. Reproduced
  with emsdk 6.0.13 locally; a throwaway probe built, saved, opened, ran an `Engine` on
  and destroyed nested graphs, and passed at 192 levels but overflowed inside Open at
  224. The limit is now 64 levels, a wide margin for a web client that calls Open from a
  deeper stack, and far beyond any nesting a project needs. The test checks 64 and 65.
  The test was not skipped or changed for web alone.
- *Checks after the fix.* Windows suite with the `desktop` label: 14 of 14 in Debug and
  14 of 14 in Release. Local `web` build (emsdk 6.0.13, Node on a Windows host): 10 of 11;
  `authoring_tests` runs to the end, and its one failure is the linked-file test that
  needs a POSIX temp path (`save: no relative path to linked file C:\...`), which passes
  on CI's Linux runner and is unrelated to this change.
