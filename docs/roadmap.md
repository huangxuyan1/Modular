# Roadmap

An ordered list of falsifiable claims. Planning for it happens on the wayfinder map at
`.scratch/roadmap/map.md`; this file is the running output, sharpened as each map ticket
resolves.

## First-users milestone

> A recognizable DAW runs on Modular while (a) the purity grep still returns nothing, and
> (b) the DAW stores nothing outside the authored graph, and every view is derived from it.
>
> **Falsified by:** any DAW feature that forced a media concept into the kernel or the
> workspace, or that needed out-of-band storage.

*Renamed from the terminal claim by map ticket 05, 2026-11-27.* This is where the user
judges it a DAW and hands it to other people, not where the roadmap ends. After it, what
those people ask for joins this roadmap as adversary apps instead of being designed up
front.

**"Recognizable" is a task, not a checklist.** From an empty project, record and write a
1–2 minute song with drums, bass, keys and one audio track, mix it with effects and
automation, export a WAV, then reopen the project and find everything as it was left. The
task needs multitrack arrangement of MIDI and audio clips, a piano roll, a mixer with sends
and buses, automation lanes, VST3 hosting, recording, loop playback, offline bounce and undo;
punch-in, freeze, comping, time-stretching, notation and video are out for now. Edits made
during playback must be heard within a few blocks without dropouts, at a scale of at least
16 tracks, 8 plugin instances and 5 minutes at 48 kHz with a 256-sample buffer.

Half (a) is already under continuous automated test: `scripts/check_kernel_purity.sh` runs
as a ctest test. Half (b) makes the "graph is the single source of truth" bet checkable the
same way. Every view is a pure function of the authored graph, so a CTest test saves a
project, reopens it in a fresh process and compares every view's serialized state byte for
byte.

**The DAW system and its GUI are two problems.** Every claim on this roadmap is proved
without a GUI, through scripts and text views. The milestone needs both: the DAW system
passing the task, and a GUI good enough for the user and others to make music in. The GUI is
planned as its own effort, and which app carries it is decided there. The features arrive one
claim at a time, starting with the walking skeleton, now proven below. Ticket 05
has the full answer.

Two sharpenings, both from resolved map tickets. **"On Modular", not "on the engine"** —
"engine" as a product word retired with ticket 02; `Engine` is the class, and Modular is the
language plus its compiler, runtime, standard library and workspace. The purity clause now
covers the workspace too, since a media word there would foreclose non-music tools. And
**"derivable" needs splitting**: ticket 01 found that a plugin's opaque state is storable in
the graph but not derivable from it, so the claim must distinguish *authored* data from
*derived* data or hosting a plugin falsifies it by definition. The plugin-hosting grilling
settled the wording on 2026-12-14: half (b) reads as quoted above, a plugin's state is
authored data stored in its node, and the plugin itself is named, never linked (ADR-0013).

## How to read this

**The unit is a claim, not a sprint.** One claim, phrased so it could be false. Sized by
cutting, never by extending — a big area becomes several claims. Each closes with a commit
whose subject *is* the claim.

**Committed near, ordered far.** The head claim is fully specified. The tail is coarse and
ordered, re-cut whenever a claim closes; tail entries are deliberately unsized, because you
cannot write a cut list for something you don't understand yet.

**Ordering: proof dependency first, then blast radius descending** — attack the unknowns
that are most expensive to be wrong about as early as dependency allows. Note this ordering
discipline is *not* part of the milestone: "every expensive unknown was attacked" has
no demo that can fail, so it is method, not a claim.

| class | meaning |
|---|---|
| cheap | new node in `nodes/`; zero kernel impact |
| moderate | kernel-internal change, no interface change |
| expensive | node interface changes; the whole library churns |
| catastrophic | port-domain model or block contract changes; everything churns |

**Applications are adversaries, not requirement sources.** A flaw is an application that
can't be expressed in user space without a kernel change. **Plugin standards are the
requirements oracle** — the engine bends to plugins, not the reverse.

## Proven

