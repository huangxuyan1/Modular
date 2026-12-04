# Undo is a journal the workspace keeps, and a command is one atomic batch

The workspace gains edit calls for every change to an authored graph and its annotations:
add or remove a node, make or cut a wire, add or remove a port, change a node's setting,
write or remove an annotation. While a batch is open it records each change. A
**command** is one batch: it commits whole or rolls back whole. Undo plays the last batch
backwards and redo plays it forwards.

A removed node stays alive in the journal, so undo puts the same object back with its
ids, its content and whatever it had loaded. A node's setting change is recorded as two
steps the caller supplies, one to apply and one to revert, which the workspace runs
without knowing what they mean. The journal lives for the session and is never saved.

This answers map ticket 07, which asked where atomicity and undo live and whether the
API offers graph edits or higher-level operations: graph edits, journaled, in the
workspace. Higher-level operations such as "add a track" stay templates in the app.

## Considered Options

- **A snapshot per command.** The app keeps the saved form of the project before each
  change and undo reopens it. Rejected. Reopening rebuilds every node, so every linked
  file is read again and anything sounding is lost; it cannot work while a project plays.
- **Each command writes its own inverse in the app.** Rejected. Every command would be
  built twice, and restoring a removed node with its old ids still needs most of the
  journal.
- **A journal in the workspace.** Chosen. It is media-neutral, so every app's commands
  get undo and all-or-nothing behaviour without writing anything.

## Consequences

- Every app edit must go through the workspace's edit calls. An edit made on the graph
  directly is not journaled and cannot be undone. The DAW's templates and edits are
  reworked onto the calls.
- An app no longer keeps a failed command clean by checking everything before changing
  anything; the batch's rollback does it.
- Ids stay never-reused, with one stated exception: undo and redo put back the very
  object that held an id.
- A batch can be rolled back after an app's constraint checks have seen it, which is
  what refusing an edit that would add a violation (ADR-0005) was waiting for.
- A batch may carry a merge key, so a run of commands from one gesture is one undo step.
- The workspace still learns no media word.

## Built (2026-12-04)

Building the journal (`.scratch/daw-gui/issues/02-the-workspace-journal.md`) settled
three things this record left open.

- **The kernel changes too, slightly.** A graph owned its nodes with no way to take one
  out alive, so `Graph` now hands back what it removes and takes it back: a node, a
  port and a wire's place. None of it names a medium.
- **Undo sets the id counter back.** A graph's next id is part of the saved project, and
  the spec asks for the same saved bytes after an undo. So undo and rollback set the
  counter back, and an id is minted again once the batch that first minted it has been
  undone and dropped, or rolled back. That is a second exception to never-reused ids,
  beside the one above. Nothing in the project can still name such an id, since the
  journal took out everything that batch made. The other choice, a counter that only
  grows, would have made every undone addition read as an unsaved change.
- **An edit call outside a batch empties the journal.** It is applied and not recorded,
  and the steps the journal held no longer describe the project.
