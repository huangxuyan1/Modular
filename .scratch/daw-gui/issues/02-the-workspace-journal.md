# 02: The workspace journal

**What to build:** undo, redo and all-or-nothing edits for any app, in the workspace. See the
[spec](../spec.md): "The journal", and
[ADR-0010](../../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md).

**App author.** I open a batch, make edits through the workspace's edit calls and commit
it, or roll it back and find the project as it was. I ask the workspace to undo the last
batch and to redo it. I write no inverse of my own.

No DAW command changes in this ticket; ticket 07 moves the DAW onto these calls.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Behaviour**

- [ ] The workspace offers edit calls for every change to an authored graph and its
      annotations, at any depth of supernode: add a node, remove a node, make a wire, cut
      a wire, add or remove a port, change a node's setting, write or remove an
      annotation.
- [ ] A batch commits whole or rolls back whole. An edit call that throws inside a batch
      leaves the batch able to roll back completely.
- [ ] Undo plays the last committed batch backwards; redo plays it forwards. A new batch
      after an undo drops what could have been redone.
- [ ] A removed node stays alive in the journal. Undo puts the same object back with its
      node id, its port ids, its content and its annotations. Redo of an add puts the same
      object back too.
- [ ] A setting change is recorded as an apply step and a revert step that the caller
      supplies. The workspace runs them without knowing what they mean.
- [ ] A batch may carry a merge key. A batch committed with the same key as the one before
      it joins that one as a single undo step.
- [ ] The journal is never saved and is cleared when the workspace is replaced.
- [ ] The workspace learns no media word: the purity check passes as it stands.

**Proof**

- [ ] Authoring tests with test-only nodes: commit and rollback; undo and redo of each
      kind of change, inside supernodes two deep; a removed node returns as the same
      object with the same ids; merge keys; redo dropped by a new batch.
- [ ] The saved bytes of a project are identical before a batch and after its undo, and
      identical after the batch and after its redo.
- [ ] A rendered result is identical before a batch and after its undo.
- [ ] The edit calls are documented where the workspace's other calls are.