| claim | closed | class |
|---|---|---|
| Three domains (audio, value, event) compose in one graph — trigger → midi block → synth → gain → WAV renders offline | 2026-07-27 | — |
| Grouping the milestone graph into a supernode changes not one sample; nesting and block-size invariance survive it | 2026-07-30 | — |
| The event payload carries a conformant plugin note (VST3 `NoteOnEvent`, CLAP `clap_event_note`), and widening it to do so changed not one line under `nodes/` | 2026-08-05 | moderate |
| A wired, stateful node gains and loses ports mid-project without disturbing any other wire or its DSP state — the edit never replaces the node; state across a recompile is map ticket 10's, still open | 2026-11-20 | expensive |
| An 80-band spectral stream and an 80-channel speaker bus cannot be connected to each other by mistake — and no file under `nodes/` changed to make that true; saved graphs moved to `MODULAR_GRAPH 2`, and version 1 still opens | 2026-11-28 | moderate |
| A window drives the DAW system through command text alone and holds nothing the graph does not — its console log, replayed by `daw_cli --script`, gives the same project file and the same bounce | 2026-12-09 | moderate |
| A project that is nothing but an authored graph holds a few tracks of MIDI clips on a timeline, plays and stops, and bounces to WAV through the soundfont node, driven from a command line with text views | 2026-12-12 | moderate |

The third one is the smallest claim on this list and is kept because its *falsifier* did real
work: "no file under `nodes/` changed" is what turned the moderate-class ruling from an
assertion into something `git diff --stat` checks. It held — `kInlineBytes` went 16 → 32,
`node_tests` passed untouched. ADR-0002 records why fixed stride survived and why the
hot-path justification for it did not.

The fourth claim headed the next-claim slot until it closed. It stays here as it was
stated, with the reasoning that ruled it and its close:

> **Claim.** A wired, stateful node gains and loses ports mid-project without disturbing any
> other wire or its DSP state.
>
> **Demo.** Append a port to a wired node and delete a different one; every surviving wire
> still points at the port it named, and rendered output is unchanged. Deleting a *connected*
> port throws. The purity grep still returns nothing.
>
> **Class.** Expensive, and the first of the four rulings that earns the label — node
> constructor signatures change, so the library genuinely churns. See ADR-0004.

Why this was a live problem rather than a hypothetical: `kernel/include/modular/Node.h:56`
froze a node's ports once it joined a graph, so a plugin Configure gesture — user ticks
parameter #47 for automation on an already-wired plugin — required *replacing* the node.
That loses every connection referencing its `NodeId`, churns the plugin's DSP state, and
destroys its automation lanes. `Graph` had no deletion at all, so replacement was not merely
awkward but unimplementable.

Map ticket 03 has since ruled, and confirmed the claim while enlarging it. Ports are created
*and deleted* by command; deleting one that still carries a wire throws, which is RESTRICT
borrowed from referential integrity, and the same rule covers nodes and boundary nodes — so
**node deletion lands here too**, and ADR-0001's known fragility retires with it. The
enlargement is that "a port can be deleted" is unanswerable while a port's identity *is* its
position in a vector: identity moves to ids minted per graph, `NodeId` stops being an index,
and construction moves into the graph (`graph.addNode<GainNode>(1)`) because an id must be
correct when minted and can never be rewritten afterwards.

Two things the ticket killed are worth recording, since both looked like cheaper routes.
**Port-per-parameter** needs no kernel change at all — declare a port for every knob the
plugin publishes and let the view hide the rest — and dies on the fact that no plugin can
enumerate its knobs up front: Serum's reverb, compressor and EQ sections switch in and out
with their own parameters. **Params are not ports.** And the *flat* model of a supernode — a
recorded command sequence replayed into the outer graph, which then owns every id — dissolves
the difficulty entirely but costs structural encapsulation, since nothing would prevent a wire
reaching into the middle of a rack. Unnecessary: ticket 02 already named the recipe half.
Supernode is the container, **Template** the recipe, and an Ableton rack is a template on disk
and a supernode once in the project.

*Closed 2026-11-20*, cut as `.scratch/identity/` (spec, three tickets). The demo held as
written, and a second one carried it to the supernode face: wire a later outer port, delete
an earlier boundary node, and the render is byte-identical. Each demo was also run against a
temporary kernel change reintroducing positional identity and failed on the sample
comparison, so neither passes by construction; the face one is kept as
`.scratch/identity/falsify-positional-face.diff`. The milestone, grouped, nested and
block-size renders are unchanged, and the purity grep still returns nothing.

