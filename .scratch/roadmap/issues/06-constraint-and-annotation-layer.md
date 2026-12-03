# The constraint mechanism and the annotation layer

Type: grilling
Status: resolved
Blocked by: 02, 05

## Question

Already ruled: constraints live in the engine, not the DAW, because otherwise an agent or
script editing through the API breaks invariants the DAW depends on. The reason is
two-way projection — the DAW can only be a pure projection if every graph the engine
*permits* is a graph the DAW can *display*; otherwise it needs a fallback rendering for
graphs it doesn't understand, and that is where a shadow source of truth grows.

Also already ruled: the engine hosts a **mechanism**, never DAW content. Apps supply the
content.

What's undecided:

- **Constraints alone don't achieve two-way projection.** They keep the projection *total*,
  but the DAW still needs to know *which* supernode to draw as a track — and nothing in the
  graph records that a supernode is a track. So constraints and the annotation/metadata
  layer already listed as Open in CLAUDE.md are one design area, not two. Confirm that, then
  design them together.
- **The DAW must not hold a track list.** The track list is a query over the graph. What
  makes that query possible?
- **Constraints must survive being violated.** A plugin gets uninstalled, an older project
  loads, a constraint set is tightened. Validation alone is insufficient — is the answer
  repair, quarantine, or refusing to load? This is the schema-migration problem.
- **Multi-tenancy.** If constraints are per-project data and two apps open the same project
  with different constraint sets — a DAW and a podcast editor — what happens? An app that
  doesn't understand a constraint still must not violate it.
- Where does this land, given ticket 02's layer naming? And does it stay clear of the
  kernel-purity rule?

CLAUDE.md already notes this layer is also the home for port-group presentation data, so
whatever is designed here has that second consumer.

## Answer

*Grilled 2026-11-27 to 2026-12-03, one question at a time. The durable trade-offs are in
[ADR-0005](../../../docs/adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md).*

**Annotation and constraint are one design area with two halves:** where an app keeps its
data on nodes, and how its rules are checked. Both are workspace mechanism carrying app
content. The kernel does not change.

**A track is a supernode that declares the DAW's Track role and passes its check.** A
**role** (`CONTEXT.md`) is what a supernode has instead of a type: in the user's words, an
interface that anything can implement, ours or someone else's. Declaring alone is not
enough: a supernode that declares Track but fails the check is reported and drawn
generically. Matching alone is not enough either: a supernode whose ports and contents
happen to fit but that declares nothing is never a track. Only supernodes declare roles. A
primitive node is known by its type, and a primitive that ever needs a role is wrapped in a
supernode, which costs nothing at run time because supernodes flatten away at compile.

The Track check looks at the outer ports (transport inputs, one audio output), the roles
Track requires, and the clip nodes inside that feed its output. There is no Clip role: a
clip is known by its primitive node type. Wired into a graph, a track behaves like any
node; only the DAW's check and its views look inside it, as opening a supernode to edit it
already does.

**Each clip is one node, directly inside its track.** Their events merge before the
instrument (`EventMergeNode`). There is no lane level. Clips may overlap; a first version
may restrict that, but it is that version's limit, not a rule. Stacked takes for comping
are overlapping clips plus a node that picks one, and come later with comping. Linked clips
("edit once, change everywhere") do not fit by-value supernodes and are a separate question.

**The track list is a query, never a stored list.** The arrangement walks the top-level
graph, keeps the supernodes that declare Track and pass its check, and sorts them by each
track's own `daw.order` annotation. Equal or missing numbers fall back to the order the
nodes were added, which Save keeps, with unnumbered tracks last. The order is stored; which
tracks exist is not. A stored list would be a second copy of what the graph already knows:
it names a track that was deleted elsewhere, or misses one built elsewhere. A number on
each track is deleted with its track. The DAW may cache anything it derives from the graph,
a track list included, if it rebuilds the cache on every graph change, never saves it and
never treats it as the source.

