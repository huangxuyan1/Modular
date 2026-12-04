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

**Status:** ready-for-agent

**Workspace**

- [ ] The workspace holds annotations on nodes and ports: set, read, remove, and list by
      node. A key carries its app's prefix. A value is opaque text.
- [ ] Deleting a node drops its annotations and those of its ports in the same edit.
      Removing a port drops that port's annotations.
- [ ] Node positions are annotations under the graph editor's prefix. The workspace keeps
      no separate position store.
- [ ] Nothing in the workspace names a media or DAW concept; ticket 01's check passes.

**File format**

- [ ] Save writes version 3: the graph part as before without positions in it, then the
      app part holding every annotation.
- [ ] Open reads versions 1, 2 and 3. A version 1 or 2 file's positions become the
      graph editor's annotations. Opening never rewrites the file.
- [ ] Annotations with an unknown prefix survive Open and the next Save unchanged.
- [ ] An annotation that names a node or port the graph part lacks, a malformed app part
      and trailing content each fail Open with an explicit error, and the caller's graph
      stays as it was.
- [ ] The format stays text, inspectable, classic-locale and within the 256 MiB limit.
- [ ] A graph with a supernode or boundary node is still refused by Save, with today's
      message.

**Windows editor**

- [ ] The editor reads and writes positions through annotations. Its existing app tests
      pass unchanged in what they observe: layout restored after Open, Save As, unsaved
      prompts.
- [ ] The editor opens the version 1 and version 2 fixtures and shows their saved layout.

**Tests and docs**

- [ ] Workspace tests cover the round trip, both older fixtures, drop-with-node,
      unknown-app survival and every Open failure above.
- [ ] The persistence doc describes version 3 and how versions 1 and 2 are read. The
      foundations doc's note on annotations matches what was built.
- [ ] The full suite passes on Windows.
