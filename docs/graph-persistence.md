# Shared graph persistence

Ticket 03 adds stream and filesystem Save/Open in `modular_workspace`. The app
and other clients call the same operations. `modular_primitive_persistence`
supplies the initial node codecs, keeping node kinds and settings outside the
kernel and the shared container.

```cpp
#include "modular/GraphPersistence.h"
#include "modular/nodes/PrimitivePersistence.h"

modular::saveGraphFile(workspace, path, modular::nodes::primitiveCodecs());
auto replacement = modular::openGraphFile(path, modular::nodes::primitiveCodecs());
// Release any Engine borrowing the old graph before replacing its workspace.
workspace = std::move(replacement);
```

A client that saves soundfont nodes passes their codec beside the primitives', in
one span:

```cpp
std::vector<modular::NodeCodec> codecs(modular::nodes::primitiveCodecs().begin(),
                                       modular::nodes::primitiveCodecs().end());
codecs.insert(codecs.end(), modular::nodes::soundFontCodecs().begin(),
              modular::nodes::soundFontCodecs().end());
modular::saveGraphFile(workspace, path, codecs);
```

A client that links soundfonts passes the link codec instead, built for the folder of
the file it is about to save or open; see
[Linked soundfont representation](#linked-soundfont-representation):

```cpp
const auto link = modular::nodes::soundFontLinkCodecs(
    modular::nodes::linkedFilesBeside(path));
codecs.insert(codecs.end(), link.begin(), link.end());
auto replacement = modular::openGraphFile(path, codecs);
```

`saveGraph` and `openGraph` accept standard streams and the same codec span.
Filesystem paths use `std::filesystem::path`, including native Windows Unicode
paths. Save encodes the complete graph before opening a temporary file, writes
and closes it, then replaces the destination on the same filesystem. A temporary
sibling directory reserves ownership exclusively. Failure cleans up only that
save's temporary file/directory and retains the previous destination. This is
ordinary explicit saving, without autosave or a crash-recovery guarantee.

Open reconstructs a separate Workspace and creates no Engine. Only successful
Open returns a replacement. Errors identify malformed/unsupported content or an
unavailable file. Cycles remain authored wiring: the existing Engine reports
them when Run compiles the graph, as it does for newly authored cycles.

## Representation: MODULAR_GRAPH 3

The versioned text container is deliberately small, inspectable and independent
of native struct layout or a GUI library. Save always writes version 3, and Open
reads versions 1, 2 and 3 (see [Reading versions 1 and 2](#reading-versions-1-and-2)).
A file has two parts (ADR-0005). The **graph part** runs from `NEXT` through the
wires, with every supernode's inner graph nested in it, and is all an `Engine` is
built from. The **app part** is the `ANNOTATIONS`
list: what apps keep on nodes and ports. Tokens occur in this order:

```text
MODULAR_GRAPH 3
NEXT 5
NODES 1
NODE 4 "modular.gain/1"
SETTINGS "2"
CONTENT ""
INPUTS 2
PORT 1 0 0 2 "in"
PORT 2 1 3 0 "gain"
OUTPUTS 1
PORT 3 0 0 2 "out"
WIRES 0
ANNOTATIONS 2
ANNOTATION 0 4 0 "graph-editor.position" "48 50"
ANNOTATION 0 4 1 "other-app.group" "left"
END
```

- `NEXT` is the next graph identity, including every deleted or consumed ID.
  It is a 64-bit decimal value from 1 through 4294967296. The last value represents
  exhausted 32-bit IDs; further minting fails instead of wrapping.
- Nodes retain insertion order. Each has its original NodeId, versioned codec
  kind, node-owned settings text, stored bytes and ordered input/output port
  lists. The graph part holds no layout.
- `PORT` stores PortId, numeric domain (Audio 0, Value 1, Event 2), the port
  type's `sub`, its `channels` and the name, in that order. `sub` is the opaque
  subtype in every domain, 0 for unspecified audio. `channels` is an audio port's
  width, at least 1; value and event ports write 0. These are the three PortType
  fields of ADR-0003. An audio port with 0 channels fails Open, and so does any
  port whose saved type differs from what its node declares.
- `WIRES` is followed by that many `WIRE srcNode srcPort dstNode dstPort` records.
  References and type/cardinality rules go through Graph's ordinary `connect`.
- `ANNOTATIONS` is followed by that many `ANNOTATION` records; see
  [The app part](#the-app-part). A graph nobody annotated writes `ANNOTATIONS 0`.
- Quoted strings use `std::quoted` escaping for quotes and backslashes. Stored
  bytes use lowercase hexadecimal within the quoted CONTENT field, including
  zero bytes. Whitespace separates tokens; there is no native-endian encoding.
- Numbers use the classic locale, with enough floating-point digits to round
  trip. Missing tokens, trailing content, invalid numbers, unknown versions/kinds,
  malformed bytes, duplicate identities, IDs outside the reserved history and
  mismatched port declarations are errors. Every version limits encoded files to
  256 MiB and bounds parsed counts by the available file size.
- Save past the limit fails naming the node whose record takes the most of the
  file, by its id and the supernodes holding it, innermost first, with that
  record's size: `save: graph exceeds 256 MiB format limit; its largest node is
  node 3 in supernode 4, at 200.0 MiB`. A client can name the node in its own
  words. Save counts each record before writing it and, once the file would pass
  the limit, only counts the rest, so such a graph is never encoded whole.

### Supernodes and boundary nodes

A graph's node list holds three kinds of record: `NODE` for a primitive, as above,
`SUPERNODE` for a supernode and `BOUNDARY` for a boundary node. A supernode's record
holds its inner graph whole, written as the top graph is, from its own `NEXT`
through its own wires, and closed by `END_SUPERNODE`. Serialization never flattens.
A boundary node's record is its direction and the one port it exposes:

```text
SUPERNODE 3
NEXT 4
NODES 2
BOUNDARY 2 input
PORT 1 1 3 0 "level"
BOUNDARY 3 output
PORT 2 1 3 0 "copy"
WIRES 1
WIRE 2 1 3 2
END_SUPERNODE
```

- `SUPERNODE id` is the supernode's NodeId in the graph that holds it. Its
  inner graph's `NEXT` is that graph's own id history, so ids minted inside a
  reopened supernode never reuse one the saved graph had used.
- `BOUNDARY id direction` names the boundary node and its direction as seen from
  outside: `input` or `output`. The `PORT` record that follows is the exposed
  port, in the format above. Inside, an `input` boundary node presents it as an
  output, and an `output` one as an input.
- A supernode saves no port list of its own. Its inputs and outputs are its
  boundary nodes' ports, ids included, in inner-graph order, so a wire in the
  graph holding it names a boundary node's port id.
- Supernodes nest to any depth up to 64 levels. Save refuses a deeper graph with
  `save: supernodes nested too deeply`, and Open such a file with
  `open: supernodes nested too deeply`.

Save refuses a boundary node in the top graph with
`save: boundary node outside a supernode`. Open fails, and the caller's graph stays
as it was, on:

- a supernode or boundary record in a version 1 or 2 file, or any other record
  where a node is due: `open: expected NODE` in versions 1 and 2,
  `open: expected a node record` in version 3;
- a missing `END_SUPERNODE`, or one where none was opened, which reads as the
  record that should have been there: `open: expected END_SUPERNODE` or
  `open: expected WIRES`;
- a boundary node in the top graph: `open: boundary node outside a supernode`;
- a direction other than `input` or `output`: `open: unknown boundary direction`;
- a wire to a supernode port that no boundary node inside exposes on that side:
  `open: wire names a port no boundary node exposes`;
- ids and port types the kernel refuses, as for a primitive, such as an inner
  graph's `NEXT` that does not reserve its boundary nodes' ids.

### The app part

`Workspace` holds annotations beside its graph: `setAnnotation`, `annotation`,
`removeAnnotation` and `annotations(node)`, each naming a node, or a node and one
of its ports. Each has a form that names a node inside a supernode by its graph
path (`GraphPath`, described below) and its id; the forms without one name a node
of the top graph. A key is the app's prefix, a dot and a name, both non-empty, such as
`graph-editor.position`. A value is opaque text; the workspace never reads it.
Every call throws for a node or port the graph does not hold, so an entry whose
node or port has gone cannot be read, listed or saved, whichever call removed it.
`removeNode`, `removePort` and `deleteNodeWithConnections` take a node's or a
port's entries with it in the same edit, and a supernode's take every entry inside
it, to any depth; an undo brings them back
([Edit calls and the journal](#edit-calls-and-the-journal)). An entry never
changes what an `Engine` does.

Each entry is one record:

```text
ANNOTATION depth supernode... node port "key" "value"
```

- `depth` supernode ids, the **graph path**, lead from the file's top graph to
  the graph that holds the node, outermost first, each by its id in the graph
  holding it. A node of the top graph has `depth` 0 and no path. Since every
  inner graph has its own ids, the path is what tells two nodes with one id
  apart: `ANNOTATION 2 3 7 4 2 "app.label" "x"` sits on port 2 of node 4 in the
  inner graph of supernode 7, which is in supernode 3.
- `node` is the NodeId. `port` is the PortId of one of that node's ports, or 0
  for an entry on the node itself; 0 is never minted.
- The key and the value are quoted strings as above, so a value may hold quotes,
  backslashes, line breaks and any other bytes.

Save writes every entry of every app: nodes in graph order, an inner graph's
entries after its supernode's own, a node's own entries before its ports', ports
by ascending id, keys in byte order. Open keeps entries
whose prefix it has never seen, and the next Save writes them back with the same
keys and values. Open fails, and the caller's graph stays as it was, when:

- a record names a node the graph part lacks, a port that node lacks, or a path
  through a node that is missing or not a supernode:
  `open: annotation names a missing node or port`;
- two records share a node, port and key: `open: duplicate annotation`;
- a key has no prefix: `open: annotation key needs an app prefix`;
- the `ANNOTATIONS` list is absent, its count disagrees with its records, or a
  record lacks a number or a quoted string;
- anything follows `END`: `open: trailing graph content`.

Node positions are the graph editor's annotations, under
`graph-editor.position` (`kGraphEditorPositionKey`). The value is the node's x and
y, two classic-locale numbers separated by one space. The editor draws a node
with no such entry, or with one it cannot read, at the origin.

### Reading versions 1 and 2

Versions 1 and 2 have no app part: `END` follows the wires. Each node instead
carries its layout in the graph part, as `POSITION x y` between `CONTENT` and
`INPUTS`, with finite coordinates. Open turns each into that node's
`graph-editor.position` annotation, written as version 3 would write it, so an
older file opens with its layout and the next Save puts it in the app part.

Version 2 otherwise matches version 3's graph part. Version 1 is the format Save
wrote before ADR-0003's third port type field. Its `PORT` carries one number
between domain and name: `PORT 1 0 2 "in"`. Open reads that number by domain:

- for an audio port, it is `channels`, and `sub` is 0;
- for a value or event port, it is `sub`, and `channels` is 0.

Every other record and every validation rule above apply to all three versions,
so an older graph opens with every port's channel count and subtype as it was
saved. Opening it never rewrites the file; it becomes version 3 at the user's
next ordinary Save. `tests/fixtures/graph-version-1.modular` is a real file that
version 1's Save wrote, and `tests/fixtures/graph-version-2.modular` one that
version 2's Save wrote; the authoring tests and the editor's app test open both.
`tests/fixtures/graph-version-3.modular` is one that version 3's Save wrote before
it wrote supernodes, and still opens and saves the same bytes.

### Versions

A change to the container format bumps `MODULAR_GRAPH`'s version, and every
older version keeps opening; there is no save-as-older and no downgrade. Each
version gets a fixture written by its own Save, committed before Save moves past
it: version 1's before version 2's writer landed, version 2's before version 3's.
Supernodes and boundary nodes extended version 3 after its first Save, so a file
that Save wrote before them is a valid version 3 file, and a fixture of one was
committed first.
A version Open does not know fails with `open: unsupported graph version`, and the
caller's graph stays as it was. Node kind versions are separate: every codec keeps
its own kind, version and encoding when the container version changes. A kind whose
content outgrows its version gets a second one, as the timer's, the clip's, the loop
node's and the soundfont's have, and the first still opens.

## Reconstruction and node content

`Graph(nextIdentity)` reserves a saved allocation history. A codec reconstructs
each primitive through `Graph::restoreNode<T>(id, ports, constructorArgs...)` in
saved node order. During that constructor, `addInput` and `addOutput` deliver the
saved IDs, names and types in their respective declaration orders. The kernel
checks unique, reserved identities and matching declared port types/counts.
Thus the node stores the correct IDs in its own private references from the
start. Later additions resume ordinary minting above the saved high-water mark.

The constructor must express the saved authored configuration. For the mixer,
the saved input list supplies its current arity, including surviving ports from
earlier edits; saved names and IDs need not be newly minted or contiguous.
Missing mandatory constant/gain/output ports and a zero-input mixer are explicit
unsupported configurations. The initial GUI cannot create these configurations.
Primitive deletion RESTRICT is unchanged.

Variable-arity growth checks the remaining identity capacity before mutating
ports. A failed node constructor can consume IDs before adoption; these remain
retired. The app marks changed allocation history unsaved even when construction
fails, so a later Save preserves it and abandoning it requires the usual prompt.

Each `NodeCodec` owns a stable kind name plus match, Save and restore functions.
The functions may hold what their client built the codec with, as a link codec holds
its folder and loader; the shared container passes them nothing more and knows
nothing of links.
`NodeContent` separates settings text from opaque stored bytes. Shared persistence
never interprets either. A codec must reject authored content it cannot reconstruct
and exclude execution state; when called during Run it may read only authored
data that remains stable during processing. Use exact concrete-type matching so
a derived node with additional owned content cannot be silently saved as its base.

The codecs cover ConstFloatNode, GainNode, MixNode, ManualTriggerNode,
MidiBlockNode, MidiFileNode, SineSynthNode, VoiceAllocatorNode, WavRecorderNode and, on Windows,
AudioOutputNode. Device codecs are unavailable on other platforms and produce
the normal unsupported-kind error there. Loading never opens an output device;
its configured channel count is restored and readiness is checked on Run.
The SoundFontNode codec lives in the same library behind its own accessor,
`soundFontCodecs()`; see [Owned soundfont representation](#owned-soundfont-representation).
So does the EventMergeNode codec, behind `eventMergeCodecs()`; see
[Owned event-merge representation](#owned-event-merge-representation).
The mixer nodes' codecs are behind `mixerCodecs()`; see
[Mixer representation](#mixer-representation). The other nodes' are each behind an
accessor of their own too, described in its own section below: `timelineCodecs()`,
`mainOutputCodecs()`, `valueCodecs()`, `lineCodecs()`, `modulatorCodecs()` and
`controllerCodecs()`. The plugin node's codec is in a library of its own,
`modular_plugin_persistence`, built per Save or Open with the way to find installed
plugins: `pluginCodecs(resolver)`; see [Plugin representation](#plugin-representation).

### Recorder settings

`modular.wav-recorder/1` stores channel count followed by quoted UTF-8 output
directory and filename prefix in SETTINGS. CONTENT is empty. Capture buffers,
retained failed takes, pending Retry/Discard requests, write status and take
number search state are transient. Saving during capture or after a write
failure yields the same authored representation as saving idle. Opening does
not create the output directory or a WAV, and the reconstructed recorder starts
idle. A new completed take searches the destination for an unused numbered path.
Owned persistent audio content in other node kinds continues to use its codec's
CONTENT bytes; recorder transience does not change that shared contract.

### Owned MIDI representation

Each node kind has its own version, independent of the generic container's
version. All stored MIDI numbers are classic-locale decimal text within
the opaque CONTENT bytes:

| Kind suffix | Settings | Decoded CONTENT |
| --- | --- | --- |
| `manual-trigger/1` | `start` or `stop` | Empty; pending presses are excluded |
| `midi-block/1` | Empty | Entry count, then `offsetFrames status data1 data2` for each entry |
| `midi-file/1` | `loaded` | Duration in seconds, skipped-SysEx count, entry count, then `seconds status data1 data2` per entry |
| `midi-file/1` | `empty` | Empty; an unconfigured node remains repairable with Load MIDI |
| `sine-synth/1`, `voice-allocator/1` | Empty | Empty; allocator arity comes from its surviving output declarations |
| `windows-audio-output/1` | Channel count, 1 or 2 | Empty |

Kind names above have the `modular.` prefix. Timestamps are stored with
`double`'s `max_digits10`, 17 significant digits, enough to recover the authored
`double` exactly. Graphs saved while times were MSVC's `long double`, which is the
same 64-bit type, open unchanged and save the same bytes. Simultaneous message order,
channel bytes and end-of-track duration survive. This preserves the parsed
meaning: source-file packaging and skipped SysEx payloads are not reconstructed.
Frames are computed again at preparation for the new sample rate.

`MidiFile::fromEntries` validates reconstructed meaning: finite nonnegative
ordered timestamps within duration and canonical channel messages (status
0x80–0xef, data bytes below 128, zero unused second byte for program change and
channel pressure). Block codecs require ordered frame offsets and the same
channel-message convention. Corrupt counts, numbers, messages and trailing
content fail explicitly. Constructors receive their saved port IDs through the
existing reconstruction contract, including an allocator with deleted voices.

Imports become owned content immediately. The original path is not required or
saved. A failed replacement import retains previous content; an empty node stays
not ready and offers Load MIDI. Transient import errors are not saved. Output
device failures remain node errors, with the app explaining default-device
repair and allowing another Run.

**What is stored and what is linked.** ADR-0007 sets the rule for every node kind.
What the user authors lives in the graph file as stored node content: a MIDI
import's notes, a preset choice, a voice limit. Source material, such as a soundfont
today and recorded audio later, is a linked file: the graph file names it by a
relative path and never holds its bytes. An imported MIDI file is authored data
under this rule, so the paragraph above stands. The soundfont node has both forms,
the [linked one](#linked-soundfont-representation) and the older
[owned one](#owned-soundfont-representation).

Saving during Run reads only the authored MIDI file or block and configuration.
Prepared frame schedules, cursors, held notes, synth phases, allocator state,
pending manual presses and device queues are excluded. Reopening creates fresh
idle nodes. A test-only node also round-trips owned PCM through `NodeContent`,
without extending the container or adding a production audio-block player.

### Owned soundfont representation

`modular.soundfont/1` saves a `SoundFontNode` inside the graph, once and whole,
so a reopened graph plays after the original soundfont file is moved or deleted:

| State | Settings | CONTENT |
| --- | --- | --- |
| Loaded | `loaded bank program voiceLimit` | The soundfont file's bytes exactly as loaded, whole |
| Empty | `empty voiceLimit` | Empty; the node reopens empty, ready for a load |

The numbers are classic-locale decimal. No path or URL is saved, and neither are
the parsed zones, the values that depend on the sample rate or the voices, so
saving during Run yields the same representation as saving idle. Reopening parses
the bytes with the same parser as a load, selects the saved preset and restores
the voice limit. Bytes that no longer parse, an absent preset, a voice limit
outside 1 to 65535, malformed or trailing settings and an empty node carrying
content each fail Open with an explicit error, and the caller's graph stays as it
was. Like the other codecs, it matches the exact concrete type and saves only the
node's own ports, `midi` (`event<midi>`) in and `out` (`audio<2>`).

**Two versions.** `modular.soundfont/1` is a node without
[control inputs](node-io.md#control-inputs), and `modular.soundfont/2` a node with
them. Their settings and content are the same; they differ in the node's ports
alone. Version 2's saved input list holds the seven control inputs after `midi`,
`value<float>` each, with their ids and names, so their wires reopen. A node saves as
the version it is: one without control inputs still writes `/1`, so a project saved
before the inputs existed saves the same bytes again, and `/1` still opens, as a node
without them. A record whose ports do not fit its version fails Open: `/1` with
control inputs, or `/2` with an input missing, of another type or with none.
`soundFontCodecs()` holds both, `/1` first.

**A separate accessor.** The codec is not in `primitiveCodecs()`. If it were, the
Windows editor's Open would accept a soundfont graph and then fail while drawing
it, since the editor has no presentation for the node. So the editor, which passes
only `primitiveCodecs()`, refuses such a graph with
`open: unsupported node kind modular.soundfont/1`, as other platforms refuse a
device codec they lack. Giving the editor the node is a later, separate ticket:
running it under Start/Stop needs `MidiBlockNode` to count held notes per channel
and key.

**A size limit follows.** CONTENT is hex, two characters per byte, and the
container caps an encoded file at 256 MiB, so a soundfont over about 128 MiB cannot be saved
in a graph: Save fails with `save: graph exceeds 256 MiB format limit`, naming the
largest node (see [Representation](#representation-modular_graph-3)). The node
itself sets no limit. A denser
encoding, or sharing one soundfont between nodes, would be a container decision.

**The owned form is no longer the only one.** It stays for a client that wants one
self-contained file. A client that follows ADR-0007 passes the link codec below
instead. A linked node saves whole under this codec too, as long as its file is
loaded; one whose file is missing has no bytes to write, and Save refuses it with
`save: linked soundfont file cannot be played` instead of writing `empty` and losing the
link.

### Linked soundfont representation

`modular.soundfont-link/1` saves a `SoundFontNode` as a link to its file
(ADR-0007). The graph file holds no soundfont bytes, so several nodes can use one
large soundfont at no cost to the file, and the 256 MiB limit no longer bounds the
soundfont.

| State | Settings | CONTENT |
| --- | --- | --- |
| Linked | `linked "path" bank program voiceLimit` | Empty |
| Empty | `empty voiceLimit` | Empty; the node was never given a file |

`path` is the linked file's path relative to the folder holding the graph file, in
UTF-8 with forward slashes and `std::quoted` escaping, for example
`linked "sounds/piano.sf2" 0 0 256` or `linked "../shared/piano.sf2" 0 0 256`.
The numbers are classic-locale decimal.

**Built with a folder and a loader.** `soundFontLinkCodecs(LinkedFiles)` returns the
codec. `LinkedFiles` holds the folder of the graph file being saved or opened and a
loader: the bytes for a relative path, or nothing. Neither mentions a soundfont, so
another link codec can take the same value. `linkedFilesBeside(graphFile)` builds
one that reads from disk; a test serves bytes from memory, and a web client can
fetch. A client builds the codec again for each Save or Open, because the folder
belongs to that file. It passes this codec instead of `soundFontCodecs()`, not
beside it: both match the node, and Save refuses two matching codecs.

**Save** writes the path from the folder to the node's `linkedFile()`. Both are made
absolute and compared as text; no file is read. It never writes an absolute path,
which would put a user name into the file. Where no relative path exists, such as
a file on another Windows drive, it fails with
`save: no relative path to linked file <file>` and writes nothing. A node loaded
whole, with no link, fails with `save: soundfont node has no linked file`. A node
whose file is missing saves the same link, preset and voice limit it was opened
with, so returning the file repairs the graph.

**Open** asks the loader for the saved path, once, and hands the result to the
node. The file is read then and not again at Run. Three outcomes follow:

- the bytes parse and hold the saved preset: the node is ready, as after a load;
- the loader returns nothing: Open succeeds, and the node is linked, not ready,
  renders silence and warns `soundfont: cannot find <file>`;
- the bytes no longer parse, or lack the preset: the same, with the reason, such as
  `soundfont: cannot use <file>: no preset at bank 1 program 5`.

The warning is a node warning (`Node::warnings()`, ADR-0008). It is derived from the
node and never saved. A missing file does not fail Open because one lost file must
not lock the user out of the rest of the graph.

Open fails, and the caller's graph stays as it was, on malformed or trailing
settings (`open: invalid soundfont link settings`), on a path that is empty,
absolute, on a drive or written with a backslash
(`open: soundfont link is not a relative path`), on a voice limit outside 1 to
65535 and on stored content. The codec matches the exact concrete type and saves
only the node's own ports, as the owned form does.

**Two versions**, as the owned form has: `modular.soundfont-link/1` is a node without
control inputs and `modular.soundfont-link/2` one with them, the same settings with
the seven inputs in the saved port list. `soundFontLinkCodecs(...)` returns both, and
a node saves as the version it is. The DAW saves a soundfont track made or given a new
sound since automation ticket 09 as `/2`, and one made before it, which it leaves
alone until `track sound`, as `/1`.

Not built: collecting linked files into the graph's folder, searching for a file
that moved, noticing that a file's contents changed, and sharing one loaded
soundfont between nodes in memory.

### Owned event-merge representation

`modular.event-merge/1` saves an `EventMergeNode`:

| Settings | CONTENT |
| --- | --- |
| The event subtype, classic-locale decimal | Empty |

The saved input list supplies the rest, as the mixer's does: how many inputs, their
order, and each one's id and name, all surviving earlier edits, so a node whose middle
input was removed reopens with the same gap in its ids. Zero inputs is a valid node and
reopens silent. Every port saves as `event` with the node's subtype. Open fails, and the
caller's graph stays as it was, on malformed or trailing settings, stored content, an
input or output whose saved type is not `event` of that subtype, and a missing or extra
output. Save refuses a node whose ports no longer match that declaration, and the codec
matches the exact concrete type. Cursors are execution state and are not saved.

The codec is outside `primitiveCodecs()` for the soundfont codec's reason: the Windows
editor has no presentation for the node, so its Open refuses such a graph with
`open: unsupported node kind modular.event-merge/1`. A client that saves merges passes
`eventMergeCodecs()` beside the others.

### Timeline representation

`timelineCodecs()` holds the codecs of the three nodes in `TimelineNodes.h` (see
[TimerNode and ClipNode](node-io.md#timernode-and-clipnode) and
[LoopNode](node-io.md#loopnode)). Numbers are classic-locale decimal, and every beat
and tempo is a `double` written with 17 significant digits, so it reopens exactly:

| Kind | Settings | Decoded CONTENT |
| --- | --- | --- |
| `modular.timer/2` | The tempo in beats per minute | `count`, then `beat numerator denominator` per time signature change |
| `modular.timer/1` | The tempo in beats per minute | Empty: in 4/4 |
| `modular.clip/2` | Empty | `start length offset count`, then `beat status data1 data2` per entry |
| `modular.clip/1` | Empty | Opened only: `start length count`, then the entries; no offset |
| `modular.loop/2` | Empty | Version 1's line, then `on count`, the tempo line's switch, `1` or `0`, and how many points it holds, then `beat tempo shape tension` per point, the shape `0` straight, `1` hold or `2` curve |
| `modular.loop/1` | Empty | `start end on`: the range in beats, then `1` for on or `0` for off; no tempo line |

A clip's start, length, offset and entry beats are in beats, each entry's beat
counted from the start of the clip's content, and the window it plays is its start,
length and offset; nothing saved is in seconds or bars. Save writes `modular.clip/2`.
`modular.clip/1` is what Save wrote before clips had an offset; Open still reads it,
with no offset, so such a clip plays its whole content from its start as it did, and
the next Save writes it as version 2. The timer's position is where
the user is and not what they authored, so it is not saved, and a reopened timer
starts at beat zero, stopped. Nor is a loop node's heard position. Anchors, held notes
and cursors are execution state, so saving during Run writes the same bytes as saving
idle. A clip imported from a MIDI file is saved as its entries; the file is not named
or needed again.

A timer saves its time signatures in `modular.timer/2`, each change's beat with 17
significant digits. A timer in 4/4 alone, from beat 0 with no other change, still saves
`modular.timer/1`, the bytes it saved before it had time signatures, so a project in
4/4 saves the bytes it did; Open reads version 1 as 4/4. The list holds beats, never a
bar: a bar is worked out from it (see [Time signatures](daw.md#time-signatures)).

A loop node saves its tempo line and the line's switch in `modular.loop/2`, each
point's beat, tempo and tension with 17 significant digits: the points drawn, never
the steps it plays. A loop node with no tempo line and its line switched on still
saves `modular.loop/1`, the bytes it saved before it had one, so a project with no
tempo lane saves the bytes it did; Open reads version 1 with no tempo line, switched
on (see [The tempo lane](daw.md#the-tempo-lane)).

Open builds each node through its constructor, so it refuses what the constructor
refuses from any caller: a tempo that is not finite and positive; a start, a length,
an offset or a beat that is not finite or is below zero; entries out of beat order; a message that
is not a MIDI channel message; a loop range that does not start at a finite beat
from zero or is shorter than 1/16 beat; time signatures that are not a list the
timer takes: the first at beat 0, the beats in order and one change to a beat, each a
whole number of 32nd notes below 2^50, each numerator from 1 to 64 and each
denominator 1, 2, 4, 8, 16 or 32; and a tempo line the loop node refuses: points out of
beat order or at a beat that is not finite or is below zero, a tempo that is not
finite and positive, or a tension outside -1 to 1 or on a segment that is not a
curve. A loop switch or a tempo line's switch other than `0` or `1`, a point's shape
above `2`, malformed
or missing numbers, a count the content cannot hold, settings on a clip or a loop,
content on a version 1 timer, a count of changes the content does not fill and
trailing content also fail. Each is an explicit error, and the
caller's graph stays as it was. Save matches the exact concrete type and refuses a node
whose ports are not its own: the timer's `transport` output, the clip's `transport`
input and `midi` output, and the loop's `transport` input and output.

The codecs are outside `primitiveCodecs()` for the soundfont codec's reason: the
Windows editor has no presentation for these nodes, so its Open refuses such a graph
with `open: unsupported node kind modular.timer/1`, `modular.clip/2` or
`modular.loop/1`. A client that saves timelines passes `timelineCodecs()` beside the
others.

### Main output representation

`modular.main-output/1` saves a `MainOutputNode` (see
[MainOutputNode](node-io.md#mainoutputnode)). SETTINGS and CONTENT are empty: the
node is its one `audio<2>` input, which the saved port list carries. Open fails, and
the caller's graph stays as it was, on any settings or stored content
(`open: unexpected main output content`) and on a saved input of another type. Save
refuses a node whose ports are not its own, and the codec matches the exact concrete
type. The last block it holds is execution state and is not saved. The codec is
outside `primitiveCodecs()` for the soundfont codec's reason; a client that saves a
main output passes `mainOutputCodecs()` beside the others.

### Mixer representation

`mixerCodecs()` holds the codecs of the nodes in `MixerNodes.h` (see
[Mixer nodes](node-io.md#mixer-nodes)). The value source and the gain a strip also
uses are `modular.const-float/1` and `modular.gain/1` in `primitiveCodecs()`, which the
gain's smoothing leaves unchanged.

| Kind | Settings | CONTENT |
| --- | --- | --- |
| `modular.pan/1` | Empty | Empty |
| `modular.any-set/1` | Empty | Empty |
| `modular.mute-solo-gate/1` | Empty | Empty |
| `modular.level-meter/1` | The channel count, classic-locale decimal | Empty |

The pan node and the gate are their ports. The any-set node's saved input list
supplies its arity, order, ids and names, as the event merge's does, so a node whose
middle input was removed reopens with the same gap in its ids, and zero inputs reopens
writing 0. Ramps and the meter's peak are execution state and are not saved. Open
fails, and the caller's graph stays as it was, on settings or stored content where the
kind has none; on a meter channel count that is missing, malformed, zero, trailing or
other than its ports'; and on any saved port whose type is not the node's. Save
refuses a node whose ports are not its own, and each codec matches the exact concrete
type.

The codecs are outside `primitiveCodecs()` for the soundfont codec's reason: the
Windows editor has no presentation for them, so its Open refuses such a graph with
`open: unsupported node kind`, naming the kind. A client that saves a mixer passes
`mixerCodecs()` beside the others.

### Value representation

`valueCodecs()` holds the codecs of the nodes in `ValueNodes.h` (see
[Value nodes](node-io.md#value-nodes)), which a DAW control's chain is built from.

| Kind | Settings | CONTENT |
| --- | --- | --- |
| `modular.select/1` | The switch: `0` picks the first input, `1` the second | Empty |
| `modular.sum/1` | Empty | Empty |
| `modular.decibels-to-gain/1` | Empty | Empty |
| `modular.product/1` | Empty | Empty |

The decibels-to-gain node and the product (automation ticket 09) are their ports. The sum's saved input list supplies its arity,
order, ids and names, as the any-set node's does, so a sum whose middle input was
removed reopens with the same gap in its ids, and zero inputs reopens writing 0. What
the nodes pass is execution state and is not saved. Open fails, and the caller's
graph stays as it was, on a switch that is missing, malformed, trailing or other than
0 or 1; on settings or stored content where the kind has none, and stored content for
a select; and on any saved port whose type is not the node's. Save refuses a node
whose ports are not its own, and each codec matches the exact concrete type.

The codecs are outside `primitiveCodecs()` for the soundfont codec's reason: the
Windows editor has no presentation for them, so its Open refuses such a graph with
`open: unsupported node kind`, naming the kind. A client that saves them passes
`valueCodecs()` beside the others, as the DAW does.

### Line representation

`lineCodecs()` holds the codec of the line node in `LineNode.h` (see
[The line node](node-io.md#the-line-node)), which a DAW control's lane is.

| Kind | Settings | CONTENT |
| --- | --- | --- |
| `modular.line/1` | Empty | `floor count`, then `beat value shape tension` per point |

Numbers have 17 significant digits; a value at minus infinity is written `-inf`. The
shape is `0` straight, `1` hold, `2` curve. For example, a volume lane fading from
-6 dB at beat 0 to silence at beat 16 along a curve, then holding:

```
-96 2
0 -6 2 0.5
16 -inf 1 0
```

The points saved are the ones drawn, never the steps the node plays from them, which
are execution state (ADR-0012). Open fails, and the caller's graph stays as it was, on
settings; on a count that is missing, malformed or larger than the content; on a point
missing, malformed or trailing; on a shape other than 0 to 2; and on whatever the
node's constructor refuses from any caller (`checkLine`, `Line.h`): no point, a beat
that is not finite or before 0, points out of beat order, a value that is a non-number
or plus infinity, a tension on a straight or held segment, a curve's tension outside -1
to 1, and a floor that is not finite. Save refuses a node whose ports are not its own:
one transport event input and one float value output.

The codec is outside `primitiveCodecs()` for the soundfont codec's reason, as the value
nodes' are; a client that saves line nodes passes `lineCodecs()` beside the others, as
the DAW does.

### Modulator representation

Status: automation ticket 07 (`.scratch/automation/issues/07-modulators-the-lfo-and-the-envelope-follower.md`);
the LFO's second version, ticket 21 (`.scratch/automation/issues/21-an-lfos-length-and-phase.md`).

`modulatorCodecs()` holds the codecs of the nodes in `ModulatorNodes.h` (see
[Modulator nodes](node-io.md#modulator-nodes)), which a DAW control's modulators are.

| Kind | Settings | CONTENT |
| --- | --- | --- |
| `modular.lfo/1` | The wave's name: `sine`, `triangle`, `square`, `rising-saw` or `falling-saw` | Empty |
| `modular.lfo/2` | `wave unit length phase`: version 1's wave, `beats` or `ms`, the length in that unit and the phase in degrees, with 17 significant digits | Empty |
| `modular.envelope-follower/1` | `channels attack release`, the times in milliseconds with 17 significant digits | Empty |

An LFO one beat long at phase 0 saves version 1, the bytes every LFO saved before it
had a length and a phase, so a project saved before opens and saves again unchanged;
any other LFO saves version 2, `falling-saw ms 350 90` or `sine beats 0.75 0`, and both
versions open. A version 1 LFO opens one beat long at phase 0.

A modulator's rate and depth are value inputs, saved as wires to whatever feeds them;
what it writes, its place in the wave, its envelope and the follower it follows the
transport with are execution state and are never saved. Open fails, and the caller's
graph stays as it was, on a wave that is missing, misspelled or followed by anything in
version 1; on a version 2 wave, unit, length or phase that is missing, misspelled,
malformed or trailing, a unit other than `beats` or `ms`, a length the LFO does not
take, 1/16 to 64 beats or 10 to 60000 milliseconds, or a phase not from 0 to 360
degrees (`nan` and `inf` included); on a channel count,
attack or release that is missing, malformed or trailing, a channel count of 0, or a
time that is not from 0 to 10000 milliseconds (`nan` and `inf` included); on stored
content, which neither kind has; and on any saved port whose type is not the node's,
the follower's input included when its channel count is not the saved one. Save
refuses a node whose ports are not its own, and each codec matches the exact concrete
type.

The codecs are outside `primitiveCodecs()` for the soundfont codec's reason: the
Windows editor has no presentation for them, so its Open refuses such a graph with
`open: unsupported node kind`, naming the kind. A client that saves them passes
`modulatorCodecs()` beside the others, as the DAW does.

### Controller representation

Status: automation ticket 09 (`.scratch/automation/issues/09-controllers-reach-the-instrument.md`).

`controllerCodecs()` holds the codec of the node in `ControllerNode.h` (see
[Controller node](node-io.md#controller-node)), which a DAW track's controller
modulations follow.

| Kind | Settings | CONTENT |
| --- | --- | --- |
| `modular.controller/1` | The controllers it follows, in its outputs' order, named `cc0` to `cc127`, `pitch-bend` and `pressure`, one space apart; empty for none | Empty |

For example, a new soundfont track's node, which follows the seven its instrument's
controls carry, saves `cc64 cc1 cc7 cc10 cc11 pitch-bend pressure`. Its outputs are in
the saved port list, one per controller, each named as its controller. What each
controller holds is execution state and is never saved. Open fails, and the caller's
graph stays as it was, on a name that names no controller (`cc128`, `cc01`, `64`), a
controller named twice, a space too many or too few, outputs other than one per
controller or not named as their controllers, stored content, and any saved port whose
type is not the node's: a transport event input, a MIDI event input and float value
outputs. Save refuses a node whose ports are not its own, and the codec matches the
exact concrete type.

The codec is outside `primitiveCodecs()` for the soundfont codec's reason; a client that
saves controller nodes passes `controllerCodecs()` beside the others, as the DAW does.

### Plugin representation

Status: plugin-hosting ticket 04
(`.scratch/plugin-hosting/issues/04-the-saved-form-the-sound-sheet-and-missing-plugins.md`).

`pluginCodecs(resolver)`, in `modular_plugin_persistence`
(`modular/nodes/PluginPersistence.h`), holds the codec of the plugin node (see
[PluginNode](node-io.md#pluginnode)), `modular.plugin/1`. A plugin is named, not linked
(ADR-0013): the record holds what the plugin is and what the user did with it, and
never where it is installed.

| Settings | CONTENT |
| --- | --- |
| The reference, the state's size, the param inputs, the values set by hand and the sound sheet, one line each | The plugin's state, byte for byte: for VST3 a `.vstpreset` |

The settings of Test Synth with its `Level` set to 0.25 and given an input, as
`tests/fixtures/plugin-project.modular` holds them, before the container quotes them:

```text
plugin "VST3" "6D6F6475546573740000000100000001" "TestSynth.vst3" "Test Synth" "Modular Tests" "1.0.0"
state 192
inputs 1 1
values 1 1 0.25
preset ""
moved 1
param 1 "Level" 0.25 "0.2500"
```

- `plugin`: the reference, each field quoted: the format, the class id (VST3's 32 hex
  digits), the bundle's file name, the name, the vendor and the version.
- `state`: how many bytes the state is; CONTENT holds exactly that many.
- `inputs`: how many params have a value input, then each one's id, in the order of
  their ports. Each port's name and id are in the saved port list.
- `values`: how many params were set by hand (`setParam`), then each one's id and value,
  in id order. They are saved beside the state because a plugin's state holds a value
  set while no Engine runs only once a block has run. Each is the value the plugin
  holds for the param at Save, so a knob turned in its own window or a state set after
  the value is what reopens; a missing node writes what it was given.
- `preset` and `moved`: the [sound sheet](../CONTEXT.md), what a person can read of the
  sound without the plugin: the preset's name the plugin reports, empty for none, then
  how many params are moved from their defaults, and a `param` line for each, with its
  id, name, value and the plugin's own text for it.

Values are 0 to 1 with 17 significant digits; numbers are classic-locale decimal and
text is `std::quoted`. The node's kind and width are read from the saved ports: an
instrument's inputs start with `midi` (`event<midi>`) and the seven control inputs, an
effect's with `in` (`audio<1>` or `audio<2>`); the param inputs, `value<float>` each,
follow, and the one output is `out`, as wide as the node.

**Save** asks each plugin for its state and works its sound sheet out from the plugin
as it is now, so a knob turned in the plugin's own window, which no value set records,
is still saved as it is. A missing node writes back what it was opened with: its
reference, state, ports, values and sheet, byte for byte.

**Open** builds each node through the resolver, as a link codec reads files through its
loader. An installed class, or one that replaces the saved id, loads with the saved
state, then the saved values; a value for a param the installed plugin no longer has is
dropped with the param. A class the resolver cannot find, one that will not load and
one that refuses its state open as a missing node with its warning (`cannot find Test
Synth (Modular Tests 1.0.0)`), so the rest of the graph opens and plays: a missing
instrument is silent and a missing effect passes its input through. Installing the
plugin repairs the project at the next Open. A build with no format, such as the `web`
build, opens every plugin as missing and saves each back unchanged.

**Formats.** The saved form knows its formats by name, whether or not the build can load
them: VST3, whose class ids are 32 hex digits. A later format adds its name and the
shape of its ids here.

Open fails, and the caller's graph stays as it was, on:

- settings that are malformed, missing a line or followed by anything:
  `open: invalid plugin settings`;
- a format the saved form does not know: `open: unknown plugin format CLAP`;
- a class id that is not 32 hex digits: `open: a VST3 class id is 32 hex digits`;
- stored bytes of another size than `state` gives:
  `open: a plugin's state is not the size its record gives`;
- a param given two inputs, two values, or two lines on the sheet:
  `open: a plugin param has one value input at most`,
  `open: a plugin param has one value set at most`,
  `open: a plugin's sound sheet names a param twice`;
- a value outside 0 to 1, `nan` included: `open: a plugin param's value is from 0 to 1`;
- ports that are neither an instrument's nor an effect's with as many param inputs as
  `inputs` gives, or an output that is not one or two channels wide:
  `open: a plugin node's ports are not an instrument's or an effect's`.

Save refuses a node whose ports are not its own (`save: a plugin node's ports are not
its own`) and a reference the saved form cannot name, with the same words as Open but
`save:`. The codec matches the exact concrete type. It is outside `primitiveCodecs()`
for the soundfont codec's reason, and holds the resolver, so a client builds it for
each Open, keeps the resolver alive while Open runs and passes it beside the others.
The graph editor passes it beside `primitiveCodecs()`, with its plugin list as the
resolver, or in a build with no format one that finds nothing (`editorCodecs()` in
`apps/graph_editor/PluginHosting.h`; see
[graph-editor.md](graph-editor.md#host-a-plugin)).

**Size.** CONTENT is hex, so the file's 256 MiB holds about 128 MiB of plugin state in
all. Save past it names the node whose record takes the most, as
[the container](#representation-modular_graph-3) does for any node, and a client that
knows the node names its plugin. The SDK's example plugins keep a few hundred bytes;
a real plugin's state of tens of MiB would reopen how state is stored.

## Edit calls and the journal

`Workspace` is also how an app changes a project (ADR-0010). Its edit calls cover
every change to an authored graph and its annotations, and each names the graph it
works in by a graph path, so it reaches any depth of supernode; an empty path is
the top graph and `graphAt(path)` returns the graph a path leads to.

| Call | Change | What undo needs from it |
| --- | --- | --- |
| `addNode<T>(path, args...)`, `addNode(path, build)` | adds one node | the node |
| `removeNode(path, node)` | removes an unwired node (RESTRICT) | the node, its entries |
| `connect(path, ...)`, `disconnect(path, node, port)` | makes or cuts a wire | the wire's place |
| `addPorts(path, node, add)` | runs the caller's step that adds ports | the new ports |
| `removePort(path, node, port)` | removes an unwired port (RESTRICT) | the port, its entries |
| `changeSetting(path, node, apply, revert)` | runs the caller's `apply` | `revert` |
| `setAnnotation`, `removeAnnotation` | writes or removes an entry | the old value |
| `deleteNodeWithConnections(path, node)` | cuts a node's wires, then `removeNode` | all of those |

- **Batches.** `beginBatch(label, mergeKey)` opens a batch, and every edit call
  until `commitBatch()` or `rollbackBatch()` is recorded in it. A commit keeps the
  batch as one undo step. A rollback plays it backwards and forgets it. Each edit
  call makes its whole change or throws having made none, so a batch can be rolled
  back after a call in it threw. One batch is open at a time; a batch call out of
  turn throws `std::logic_error`.
- **Undo and redo.** `undo()` plays the newest committed batch backwards and
  `redo()` plays the newest undone one forwards. Each returns the batch's label,
  opaque text the workspace only stores, or nothing when there is no such batch.
  Committing a batch drops whatever could have been redone; a batch that recorded
  nothing is no step and drops nothing. `canUndo()` and `canRedo()` say whether
  there is a step.
- **The same objects.** A node a batch removed stays alive in the journal, and so
  does one whose addition was undone. It returns as the same object, with its id,
  its ports' ids, its content, whatever it had loaded and its annotations. A
  removed port returns with its id at its old place and the node is told
  (`Node::portRestored`); what a node kept about a port, it keeps itself. A cut
  wire returns at its place among the graph's wires.
- **The same bytes.** Undo also sets each graph's `NEXT` back to what it was, so a
  project saved before a batch and after its undo is the same bytes, and likewise
  after the batch and after its redo. An id is therefore minted again when the
  batch that first minted it was undone and then dropped by a newer batch, or was
  rolled back. Nothing in the project can name such an id, because the journal
  took out everything the batch made; an app must not keep one either. Within the
  steps the journal still holds, an id only ever names the object that had it.
- **Settings.** The workspace does not know what a node's setting is. The caller
  supplies two steps, each given the graph and the node's id: `apply` runs now and
  at redo, `revert` at undo and rollback. Neither may add or remove a port.
- **Ports.** A node adds its own ports, each kind in its own way, so `addPorts`
  takes the step that does it and records the ports that appeared. A supernode's
  ports are its boundary nodes: add and remove those with `addNode` and
  `removeNode` on the inner graph. Removing a boundary node also cuts the wires on
  the port it exposed, in the graph that holds its supernode, and returns them; one
  undo brings back the port and those wires.
- **Merge keys.** A batch committed with the same non-empty merge key as the batch
  committed just before it joins that batch: one undo step, under the later label.
  Nothing joins a step that undo or redo has walked, and nothing else ends a run,
  so each gesture needs a key of its own.
- **Outside a batch.** An edit call with no batch open is applied, is not recorded,
  and empties the journal, since the steps it held no longer describe the project.
- **Around the calls.** An edit made on `graph()` or on a node directly is not
  recorded. An undo or redo that meets one may be refused; it then puts back what
  it had played, leaves the project as it stood and throws.
- **Lifetime.** The journal is never saved. `clearJournal()` empties it, a
  workspace that Open built has none, and assigning a workspace over another
  replaces the journal with the rest.
- **While running.** Undo, redo and a rollback are structural edits like any other
  (ADR-0011): made between two blocks and followed by a recompile. A node the
  journal keeps is shared with it, not copied. If no recompile came while the node
  was out, the Engine carries it on; if one did, the Engine released it, and the
  same object starts a new running life when it returns.

The kernel gives the journal four small things on `Graph`, none of which names a
medium: `removeNode` returns the node, and `reinsertNode` puts that object back
under its id; `removePort` returns the port, and `reinsertPort` puts it back;
`disconnect` returns the wire's place, and `connect` takes one;
`setNextIdentity` sets the id counter, refusing a value at or below an id the
graph holds.

## Verification

Journal coverage, with test-only nodes two supernodes deep, checks that the saved
bytes before a batch are those after its undo, and those after it are those after
its redo, for each kind of change and for several in one batch. It also checks a
rollback after an edit call threw, that a removed node and a removed supernode
return as the same objects with their ids, content and annotations, merge keys,
redo dropped by a new batch, an edit call outside a batch, a workspace replaced by
Open, an undo refused part-way, a render that is the same before a batch and
after its undo at three block sizes, and a removal undone across a recompile.

Real-graph tests exercise settings, layout, topology, all surviving IDs and names,
middle-port deletion, later growth, trailing deleted IDs and exhausted allocation.
After loading, new signal/sink nodes drive the reconstructed constant/gain/mixer
through Engine and verify actual samples. Corrupt-content tests retain the caller's
original graph. File tests cover Unicode paths, replacement and failure preservation.

Version coverage opens the version 1 and version 2 fixtures and checks every
node, port, wire and position against literal values. Saving either writes
version 3, which reopens with the same ids, names, types, wires and annotations
and leaves the fixture's bytes unchanged; the version 2 fixture's saved bytes are
checked whole. Annotation coverage sets, reads, replaces, removes and lists
entries on nodes and ports, checks the exact bytes Save writes, also under a
global locale that groups digits, and checks that a deleted node's and a removed
port's entries reach no file, whether the workspace or the graph removed them. A
hand-written file with another app's keys reopens and saves with them unchanged. Every Open failure
listed under [The app part](#the-app-part) is checked by its message, with the
caller's graph kept.

Supernode coverage saves a graph with a supernode inside a supernode, exposed
ports both ways and an annotation at every depth, and checks the exact bytes. The
reopened graph keeps every inner node, boundary node, port id, wire and
annotation, saves the same bytes again, and mints above each inner graph's own
history. A graph with a test-only audio source two supernodes down renders the same
samples after reopening at three block sizes. Annotations are set, read, listed and
removed by graph path, and deleting a supernode drops those under it while a second
supernode with the same inner ids keeps its own. Every Open failure listed under
[Supernodes and boundary nodes](#supernodes-and-boundary-nodes) and a path that
leads nowhere are checked by message with the caller's graph kept, and the nesting
limit is checked on both sides. The version 3 fixture opens and saves its bytes
unchanged, and the editor's app test opens a supernode file and keeps its graph. A test-only node with an `audio(80, kMel)` output round-trips with its
subtype and still refuses an `audio(80)` input. Audio ports saved with zero
channels, in either version, and version 2 ports with a lost or gained subtype or a
channel count on a value port fail Open without replacing the graph.

The actual Windows app tests cover Save/Open and Save As, restored layout/settings,
both older fixtures opened with their saved layout and saved as version 3,
Edit after Open from Run, unchanged saved content during processing, unsaved choices
for New/Open/Close, cancelled Save, real Windows sharing-violation failures,
unsupported Save, invalid Open, no autosave, Discard and Save while closing a running
graph. The normal Debug/Release CTest suites include identity/supernode regressions
and the kernel and workspace purity check.

Owned-content coverage adds source-file removal, parsed tempo/channel-message
round trips, MIDI times that need all 17 digits checked against the bytes an
earlier Save wrote, fresh deterministic MIDI/audio comparison at several block sizes,
idle reload after an active/pending-control Save, stored PCM through a test codec,
allocator identity gaps, malformed content and import repair. The app smoke path
also closes and reopens in a fresh process after removing the import source.

Soundfont coverage builds its own SoundFont 2 files in memory
(`tests/SoundFontTestFiles.h`). It saves a node loaded from a path, deletes the
file, and checks the saved CONTENT is the file whole, trailing bytes included.
The reopened node keeps its preset and voice limit and renders the same samples at
two sample rates and four block sizes. It also covers an empty node reopened and
then loaded, saving during Run, every Open failure above, the exact-type and port
checks, and the refusal by `primitiveCodecs()` alone, both through `openGraph`
and through the actual editor's Open.

Linked soundfont coverage serves files from memory through the loader. It checks
the saved record, the relative path from several folders, absolute and relative
alike, and that Save reads no file. A reopened linked node renders the same samples
as the same graph saved whole, at two sample rates and four block sizes. With the
file missing, truncated, empty or lacking the preset, the graph opens, prepares,
renders silence, returns one warning naming the file, and saves the same bytes
again; the missing file is rendered at both rates and three block sizes, and
putting it back repairs the graph at the next Open. It also
covers the refusals above, a node never given a file, which still refuses to
prepare, every malformed setting, and on Windows a file on another drive. One test
uses real files through `linkedFilesBeside` and deletes the soundfont.

Event-merge coverage saves a merge fed by two MIDI blocks, with its middle input
removed and one appended, and checks the saved records. The reopened node keeps its
subtype, its inputs in order with their ids and names, its output and its wires, and
renders the same events in the same order at three block sizes; growth after Open
mints above the saved history. It also covers a merge with no inputs, every Open
failure above, the exact-type and port checks, and the refusal by `primitiveCodecs()`
alone through `openGraph`.

The timeline, mixer, value, line, modulator and controller codecs are covered beside
their nodes' tests. Each test file checks that the nodes save their settings and reopen
with their ports, and that malformed content fails Open and keeps the caller's graph;
all but the line node's, which compares its points, also check that a reopened node
plays as the authored one. The timeline's tests check which version a timer and a loop
node save, and that version 1 of the timer, the clip and the loop node still opens.

Plugin coverage, `plugin_persistence_tests`, runs in every build. With no format it
checks a missing node's exact record and its byte-for-byte round trip, opens
`tests/fixtures/plugin-project.modular`, a project a build with Test Synth saved, where
the synth is not installed: the synth is missing, silent and says so, keeps its inputs,
values and sheet, the sibling plays on at six block sizes, and Save writes the file's
bytes again. A missing effect reopens as an effect and passes its input through. Every
Open refusal above is checked by its message, before the resolver is asked for the
plugin, and so are Save's. With the VST3 format, on Modular's fixture plugins, it checks
that this Save writes that fixture's bytes; that Test Synth with a value set and an
input, and another fed by a value's steps, and Test Delay with its delay set, reopen and
play their documented output at six block sizes; that Test Gain set by hand, then moved
by a knob in its own window or by a state, reopens at the later value; that the received project saves back
unchanged and, opened again where Test Synth is installed, sounds as before; the sound
sheet of Test Gain after a value set and after a knob turned in its own window, and Test
Big State's preset; and the size limit with Test Big State, 10 MiB at the top, 120 MiB
inside a supernode and 1 MiB after, which names the node inside, neither the first nor
the last.
