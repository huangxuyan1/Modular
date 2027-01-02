# Modular

The ubiquitous language for Modular: a minimal graph runtime from which DAW-like
applications are meant to emerge. Terms here are the canonical vocabulary; `docs/adr/` and
`docs/project-foundations.md` hold the decisions, this file holds the words.

## Language

**Modular**:
The whole thing: a *language* for stream processing, with a compiler and a runtime, plus a
standard library and the tooling above it. Not "the engine" — that word understates a
language and collides with the `Engine` class.
_Avoid_: the engine (as a name for the product), the framework

**Kernel** (`modular_kernel`):
The language itself: graph, typed ports, connection rules, compile, block loop. Deliberately
the smallest layer; names no media concept, grep-enforced.
_Avoid_: core, runtime, engine

**Workspace** (`modular_workspace`):
The media-neutral authoring layer that holds an authored graph, its annotations and
reusable editing behavior for interchangeable clients (DAW, CLI, script, RPC). It stores
annotations and runs an app's constraint checks without knowing what either means.
Hosts mechanism; the app supplies policy and content.
_Avoid_: shell, session, host, the engine

**Engine**:
The class, and only the class: one instance per compile, built from a Graph, discarded on
edit. `process()` and `streamTime()`. Owns wiring tables and storage — never node state,
which belongs to the Graph.
_Avoid_: using it for the product or for any layer

**Command**:
A reified mutation of the authored graph exposed by Modular to its clients; the GUI
invokes this shared behavior. It is the representation behind undo, atomic batching,
logging and scripting; queries and lifecycle calls are not commands. A command is one
atomic batch: it happens whole or not at all, and the journal records it.
_Avoid_: action, transaction, edit (as the type name)

