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

**Status:** ready-for-agent

- [ ] Save writes a supernode with its inner graph, and each boundary node with its
      direction, type and name. Serialization never flattens.
- [ ] Open rebuilds each inner graph with its own id history, so ids minted later inside a
      reopened supernode never reuse an old one.
- [ ] A supernode's exposed port ids are its boundary nodes' port ids after reopening, so
      outer wires reconnect by id.
- [ ] Annotations are keyed by graph path and id. One on a node two levels down round
      trips. Deleting a supernode drops every annotation under it.
- [ ] A reopened graph with nested supernodes renders the same samples as the graph it was
      saved from, at several block sizes.
- [ ] A file written by ticket 02's Save still opens.
- [ ] Malformed nesting, a boundary node at the top level of a file, an annotation path
      that leads nowhere and an outer wire to a port no boundary node exposes each fail
      Open with an explicit error, and the caller's graph stays as it was.
- [ ] The Windows editor refuses a file that holds a supernode and keeps its graph; an app
      test covers it.
- [ ] The persistence doc describes the supernode and boundary records and the annotation
      paths.
- [ ] The full suite passes on Windows.
