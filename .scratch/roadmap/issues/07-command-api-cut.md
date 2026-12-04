# How is the command/edit API cut?

Type: grilling
Status: resolved
Blocked by: 02, 03

## Question

The DAW is a mapping from user gestures to engine operations: drag a MIDI file in, and the
app calls the engine to add a midi-block node connected to the track supernode. That
presupposes a layer that doesn't exist. Today `Graph` exposes `addNode` and connection
edits directly, with no atomicity, no undo, and no story for editing a graph an `Engine` is
currently running. Ids are no longer missing: map ticket 03 has them minted per graph at
authoring time ([ADR-0004](../../../docs/adr/0004-ports-and-nodes-have-graph-scoped-ids.md)),
and Save/Open restores every saved id ([graph persistence](../../../docs/graph-persistence.md)).

The work is entangled, so the decision is mostly about where to cut:

- **Stable node ids** pull in serialization, which pulls in the deferred
  `value<T>`/`event<T>` parameterized-vs-dynamic ruling, since type ids must survive a
  round trip. Does the API need persistence-grade ids on day one, or session-scoped ones?
- **Atomicity.** "Add a node and connect it" must not half-apply. Is that a transaction
  concept, or is it avoided by making the whole edit-then-recompile step the unit?
- **Undo/redo.** If the graph is the single source of truth and apps issue commands, undo
  is a property of the command layer, not of the graph. Confirm, and decide whether undo is
  in this cut at all.
- **The offline/live cut.** Recommended shape is offline editing first (edit, recompile,
  play), live editing later (edit while audio runs). Live editing drags in the flagged
  hard/open problem — recompilation mid-playback without dropout — plus thread safety
  between the audio callback and the editing thread, which is a kernel-level ownership
  question the project has never addressed.
- Does the API surface graph edits, or higher-level operations? Higher-level risks the
  engine learning what a track is.

Ticket 03's ruling matters here: if ports can grow after graph-add, "reconfigure a node" is
an API operation; if not, it's delete-and-recreate, which needs deletion to exist first.

## Answer

*Grilled 2026-12-04, inside the DAW GUI grilling; spec at
[`.scratch/daw-gui/spec.md`](../../daw-gui/spec.md), decision in
[ADR-0010](../../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md).*

**The cut is a journal in the workspace.** The workspace offers edit calls for every
change to an authored graph and its annotations, and records them while a batch is open.

- **Ids.** Persistence-grade from day one. Ticket 03 delivered them, so nothing waits.
- **Atomicity.** A command is one batch that commits whole or rolls back whole. The
  edit-then-recompile step is not the unit: a batch can fail before any compile.
- **Undo and redo.** A property of the command layer, as the question supposed, and in
  this cut. Undo plays a batch backwards. A removed node stays alive in the journal, so
  it returns as the same object with its ids. A snapshot per command and app-written
  inverses were both rejected.
- **Offline and live.** Not cut apart. Live editing arrives with the same work, because
  ticket 10 was ruled alongside: an edit is applied between two blocks.
- **Graph edits or higher-level operations.** Graph edits. "Add a track" stays a
  template in the app that issues them, so the workspace learns no media word.
- **Reconfiguring a node** is an edit call like the others: a setting change recorded as
  an apply step and a revert step.

What the user ruled around it: a GUI reaches the project only through command text
([ADR-0009](../../../docs/adr/0009-a-gui-changes-the-project-through-command-text-only.md)),
so the app's command lines sit above this journal and `undo` is one of them.
