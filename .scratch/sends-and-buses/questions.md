# Grilling prep: sends and buses

Status: prepared, not asked. Written on 2026-12-18 by a session working while the user was
away, so **nothing here is decided**: every "Recommend" is a leaning for the grilling to
put to the user. The survey behind the questions is [research.md](research.md), and what
Modular has today is [facts.md](facts.md).

The grilling rule in `AGENTS.md` asks for the whole ready frontier at once, each question
with a scenario and a recommendation, labelled `[Modular]` or `[GUI app]`, and with
answers, recommendations, prerequisites and unresolved facts kept apart. Questions that
can only be asked once round 1 is answered are listed after it.

## Where things stand

- **Answered:** none.
- **Prerequisites:** [below](#prerequisites). The ones that block tickets, not the
  grilling: plugin hosting (draft PR 119) for plugin side-chains, the song's effects and
  delay compensation; the audio-tracks grilling for mono sources.
- **Unresolved facts:** [below](#unresolved-facts). None blocks round 1.
- **Ready frontier:** round 1, Q1–Q23. Q1–Q10 are the ones to ask first.

## Round 1: the ready frontier

### ❓ Q1. [Modular] What the claim covers

Which of these does the sends-and-buses claim take on?

*Scenario.* A four-minute song: drums, bass, keys, pad, a vocal later. The three drum
tracks go into a **Drums** bus with a compressor. Keys and vocal send to a **Hall** reverb,
the keys post-fader, the vocal pre-fader so its reverb stays while its fader rides. The
bass ducks under the kick, once through a compressor plugin keyed by the kick and once
through Modular's own envelope follower on the pad's volume. One VCA fader rides keys and
pad together in the last chorus. The song's fader fades the end. Soloing the vocal still
plays its reverb. A send from Hall back into a delay that feeds Hall is refused.

*Survey.* Every DAW has returns, sends, group buses, side-chains and a main fader; five
have VCAs ([research §10](research.md#10-comparison)).

➡️ **Recommend the whole scenario**, as one claim split into parallel tickets:

- **In:** buses fed by track outputs and by sends, nested to any depth; pre- and
  post-fader sends whose level is a control (lanes, modulators, `set`); a send's pan for
  pre-fader sends; side-chains into plugin key inputs and into envelope followers; the
  song's strip with a fader; VCA faders; solo that keeps the signal path; delay
  compensation across all of it; feedback refused with a reason; an instrument plugin's
  extra outputs feeding buses; every piece in `daw_cli` first and then in `daw_gui`.
- **Out:** feedback routing with a delay (its own claim, the cycle half of "PDC and
  cycles"); MIDI sends; surround and other widths than stereo; cue and headphone mixes;
  low-latency monitoring (recording's); per-voice anything.
- **A first ticket split**, to be cut properly by `/to-tickets`: (1) buses and track
  output routing, with the rule change of Q4; (2) sends and their controls; (3) the solo
  network; (4) the song's strip; (5) VCAs; (6) follower side-chains; (7) plugin
  side-chains, after PR 119; (8) extra instrument outputs, after PR 119; (9) the feedback
  check; (10–13) the window: sends on strips, buses in the arrangement, the side-chain
  picker, the routing view; (14) the demo and close. Tickets 1 and 2 come first; most of
  the rest can run in parallel after them.

### ❓ Q2. [Modular] What a bus is in the graph

Is a bus a kind of track, or a role of its own?

*Scenario.* You add **Hall** and **Drums**. Both need a fader, pan, mute, a meter, effects,
lanes for automation and a row in the arrangement, like a track. Neither plays clips or
holds an instrument.

*Survey.* REAPER and FL Studio have one kind of track that any other can feed. Logic and
Pro Tools have one aux for returns and groups alike. Live, Bitwig, Cubase and Studio One
name returns apart from groups, but their sends can usually target either.

*Modular today.* The Track role checks one transport input and one audio output and no
other port, so a supernode with an audio input, a strip, a transport input (for its lanes)
and no instrument already passes it; view data already prints "no instrument"
([facts §2](facts.md#2-how-a-track-is-found)).

➡️ **Recommend one kind, a bus, in the DAW's words: a track with audio inputs and no
instrument**, under the Track role, so every track command, the strip, lanes, modulators,
the meter and the arrangement row work on it unchanged. Returns and groups are the same
bus fed in two ways (Q3); nothing stores which. A track with an instrument takes no audio
input in this claim. The alternative is a `bus` role of its own, which makes every finder,
view and rule learn a second kind.

### ❓ Q3. [Modular] Groups as folders or as routing

How do a group's members relate to it: does the group contain them, or do they route to
it?

*Scenario.* You select kick, snare and hats and choose "group". They fold under a
**Drums** row in the arrangement and sum into one fader. Later you send the snare's output
to a parallel-compression bus instead, but you still want to see it with the drums.

*Survey.* Seven of eight let a folder be the bus its members feed (all but FL Studio).
Live and Bitwig groups contain their members; Logic, Pro Tools and Studio One keep
membership and routing apart, and reroute a track when it enters or leaves.

*Modular today.* A track must be a top-level supernode, and the milestone forbids storing
a list the graph does not hold, so a group that contained tracks would be a supernode
nesting supernodes.

➡️ **Recommend routing, with the folder derived from it.** A bus stays at the top level;
"group" is a command that makes a bus and routes the selected tracks' outputs into it; the
arrangement and the mixer fold every track whose output feeds a bus under that bus,
nested as the buses nest, read from the wires each time. A track whose output goes
elsewhere is no longer shown under the bus. Membership apart from routing (Logic's folder
stack, Pro Tools' Basic Folder) is out.

### ❓ Q4. [Modular] How a send leaves its track

Where does a send live in the graph, and what happens to the Track role's "exactly one
audio output"?

*Scenario.* Keys has a pre-fader send to Hall and a post-fader send to Delay. Its send
levels are automated on Keys' own lanes, as in every DAW.

*Modular today.* A lane and a modulator need the transport input of the graph their
control is in, so a send level at the top level could not take a lane. A second audio
output on a track breaks rule 1 and drops the track from `tracks()`
([facts §6](facts.md#6-sends-and-buses-in-todays-graph-with-no-kernel-change)).

➡️ **Recommend the send inside the sending track, leaving through a send output on its
face**: a tap (Q5), the send's gain, whose level is a control of the track, and one
audio output per send. The bus gets one audio input per sender and sums them inside with
its own mix node. Rule 1 then counts only the **main output**, the one the strip's meter
feeds, found by wires as the strip is. The alternative, gains inside the bus, makes a send
level a control of the destination (Bitwig shows them there too, but keeps them on the
source), and still needs a second output for pre-fader sends.

### ❓ Q5. [Modular] Send taps, their default, and mute

Which taps does a send offer, which is the default, and do mute and solo silence a
pre-fader send?

*Scenario.* You mute the snare. Its pre-fader send keeps feeding the plate reverb, so you
still hear a ghost snare in the reverb. Or: you mute a track during a live take and want
its headphone feed to stay.

*Survey.* All eight tap after the effects; pre- and post-fader everywhere (FL Studio's
pre-fader only through a plugin); Logic adds post-pan, REAPER pre-FX. Post-fader is the
default wherever documented, nowhere pre. Pre/post is per send everywhere but Live (per
return). Mute versus pre sends splits: Live lets them through, REAPER silences them by
default, Cubase has a setting, five say nothing.

*Modular today.* The strip runs volume, pan, mute gate, meter, so a tap before the volume
gain is also before the gate ([facts §6](facts.md#6-sends-and-buses-in-todays-graph-with-no-kernel-change)).

➡️ **Recommend two taps per send, post-fader (after volume, pan and the gate) by default
and pre-fader (after the effect chain, before volume), switchable per send; and one gate
for everything leaving a track**, so a muted or solo-silenced track sends nothing, pre or
post, as REAPER does by default. Headphone feeds belong to cue mixes, which are out.

### ❓ Q6. [Modular] A send's controls

What does a send expose as controls, how are they named, and what does a new send hold?

*Scenario.* `send add Keys Hall` and play: do you hear reverb at once? Later you draw a
swell on the vocal's reverb send in the chorus, and you switch the send off for one bar
without losing its level.

*Survey.* Send levels are automatable everywhere; Live, Bitwig and Cubase also modulate
them. A new send is −∞ in Pro Tools (a preference), switched off in Bitwig, 0 dB in
REAPER; Live's reset value is −∞. Most label a send by its destination; Live and Pro Tools
by letter. Bitwig, Logic, Cubase, REAPER, Pro Tools and Studio One have a per-send on/off.

➡️ **Recommend a level control named after its bus, `send.Hall`, in decibels from −∞ to
+6 dB like volume, with the same unit node and ramp; and an on/off flag, `send.Hall.on`.
A new send holds −∞ and on, so adding it changes nothing heard**, as a new modulator's
depth 0 does today; `send add` takes an optional level. Both take lanes and modulators
through the existing commands. One send per track per bus.

### ❓ Q7. [Modular] Side-chains

Which side-chains are in, how is the source chosen, and what feeds the key?

*Scenario.* The bass compressor listens to the kick: you open the compressor and pick
"Kick, post-fader". The pad ducks too, with no plugin at all: `mod add Pad volume
follower`, hearing Kick, depth −12 dB.

*Survey.* Six choose the source at the listener (in the plugin's header or panel);
underneath, Cubase, Pro Tools, Studio One, REAPER and FL Studio feed it with a send or an
output. Instruments and buses can be sources. Taps differ: Live's Pre FX/Post FX/Post
Mixer, Bitwig's pre/post or any point in a chain, Cubase's per-source pre/post. In the
plugin standards a side-chain is just an extra input; VST 3 calls it `kAux`. PR 119 feeds
it silence until buses exist (N20).

➡️ **Recommend both kinds in this claim, chosen at the listener and built as a send.** A
side-chain is a send from the source track or bus into a key input on the listener's face,
with the same taps (post by default), a level control, and the source's gate (Q5). It feeds
either a plugin's key input (after PR 119) or an envelope follower, which then hears that
key instead of its own instrument. The follower half needs no plugin and can ship first.

### ❓ Q8. [Modular] Feedback

What happens when a send or an output would close a loop?

*Scenario.* Hall sends to Delay, and you add a send from Delay back to Hall for a
self-feeding wash.

*Survey.* Cubase, FL Studio and Studio One prevent it; REAPER needs a per-project option,
off by default; Pro Tools flags it; Logic is silent. Live allows it, starting a return's
sends disabled. Bitwig allows it between FX tracks with **one buffer** of delay, by mixer
order. No DAW documents a shorter loop.

*Modular today.* The compile throws on any cycle; while playing the edit is taken back,
while stopped the project would save and fail at Play. The DAW already refuses one loop up
front, the follower on its own instrument ([facts §3](facts.md#3-what-the-kernels-compile-does-with-a-cycle)).
A one-buffer delay would change the sound with the block size, which the foundations
forbid; a fixed delay of D samples would need the engine to run the loop in chunks of at
most D frames.

➡️ **Recommend refusing every command that would close a loop**, checked by the DAW from
the wires before it edits, with an error that names the path: `error: send: Delay already
reaches Hall through Delay → Hall`. Feedback routing becomes its own later claim with the
kernel's cycle-breaking.

### ❓ Q9. [Modular] The song's strip

Does the song get a fader, and what is it in the graph?

*Scenario.* You draw a fade-out over the last eight bars on the song's fader. You put a
limiter on the whole song (PR 119) and want its input level under control.

*Survey.* All eight have a master level with automation; six make it a full strip with
effects and a fader. Logic splits it into Stereo Out plus a master VCA; Pro Tools makes it a
gain stage on a path. Modular's glossary already avoids "master".

*Modular today.* The mix node feeds the main output directly; the window's Song strip is a
meter only, and no song control exists. A control needs a transport input in its graph
([facts §1](facts.md#1-the-mixer-as-built)).

➡️ **Recommend a song strip**: a top-level supernode declaring a `song` role that holds the
mix of all tracks and buses, the song's effect chain from PR 119, a volume gain and a meter,
and feeds the main output, with a transport input so its volume takes lanes and modulators
(`set song volume -3`). No pan, mute or solo. A project saved before it plays as it did and
gets one at its first need, as strips did.

### ❓ Q10. [Modular] Solo with buses

What does solo do once buses exist?

*Scenario.* You solo the vocal: you want to hear its Hall reverb, but not the drums' Hall
sends. You solo the Drums bus: you want all three drum tracks, not silence.

*Survey.* Implied solo of a soloed bus's sources: Logic, Bitwig, Live, REAPER, FL Studio's
Alt Solo. Solo-safe returns by default: Pro Tools' new Aux, Studio One's FX channels.

*Modular today.* The solo node silences every strip not soloed when any is soloed, so a bus
with a strip would go silent with its reverb.

➡️ **Recommend: a bus is never silenced by another track's solo** (with Q5's gate it
carries only what its sounding sources send, so soloing the vocal leaves only the vocal in
Hall), **and soloing a bus keeps every track and bus that feeds it**, through outputs and
sends. Both stay in the graph as value wires beside the audio, maintained by the routing
commands, so a project with every annotation stripped solos alike.

### ❓ Q11. [Modular] A send's pan

Does a send follow the track's pan or have its own?

*Scenario.* The keys are panned left; their post-fader reverb send should sit left too. A
pre-fader send to a mono-ish delay should sit centre whatever the fader and pan do.

*Survey.* Live has no send pan (post follows the track); Pro Tools' Follow Main Pan, Studio
One's lock and Cubase's Link Panners start from the track's pan; Logic offers post-pan and
independent pan. Five give a send a pan of its own.

➡️ **Recommend: a post-fader send follows the track's pan (it taps after it) and has no
pan of its own; a pre-fader send has its own pan control, `send.Hall.pan`, resting at
centre.**

### ❓ Q12. [Modular] VCA faders

Are VCAs in, and what do they control?

*Scenario.* In the last chorus you pull keys and pad down 3 dB together while each keeps
its own automation.

*Survey.* Logic, Cubase, Pro Tools, Studio One and REAPER have them; Live, Bitwig and FL
Studio do not. They carry no audio, move members relatively, and nest; Cubase and Studio
One can merge a VCA's automation into its members'.

*Modular today.* Volume's chain sums decibels before its unit node, so one value fed into
several tracks' sums offsets each by the same decibels; but a sum fed by anything other
than the base and modulators reads as `unknown` today
([facts §6](facts.md#6-sends-and-buses-in-todays-graph-with-no-kernel-change)).

➡️ **Recommend VCAs in, volume and mute**: a top-level supernode with a `vca` role, a
transport input and a volume control with lanes, whose value feeds each member's volume sum
and whose mute joins each member's mute; VCAs may control VCAs. The DAW learns the shape,
and `controls` lists the VCA's offset beside the member's volume.

### ❓ Q13. [Modular] Delay compensation across buses and keys

Does PR 119's compensation line up side-chain keys too?

*Scenario.* The kick track has a lookahead limiter of 5 ms. Its key reaches the bass
compressor 5 ms late, so the ducking lags the kick.

*Survey.* Compensation covers sends and returns wherever documented. Keys are the weak
point: optional in Pro Tools, not documented in Live and Cubase, reported failing in Studio
One, fixed again and again in FL Studio; Logic and Bitwig claim them. The plugin standards
give one latency per plugin and leave alignment to the host.

➡️ **Recommend every join aligned, key inputs included**, as PR 119's "every path into a
join arrives together" already reads: the listener's track is delayed until its key
arrives, and the whole song lines up again at the song's mix. Nothing to choose per track.

### ❓ Q14. [Modular] Removing a bus

What happens to the tracks routed into a bus, and the sends into it, when the bus goes?

*Scenario.* You delete Drums. Are the drums silent, on the song, or where Drums went?

*Survey.* FL Studio gives a deleted track's feeders its own output; Studio One sends a
removed bus's sources to Main Out; the rest do not say.

➡️ **Recommend: its feeders take the bus's own output (FL Studio), so they still reach the
song; sends and side-chain keys into it go with their lanes and modulators; one step of
undo** brings it all back.

### ❓ Q15. [Modular] Extra instrument outputs

Do an instrument plugin's extra outputs reach buses in this claim? PR 119 leaves them
unused "until buses exist" (N11).

*Scenario.* A drum plugin with eight outputs: the kick out of output 3 into its own bus
with its own compressor.

*Survey.* Logic and Pro Tools give each extra output an aux; Studio One a channel; Bitwig a
chain; Live lets other tracks tap them.

➡️ **Recommend in, after PR 119**: each extra output of a track's instrument leaves the
track through an output on its face (as a send does, Q4) and is routed to a bus with the
same command as a track's output. A soundfont stays one stereo output.

### ❓ Q16. [Modular] The commands

Are these the right command words?

*Scenario.* The scenario of Q1, typed.

➡️ **Recommend:** `bus add <name>`; `group <name> <tracks>` (a bus plus routing);
`track output <track> song|<bus>`; `send add <track> <bus> [pre|post] [<dB>]`;
`send remove <track> <bus>`; `send tap <track> <bus> pre|post`; `set <track>
send.<bus> <dB>`, `send.<bus>.on`, `send.<bus>.pan`; `sidechain <track> <effect>
<source> [pre|post]` and `mod hear <track> <control> <modulator> <source>`; `vca add
<name>`, `vca assign <vca> <tracks>`; `set song volume <dB>`; a `routing` view listing every
output, send and key, read from the graph; `mixer` printing sends and outputs. `track
remove`, `rename`, `move` work on buses. Each is one step of undo, and the window sends the
same lines (ADR-0009).

### ❓ Q17. [Modular] The words

Which words enter `CONTEXT.md`?

*Survey.* Return, aux, FX track, effect channel, bus, group, submix, master, main: every DAW
spells them differently; DAWproject's roles are regular, master, effect, submix, vca.

➡️ **Recommend:** **Bus** (one word for return and group; avoid return, aux, FX track,
group track, submix), **Send** (pre-fader or post-fader), **Output** (a track's one
destination), **Side-chain** (avoid key, sidechain as one word), **VCA**, **Song strip**
(avoid master, main track). PR 119's glossary already lists *bus* under the effect chain's
"Avoid", which fits: a chain is not a bus.

### ❓ Q18. [GUI app] Sends on the mixer's strips

How does a strip show its sends?

*Scenario.* Twenty tracks and four buses; you want to see at a glance which tracks feed
Hall and how hard.

*Survey.* Live and Bitwig give every strip a knob per return; Logic, Cubase, Pro Tools,
Studio One and REAPER show slots or a list of the sends a track has.

➡️ **Recommend a sends area on every strip listing the sends it has**, each with the bus's
name, a small fader, a pre/post mark and its on/off, and a **+** to add one; an output
chooser at the strip's foot; strips ordered tracks, buses, VCAs, then the song. A knob per
bus grows every strip with every bus and shows sends the graph does not hold.

### ❓ Q19. [GUI app] Buses in the arrangement

Where do buses, VCAs and the song appear in the arrangement?

*Scenario.* You want to draw the Hall send's swell under the vocal and the song's fade at
the bottom.

*Survey.* Live shows returns and Main at the bottom of the arrangement; Bitwig and REAPER
show buses as tracks; Logic needs a track made for an aux.

➡️ **Recommend: every bus and VCA has a row, in the track order, with a fold arrow over the
tracks routed into it (Q3); the song has a row at the bottom for its lanes.** A send's lanes
sit under its own track, as its other controls' do.

### ❓ Q20. [GUI app] Choosing a side-chain

Where does the user pick a key?

*Survey.* Six put the picker on the plugin.

➡️ **Recommend: in the Device tab (automation ticket 23), an effect with a key input shows a
Side-chain menu in its header listing tracks and buses with pre/post and a level; a
follower in the modulators area shows a Hears menu.** Each choice sends Q16's line.

### ❓ Q21. [GUI app] A routing overview

Is there a routing matrix?

*Survey.* Only REAPER has one. Pro Tools answers "who feeds this bus" by Bus Interrogation,
Studio One by a count on the input, Bitwig by listing every sender in the FX track's header.

➡️ **Recommend no matrix in this claim**: a bus's strip shows how many feed it, and a click
lists them; the console's `routing` view prints the whole picture.

### ❓ Q22. [Modular] The claim and its demo

Is this the claim?

➡️ **Recommend:**

> **Claim.** A song's tracks reach the main output through buses, sends, side-chains and
> VCAs built of graph nodes: every send is a control, solo keeps the signal path, a loop is
> refused with its reason, and every path lines up whatever a plugin delays. The kernel
> learns nothing new.
>
> **Demo.** A test song made of Modular's own nodes and fixture plugins, as in Q1: a Drums
> bus nested in a Music bus, a Hall bus fed by a pre- and a post-fader send with a lane on
> one, a plugin compressor and a follower keyed by the kick, a VCA, a song fade. It bounces
> the same bytes at every block size, after Save and Open, and with every annotation
> stripped; soloing the vocal renders the vocal and its Hall only; the loop of Q8 is
> refused; the window's log replays through `daw_cli --script` to the same project and
> bounce. Then the user's tries by hand.
>
> **Falsified by:** a kernel change; a routing table stored beside the graph; a send level
> that cannot take a lane; a bounce that changes with the block size; a loop that reaches
> the compile.

### ❓ Q23. [Modular] Its place on the roadmap

The tail reads plugin hosting, then audio tracks and recording, then sends and buses.
Keep that order?

*Facts.* Every ticket except plugin side-chains (Q7) and extra outputs (Q15) works on MIDI
tracks with soundfonts. Plugin side-chains need PR 119's node; mono sources need audio
tracks.

➡️ **Recommend keeping the order, and letting the grilling and the plugin-free tickets run
beside audio tracks if the user wants the parallel capacity.** The order is the user's.

## After round 1

These wait on answers above:

- **Q2 → kinds of tracks.** If a bus is a track: may a later audio track take audio
  inputs too (REAPER's "any track is a bus")? If a role of its own: its rule text.
- **Q3 → the arrangement's tree.** Where a bus row sits relative to the tracks folded under
  it, and what `track move` does to a folded track.
- **Q4 → the main output's mark.** Whether the main output is found by the meter's wire
  alone, or also by its port name, and what a track that another tool rewired reads as.
- **Q5 → the gate's place** for pre-fader sends: one more gain fed by the gate, or the
  send's level multiplied by it.
- **Q7 → the key's width and tap list:** whether a key may also tap before the effects
  (Live's Pre FX, Bitwig's any point), and what a mono key does to a stereo source.
- **Q9 → the song's controls** beyond volume, and what the window's Song strip draws.
- **Q12 → VCA solo**, and how `controls` and the lanes show a VCA's offset.

## Prerequisites

- **P1. Plugin hosting (draft PR 119)** for plugin side-chains (Q7), the song's effect chain
  (Q9), compile-time delays (Q13) and extra outputs (Q15). Sends, buses, followers, VCAs,
  solo and the song's fader need none of it.
- **P2. The automation claim's close** on the user's tries, which frees the next-claim slot.
- **P3. The audio-tracks grilling** (a sibling session is surveying it on 2026-12-18),
  which may bring mono tracks and audio inputs on tracks, and so bears on Q2 and Q11.
- **P4. Automation ticket 23, the Device tab**, where Q20's picker lives.

## Unresolved facts

To check before or during the grilling; none blocks round 1.

- **U1. Mute and pre-fader sends** in Bitwig, Logic, FL Studio, Pro Tools and Studio One
  (Q5): undocumented; Pro Tools only from forum excerpts.
- **U2. Logic's feedback rule** and whether Studio One's covers sends (Q8).
- **U3. Side-chain compensation** in Live and Cubase (Q13).
- **U4. What deleting a destination does** in six of eight (Q14).
- **U5. How PR 119's delay pass treats a key input.** Its glossary aligns "every path into a
  join"; whether the plugin node's aux port is such a join is for its spec (Q13).
- **U6. Cost at the milestone's scale.** Sixteen tracks with sends and buses add gains, mix
  inputs and fan-out; nothing measured. The milestone's bar is 16 tracks and 8 plugins at a
  256-sample buffer.
- **U7. Feedback by chunks.** Whether running a loop in chunks of at most D frames, which
  block-size invariance permits, is admissible for the later feedback claim (Q8). Not
  needed in this one.
- **U8. The big manuals** (REAPER, Logic, Bitwig, Pro Tools PDFs) were not read; they may
  settle several "not documented" cells.

## Proposed node policy, for the grilling session to decide and report

- A send's gain is today's `GainNode` with its 5 ms ramp; a bus sums its inputs with a
  `MixNode` in the order the sends were added, so the sum is block-size invariant.
- A key input is stereo, like every track output today; a plugin that wants mono gets PR
  119's N10 average.
- A bus's transport input is fed from the transport like a track's, so its lanes and LFOs
  work unchanged.