Two edges are sharper than the claim's wording. **"Or its DSP state"** holds as far as
authoring reaches: a port edit changes the node in place instead of replacing it, so its
state is never rebuilt by the edit. Whether state survives the *recompile* that makes the edit
audible is map ticket 10's, still open. And **a boundary node's outer wires** are not the
kernel's to refuse. RESTRICT sees one graph, and an inner graph cannot see the wire into its
supernode, so deleting a boundary node whose outer port is wired succeeds and the compile then
rejects the stale wire. The user ruled that shared editing in `workspace/` removes such wires
with the edit, so one Undo restores both. That arrives with supernode editing (ADR-0004,
2026-11-15).

The fifth claim headed the next-claim slot until it closed. It stays here as it was
stated, with the reasoning that kept it next, its sharpening and its close:

**Ticket 01's checklist promoted event payload shape ahead of this, and ticket 11's probe has
since demoted it again** — to moderate, and out of the way. The 16-byte payload genuinely
cannot carry a plain VST3 note-on, but the fix is a widened fixed inline array, which changes
no source under `nodes/`; the variable-stride shape that would have churned every event node
was rejected. So the "cost rises with every event node written" urgency was conditional on a
fix that isn't needed, and payload shape no longer competes for ordering. See
ADR-0002 and the claim below.

**Channel layout vs count (map ticket 12) has since been ruled the same way** — catastrophic on
paper, moderate in fact, and additive. That is two overshoots in a row from the same proxy, so
the oracle's blast-radius ranking is now treated as a prompt to measure rather than a class to
inherit. Its claim is below; it competes for ordering no more than payload shape does.

Both of the oracle's catastrophic-class items are therefore retired without churn, which leaves
the tail's ordering resting on the map's own tickets rather than on the checklist.

**Ticket 04's rate probe promoted nothing.** A 4x-oversampled distortion needs no kernel change
(see the tail), so this claim stays next. The probe adds one more pair that the subtype keeps
apart: a 4x signal carried as four polyphase channels, and a 4-channel bus. The claim and its
demo do not change.

> **Claim.** An 80-band spectral stream and an 80-channel speaker bus cannot be connected to
> each other by mistake — and no file under `nodes/` changed to make that true.
>
> **Demo.** Declare `audio(80, kMel)` and `audio(80)`, attempt the connection, and require it
> to throw; the existing suites pass untouched and the purity grep still returns nothing.
>
> **Class.** Moderate — a defaulted `PortType` field plus two lines in `Engine.cpp`. The
> falsifier doing the real work is again "no file under `nodes/` changed", which `git diff
> --stat` checks. See ADR-0003.

*Sharpened 2026-11-15, after Save/Open landed.* The save file stores an audio port's channel
count in `sub` (`docs/graph-persistence.md`), so this claim also changes the save format.
Saving writes `MODULAR_GRAPH 2` with separate `sub` and `channels` fields. Opening still reads
version 1: an audio port's single number becomes `channels` with `sub` 0, and a value or event
port's stays `sub`. This is the first save-format change, so it sets the rule for later ones:
versioned, with older versions still opening. The `nodes/` falsifier stands; the change under
`workspace/` is expected, persistence tests change with it, and the demo gains one check: a
graph saved as version 1 still opens with every port's channel count intact. With ADR-0003 and
this note, nothing is left to grill; the next step is `/to-spec`.

*Closed 2026-11-28*, cut as `.scratch/audio-subtype/` (spec, two tickets). The demo held as
written: with `kMel` defined only in the test, `audio(80, kMel)` → `audio(80)` throws at
connect in both directions, and so does a supernode face exposing `audio(80, kMel)`. `git diff
--stat` shows no path under `nodes/`, and the purity grep still returns nothing. None of it
passes by construction: dropping `sub` from type equality fails the demo, the face and the
retype tests, dropping `channels` fails the width test, and an Engine still reading `sub`
crashes the first render test. The sharpened check held as well. Ticket 01 committed a file
that version 1's Save wrote before the writer changed; it opens, unedited, with every port's
channel count intact, and saved again it becomes version 2 and reopens identical. The class
held at moderate: the port type, three Engine sites rather than two, a zero-channel check, the
persistence reader and writer and one editor label line, and nothing under `nodes/`.

One edge is sharper than the claim's wording. **"The existing suites pass untouched"** held
everywhere but the persistence tests, as the sharpened note expected, and there it took two
edits where the spec named one. The corrupt-input test's unsupported version moved from 2 to
3, as planned. A MIDI-times test added after the spec compared Save's whole output with
literal version 1 bytes, and now expects the same MIDI content in a version 2 container. Any
new container version would break such a comparison; neither edit reaches the kernel.

