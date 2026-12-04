# 02: The workspace journal

**What to build:** undo, redo and all-or-nothing edits for any app, in the workspace. See the
[spec](../spec.md): "The journal", and
[ADR-0010](../../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md).

**App author.** I open a batch, make edits through the workspace's edit calls and commit
it, or roll it back and find the project as it was. I ask the workspace to undo the last
batch and to redo it. I write no inverse of my own.

No DAW command changes in this ticket; ticket 07 moves the DAW onto these calls.

**Blocked by:** None (can start immediately).

**Status:** done

**Behaviour**

- [x] The workspace offers edit calls for every change to an authored graph and its
      annotations, at any depth of supernode: add a node, remove a node, make a wire, cut
      a wire, add or remove a port, change a node's setting, write or remove an
      annotation.
- [x] A batch commits whole or rolls back whole. An edit call that throws inside a batch
      leaves the batch able to roll back completely.
- [x] Undo plays the last committed batch backwards; redo plays it forwards. A new batch
      after an undo drops what could have been redone.
- [x] A removed node stays alive in the journal. Undo puts the same object back with its
      node id, its port ids, its content and its annotations. Redo of an add puts the same
      object back too.
- [x] A setting change is recorded as an apply step and a revert step that the caller
      supplies. The workspace runs them without knowing what they mean.
- [x] A batch may carry a merge key. A batch committed with the same key as the one before
      it joins that one as a single undo step.
- [x] The journal is never saved and is cleared when the workspace is replaced.
- [x] The workspace learns no media word: the purity check passes as it stands.

**Proof**

- [x] Authoring tests with test-only nodes: commit and rollback; undo and redo of each
      kind of change, inside supernodes two deep; a removed node returns as the same
      object with the same ids; merge keys; redo dropped by a new batch.
- [x] The saved bytes of a project are identical before a batch and after its undo, and
      identical after the batch and after its redo.
- [x] A rendered result is identical before a batch and after its undo.
- [x] The edit calls are documented where the workspace's other calls are.

## Delivery record (2026-12-04)

Everything above is built and proved. The calls are in
`workspace/include/modular/Workspace.h` and documented in
[graph-persistence.md](../../../docs/graph-persistence.md#edit-calls-and-the-journal).

**The interface ticket 07 stands on**

- Batches: `beginBatch(label, mergeKey)`, `commitBatch()`, `rollbackBatch()`,
  `batchOpen()`. Undo: `undo()` and `redo()` return the batch's label, or nothing;
  `canUndo()`, `canRedo()`, `clearJournal()`.
- Edit calls, each taking a graph path: `addNode<T>(path, args...)` and
  `addNode(path, build)`, `removeNode`, `connect`, `disconnect`, `addPorts`,
  `removePort`, `changeSetting(path, node, apply, revert)`, `setAnnotation`,
  `removeAnnotation`, `deleteNodeWithConnections`. `graphAt(path)` reads a graph.

**Decided while building**

- **A batch carries a label.** The spec has `undo` print what it undid, so the batch
  holds opaque text and `undo()` returns it. The app keeps no second stack.
- **The merge key is given at `beginBatch`.** A joined step carries the later label.
  Undo and redo end joining, so a new batch never joins a step that was walked.
- **A batch that recorded nothing is no step** and drops no redo, so a session can wrap
  every command, a view included, in a batch.
- **An edit call outside a batch is applied, not recorded, and empties the journal.**
  The graph editor and today's DAW call `setAnnotation` and
  `deleteNodeWithConnections` with no batch; they behave as before and keep no
  journal. Stale steps cannot be replayed on a project they no longer describe.
- **A setting step is `void(Graph&, NodeId)`.** The workspace resolves the graph from
  the path at each run. It refuses a step that adds or removes a port.
- **`addPorts` takes the caller's step and records what appeared.** A node adds ports
  in its own way; the workspace compares the port lists. Redo puts the same ids back.
- **A removed port's content is the node's to keep.** `Node::portRestored(port)` is a
  new hook beside `portRemoved`. `MixNode`, `EventMergeNode` and `VoiceAllocatorNode`
  implement it, since each forgets a port in `portRemoved`.
- **Removing a boundary node cuts the outer wires on its port in the same edit** and
  returns them, as ADR-0004's 2026-11-15 note ruled.
- **An undo or redo that is refused part-way puts back what it played** and throws.
  Only an edit made around the calls can cause that.
- **`std::logic_error` for a call out of turn or a caller's step that broke its rule;**
  `std::invalid_argument` for everything a graph refuses, as before.

**Two things beyond the ticket's wording, both recorded in ADR-0010's "Built" note**

- **The kernel changed.** The spec's layer list gives the kernel one change, the
  carry-over contract. The journal needs a second: a graph could not give up a node
  alive. `Graph::removeNode`, `removePort` and `disconnect` now return what they
  removed, `reinsertNode`, `reinsertPort` and `connect` at a position put it back,
  and `setNextIdentity` sets the id counter. Kernel tests cover each.
- **Undo sets each graph's id counter back.** `NEXT` is in the saved bytes, and the
  proof asks for the same bytes after an undo and after a rollback. So an id is
  minted again once the batch that minted it was undone and dropped, or rolled back.
  ADR-0010 named one exception to never-reused ids; this is a second.

**Checks**

- Red then green: the kernel and node tests were run failing before their code. The
  journal's authoring tests were written before the workspace code; their red was a
  build that could not compile, which was not run. Two deliberate breakages afterwards
  (wire place ignored, counter never set back) each failed the tests that should catch
  them.
- Full Windows suite, `scripts/build_windows.ps1`: Debug 20 of 20, Release 20 of 20,
  the `desktop` tests included.
- `python scripts/check_docs.py`, `check_line_length.py`, `check_public_content.py`
  and `git diff --check`: clean.

**Review** (`/code-review` over `git diff origin/main...HEAD`, two separate reviewers)

- Standards: no hard violation. Fixed: a build step or a port step that threw part-way
  left an unrecorded change that blocked rollback (it is now recorded, so rollback
  removes it); `Graph::reinsertNode` did not check the node's port ids against the
  counter; stale "never reused" comments. Left as they are: one step type holding every
  kind's fields, and three near-identical `portRestored` bodies.
- Spec: every Behaviour and Proof item is met. Fixed: writing an annotation's own value
  made an empty undo step; the rollback, render and boundary tests now also cover a
  removed node, a removed port and redo. Raised for the user, not changed: the kernel
  change and the counter set back by undo (both above), and that an edit call outside a
  batch empties the journal where the spec names only New and Open.

**Left open**

- A caller's step that breaks its rule (`std::logic_error`) is not undone.
- No scoped batch guard: a command wraps its batch in its own try and rollback.
- The label and merge key are fixed at `beginBatch`.

**After `main` moved (tickets 01, 03, 05 and 06 merged)**

- Ticket 03 made a graph share each node with the Engine that runs it. The journal now
  shares a removed node the same way (`std::shared_ptr`) instead of owning it alone.
  A node put back before any recompile is carried on; one put back after a recompile
  was released meanwhile and starts a new running life as the same object. A kernel
  test and an authoring test cover both.
- `VoiceAllocatorNode::portRestored` also puts back the voice's slot, free, beside
  ticket 03's `portRemoved`.
- Ticket 05's `AnySetNode` forgets a removed input as the others do, so it gained
  `portRestored` too, and the node test covers it.
- The user accepted the kernel change and the counter set back by undo (relayed by the
  planning hub, quoted: "Yes, merge all six").
- Full suite again after the merge: Debug 21 of 21, Release 21 of 21; the four repo
  checks clean.
