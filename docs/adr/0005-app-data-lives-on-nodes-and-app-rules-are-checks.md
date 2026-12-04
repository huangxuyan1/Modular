# App data lives on nodes in the project file, and app rules are checks that report

A project is one file in two parts. The **graph part** is universal: the id counter, nodes,
settings, content, ports and wires. It is all any app needs to open and play the project,
and the only part an `Engine` is built from. The **app part** holds **annotations**: entries
on a node or port, keyed by graph path and id, each key prefixed by the app that wrote it.

```
daw.role  = track      on Bass, at the top level
daw.name  = "Bass"     on Bass, at the top level
daw.order = 2          on Bass, at the top level
daw.name  = "verse"    on a clip node inside Bass
```

The workspace saves and loads annotations without reading them, keeps those of apps it does
not know, and drops a node's annotations with the node. An annotation describes its own node
and never names another. Annotations never change what is heard.

An app's rules are **constraints**: checks the app supplies, run by the workspace over the
whole project, returning **violations** that name the nodes concerned. A **role** such as the
DAW's Track is an annotation plus a check: a supernode fulfils it only while it declares it
and passes the check. A project with violations opens, plays and shows them. For an edit, the
workspace reports the violations it would add, and the app decides whether to refuse it or
only report them. Kernel rules are not constraints: the kernel refuses a mismatched connection always.

Map ticket 06 asked which supernode is a track when nothing in the graph says so, how a view
finds its tracks without a list held beside the graph, and what happens to a project that
breaks the rules.

## Considered Options

**Where app data lives.**

- **The app's own model as the truth, converted into a graph for the engine.** Rejected. It
  is how most DAWs work, and it is the design the walking skeleton exists to falsify: views
  would read the app's model, and the graph would become an output.
- **An app file beside the graph file, keyed to node ids.** Rejected. When another app or a
  script deletes a node, the app file still names it; undo has to restore two files
  together; and a track list grows there easily.
- **Annotations stored in the kernel's `Graph`.** Rejected. A supernode's entries would move
  with its inner graph for free, but the kernel would carry data the compile never reads. The
  workspace can move entries itself when supernode import arrives.
- **One file, a graph part and an app part, held by the workspace.** Chosen. Deleting a node
  drops its entries in the same edit, so nothing can name a vanished node. The project stays
  an ordinary Modular graph that any app opens. Another developer's app may still wrap the
  file inside its own format.

**Whether an annotation may name other nodes.** A value such as `[5, 9, 12]` naming the
tracks in order would be a track list: the workspace cannot reach inside a value it never
reads, so deleting node 9 would leave the list naming it. So the order lives on each track
as its own number, and an annotation names only the node it sits on. A derived cache, such
as a track list the app rebuilds on every graph change and never saves, is allowed.

**What a role is.** A role is declared rather than inferred: a supernode whose ports and
contents happen to fit the Track contract but that declares nothing is not a track, so a
utility supernode is never drawn as one by accident. Declaring alone is not enough either; the
check must pass. Only supernodes declare roles, because a primitive node already has a type
that the app can recognize. A primitive that needs a role is wrapped in a supernode, which
costs nothing at run time.

**Whether constraints are role checks only.** Rejected: "exactly one master bus" holds or
fails only over the whole project, since each of two masters passes its own check. A
constraint is any check over the project; role checks are the common kind.

**Whether constraints are project data.** Rejected. Constraints are app code. A project never
carries a rule that an app must obey without understanding it; each app checks its own rules
when it opens a project, and keeps the annotations it does not understand.

**What happens to a project that breaks the rules.**

- **Refuse to open.** Rejected. A project would become unopenable whenever an app tightens a
  check, or another app makes an edit the first app forbids.
- **Repair it silently on open.** Rejected. The user's project changes without their asking.
- **Quarantine the offending nodes.** Rejected. It needs a second state for nodes that the
  graph has no way to express.
- **Open and report.** Chosen. Views are total: anything a view does not recognize gets a
  generic rendering. Repair is an explicit, undoable command.

**Who refuses an edit that would add a violation.**

- **The workspace, always.** Rejected. Refusing is policy, and the workspace hosts mechanism.
- **Nobody; reports only.** Rejected as the default. Map ticket 06 exists so that scripts
  and agents editing through the API cannot break the DAW's invariants unnoticed, and a
  report printed to a script is easily missed.
- **The workspace reports, and the app decides.** Chosen. The DAW refuses by default, and a
  setting kept with the app's preferences, not in the project, switches it to report only.

## Consequences

- The kernel is unchanged, and the purity check extends over the workspace untouched: the
  word "track" is spelled only in `apps/daw/`, beside the Track check and the `makeTrack`
  template.
- Map ticket 06's premise that constraints keep the projection total is corrected. Views are
  total by themselves; constraints protect edits.
- A track is a supernode that declares Track and passes its check: outer ports (one
  transport input, one audio output), the roles Track requires, and the clip nodes inside
  that feed its output. A clip is one primitive node, known by its type.
- The arrangement asks the graph for its tracks each time and sorts them by each track's own
  order annotation. Ties and missing numbers fall back to the order nodes were added.
- Node positions are graph-editor annotations. They move into the app part in the same format
  change that saves nested supernodes, which the walking skeleton needs; older files still
  open.
- Annotations are authored data saved with the project. Stripping them all leaves a
  byte-identical bounce.
- Refusing an edit needs a batch of edits checked as one, so it waits for map ticket 07's
  atomic batches. Until then the walking skeleton only reports.
- Port groups use the same keys, since ports share their graph's id space.
- "One file" means the graph part and the app part together. Source material a node links
  to, such as a soundfont, sits outside it (ADR-0007).
- "Warning" now names what a node reports about itself (ADR-0008), so this record says an
  app *reports* a violation it does not refuse.