The sixth claim, the DAW's window, never headed the next-claim slot. It was cut from the
tail on 2026-12-04 while the walking skeleton held that slot (see the tail), and it closed
first. It stays here as it was stated, with its close:

> **Claim.** A window drives the DAW system through command text alone and holds nothing
> the graph does not.
>
> **Falsified by:** an edit that reaches the project without a command line; a GUI session
> whose console log, replayed by `daw_cli --script`, does not give the same project file
> and the same bounce; or anything the window shows that is lost or changed by save and
> reopen. Selection, scroll, zoom and which pane is open do not count: they are where the
> user is looking.

*Closed 2026-12-09*, cut as `.scratch/daw-gui/` (spec and nineteen tickets; ticket 20 added
**Copy lines** for a user story ticket 19 found unmet, and eleven more came from the user's
tries). Each falsifier has a check that runs on every build:

- **No other way in.** The `daw_gui_sources` build check fails a window source that
  reaches past the session's calls and the view data (ADR-0009).
- **The log replays.** A window test performs one session of gestures covering every
  feature, with no line typed, and gives its console's lines to the real
  `daw_cli --script` on a new project. The saved project file and the bounce matched the
  window's byte for byte on the first run, and still do.
- **Nothing shown is lost by save and reopen.** A fresh `daw_cli` that opens the saved
  project prints the window's view data again byte for byte, except the playhead, which is
  not saved.
- **Edits while playing.** A note drawn and a fader dragged between two blocks are heard
  as the edited song's bounce from the same place, sample for sample, and the window never
  sends `stop` for an edit.

The spec left the close to the user: a short song written in the window by hand, judged
for how it looks, feels and sounds. The user tried the window on Windows with their own
soundfonts and MIDI files in four rounds, and each round's findings became tickets: 21 to
23, 24 to 26, 27 and 28, then 29 to 31. None was an edit outside the command line or a
replay that differed. They were how the window looks, feels and sounds: Play slow to start
and the keyboard slow to sound, the bottom pane, piano roll zoom, the playhead and the loop
handles, queued audio playing on after Stop, delete gestures, the bar counter, a soundfont
instrument too quiet to use, a drag's one-frame snap-back, the wheel moving the wrong pane,
and Chinese names drawn as boxes. After the fourth round the user found nothing more and
ruled that their tries stand for the by-hand song.

Two findings bear on the claim's wording. **The soundfont's level** was fixed in the
graph, not in the window: `track add` and `track sound` place a gain node after the
soundfont node and set it from the preset, so the fix is command text and replays like
everything else. A project saved before it keeps its old level until `track sound` runs
again. And **"holds nothing the graph does not"** allows one kind of state that
the falsifier's list did not name: a gesture's preview. A dragged playhead, clip, note or
fader is drawn where the pointer left it until its line has run and the next view data
arrives (ticket 29). Like selection, it is where the user is looking, never saved, and
replaced by the view data the line produces.

The class is moderate. The kernel gained a node's running life (ADR-0011): a
recompile carries running nodes over, and `Node`'s additions are defaulted hooks with
`PrepareInfo` unchanged, as map ticket 10 ruled. The workspace gained the undo journal
(ADR-0010) with no media word. The walking skeleton's claim stays where it is, under Next
claim, with its own by-hand listening check (its ticket 12) still the user's; this close
changes nothing there.

The seventh claim, the walking skeleton, the DAW's first, headed the next-claim slot from
2026-12-04 until it closed. It stays here as it was stated, with what its grilling
settled and its close:

> **Claim.** A project that is nothing but an authored graph holds a few tracks of MIDI
> clips on a timeline, plays and stops, and bounces to WAV through the soundfont node,
> driven from a command line with text views.
>
> **Falsified by:** a track or clip concept forced into the kernel or the workspace, or a
> track list held anywhere but the graph.

The spec is `.scratch/walking-skeleton/spec.md`, with twelve tickets beside it. What the
grilling settled, in brief:

- **Transport.** One timer node holds the timeline position and the tempo and sends anchors
  down one wire per track. The timeline is in beats, and a clip keeps its start and notes in
  beats (ADR-0006). No loop, tempo changes inside a song or time signatures yet; none is
  locked out.
- **Shape.** A new project is a timer, a mix node and a main output that holds no device. A
  track is a supernode with the Track role holding its clips, a merge node and an
  instrument. Instrument is a role for anything that turns MIDI into audio; the soundfont is
  the only one so far.