**One project file, in two parts.** The *graph part* is universal: the id counter, nodes,
settings, content, ports and wires. It is everything any app needs to open and play the
project, and the only part an `Engine` is built from. The *app part* holds
**annotations**: entries on a node or port, keyed by graph path and id, each key prefixed by
the app that wrote it (`daw.role = track`, `daw.name = "Bass"`, `daw.order = 2`). The
workspace saves and loads them without reading them, keeps entries from apps it does not
know, and drops a node's entries, and everything under a deleted supernode, with the node.
An entry describes its own node and never names another: the workspace cannot reach inside
a value it never reads, so a value naming other nodes would be left pointing at deleted
ones. Node positions are graph-editor annotations and move into the app part.

Rejected: an app's own model as the truth, converted into a graph for the engine (the usual
DAW design, and what the walking skeleton exists to falsify); and an app file beside the
graph file, keyed to node ids (it drifts when another app or a script deletes a node, undo
spans two files, and a track list grows there). Another developer's app may still wrap a
Modular file inside its own format; `saveGraph` and `openGraph` already work on streams.

**Annotations never change what is heard.** Data that changes the render is node data: a
clip's start and notes, mute as a gain, the soundfont preset. Names, colours, track order
and clip names are annotations. Test: strip every annotation, bounce, and the WAV is
byte-identical. Annotations are authored, not derived, the same kind of data as node
positions already are; half (b) of the milestone reads them as part of the project, as
ticket 05's "the authored graph and its presentation data" already did.

**A constraint is any check the app supplies over the whole project.** It reads the graph
and the app part and returns **violations**, each naming the nodes it concerns. Role checks
are the common kind but not the only one: with two master buses, each passes its own check,
so "exactly one master bus" must look at the whole project. The workspace stores
annotations and runs the app's checks; it keeps no store of roles, because declaring a role
is writing an annotation. Constraints are app code, never project data: each app reports
its own violations when it opens a project and keeps the annotations it does not
understand. Multi-app projects beyond that are deferred, and the question's "an app that
doesn't understand a constraint still must not violate it" is dropped.

**Kernel rules are not constraints.** Connecting mismatched types, a second wire into one
input, deleting a wired node: the kernel throws, always, and no setting changes that. A file
whose graph part breaks a kernel rule is malformed, and Open refuses it, as it does today.

**Broken projects open and report.** A project that breaks an app's constraints, whether
from an older version, an edit made in another app or a tightened check, opens, plays and
shows everything, with its violations listed. It is never refused and never silently
repaired; repair is an explicit, undoable command. Views are total: anything a view does not
recognize gets a generic rendering, still a pure function of the project. This corrects the
question's premise. Constraints do not keep the projection total; views are total by
themselves, and constraints protect edits instead.

**For edits, the workspace reports and the app decides.** For each batch of edits the
workspace runs the app's checks and reports the violations the batch would add; it never
refuses by itself. Refusing or warning is a DAW setting, kept with the app's preferences
rather than in the project. It refuses by default, because this ticket exists so that
scripts and agents cannot break the DAW's invariants unnoticed, and a warning printed to a
script is easily missed. Edits that leave existing violations in place are allowed. A role
may also gate which edits the app offers, such as wiring automation only into a supernode
that declares an automatable role; once a wire exists it is authored graph and plays
regardless of roles.

**Where it lands.** `modular_workspace` holds annotations and runs checks. The Track role,
its check and the `makeTrack` template live in `apps/daw/`. The kernel is unchanged, and the
purity check holds because "track" is spelled only in the app. Port groups, the second
consumer the question names, use the same keys, since ports share their graph's id space.

**What the walking skeleton builds.** The app part, in the same format change that saves
nested supernodes (Save refuses them today) and moves node positions into it. The DAW's
checks, run on open and after each command-line step, printing violations. Total text
views. Tests: save, reopen and compare every view; strip every annotation and bounce
byte-identically; open a broken project and list its violations. The skeleton warns only.
Refusing needs a batch of edits checked as one, which is ticket 07's atomic batches, and
undo is a later DAW claim. Node policy decided here: the skeleton also needs a
timeline-aware clip node that keeps its start with its notes and reads the transport.
`MidiBlockNode` plays from its top on a trigger and is not one.

**Glossary watch.** `CONTEXT.md`'s **Take** is the WAV recorder's take. Comping takes are
compatible with it (a recorded take becomes a clip), but the entry may need widening when
comping arrives.