**Journal**:
The record the workspace keeps of what each command changed in the authored graph and its
annotations, in order. Undo and redo walk it. It lasts as long as the project is open and
is never saved.
_Avoid_: history (a view of it), undo stack, log (the console's lines)

**Gesture**:
A run of commands from one continuous control, such as a fader drag, sent while it moves so
it is heard. Each carries the gesture's merge key, so the journal keeps the run as one step
of undo.
_Avoid_: drag (one kind of gesture), transaction

**Structural edit**:
A command that changes which nodes, wires or ports the authored graph has, so the graph
must be compiled again before it is heard.
_Avoid_: topology change, rewire

**Value change**:
A command that changes a number a running node reads, such as a track's volume, and
nothing about the graph's shape. It is heard without a compile.
_Avoid_: parameter change (a param is a plugin's), tweak

**Template**:
A function that issues commands to build a subgraph — `makeTrack(ws)` and nothing more
ceremonious. Lives in the app that names it (`apps/daw/`), never in the workspace, because
its vocabulary is media vocabulary.
_Avoid_: preset, macro, factory

**Primitive node**:
A node whose behavior is defined in code. It is a *type*: instances reference it, and its
behavior follows the code — projects pick up changes when the code changes.
_Avoid_: built-in node, native node

**Supernode**:
A node whose implementation is an embedded graph it owns *by value* — a snapshot taken when
placed. Externally indistinguishable from a primitive node (ports only); later edits to the
source it was copied from do not propagate. Flattened away at compile.
_Avoid_: group, macro, subpatch, definition

**Boundary node**:
An ordinary-looking node inside a supernode's inner graph that marks one exposed port; the
supernode's outer face is derived from its boundary nodes. Never executes — the compiler
splices it out by rewiring through it. Exposure is wiring, not configuration.
_Avoid_: port mapping, inlet/outlet (as kernel terms), proxy port

**Role**:
A named contract a supernode declares it fulfils, such as the DAW's track role: what a
supernode has instead of a type. A supernode fulfils a role only while it declares it and
passes the role's check, which may look at its ports, the other roles it fulfils and what is
inside it. One whose ports and contents happen to match but that declares nothing never
fulfils it. A primitive node is known by its type and has no role. The role's name and its
check belong to the app that defines it.
_Avoid_: interface (a node's C++ API), type, kind, tag

**Authored graph**:
The graph as the user built it, with supernodes intact and nodes, ports and connections
available for authoring. The single source of truth from which execution and views are derived.
_Avoid_: patch, project graph

**View**:
A pure function of the authored graph and its presentation data, such as an arrangement,
a piano roll or a mixer. It holds nothing the graph does not, apart from where the user
is looking: window size, scroll position, zoom and what is selected.
_Avoid_: display (as somewhere state lives), shadow model

**View data**:
The DAW's one structured reading of a project, from which every text view is printed and
every pane of its window is drawn. It has one stable serialized text form. Read again
after each change; never saved.
_Avoid_: view model, model (as something kept beside the graph)

**Annotation**:
An entry an app keeps on a node or port, such as a track's name or its order, saved in the
app part of the project beside the graph. Modular stores it without reading it, and it never
changes what is heard. It describes its own node and never names another; it is dropped
with its node and kept by apps that do not know its key. Declaring a role is writing one.
_Avoid_: metadata, tag, property

**Constraint**:
A rule an app checks over the whole project, such as "a track has one audio output" or
"exactly one master bus". App code, never project data. Unlike the kernel's connection
rules, which always refuse, a project can hold a constraint's violations: it opens and
reports them, and the app decides whether an edit that would add one is refused or warned
about.
_Avoid_: invariant (for an app's rule), validation rule

**Violation**:
What a constraint's check reports: which nodes break which rule. A project with violations
still opens, plays and shows everything.

**DAW system**:
The DAW as behavior on Modular: an authored graph built by templates, edited by commands
and shown through views, apart from any app that draws it. Its claims are proved through
scripts and text views. The GUI that people make music in is a separate effort that
represents the system and never decides whether one of its claims holds.
_Avoid_: the DAW app, the GUI (for the system)

**First-users milestone**:
The point at which the user judges the DAW system, with a GUI to use it, good enough to hand
to other people. A milestone, not an end: after it, what those people ask for joins the
roadmap as adversary apps.
_Avoid_: terminal claim, finish line, v1

**Graph persistence**:
Saving and reconstructing an authored graph, its settings and stored node content through
Modular's shared facilities. Generated signals and in-flight processing are transient.

**Stored node content**:
Data a node retains as part of the authored graph, such as a clip's notes. It is saved with
the node. Source material is not stored: see linked file.

**Linked file**:
A file a node reads its source material from, such as a soundfont or recorded audio. The
project names it by a path relative to the project file and never copies it in. What the
user authors, such as a clip's notes, is stored node content instead.
_Avoid_: asset, external content, embedded file

**Generated signal**:
The transient events, audio samples or values emitted while a graph runs.

**Graph session** (GUI app):
An open authored graph being worked on in the GUI. Its graph can be saved and later
reopened or reused inside another graph as a supernode.

**Take**:
The audio collected by the current WAV recorder between an accepted Start and Stop.
Each completed take is saved as its own WAV file.

**Executed graph**:
The graph the engine actually runs: supernodes flattened, ports fixed as the compile found
them, delay inserted by the compiler. Never edited directly; always derivable from the
authored graph.
_Avoid_: runtime graph, compiled patch

**Compile**:
The step that turns the authored graph into the executed graph (today: flattening, topo
sort, delay compensation and storage allocation in the Engine constructor). It also
resolves ids into whatever dense form the engine wants — unobservable from outside, since
no node names another.
_Avoid_: bake, freeze (nothing is frozen; the compiled form is a snapshot)

**Recompile**:
Building the next Engine from an edited graph and the running Engine, between two blocks.
Nodes in both are carried over, new ones are prepared, removed ones are released, and
stream time goes on (ADR-0011). Building an Engine with no running Engine is a compile.
_Avoid_: rebuild, restart, hot swap

**Delay compensation**:
The delays a compile adds so that every path into a join arrives together, whatever
latency a node on one of them reports. Nobody sets it; a latency that changes is lined up
again at the next recompile.
_Avoid_: PDC, latency compensation

**Path latency**:
The latency of the longest path into a node: the sum of what the nodes on it report.
Every input of the node is heard that late, so a client asks it of the node it hears.
_Avoid_: total latency, plugin delay

**Tail**:
How long a node goes on sounding after its input falls silent, as a reverb rings. Tails
add along a path: an echo after a reverb rings for both.
_Avoid_: release (a node's release ends its running life), decay

**Running life**:
The stretch from a node's `prepare` to its `release`. It spans every recompile that
carries the node over, so a node is prepared once and released once however often the
graph around it is edited.
_Avoid_: session, playback (the kernel knows no playback)

**Variable arity**:
A node configuration that sets how many ports of a kind the node declares (e.g. a mixer's
input count). Changing it is a graph edit → recompile; the runtime never sees it change.
Since ADR-0004 it need not be set at construction — a node may add and delete ports for as
long as it is being authored.
_Avoid_: dynamic ports, fan-in

**Port id**:
A port's identity, minted by the graph its node lives in and never reused. What a connection
names on both ends. A port's *position* in `inputs()`/`outputs()` is display order only —
ordering, never identity, so deleting one port cannot silently repoint a wire onto another.
A supernode's outer port id is the port id of the boundary node backing it.
_Avoid_: port index, port number, slot

**Id source**:
The per-graph counter minting node and port ids. Owned by the graph but separately allocated,
because `Graph` is movable and a supernode holds one by value — a node holding a `Graph*`
would dangle. Its high-water mark is part of a saved project: reusing an id after a reload
would resurrect a wire onto the wrong port. The journal's undo sets it back with the rest
of the graph, so a project is the same bytes before a command and after its undo.
_Avoid_: allocator, registry, id pool

**Plugin**:
Installed software in a plugin format, VST3 today, that a node hosts to make or change
sound. A project names a plugin by what it is, never by where it is installed, and keeps
its state as stored node content (ADR-0013). A plugin that cannot be found is missing: it
says so and keeps its state, and is inert, a missing instrument playing silence and a
missing effect passing its input through (ADR-0013 as amended 2026-12-18).
_Avoid_: VST (one format's name, and a trademark), device (Modular's word for the sound
card), linked file (a plugin is named, not linked)

**Sound sheet**:
What a person can read of a plugin's sound, written beside its state at every Save: the
preset's name when the plugin reports it, and every param moved from its default, with
its value in the plugin's own words. A missing plugin keeps its sheet as it was loaded,
so someone without the plugin can rebuild the sound by hand.
_Avoid_: preset (a plugin's own saved state), patch notes

**Plugin window** (GUI app):
A plugin's own interface, opened by an app in a floating window of its own, one per
plugin. A plugin with none, or whose own will not open, or any plugin on request, gets
the **generic window** in its place: a slider per automatable param, in the plugin's own
words, under a box that filters them by name. Whether either is open is where the user
is looking, not part of the project.
_Avoid_: editor (VST3's word for the interface), plugin GUI

**Param**:
A knob *inside* a hosted plugin, in that plugin's own vocabulary. Not a port. Which params a
node exposes as ports is the node's private business, changed by command while the node sits
in the graph — no plugin can enumerate all of its params up front, so a port per param is not
available. Nothing in the kernel knows the word.
_Avoid_: parameter (as a kernel term), control, knob

**Port group**:
A presentation-level bundle of single-connection ports that reads as one multi-input port
in a view. The kernel knows nothing of groups; every connection underneath is one-to-one.
_Avoid_: multi-port, bus input

**Stream time**:
The engine's monotonic frame counter; never jumps, and goes on across a recompile. The
only time the kernel knows.
_Avoid_: sample position, transport time, playhead

**Timeline position**:
Where in a project the user is reading; jumps on seek, wraps on loop. User-space — a
projection nodes compute, not a kernel quantity. The draggable playhead displays it.
_Avoid_: playhead (that's the UI widget), song position

**Beat**:
One quarter note. The unit of a timeline position, a clip's start, a note's time and its
length. It does not change with the time signature. Only where a position is typed or
printed as a bar and a beat, `9:4`, does the beat after the colon count the bar's own beat,
the note its time signature's denominator names: the fourth eighth of a bar of 6/8.
_Avoid_: tick, pulse, count

**Tempo**:
How many beats pass in a minute. It decides when each beat is heard, so it is authored data
of the project, never an annotation.
_Avoid_: BPM (as the concept's name), speed

**Bar**:
A group of beats that a view shows and a user types, as many as the time signature in force
gives it; the bar before a change may be short. Never stored: a position is kept in beats.
_Avoid_: measure

**Time signature**:
How many beats a bar holds from a bar on: a numerator over a denominator, numerator × 4 /
denominator beats, since a beat stays a quarter note. The denominator names the bar's own
beat, which a typed or printed position counts in the bar. The timer holds them as a list of
changes, each at a beat, which keeps its beat when an earlier one changes. Nothing heard
depends on one.
_Avoid_: meter

**Transport**:
The part of a project that says when the timeline runs and from where. It is ordinary nodes
in the authored graph, not a kernel service. In the DAW it is a supernode declaring the
transport role that holds the timer node and the loop node, with one transport output that
feeds every track; a project saved before that has a bare timer node in its place.
_Avoid_: playback engine, sequencer

**Timer node**:
The node that holds a project's timeline position and tempo and tells the tracks when to
play from a beat and when to stop. An app sets it; nothing in the kernel knows it.
_Avoid_: clock (the kernel's stream time is the only clock), playhead

**Loop node**:
The node between the timer node and the tracks that sends the timeline back to the start
of a range each time it reaches the range's end. Switched off, it passes everything
through unchanged.
_Avoid_: cycle (no wire runs backwards), repeat

**Main output**:
The node where a project's sound leaves the graph. It holds no device: whatever runs the
engine takes each block from it, for the sound card or for a file.
_Avoid_: master, audio device, speaker node

**Instrument**:
The DAW role of a supernode that turns MIDI events into audio. A track holds one between its
clips and its output.
_Avoid_: synth, sound source, plugin (each is one kind of instrument)

**Effect** (DAW):
The DAW role of a supernode that takes audio and gives back audio, such as a reverb or a
limiter. Effects sit in effect chains.
_Avoid_: insert (a slot, not what fills it), FX, processor, plugin (one kind of effect)

**Effect chain** (DAW):
Effects in order, each feeding the next. A track holds one between its instrument and its
mixer strip; the song holds one between the mix of all tracks and the main output.
_Avoid_: inserts, insert chain, FX chain, rack (a rack holds chains side by side), bus

**Clip window**:
The part of a clip's content that the clip plays: from its content offset, for its
length, placed at its start on the timeline. Trimming moves an edge of the window and
keeps every message; a split is a copy and two trims. An imported clip's window is its
whole file.
_Avoid_: region, crop (the content is not cut); window alone (the DAW's window is the GUI)

**Mixer strip**:
The small nodes a track holds between its instrument and its audio output: a volume gain,
a pan node and a mute-and-solo gate, each fed down a value wire, and a level meter. Known
by that chain of wires alone, read from the audio output, and the solo flag's value
source; volume, pan and mute are controls, so what feeds their inputs, a value source or
a control's chain, is no part of it. A track made before strips existed has none and
plays as it did.
_Avoid_: channel (a MIDI word), fader (one control of it), bus

**Level stage**:
The gain node inside a soundfont instrument, after its soundfont node, fed down a value
wire from a value source there. It is set from the preset whenever the sound is chosen,
so that the preset plays at a normal DAW level and the track's fader at 0 dB means that
level. Known by its wires alone. An instrument made before level stages has none and
plays as it did.
_Avoid_: normalization (no rendering is measured: the level is read from the preset's
zones), trim, makeup gain

**Solo node**:
The one top-level node every mixer strip sends its solo flag to, which says whether any
track is soloed and sends that back into every strip's gate.
_Avoid_: solo bus, solo group

**Control** (DAW):
A value input that the DAW lets a user automate or modulate, such as a track's volume or
an instrument's sustain. One wire feeds it, and automation and modulation reach it as
small nodes on that wire. A DAW word: the kernel and the workspace see a value input.
_Avoid_: parameter; param (a plugin's own knob, which becomes a control only once its node
exposes it as a port); knob (one way a view draws a control)

**Automation** (DAW):
An authored curve along the timeline that a project plays back: a control's value, the
tempo or the time signature. Saved with the project and kept in beats, so a tempo change
moves it with the music. A DAW word, like the three around it.
_Avoid_: envelope, automation clip (other DAWs' words for it)

**Lane** (DAW):
One automation as the user draws it: points along the timeline and the shape of each
segment between them, for one control of a track, the tempo or the time signature. The
project holds the points; the steps heard are worked out from them as it plays.
_Avoid_: envelope, automation clip, curve (the shape of one segment)

**Override** (DAW):
A lane switched off because the user moved its control by hand. The control holds the
value set by hand until the lane is re-enabled. Saved with the project, since it changes
what is heard.
_Avoid_: bypass (a plugin's), disarm

**Modulation** (DAW):
A running signal combined with a control's value as an offset or a scale, such as an LFO
moving a track's pan. How it is wired is saved; its output never is.
_Avoid_: automation (authored and played back, where modulation is generated), CV

**Modulator** (DAW):
What makes modulation for a control: an LFO that follows the beat or keeps its own
time, an envelope follower on a track's own audio, or the controllers in a track's
clips.
_Avoid_: modulation source, mod

**Length** (an LFO's):
How long one cycle of an LFO takes, chosen by the user in one of two units: in beats,
one of a musician's lengths, 1/8 to 16 beats, straight, dotted or triplet, so it stays
on the beat through every tempo; or in milliseconds, so it keeps its own time. Its rate
then counts cycles in each length, 1 by default. Its **phase**, 0 to 360 degrees, is
where in the cycle the wave starts.
_Avoid_: rate or speed for what the user chooses (a rate in cycles per beat is what a
length replaced); period; sync and free (other instruments' words for the two units)

**Controller** (DAW):
A value a clip's MIDI sets on each channel and that holds until set again: a control
change by its number, such as `cc64`, the sustain pedal, or the pitch bend or the channel
pressure, named `pitch-bend` and `pressure`. The DAW turns a controller into a control's
value.
_Avoid_: CC (only the control changes); controller in VST3's sense (a plugin's edit
controller); controller for one message (a controller message)

**Controller message** (DAW):
One MIDI message in a clip's content that sets a controller on a channel at a beat: a
control change, a pitch bend or a channel pressure. Named by its number among its
controller's messages in the clip, by beat, as a note is among the clip's notes.
_Avoid_: CC message (for a pitch bend or a pressure); automation point (a lane's)

**Chase**:
What a clip sends first when it starts playing from a beat, at Play, a seek or a loop's
wrap, and when it is played into its window's start: the last controller message of each
controller and channel its content sets before that beat, the part before the window
included. So the values set before a passage hold in it, and the second half of a split
keeps a pedal held across the cut. A clip whose window has ended chases nothing.
_Avoid_: catch-up, resend; chasing notes (a note begun before the beat is not sounded)

**Note**:
What a DAW user edits in a piano roll: a start and a length in beats, a key, a velocity
and a channel. A clip keeps it as the MIDI messages that start and end it: a note-on
paired with the next note-off of its channel and key, the oldest waiting note-on first;
one with no note-off ends at the end of the clip's content. A note has no id: it is named
by its number in its clip's notes view, by start and then key.
_Avoid_: event (the kernel's word for anything at an instant), MIDI note (for the pair
of messages)

**Audition**:
Sounding one key on a track's instrument so the user hears it, as the piano roll's
keyboard does. It changes nothing in the project and is no step of undo. The key goes
through the track's live notes into its own instrument and strip.
_Avoid_: preview (the GUI's word for what a drag shows until its command has run)

**Live notes**:
A track's source of notes that come from no clip: a live event node merged with its
clips, which the DAW session writes between blocks, as an audition does. It saves
nothing it was sent.
_Avoid_: input track, MIDI input (recording's words, for notes that come from a device)

**DAW session**:
One open project together with what runs DAW commands on it, given as text. The command
line and the DAW's window each hold one. Not the workspace, which it owns, and not the
graph editor's graph session.
_Avoid_: session (alone), document

**Console**:
The pane of the DAW's window that lists every command line the window sent with its
reply, and takes typed commands. Its lines are a script.
_Avoid_: log, terminal

**Chain** (GUI app):
A track's instrument and its mixer strip, in the order its sound passes through them, as
the DAW's window draws them left to right in its Device tab; plugin effects will join
between the two. Read from the graph, which already holds them in that order; nothing of
it is saved.
_Avoid_: device, device chain, rack (Modular's device is the sound card, and Device is
only the tab's label); chain alone where a control's chain, the select and sum before its
input, could be meant

**Node warning**:
Something a node reports about itself that the user should know and that does not stop it
running, such as a linked file it cannot find. Derived, never saved.
_Avoid_: violation (an app's rule broken), error or failure (a node that cannot go on, which
stops the run)