- **Files.** Format version 3 saves supernodes and the app part. Soundfonts are linked by
  relative path, and a clip's notes are stored in the project (ADR-0007).
- **Trouble.** The DAW checks four rules and only reports. Any node can raise a warning
  about itself (ADR-0008), which is the one addition to the kernel.
- **Proof.** A `daw_cli` prompt driven by tests with no sound card; the media-word check
  extended to the workspace; a test that deletes a track through the plain graph calls and
  finds no trace of it in any view; and one check of real sound on Windows by hand.

The Windows editor behaves as before and does not open DAW projects yet; the user's
direction is that it will open almost any graph later.

*Closed 2026-12-12*, cut as `.scratch/walking-skeleton/` (spec and twelve tickets).
Tickets 01 to 11 merged on 2026-12-04, and their checks run on every build: the
media-word check covers the workspace as well as the kernel, and a track deleted through
the plain graph calls leaves no trace in any view. Ticket 12, real sound on Windows, was
the one check that needed a person. In the automation grilling the user ruled that it
counts as done on their tries of the DAW's window, recorded above under the window's
close; the window plays through the same session as `daw_cli` (ADR-0009). Its step
"`track add` while playing answers `stop before editing`" is struck as superseded by
ADR-0011: an edit while playing is now taken between two blocks. The class is moderate:
the kernel's one addition is a defaulted call through which a node reports its own
warnings (ADR-0008).

## Next claim

*Chosen 2026-12-12.* Automation and modulation as one mechanism:

> **Claim.** Automation and modulation are one mechanism in the graph: a lane, a
> controller in a clip, an LFO and a track's own audio all reach a control as steps on
> its value wire, each on its own frame, so a song with automation bounces to the same
> bytes at every block size.
>
> **Falsified by:** a song with a volume lane, a tempo curve, a pan LFO, a clip with a
> sustain pedal and an envelope follower that bounces differently at two block sizes,
> or a step heard on a frame other than the one its beat maps to; a controller that
> reaches an instrument by a way a lane cannot also take; a lane, modulator, override or
> time signature held anywhere but the graph, or lost or changed by save and reopen; a
> time-signature change that moves a clip, a note or a saved position; an edit to a
> lane's points that recompiles; a DAW word in the kernel or the workspace; a change to
> `Node` or to `valueAt`'s signature; a control that needs code of its own, beyond
> being declared a control, to take a lane or a modulator (a test puts a lane and a
> modulator on every control the views list, through the same commands).
>
> **Class.** Moderate.

The demo also runs against a kernel that ignores `valueAt`'s offset again, and must fail
there. The spec is `.scratch/automation/spec.md`, with sixteen tickets beside it; the
grilling's answers are `grilling.md` there and the survey of other DAWs behind them
`research.md`. What the grilling settled, in brief:

- **One mechanism.** Every control a DAW user sees is one value input fed by one wire,
  and automation and modulation are small nodes on that wire. A lane plays the points the
  user drew and replaces the control's base value; an LFO, an envelope follower and a
  controller node, which reads the controllers in a track's clips, add on top. A control
  moved by hand overrides its lane until the lane is re-enabled. One table declares the
  controls, so every control takes a lane and a modulator the same way.
- **Steps on value wires.** A value wire carries steps inside a block, each heard on its
  own frame, and `valueAt` honours its offset; `Node` and `valueAt`'s signature do not
  change (ADR-0012). A line the user draws is kept as points and played as steps on a
  grid fixed in stream time.
- **Tempo and time signature** join the claim as lanes in the DAW's words. The loop node,
  which knows the beat heard, plays a tempo lane as ordinary tempo anchors; the timer
  keeps the hand-set tempo and the time signatures, and a bar is numerator × 4 /
  denominator beats.
- **Controllers stay MIDI in clips.** The soundfont node gains a sustain input and six
  controller inputs, which the controller node feeds through the same wire a lane takes,
  and a clip chases its controllers when it starts playing mid-song.
- **Proof.** Through `daw_cli` and text views alone; the window's views follow their
  command lines as tickets of the same effort (ADR-0009). Recording automation,
  per-voice modulation, clip lanes and modulating the tempo are out.

## Tail — ordered, unsized

