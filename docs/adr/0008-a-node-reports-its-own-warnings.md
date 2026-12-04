# A node reports its own warnings, through one call on the kernel's node

Every node can be asked for its **node warnings**: text about itself that the user should
know and that does not stop it running. The kernel's `Node` gains one call for this, beside
the failure message it already has. It returns nothing by default, the kernel never calls
it, and it names no media.

```
violation      the project breaks one of an app's rules           (ADR-0005)
node warning   a node says something about itself; all still plays
failure        a node cannot go on while running; the run stops    (exists today)
```

The workspace offers one query that returns every warning in a project with its graph path
and node id, the inner graphs of supernodes included. An app prints them beside its
violations. A warning is worked out from the node's own state and is never saved.

The walking skeleton asked who tells the user that a track is silent because its linked
soundfont file is missing (ADR-0007).

## Considered Options

- **The DAW checks soundfont nodes itself.** Rejected. It works for one instrument, but the
  user had just made the instrument general: "anything that converts a MIDI message into
  audio". Every new instrument would need its own check written into every app.
- **Reuse the failure message.** Rejected. A failure stops the run, and a missing file must
  not: the other tracks play.
- **An interface outside the kernel that a node may also implement.** Rejected. The nodes
  layer cannot be seen from the workspace, and the workspace is where every app would ask.
  `Node` is the one type every layer already shares, and it already carries the failure
  message on the same terms.
- **One call on the kernel's `Node`.** Chosen, at the user's suggestion: "warning can be
  initiated from node".

## Consequences

- The kernel grows by one call that the compile never reads. It was accepted because it is
  one media-free call and the failure message set the precedent. The kernel purity check
  must pass with it.
- The call is read on the authoring thread, never from `process()`. Like a codec's Save
  during Run, it may read only authored state that stays stable while processing.
- A warning does not change what is heard. The state behind one may: a missing file plays
  silence.
- "Warning" now means the node's. ADR-0005 is reworded so that an app *reports* a violation
  it does not refuse.
- The walking skeleton's only user is the linked soundfont node. Existing per-node status
  calls, such as a soundfont's list of ignored features, stay as they are; moving them onto
  this call is a later choice.