Pending the map's tickets. Ticket 01's oracle ranked three of these directly: event payload
shape (settled — see above), channel layout vs count (settled — see above; the deficiency was
real, but it was a missing *subtype* rather than a missing layout), and **tail length**
(expensive,
and the clearest cheap-now/expensive-later item: the exact twin of `latencySamples()`,
earning its place independent of plugins because offline render is the primary verification
path). It also *lowered* one bar — dropout-free mid-playback recompile is stricter than any
spec requires, so PDC plus recompile-on-demand stays moderate provided the recompile-request
path is kept out of `Node`.

Remaining candidates and their suspected classes are tracked under "Not yet
specified" in `.scratch/roadmap/map.md`: rate beyond oversampling (unprobed; see below),
the per-sample subgraph domain (catastrophic),
threading (expensive), dynamic polyphony (catastrophic), the command/edit API and its
offline-then-live cut, persistence and the subtype-id policy, PDC and cycles (moderate),
plugin-host node design, full realtime device IO with JUCE, the DAW view layer, and engine-as-plugin-guest (last, and judged easy).

Ticket 03 moved two of these. **Persistence gained a hard requirement** — ids are minted at
authoring time now, so a save file must round-trip every id and each graph's `IdSource`
high-water mark; reusing an id after a reload resurrects a wire onto the wrong port. And it
delivered the **stable node ids** the command/edit API was waiting on, so that item is no
longer blocked behind the type-system question. It also spun off one new claim, ranked
moderate and independent of everything above: an unconnected `value` input currently reads
zero, which is a wrong answer rather than a missing one for a plugin parameter that must read
its current setting (map ticket 13).

**Ticket 04 took rate off the catastrophic list.** A 4x-oversampled distortion renders
sample-for-sample equal to a plain 4x reference, at every block size, with no kernel change. It
works either as `audio<4>` polyphase channels between an upsampling and a downsampling node, or
inside a node that owns a 4x `Engine`. So one global rate survives, and oversampling is
cheap-class node work rather than a claim. This is the third catastrophic ranking in a row that
its probe did not bear out. Two constraints carry forward. `latencySamples()` cannot state a
fraction of a base frame, so PDC can align an oversampled section only if its total latency is
whole. And the nested-`Engine` form hides its inner graph from compile and Save/Open, which
matters only if users must author what runs at 4x. The user ruled that not wanted now; if it
ever is, it becomes a moderate claim, a supernode whose inner graph runs at an integer multiple
of the outer rate and is visible to compile and Save. Sub-rate analysis and live varispeed stay
unprobed, in the map's fog. The rate rule and its two constraints are now part of the kernel
contract in `docs/project-foundations.md`.

**Ticket 05 gave the DAW its first claim and an order for the rest.** The first DAW claim
is the walking skeleton, now proven above. After it, each remaining
feature of the milestone's task is one claim, riskiest first: live editing (the command/edit
API and the realtime probe), automation, sends and buses, plugin hosting, undo. The user sets
the exact order claim by claim, so this entry orders the DAW claims among themselves.

**Ticket 06 said how the DAW finds its tracks, and what the skeleton still lacks.** A track
is a supernode that declares the DAW's Track role and passes the DAW's check. The
arrangement asks the graph for its tracks each time and sorts them by each track's own order
annotation. An app keeps such data as annotations in the project file's app part, beside the
universal graph part, and its rules as constraints that the workspace runs and reports. A
project that breaks them opens and lists its violations (ADR-0005). Read the skeleton's
falsifier with that in mind: an annotation on its own node is not a track list, and neither
is a cache the DAW rebuilds on every graph change and never saves; a saved list that is the
source of truth still falsifies the claim. Before the skeleton can pass it needs a format
change that saves nested supernodes (Save refuses them today) and adds the app part, moving
node positions into it; a timeline-aware clip node, since `MidiBlockNode` only plays from its
top on a trigger; and the checks and total text views themselves. `EventMergeNode` already
merges a track's clips before its instrument. The skeleton reports violations only: refusing
an edit that adds one waits for ticket 07's atomic batches.

**Tickets 07 and 10 are ruled, and the DAW's GUI has its spec.** The user grilled the GUI
on 2026-12-04 and set its scope as a window in which a whole MIDI song can be written.
Its claim is that the window drives the DAW system through command text alone and holds
nothing the graph does not (ADR-0009); the spec is `.scratch/daw-gui/spec.md`. Every
feature lands in the command line first, so the same effort carries the DAW system's next
steps: note and clip editing, a mixer on value wires, a loop node, undo from a journal
the workspace keeps (ticket 07, ADR-0010) and edits while playing under a recompile that
carries running nodes over (ticket 10, ADR-0011). Live editing and undo therefore leave
this tail. What stays in it from the milestone's task: plugin hosting, audio tracks and
recording, automation, sends and buses, and the callback-driven backend that the
milestone's latency bar needs.

**Automation leaves the tail.** The user chose it as the next claim on 2026-12-12, with
modulation in the same mechanism, and with tempo changes inside a song and time
signatures, which the walking skeleton left for later. What stays in the tail from the
milestone's task: plugin hosting, audio tracks and recording, sends and buses, and the
callback-driven backend that the milestone's latency bar needs.

**Plugin hosting follows automation.** The user chose it on 2026-12-14 as the claim after
automation, ahead of sends and buses, and grilled it until 2026-12-18. The answers are
`.scratch/plugin-hosting/grilling.md`, with a survey of seven DAWs beside it
(`daw-survey.md`) and ADR-0013. It heads the next-claim slot when automation closes. Its
spec is `.scratch/plugin-hosting/spec.md` (2026-12-18), with sixteen tickets beside it,
written on the user's word without waiting for their try of real plugins, which now
closes the claim. As grilled:

> **Claim.** Modular hosts VST3 instruments and effects as nodes: a DAW user plays,
> automates, saves, reopens and bounces them, and the kernel learns nothing about plugins.
>
> **Demo.** A test song with Modular's own fixture plugins: an instrument with a lane on
> one param, a delaying effect on another track and an effect on the whole song. It lines
> up exactly despite the delay; bounces the same twice, and after Save and Open; plays its
> other tracks with a plugin missing and saves that plugin's state back unchanged; and its
> window session replays from the log through `daw_cli --script` to the same project and
> bounce. The same node plays in the graph editor. Then the user tries real plugins by
> hand in both apps, and the claim closes on their word.

- **Tracks.** A plugin can be a track's instrument. Each track has an ordered effect chain
  before its fader, and the song has one before the main output. Every automatable param
  can take a lane, a modulator or `set`.
- **Windows.** Each plugin's own interface opens in a floating window; a plugin without
  one, or any plugin on request, gets a generic window of sliders. In `daw_gui` a track's
  or the song's chain is drawn in the Device tab.
  The graph editor hosts the same node.
- **Sound.** Delay compensation lines up every path. The engine keeps running while
  stopped, so keys and tails sound. A bounce renders offline: the whole song with its
  tails, or a range cut exactly at its end.
- **Projects.** A plugin is named, never linked by path (ADR-0013). A missing one plays
  silence and keeps its state, and Save writes a readable description of each sound.
- **Kernel.** Three media-free changes: delays added at compile, a tail length beside the
  latency, and an "offline" field in `PrepareInfo`. So this claim takes the tail's tail
  length, PDC (not cycles) and plugin-host node design. Its class is the spec's to set.
- **Out.** CLAP and Audio Unit, a Mac build, plugins in a separate process, side-chains,
  extra outputs, MIDI from plugins and MIDI-effect plugins.

**Recording, when it is cut, takes two notes from the plugin grilling.** Low-latency
monitoring, which drops delay compensation for a track being played live, waits for
recording. A plugin that changes its latency while playing is realigned at the next
recompile, with the brief interruption VST3 allows.

**Surviving missing plugins is a claim of its own, after audio tracks.** The user chose it
on 2026-12-16: "a project opened without its plugins still plays as its maker heard it, and
can be edited in another format of the same plugin". A command writes a shared copy of the
project with each plugin track's audio beside it, which a missing plugin plays instead of
silence, so it needs the audio tracks' file player. It brings CLAP as the second format,
since CLAP runs on Windows and Mac and has an interface for converting a plugin's state
between formats; Audio Unit joins with the Mac version.

What stays in the tail from the milestone's task, after automation: plugin hosting, then
audio tracks and recording, sends and buses, and the callback-driven backend that the
milestone's latency bar needs. Surviving missing plugins follows audio tracks.

## Out of scope

Multi-user collaboration (the biggest redraw risk — concurrent editing is a different
source-of-truth model), a binary third-party node ABI (freezing the kernel's C++ interface
while kernel requirements are still being discovered; *source*-level node contribution is
free and not out of scope), video / picture sync, and mobile platforms plus GPU DSP. See the
map for the reasoning on each.
