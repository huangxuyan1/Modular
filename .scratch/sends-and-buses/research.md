# Sends, returns, buses, groups and side-chains in eight DAWs and three plugin standards

Type: research (survey for the sends-and-buses grilling)
Date: 2026-12-18

Research only. Nothing here is a recommendation for Modular; what Modular has today is
[facts.md](facts.md), and the questions built on both are [questions.md](questions.md).
Each product was read from its vendor's own manual, help centre, release notes or SDK
on 2026-12-18, one pass per product. Facts are summarized in my own words, each with a
source key; the URLs are in [Sources](#sources) at the end. "Not documented" means the
pages read do not say, not that the product lacks it. "Secondary" marks the few facts
taken from a forum or a third-party page because no vendor page covered them.

The ten questions asked of every DAW: return, group and VCA kinds; pre- and post-fader
sends and their default; send levels as automatable controls; mono, stereo and send
panning; side-chain inputs; feedback loops; delay compensation across buses; the main
output; how the mixer shows it; and what the saved project stores. Solo comes up in
every product too, so it has its own line.

**Versions read.** Ableton Live 12.4.17; Bitwig Studio 6.1 (guide labelled 5.3); Logic
Pro for Mac 13.0; Cubase Pro 16.0; REAPER 7.86; FL Studio 2026.2 (26.2.3); Pro Tools
2026.11 (help build 2026.4); Fender Studio Pro 8.2, which is Studio One renamed. VST 3
interfaces from `master` (SDK 3.8.1 the latest listed), CLAP 1.2.11, Apple's current
Audio Toolbox reference.

**Not read.** The big PDF manuals: REAPER's (28.5 MB), Logic's (47.9 MB), Bitwig's
(62 MB) and Pro Tools' (89 MB). Studio One 6 and 7 pages, now redirected to the Fender
manual. No vendor documents its native project format.

## Contents

1. [Ableton Live](#1-ableton-live)
2. [Bitwig Studio](#2-bitwig-studio)
3. [Logic Pro](#3-logic-pro)
4. [Cubase Pro](#4-cubase-pro)
5. [REAPER](#5-reaper)
6. [FL Studio](#6-fl-studio)
7. [Pro Tools](#7-pro-tools)
8. [Studio One (Fender Studio Pro)](#8-studio-one-fender-studio-pro)
9. [Plugin standards: VST 3, CLAP, Audio Unit](#9-plugin-standards-vst-3-clap-audio-unit)
10. [Comparison](#10-comparison)
11. [What most of them share](#11-what-most-of-them-share)
12. [Not found anywhere](#12-not-found-anywhere)
13. [Sources](#sources)

## 1. Ableton Live

Live 12.4.17 (2026-12-10) [AL-rn]. The current manual split the old "Mixing" chapter into
"Tracks" and "The Mixer"; the old page is still served and cited as [AL-mixing-old] only
where the new ones are silent. The knowledge base refused automated fetches and was read
in a browser.

- **Track kinds.** Audio, MIDI, **Group**, **return** and **Main** [AL-tracks]. A return
  holds effects and no clips, and takes input only from sends; returns are lettered A, B…
  by position [AL-tracks] [AL-routing]. A **Group Track** wraps selected tracks (groups
  nest) and sums them, with its own effects and mixer; if its members route elsewhere it
  becomes a plain folder [AL-tracks]. **Any audio track can be a submix bus**: other
  tracks pick it as their output [AL-routing]. **No VCA**: the word appears in no mixer
  chapter and no knowledge-base article; moving one control of a multi-track selection
  moves the others by the same amount [AL-tracks].
- **Into a bus.** One **Audio To** per track: Main, a track, a device's input on a track,
  Ext. Out, or **Sends Only** [AL-routing]. Grouping sets each member's output to the
  group unless it already had a custom one [AL-tracks]. A track can also **tap another
  track as its input**, Pre FX, Post FX or Post Mixer, so many tracks may listen to one
  [AL-routing].
- **Sends.** **At most twelve returns per Set**, so one send per return on every track,
  lettered to match [AL-mixer] [AL-lom-mixer]. **Pre/Post is set per return, not per
  send**: one toggle per letter on the Main strip, governing every track's send to that
  return; **Post by default** [AL-mixer] [AL-mixing-old]. Pre skips the track's pan,
  volume and Track Activator (mute) [AL-mixer]. No pre-FX send; that is an input tap
  instead [AL-routing]. Range and a new send's level are not documented; a 12.1 fix
  suggests −∞ is the reset value [AL-rn].
- **Automation.** "Practically all" mixer controls, sends included; each send is a
  parameter like volume and pan [AL-auto] [AL-lom-mixer]. **Clip envelopes modulate a
  send** only downward, as a percentage of the knob [AL-clipenv].
- **Channels and pan.** Everything in a device chain is stereo; mono is copied to both
  sides [AL-routing]. **Sends have no pan of their own**: a Post send follows the track's
  pan, a Pre send ignores it [AL-mixer].
- **Side-chains.** **Chosen in the device**: built-in dynamics, filters and Roar offer any
  routing point as a source with a tap (Pre FX, Post FX, Post Mixer), a gain, a mix and a
  listen button [AL-fx]. Third-party VST and AU plug-ins get the same panel since 10.1
  [AL-plugins] [AL-kb-sc]. The older way, still documented, routes a source's output to a
  device input on another track [AL-routing]. Instrument tracks and groups can be sources
  [AL-fx] [AL-rn]. A side-chained device is a point the scheduler must wait at
  [AL-kb-mc].
- **Feedback.** **Allowed.** A return can feed its own input, which is why **every send
  on a return starts disabled**, to be enabled from the context menu [AL-mixer]. The
  Looper recipe routes a track's output through another and back into the same Looper
  [AL-fx]. A return may output to an audio track [AL-mixer]. Warnings and the loop's delay
  are not documented.
- **Delay compensation.** On by default, saved with the Set; it covers audio, automation
  and modulation and **plug-ins on returns** [AL-kb-pdc] [AL-devices]. **Documented
  gaps**: a return routed back into a track is not compensated while that track's send to
  it is on; "Reduced Latency When Monitoring" drops compensation on returns, so a
  monitored track and its reverb drift apart [AL-kb-pdc] [AL-kb-rlwm]. Side-chain paths:
  not documented.
- **The main output.** The **Main track** (renamed from Master in 12.0): one only, with a
  fader and effects, the send Pre/Post toggles, cue controls and the tempo and crossfader
  automation; no sends [AL-tracks] [AL-rn] [AL-mixer] [AL-auto]. Any track may output to
  hardware instead [AL-routing].
- **The mixer.** In Session and, since 12.0, Arrangement view; a **send knob per return
  on every strip**; returns and Main on the right of the mixer and at the bottom of the
  arrangement; an In/Out section with From and To choosers; groups fold [AL-mixer]
  [AL-tracks] [AL-routing]. Racks can unfold their chains into the mixer [AL-racks]. No
  matrix.
- **The saved project** (`.als`, not documented). Merging Sets brings every track but
  the returns [AL-kb-merge]. What deleting a return does to sends is not documented.
- **Solo.** Soloing a track keeps the returns audible when Solo in Place is on;
  soloing a return still lets other tracks' sends reach it; soloing a receiver keeps its
  feeders [AL-mixer] [AL-mixing-old] [AL-routing].
- **Racks.** A Drum Rack has up to six **return chains** fed by per-pad post-fader sends
  [AL-racks].

## 2. Bitwig Studio

Bitwig Studio 6.1 (2026-08-26) [BW-rn61]. The online guide still describes 5.3, and the
6.0 and 6.1 release notes change nothing about sends, FX tracks or side-chains, so the
5.3 guide stands for those [BW-rn60] [BW-rn61]. The guide's PDF (62 MB) was not read.

- **Track kinds.** Instrument, Audio, Hybrid, **Group**, **FX**, and one **Master**
  [BW-tracks]. An **FX track** sums what other tracks send it and processes the sum; since
  4.3 it has sends of its own [BW-tracks] [BW-rn43]. A **group** holds any tracks, other
  groups and **its own FX tracks**, with an internal master and its own output; in 6.0 clips
  on the group's lane override that master [BW-tracks] [BW-rn43] [BW-rn60]. **No VCA**
  [BW-tracks]. Layers inside Drum Machine and the layer containers have their own volume,
  pan and sends, and unfold as mixer channels [BW-mix].
- **Into a bus.** One output chooser per track, Master by default [BW-io] [BW-master].
  **Fan-out is pulled from the other end**: sends, an audio track's input chooser, the
  **Audio Receiver** device and side-chain choosers each pick a source, which can be any
  track, a point inside a device chain, a single Drum Machine pad, or one output of a
  multi-output plug-in [BW-io] [BW-route] [BW-rn11] [BW-sc-tut] [BW-vst].
- **Sends.** One per FX track on every track, named after it [BW-mix]. Each send's mode is
  **Auto, Pre or Post; Auto is the default** and follows the destination FX track, which is
  post-fader unless its "Pre-fader (Cue)" button is on [BW-other]. No pre-FX mode [BW-mix].
  **New sends start switched off** (since 4.3) and switch on when touched or automated; a
  disabled send keeps its level [BW-mix] [BW-rn43]. Old fixes treat sends as following the
  channel's mute and solo [BW-rn13]; a Pre send under mute is not documented.
- **Automation and modulation.** Send levels take automation lanes, and **modulators** on a
  track, a group (reaching its children) or the master (reaching any track) can drive
  volume, pan, mute and **send levels** [BW-auto] [BW-mod] [BW-rn50]. Range and a new
  send's level are not documented.
- **Channels and pan.** "All audio paths are stereo" [BW-sig]. A send's own pan is not
  documented.
- **Side-chains.** **A chooser in the device or plug-in header** lists every track, pre- or
  post-fader, and through a nested menu any point inside a device chain or a single pad;
  a small fader sets the key's level and an "Sc FX" slot processes it [BW-sc-tut]
  [BW-dyn]. Third-party plug-ins get the chooser when they have a side-chain bus [BW-sc-tut]
  [BW-rn11]. **Modulators also listen to any project audio**: Audio Sidechain (averaged) and
  Audio Rate (instantaneous) [BW-modlist].
- **Feedback.** **Allowed between FX tracks, with one buffer of delay**: a send to an FX
  track on its right in the mixer runs at once; a send to one on its left, or to itself, is
  delayed by one audio buffer and marked with an icon. The same holds inside groups and Drum
  Machine [BW-rn43] [BW-other]. Elsewhere the release notes fix loops as bugs [BW-rn13].
  The Grid refuses a direct feedback cable and offers a Long Delay module of at least one
  block [BW-grid].
- **Delay compensation.** One engine since 1.1, no modes; the notes name "complex
  side-chaining", Drum Machine return chains, group and project modulators and cue outputs
  as covered [BW-rn11] [BW-rn13] [BW-rn33] [BW-rn50b] [BW-rn51]. A maximum exists and a
  notification says when it is exceeded [BW-rn33]. Backward FX sends keep their one-buffer
  delay by design [BW-other].
- **The main output.** **Master**, one per project, a full track with devices, modulators
  and a fader, no sends; it outputs to the Studio path; tracks may go to hardware outputs
  directly [BW-master] [BW-mix] [BW-rn11].
- **The mixer.** Sections from the top: headers, clips or meters, remotes, devices,
  **sends as a column of named knobs**, I/O, channel strip, crossfader [BW-mix]. **FX tracks
  stand left to right, and that order decides which FX-to-FX sends are delayed** [BW-rn43].
  An FX track's header lists every track sending to it, with meters and amounts [BW-dev].
  Groups fold; in 6.0 a group can be entered [BW-rn60]. No matrix.
- **The saved project** (`.bwproject`, not documented) [BW-proj]. Copy and paste carries
  sends and I/O routing [BW-rn50]. Renaming an FX track renames its sends [BW-rn11]; what
  deleting it does is not documented. **DAWproject**, Bitwig's open exchange format, does
  document routing: a channel has a role (`regular`, `master`, `effect`, `submix`, `vca`)
  and a destination channel by id; a send has a `pre` or `post` type, a destination id, a
  volume and an optional pan and enable; there is **no side-chain element** [BW-dawp]
  [BW-dawp-xsd].
- **Solo.** Exclusive solo and Solo as Cue [BW-mix]. Soloing a return keeps its sources'
  sends audible (a 1.3.10 fix) [BW-rn13]; since 6.0, solo no longer pulls in tracks fed
  from a soloed track's output [BW-rn60].

## 3. Logic Pro

Logic Pro for Mac 13.0, the guide's current version [LP-new13]. The full PDF (48 MB)
was not read; one legacy Logic 9 page is used where the current guide is silent, and
marked.

- **Track kinds.** Tracks and channel strips are kept apart. Strip types: audio,
  instrument, aux, output, master, VCA, MIDI; "bus" and "input" strips survive only in
  old projects and the Environment [LP-cstypes] [LP-busobj]. An **aux** is the return,
  the subgroup and the splitter alike, and also takes a multi-output instrument's extra
  outputs [LP-auxov]. It is made automatically when a send or an output picks an unused
  bus [LP-auxov] [LP-subgroup]. Auxes and outputs have no track unless one is made for
  them, for automation [LP-sigflow]. A **folder stack**'s main strip is a VCA-like master:
  no audio passes through it. A **summing stack** routes each subtrack to a bus whose aux
  belongs to the main track, which then has inserts, sends and a fader [LP-stacks].
  Stacks nest [LP-stackedit]. A **VCA strip** changes its members' own volumes; members
  may go to different outputs, and their post-fader sends follow it [LP-vca].
- **Into a bus.** **A bus is a numbered route, not a channel**: sends and outputs choose
  "Bus N", and the aux whose input is that bus receives it; up to 256 buses [LP-sends]
  [LP-subgroup] [LP-specs]. A strip has **one output slot**; more destinations are
  sends [LP-multidest]. Adding a track to a summing stack reroutes its output to the
  stack's bus; removing it sends it back to Stereo Out [LP-stackedit].
- **Sends.** Up to **12 per strip** [LP-sends] [LP-specs]. **Three taps**: Pre Fader
  (before fader and pan), Post Fader (after the fader, before pan), Post Pan; no pre-insert
  tap [LP-sends]. The **default** is not in the current guide; the Logic 9 manual says Post
  Fader [LP-l9sends]. A send slot shows its bus number and the aux's name; each send has a
  level, a position and a mute [LP-sends] [LP-css]. Whether mute silences a pre-fader send
  is not documented.
- **Automation.** Send levels are automatable, Trim and Relative modes included, and
  "Volume, Pan, Sends" can be sample accurate [LP-automodes] [LP-audiogen]. Send pan and
  on/off automation, the range and a new send's level are not documented. **Sends on
  Faders** puts one bus's send levels on every strip's fader [LP-sof].
- **Channels and pan.** A Post Pan send carries the channel's pan; Pre and Post Fader
  sends do not [LP-sends]. **Independent Pan** gives a send its own pan type and position
  [LP-sendpan]. An auto-made aux takes its source's format [LP-outfmt].
- **Side-chains.** A **Side Chain menu in the plug-in header** lists tracks (instruments
  included), hardware inputs and buses; an aux reaches it only through a bus
  [LP-plugwin] [LP-ultrabeat]. The side chain only controls; its audio is not heard,
  except in Ducker, which mixes it in [LP-compuse] [LP-ducker]. Several instruments take a
  side chain [LP-plugwin]. The tap of a track used as a source is not documented.
- **Feedback.** **Not documented.** Auxes have sends, so auxes feed auxes [LP-sends].
- **Delay compensation.** Off, "Audio and Software Instrument Tracks" (aux and output
  strips not covered), or **All**, which delays every strip, auxes and outputs included,
  and also covers **side-chain signals and automation** [LP-audiogen] [LP-latency]. Low
  Latency Monitoring bypasses plug-ins on monitored tracks and switches off their sends
  unless a send is marked "Low Latency Safe" [LP-latency].
- **The main output.** **Stereo Out**, an output strip, takes every track by default; it
  has inserts and no sends [LP-outcs] [LP-stereoout]. The **master strip is a VCA**,
  scaling every output strip, with Dim [LP-cstypes] [LP-projvol]. Several output strips
  can exist; output and master strips cannot be deleted [LP-outcs] [LP-cstypes].
- **The mixer.** Single (the focused track's signal flow), Tracks and All views; a filter
  shows only strips that send or receive a bus [LP-mixov] [LP-mixview]. Sends are stacked
  slots with a knob; Shift-click jumps to the destination aux [LP-sends]. Stacks collapse
  [LP-stackmix]. No routing matrix [LP-csobj].
- **The saved project** (format not documented). Track Import brings sends with their
  destinations, and a "Keep Bus Number" option, which suggests **routing is kept by bus
  number** [LP-import]. Bus labels live in app settings, not the project [LP-iolabels].
  Deleting a fed aux raises a dialog [LP-cstypes]; what happens to the sends is not
  documented.
- **Solo.** A strip in a soloed strip's signal flow stays audible, its Solo button
  flashing: **soloing an aux keeps its sources playing** [LP-mutesolo] [LP-solotrk].
  Control-click makes a strip solo-safe [LP-mutesolo].

## 4. Cubase Pro

Cubase Pro 16.0, released 2026-11-04 [CB-rel16] [CB-new16]. Most topics are shared with
Nuendo.

- **Track kinds.** **Effect channel tracks** (returns, made with their plug-in),
  **group channel tracks** (submixes holding only automation), **folder tracks**, which
  since 15.0.20 may have a group channel summing their contents, and **VCA fader
  tracks**, a control for one link group's volume, mute, solo, listen, monitor and record
  [CB-fxtrk] [CB-grptrk] [CB-folder] [CB-new15] [CB-vca]. Input and output busses are
  set in Settings > Audio > Connections [CB-conn]. An audio track can take a group or
  effect bus as its input, to record it [CB-usegrp].
- **Into a bus.** Output routing of audio, instrument, group and effect channels goes to
  output busses, groups or effect channels, or to a side-chain input [CB-outbus].
  "Group Track to Selected Tracks" makes a group and routes the selection to it; tracks
  moved into a folder with a group channel are rerouted to it [CB-grpsel]
  [CB-foldergrp]. **Direct Routing** gives a channel eight post-fader, post-pan
  destinations; one is active unless **Summing Mode** feeds several at once, and the
  switches are automatable [CB-dr] [CB-drsum] [CB-drauto].
- **Sends.** **16 per channel** since 16.0, up from 8 [CB-new16]. Each moves between
  **pre- and post-fader** from its context menu; no pre-FX or pre-pan send [CB-prepost].
  The default is not stated [CB-prepost] [CB-mixing]. A setting, **Mute Pre-Send when
  Muting Channels**, makes mute silence pre-fader sends [CB-mixing]. Choosing a
  destination does not switch a send on; an on/off control does, and Sends Bypass
  bypasses them all [CB-sendadd] [CB-sendbyp]. A send is labelled by its destination
  [CB-sendview]. "Connect Sends Automatically for New Channels" wires new channels' sends
  to the existing effect channels [CB-mixing].
- **Automation.** Sends have automation tracks [CB-show]; which send parameters is not
  listed. A **Default Send Level** setting; no range stated [CB-sendlvl] [CB-mixing].
  Channel **modulators** reach mixer parameters, sends not named [CB-mod]. Link groups
  link sends [CB-linkset].
- **Channels and pan.** Each send has its own pan; **Link Panners** makes send panners
  follow the channel's, and a setting turns it on for new tracks [CB-sendpan]
  [CB-mixing]. The panner follows the destination's format [CB-surr].
- **Side-chains.** Enabled in the plug-in panel; a **Side-Chain Routing panel** lists one
  row per source with on/off, level, meter and a **pre/post-fader switch**, and adds or
  removes sources [CB-scpanel] [CB-sccomp]. A source is a channel's **output routing or
  one of its sends**, from audio, instrument, group or effect channels [CB-outbus]
  [CB-sendsec]. Instruments take side-chains too [CB-scvsti]. Moving the plug-in to
  another channel drops its connections [CB-sc].
- **Feedback.** **Prevented.** Side-chain options that would make a loop "or added
  latency" are made unavailable [CB-sc]. For sends and output routing only a forum thread
  says a destination that would close a loop is not offered [CB-forum-fb, secondary].
  Returns send to returns [CB-sendsec].
- **Delay compensation.** Across the whole signal path [CB-pdc] [CB-dc]. **Constrain
  Delay Compensation** puts plug-ins on instrument, record-enabled, group and output
  channels into a low-latency mode or off, **leaving effect channels alone** [CB-cdc].
  Side-chain compensation is not documented.
- **The main output.** **Main Mix**, the output bus every new channel goes to; several
  output busses may exist, and only Main Mix passes the Control Room [CB-mainmix]
  [CB-crout]. Output channels have inserts and Direct Routing [CB-cdc] [CB-dr].
- **The mixer.** The MixConsole's sections run Routing, Pre, Modulators, Inserts, EQ,
  Strip, Sends, Cue Sends, Direct Routing, Quick Controls [CB-racks]. Send slots above the
  fader show destination and level [CB-sendview]. VCAs sit at the right before the
  outputs [CB-vcamix]. Since 16.0 folder collapse syncs between track list and mixer
  [CB-new16]. No matrix.
- **The saved project** (`.cpr`, not documented) records its busses' ports; on another
  machine unmatched ports open a **Missing Ports** dialog [CB-ports]. Saving mixer
  channels to a preset leaves out their routing [CB-savech]. What deleting a destination
  does is not documented.
- **Solo.** Solo Defeat keeps a channel audible; a setting makes a group's mute also mute
  its sources; implied solo is not documented [CB-solo] [CB-mixing].
- **VCAs nest** and their automation can be merged into the members' own
  [CB-vcanest] [CB-vcaauto]. **Instrument stacks** (16.0) sum up to eight layers into one
  channel [CB-stack].

## 5. REAPER

REAPER 7.86 (2026-11-13) [RP-chg]. The User Guide PDF (28.5 MB) was not read; facts come
from the changelog, the ReaScript reference, the feature page and smaller official PDFs
that reproduce changed guide pages. The `.RPP` layout comes only from search excerpts of
an offline community wiki, marked secondary.

- **Track kinds.** **None**: "any track can be a bus" [RP-sonar]. A **folder** is a depth
  number on an ordinary track; its children feed it, and it feeds its parent; folders
  nest [RP-api] [RP-u669] [RP-about]. **VCA is a group setting** (lead and follow) on
  ordinary tracks, chainable [RP-api] [RP-chg]. FX containers (7.0) have their own
  channels and explicit feedback channels [RP-api] [RP-wn7].
- **Into a bus.** Three ways: the **parent send** (on by default, to the folder or the
  Master, with a channel offset and count), **sends**, and per-track **hardware
  outputs**. A send is one object, a send at its source and a **receive** at its
  destination [RP-api] [RP-wn7]. A track may use all of them at once [RP-api].
- **Sends.** Modes: post-fader (post-pan), pre-fader post-FX, pre-FX, and **pre-receive**
  (7.78), which leaves out what the track receives so a track can send MIDI to a sampler
  and take its audio back without a loop [RP-api] [RP-chg] [RP-u674]. **Default
  post-fader (post-pan), at +0 dB, both set in preferences** [RP-u674] [RP-wn7]. A
  preference lets pre-fader sends ignore the source's mute, implying that **by default
  mute silences them** [RP-u674]. Sends are named by track, unlimited, reorderable, and
  carry audio, MIDI or both [RP-api] [RP-chg].
- **Automation.** Volume, pan and mute envelopes per send, each with its own automation
  mode [RP-api] [RP-chg]. Parameter modulation is documented for FX parameters only.
- **Channels and pan.** Tracks have 2–128 channels; a send picks source channels, width
  and destination offset, with a mono flag; channel counts grow to fit [RP-api] [RP-chg].
  Every send has its own pan and pan law; post-fader sends are after the track's pan, both
  pre-fader modes before it [RP-api] [RP-u674].
- **Side-chains.** **An ordinary send into spare channels, usually 3/4**, which the
  plug-in's pin connector maps to its auxiliary input [RP-fx]. Dragging a track's routing
  button onto a plug-in window makes the send and the pins [RP-chg]. Any track, bus or
  folder can be a source, at any send mode [RP-api]. Any plug-in can also be driven from
  audio through parameter modulation [RP-about].
- **Feedback.** A per-project checkbox, **"Allow feedback in routing", off by default**,
  with a warning about loud noises [RP-u669] [RP-sos, secondary]. Sends to self are
  dropped on load [RP-chg]. A 2006 note says feedback routing turns off delay
  compensation and read-ahead for the tracks involved [RP-chg]. The loop's delay is not
  documented.
- **Delay compensation.** Automatic, with a per-FX-chain mode (per FX, per chain by
  default since 6.20, or ignore) and a hardware-output mode for the Master chain [RP-chg]
  [RP-api]. No page states outright that sends, folders and side-chains are covered;
  changelog fixes to "sends to tracks that use PDC" imply sends are [RP-chg].
- **The main output.** The **Master** is a track: FX chain, volume, pan, mono modes,
  envelopes, more than two channels, several hardware outputs [RP-wn7] [RP-chg]. Since
  7.46 an optional dedicated solo bus [RP-chg].
- **The mixer.** A send list on each strip, reorderable, tinted by destination; a
  per-track routing window; and a **routing matrix** of sources by destinations, where a
  click makes a send [RP-chg] [RP-u674] [RP-sonar]. A wiring view since 6.0 [RP-chg].
  Folders collapse [RP-api] [RP-wn7].
- **The saved project** is text ("RPPXML"), with no official spec [RP-api]. Secondary:
  a send is an `AUXRECV` line on the **receiving** track naming its source by **track
  index** [RP-wiki]. Tracks carry GUIDs [RP-chg]. What deleting a destination does is not
  documented.
- **Solo.** Solo-in-place by default; **soloing a track keeps every track that receives
  from it audible**, through several levels; solo defeat (solo-safe) per track [RP-u674]
  [RP-chg] [RP-api].

## 6. FL Studio

FL Studio 2026.2, last updated 26.2.3 on 2026-12-17 [FL-new].

- **Track kinds.** **One kind**: up to 500 stereo **Insert** tracks, plus **Master** and
  **Current** (a monitor that follows the selection) [FL-mix] [FL-new25]. No return, bus,
  folder or VCA type: any insert becomes a bus by routing into it, and mixer "groups" are
  visual separators [FL-mix] [FL-menu]. "Create submix" rewires selected tracks through
  one [FL-menu]. Instruments reach the mixer through their channel's mixer-track
  selector [FL-rack].
- **Into a bus.** Select a source and click the **send switch** on the destination; the
  switch becomes a level knob on the destination's strip [FL-mix] [FL-io]. **The link to
  Master is itself such a switch**, which may be turned off [FL-io]. A track may send to
  any number of tracks, and may go straight to a hardware output, skipping Master [FL-mix].
- **Sends.** **Always post-fader**, a level knob only, no pan; a pre-fader or mid-chain
  send needs the **Fruity Send** plug-in in an effect slot, with its own level and pan
  [FL-mix] [FL-send]. Range and a new send's level are not documented.
- **Automation.** "Most mixer controls" are automatable; no primary page names the send
  knob, a tutorial says it is [FL-mix] [FL-auto] [sec-payhip, secondary].
- **Side-chains.** **A send at level 0 is a side-chain-only link**, drawn as a grey
  cable; a plug-in picks its source among tracks linked to its own track [FL-mix]
  [FL-lim]. Third-party plug-ins map linked tracks to inputs in the wrapper [FL-wrap].
  Instrument channels take no audio input, so a synth cannot be side-chained [FL-wrap].
- **Feedback.** **Prevented**: FL disables any routing that would make a loop, a track
  to itself included; a track already feeding the selection shows a greyed switch
  [FL-io] [FL-mix]. No option to allow loops.
- **Delay compensation.** Automatic by default, covering routing between tracks,
  multi-output plug-ins and side-chains; per-track opt-out and manual offsets
  [FL-menu] [FL-props]. Recent changelog fixes show side-chain and plug-in-send
  compensation is fragile [FL-log].
- **The main output.** **Master**, a track with effects and fader; renders include only
  tracks that reach it [FL-mix] [FL-export].
- **The mixer.** A routing area at each strip's foot: arrows, knobs, cables, grey links
  for side-chains, grey switches for the loop guard; optional cables drawn between tracks
  [FL-mix] [FL-menu]. "Alt Solo" solos a track with everything routed to and from it
  [FL-menu].
- **The saved project** (`.flp`, not documented). **Deleting a track that others feed
  reroutes them to its own destinations** (since FL 25) [FL-log]. Plug-in routing is kept
  as absolute mixer-track numbers since 2026.2 [FL-wrap] [FL-new].

## 7. Pro Tools

Current release 2026.11; its What's New lists no mixer changes [PT-wn2611]. Facts come from
the HTML Reference Guide's 2026.4 build, the newest dated one online [PT-help]. avid.com
refuses automated fetchers, so its pages were read in a browser; the user forum only
through search excerpts, marked secondary.

- **Track kinds.** Audio, Aux Input, Instrument, MIDI, Master Fader, VCA Master, and two
  folders [PT-types] [PT-folders]. An **Aux Input** is the return and the submix alike:
  its input is a bus or a hardware input, its inserts pre-fader [PT-types]. A **Routing
  Folder** is a folder that is also an Aux; membership and routing are separate, so a
  member is routed through it only if "Route Tracks to New Folder" is ticked, and any
  outside track may feed it. A **Basic Folder** only organizes. Folders nest nine deep
  [PT-folders]. A **VCA Master** has no audio, input, output, inserts or sends: it drives
  its Mix group's volume, mute, solo and record-enable, member faders move to show the
  combined level, VCAs nest, and a track in several VCAs sums them [PT-vca]. Limits on
  Ultimate: 1,024 Aux and Routing Folder tracks, 128 VCAs, 512 Master Faders [PT-limits].
- **Into a bus.** Nothing routes track to track: every output and send targets a named
  **bus path** from the I/O Setup, and the destination picks that bus as its input
  [PT-buses]. "New Track…" in a send or output selector creates the track and the bus and
  wires both [PT-sends] [PT-assign]. A track output may go to several paths at once, and
  so may one send [PT-iopaths] [PT-sends]. No "receive" exists [PT-assign].
- **Sends.** Ten per track, A–J, addressed by slot letter, the button showing the path's
  name [PT-sends]. Each is **pre- or post-fader**, both after the inserts; no pre-FX or
  post-pan tap is documented [PT-outwin] [PT-inserts]. The **default tap is not
  documented**; forum excerpts say post-fader [PT-duc, secondary]. A new send's **level**
  is a preference, from −∞ to +12 dB, **−∞ by default** [PT-mixpref]. Whether mute
  silences a pre-fader send is not documented; forum excerpts say it does not [PT-duc,
  secondary]. Each send has its own mute; an inactive send keeps its slot and automation
  [PT-sends] [PT-editsends]. Low Latency Monitoring bypasses sends unless told otherwise
  [PT-mixpref].
- **Automation.** Send level, mute and pan are each an automation playlist; a send can
  follow Mix groups; "Copy to Send" copies a track's fader moves or automation onto sends
  [PT-autosend] [PT-groups]. Range not stated; Alt-click sets 0 dB [PT-sends]. No
  modulation.
- **Channels and pan.** A send is mono, stereo or wider, taking the width of its path;
  narrower or wider paths fold down or fan out [PT-sends]. A send has its own pan, or
  **Follow Main Pan** per send, which greys its pan out [PT-outwin] [PT-editsends]. Pan
  depth is per session, −3 dB by default [PT-pan].
- **Side-chains.** A plugin with a key input shows a **Key Input selector in its window
  header** listing inputs and buses, with External Key and Key Listen buttons; **keys are
  mono** [PT-sc] [PT-plugwin]. A track feeds a key by a send or output to a bus, so the
  key is pre- or post-fader as that send is [PT-ug] [PT-sc]. No track picker.
- **Feedback.** **Flagged, not blocked**: the delay-compensation indicator turns red for a
  loop it cannot compensate, the example being a track routed to its own input [PT-adc].
  Auxes have sends, so returns feed returns [PT-types]. The delay inside a loop is not
  documented.
- **Delay compensation** covers plugin and hardware-insert delay **and the mixer's
  routing, sends and buses included**, up to 16,383 samples per channel at 48 kHz; a
  track over that gets none [PT-adc]. **Side-chains are compensated only with the
  "Compensate Side Chains" preference on**. An Aux can bypass compensation for
  low-latency monitoring; each track has a user offset [PT-adc] [PT-mixpref].
- **The main output.** The **Master Fader is a gain stage on one path, not a summing
  track**: no input, sends, pan, mute or solo; post-fader inserts; one per path, but many
  paths [PT-types]. New tracks go to a "Default Output Bus" [PT-ioopt].
- **The mixer.** Strips show inserts, sends, I/O, pan, fader and meter [PT-ug]. Sends
  show as five slot buttons per bank, in a floating send window, or **expanded**: one
  send's level, pan and mute inline on every strip [PT-sendview] [PT-outwin]. A pre-fader
  send is blue [PT-editsends]. Auxes, VCAs and folders are ordinary strips; a folder's
  members close with it [PT-strips] [PT-folders]. No matrix; **Bus Interrogation** shows
  which tracks use a path [PT-busint].
- **The saved session** (`.ptx`, format not documented) keeps its buses, so assignments
  survive a move; on open, output buses match **first by unique id**, then by name and
  format [PT-buses] [PT-session]. A send stores its path, level, pan, mute, FMP, pre/post
  and automation [PT-editsends]. What happens to sends when a bus is deleted is not
  documented.
- **Solo.** Solo-in-place by default, with AFL/PFL paths on request [PT-solo]. Soloing a
  track mutes every other, returns included, unless solo-safe; **a new Aux starts
  solo-safe** [PT-submix] [PT-solo]. Soloing a folder keeps its members; muting a Routing
  Folder mutes only its output [PT-solo].
- **Multi-output instruments** feed one Aux per output [PT-submix] [PT-plugbus].

## 8. Studio One (Fender Studio Pro)

Fender Studio Pro 8.2, Studio One's new name; the old manual's address redirects to it
[FS-help]. No Studio One 6/7 page and no 8.x release notes could be read.

- **Track kinds.** Channel types: Audio, Instrument, Aux (an external source with no
  track), **Bus**, **FX**, Output (Main Out, Sub Outs), plus **VCA** channels and the
  **Listen Bus** [FS-console] [FS-vca] [FS-listen]. A Bus is a submix fed mostly by
  channel outputs; an FX channel is a return fed by sends, created by dragging an effect
  onto a send slot, and **solo-safe by default** [FS-console] [FS-routing]. Sends can
  target either [FS-routing]. A **VCA** carries no audio, changes its members' levels
  relatively, controls other VCAs, and can merge its automation into theirs [FS-vca]. A
  **folder track**'s Bus selector routes every track in it to a bus named after the folder
  [FS-folder].
- **Into a bus.** One Output per channel (Main Out by default) plus any number of sends
  [FS-console] [FS-routing]. A Bus or FX input shows how many tracks feed it [FS-console].
- **Sends.** "Always post-inserts", with a **Pre/Post Fader button** per send; the
  default is not documented [FS-routing]. Controls: active, level, pan, pre/post
  [FS-routing]. Cue-mix sends are locked to the channel's level and pan by default
  [FS-cue].
- **Automation.** "Nearly every parameter", send parameters included; range **−∞ to
  +10 dB**; no modulation of mixer controls [FS-auto] [FS-routing]. **Fader Flip** puts
  one send target on the big faders [FS-flip].
- **Channels and pan.** A send has its own pan, **locked to the channel's pan by default**;
  unlocking one makes new sends unlocked [FS-routing]. Buses are mono or stereo
  [FS-console].
- **Side-chains.** **A Sidechain button and menu in the plug-in's header** pick one or
  more source channels, each fed either by a **send** (with pre/post) or by routing the
  source's **output** [FS-routing]. Instruments can be targets [FS-routing].
- **Feedback.** Buses nest without limit, and **"feedback prevention is in place"**: a bus
  routing that would loop cannot be made; whether that covers sends is not documented
  [FS-routing].
- **Delay compensation.** Automatic "through the entire audio path", no settings
  [FS-pdc] [FS-adc]. Side-chains are not covered by the vendor; secondary forum reports
  describe side-chain compensation failures on buses in 8.x [FS-forum, secondary].
- **The main output.** **Main Out**, an output channel at the console's far right, with
  inserts, metering, a Mix Engine FX slot and automation; all channels route to it by
  default; Sub Outs can be mixed down too [FS-console] [FS-mixdown] [FS-mef].
- **The mixer.** I/O at the top, then inserts, then sends; an optional row shows sends
  above the fader; FX, Bus and VCA channels can be kept at the right; Main Out is fixed at
  the far right [FS-console]. Collapsing a folder hides its channels [FS-folder]. No
  mixer-wide matrix [FS-chedit] [FS-io].
- **The saved project** is a `.song` "bundled file" [FS-save] [FS-browse]; routing by
  name or id is not documented. **Removing a Bus reroutes its sources to Main Out**
  [FS-routing]. "Transform to Rendered Audio" renders a whole bus structure [FS-routing].
- **Solo.** Solo-in-place; solo-safe channels (FX channels by default) keep playing
  [FS-console]. The Listen Bus can take soloed channels apart from Main Out [FS-listen].

## 9. Plugin standards: VST 3, CLAP, Audio Unit

The standards describe one plugin's own ports. None defines a send, a return or a mixer
bus; VST 3's only mention is an instrument's *internal* FX sends and returns exposed as
extra output buses [VST3-mdio]. CLAP's repository has no "sidechain" at all (a code
search, 2026-12-18).

- **A side-chain is one more input.** VST 3 marks it with the `kAux` bus type, listed after
  every main bus [VST3-comp]. CLAP has only `CLAP_AUDIO_PORT_IS_MAIN`, one main port per
  direction at index 0; any other port is just another port [CLAP-ports]. Audio Unit has
  no role at all: an extra input bus, which Logic is said to treat as the side-chain by
  convention [AU-guide] [AU-forum, secondary].
- **Where its signal comes from is the host's business** [VST3-mdio].
- **Inactive inputs.** VST 3 buses start inactive and the host activates the ones it uses;
  a plugin may ask for one [VST3-comp] [VST3-busact]. The host still passes buffers for an
  inactive bus: the header allows null pointers, the FAQ says silence [VST3-proc]
  [VST3-faqproc]. CLAP ports start active, and an inactive one still gets zero-filled
  buffers marked constant [CLAP-act]. An AU host must enable an input bus before using it
  [AU-enabled].
- **A plugin may refuse a layout** in all three, and layouts change only while it is
  deactivated: VST 3 `setBusArrangements` adapts or returns false [VST3-proc]; CLAP's
  `select` and `apply_configuration` can fail, the latter all or nothing [CLAP-pcfg]
  [CLAP-cfgp]; AU `setFormat` throws [AU-setfmt]. VST 3's own examples include a mono-only
  side-chain and one that must match the main input [VST3-mdio].
- **Latency is one number per plugin** in all three: samples in VST 3 and CLAP, seconds in
  AU. No standard reports a separate latency for a side-chain or for an output bus
  [VST3-proc] [CLAP-lat] [AU-lat2]. A change goes through deactivation and reactivation
  [VST3-latseq] [CLAP-lat]. None makes host compensation mandatory: the VST 3 FAQ says the
  host adjusts "if it supports that" [VST3-faqproc].
- **The host may tell a plugin each bus's path latency**: VST 3
  `IAudioPresentationLatency`, CLAP's per-buffer `latency`, AU's
  `contextPresentationLatency` [VST3-apl] [CLAP-buf] [AU-ctxlat].
- **Tail** is in samples in VST 3 and CLAP (CLAP's may change while processing) and in
  seconds in AU [VST3-proc] [CLAP-tail] [AU-tail3].
- **Bypass** stays the plugin's job in VST 3, and a bypassed plugin keeps delaying its
  output by its latency [VST3-faqproc].

## 10. Comparison

"n.d." is not documented in the pages read; "sec." is a secondary source.

| | Live | Bitwig | Logic | Cubase | REAPER | FL Studio | Pro Tools | Studio One |
|---|---|---|---|---|---|---|---|---|
| Return | return track, 12 at most | FX track | aux strip | effect channel | any track | any insert | Aux Input | FX channel |
| Group or bus | group track; any audio track | group track, with its own FX tracks | aux; summing stack | group channel; folder group channel | folder parent | any insert | Aux; Routing Folder | bus channel; folder bus |
| VCA | none | none | VCA strip; folder stack master | VCA fader | lead/follow group setting | none | VCA Master | VCA channel |
| A track's output | one | one | one | one, or Direct Routing's eight | parent send, sends and hardware outs | sends, Master's included | one or several paths | one |
| Sends per track | one per return | one per FX track | 12 | 16 | unlimited | unlimited | 10 | n.d. |
| Send taps | pre, post | auto, pre, post | pre, post fader, post pan | pre, post | post, pre post-FX, pre-FX, pre-receive | post; pre by a plug-in | pre, post | pre, post |
| Default tap | post, per return | auto: the return's, post | post (Logic 9 manual) | n.d. | post, a preference | post | n.d. (sec.: post) | n.d. |
| Mute and a pre send | pre ignores the track's mute | n.d. | n.d. | a setting | muted by default, a preference | n.d. | n.d. (sec.: not muted) | n.d. |
| A new send's level | n.d. (−∞ hinted) | starts off | n.d. | a setting | +0 dB, a preference | n.d. | −∞, a preference | n.d. |
| Send pan | none; post follows the track | n.d. | post-pan tap; Independent Pan | own; Link Panners | own | none; Fruity Send's own | own, or Follow Main Pan | own, locked to the track by default |
| Send automation | yes; clip envelopes modulate | yes; modulators | yes | yes; modulators (sends not named) | yes | sec. only | yes | yes |
| Side-chain chosen | in the device | in the device header | in the plug-in header | in the plug-in's routing panel | a send into channels 3/4 | a level-0 send, then the plug-in | in the plug-in header, buses only | in the plug-in header |
| Side-chain tap | Pre FX, Post FX, Post Mixer | pre, post, any point in a chain | n.d. | pre or post per source | the send's mode | n.d. | the feeding send's | the send's pre or post |
| Feedback | allowed; a return's sends start disabled | FX to FX, one buffer late | n.d. | prevented | off by default, per project | prevented | flagged, not blocked | bus loops prevented |
| PDC over buses | yes, documented gaps | yes, up to a maximum | "All" mode, side-chains included | whole path; Constrain mode | per chain; sends implied | yes, side-chains included | yes; side-chains by preference | whole path; side-chain failures (sec.) |
| Main output | Main track | Master track | Stereo Out, and a master VCA | Main Mix output bus | Master track | Master | Master Fader, a gain stage | Main Out |
| Sends in the mixer | a knob per return | a column of knobs | slots | slots | a send list; a matrix | knobs and cables at the foot | slots A–J; expanded view | a send rack |
| Deleting a destination | n.d. | n.d. | a dialog; sends n.d. | n.d. | n.d. | its feeders take its output | n.d. | its sources go to Main Out |
| Solo | in place keeps returns; a receiver keeps its feeders | a soloed return keeps its sources | a soloed aux keeps its sources | solo defeat | receivers of a soloed track stay | Alt Solo: everything routed to and from | new Aux is solo-safe | FX channels solo-safe |

## 11. What most of them share

1. **Two ways in.** Every DAW feeds a bus by routing a track's one output into it and feeds
   a return by sends. Four name a return kind apart from a group kind (Live, Bitwig,
   Cubase, Studio One); Logic and Pro Tools use one aux for both; REAPER and FL Studio have
   one kind of track. Even where the two kinds are apart, they differ in how each is made
   and in their defaults more than in what they can do: Cubase's and Studio One's sends
   target either.
2. **A folder can be the bus.** Seven of eight let an arrangement container be the bus
   its members feed: Live and Bitwig groups, Logic's summing stack, Cubase's folder group
   channel, REAPER's folder, Pro Tools' Routing Folder, Studio One's folder bus. FL Studio
   alone has none. Logic, Pro Tools and Studio One keep membership and routing apart, so a
   track can sit in a folder and go elsewhere.
3. **Sends tap after the effects.** Every DAW offers pre- and post-fader (FL Studio
   pre-fader only through a plug-in), always after the inserts; only REAPER taps before
   effects, and Live does it through an input tap instead. **Post-fader is the default
   wherever one is documented** (Live, Bitwig, REAPER, FL Studio, Logic's old manual); no
   DAW makes pre the default.
4. **Mute and pre-fader sends split them.** Live's pre sends ignore the track's mute;
   REAPER's are muted unless a preference says otherwise; Cubase has a setting; the rest
   do not say.
5. **Send levels are controls.** Automatable everywhere; Live, Bitwig and Cubase also let
   something other than automation move them (clip envelopes, modulators).
6. **Send pan follows the track unless told otherwise**: Live has no send pan at all,
   Logic's Post Pan, Pro Tools' Follow Main Pan, Studio One's lock and Cubase's Link
   Panners all start from the track's pan. Five give a send a pan of its own.
7. **A side-chain is picked at the listener and fed like a send.** Six put the source
   picker on the plugin (Live, Bitwig, Logic, Cubase, Pro Tools, Studio One); underneath,
   Cubase, Pro Tools, Studio One, REAPER and FL Studio say outright that a send or an
   output feeds it. Instruments and buses can be sources wherever it is said. DAWproject,
   the one open format, has no side-chain element.
8. **Feedback is mostly refused.** Cubase, FL Studio and Studio One prevent it, REAPER
   needs a per-project option that is off by default, Pro Tools lets it be made and flags
   it red, Logic is silent. Only Live and Bitwig allow it between returns: Live with a
   return's sends disabled by default, Bitwig with **one buffer of delay** on any send to
   an FX track to its left. No DAW documents a loop shorter than a block.
9. **Delay compensation covers sends and returns** wherever it is documented. Side-chains
   are its weak point: optional in Pro Tools, not documented in Live and Cubase, failing in
   Studio One by forum reports, fixed again and again in FL Studio; Logic and Bitwig claim
   them. Live documents one gap: a return routed back into a track is not compensated
   while that track's send to the return is on.
10. **The main output is a full strip** with effects, a fader and automation in six (Live,
    Bitwig, REAPER, FL Studio, Studio One, and Cubase's output channel). Logic splits it into
    the Stereo Out strip and a master VCA; Pro Tools makes it a gain stage on one path.
11. **VCAs in five, none in three.** Logic, Cubase, Pro Tools, Studio One, and REAPER as a
    group setting; Live, Bitwig and FL Studio have none. Where they exist they carry no
    audio, move members relatively, and nest (Cubase, Pro Tools, Studio One, REAPER).
12. **Solo keeps the path audible**, by implied solo of a soloed bus's sources (Logic,
    Bitwig, Live, REAPER, FL Studio's Alt Solo) or by solo-safe returns by default (Pro
    Tools' new Aux, Studio One's FX channels).
13. **Deleting a destination** is documented only by FL Studio (its feeders take its
    output) and Studio One (its sources go to Main Out).
14. **Saved routing points at a number or an id**: Logic's bus number, REAPER's track
    index (secondary), Pro Tools' bus path matched by unique id, FL Studio's mixer-track
    numbers for plugin routing, DAWproject's channel id. No vendor documents its native
    format.

## 12. Not found anywhere

- The delay a permitted loop adds, except Bitwig's one buffer.
- Whether Logic and Studio One refuse loops made by sends (Studio One documents bus
  routing only).
- Side-chain delay compensation in Live and Cubase.
- The default tap of a new send in Cubase, Pro Tools and Studio One (Pro Tools' only from
  forum excerpts).
- What mute does to a pre-fader send in Bitwig, Logic, FL Studio, Pro Tools and Studio One.
- What happens to sends when their destination is deleted, in six of eight.
- A send's level range in most products; Studio One gives −∞ to +10 dB, Pro Tools' default
  setting accepts up to +12 dB.
- Any vendor documentation of a native project format.

## Sources

Only the sources this file cites. "Sections read" names what was read.

### Ableton Live

| tag | what, sections read | URL |
|---|---|---|
| AL-tracks | Manual ch. 8 "Tracks": 8 intro, 8.1, 8.2, 8.3 Group Tracks, 8.4 Return Tracks and the Main track | https://www.ableton.com/en/live-manual/12/tracks/ |
| AL-mixer | Manual ch. 19 "The Mixer": 19.1, 19.2, 19.3 Track Sends and Return Tracks, 19.4 (19.4.1–19.4.3), 19.5 Soloing and Cueing, 19.6.1 Track Delays, 19.7 Crossfading | https://www.ableton.com/en/live-manual/12/the-mixer/ |
| AL-mixing-old | Older Live 12 manual page "18. Mixing" (still served, not in the current TOC): Return Tracks and the Main track, Soloing and Cueing, crossfader | https://www.ableton.com/en/live-manual/12/mixing/ |
| AL-routing | Manual ch. 18 "Routing and I/O": intro, 18.1, 18.2, 18.2.1 Mono/Stereo Conversions, 18.4 Resampling, 18.5 Internal Routings, 18.5.1 (and 18.5.1.1), 18.5.2.x examples (submix, Sends Only, several MIDI tracks to one instrument, Impulse outs, multitimbral, sidechain input) | https://www.ableton.com/en/live-manual/12/routing-and-i-o/ |
| AL-racks | Manual ch. 26: 26.1, 26.3.1 Signal Flow, 26.5 Chain List, 26.7 Drum Racks, 26.9 Mixing With Racks, 26.9.1 Extracting Chains | https://www.ableton.com/en/live-manual/12/instrument-drum-and-effect-racks/ |
| AL-fx | Manual ch. 30 "Live Audio Effect Reference": 30.2.7 Auto Filter sidechain, 30.9.1–30.9.2.2 Compressor sidechain, 30.18 External Audio Effect, 30.20 Gate, 30.21.1 Glue Compressor sidechain, 30.25.1 Looper Feedback Routing, 30.26.3 Multiband Dynamics sidechain, 30.33.6 Roar sidechain, 30.42 Vocoder | https://www.ableton.com/en/live-manual/12/live-audio-effect-reference/ |
| AL-plugins | Manual ch. 25 "Using Plug-Ins": intro, 25.2.3 Sidechain Parameters | https://www.ableton.com/en/live-manual/12/using-plug-ins/ |
| AL-devices | Manual ch. 24: intro, 24.3 Device Delay Compensation | https://www.ableton.com/en/live-manual/12/working-with-instruments-and-effects/ |
| AL-auto | Manual ch. 27 "Automation": intro, 27.1–27.3, 27.5, tempo automation | https://www.ableton.com/en/live-manual/12/automation/ |
| AL-clipenv | Manual ch. 28 "Clip Envelopes": 28.1, 28.3 (mixer: volume, sends, pan; devices) | https://www.ableton.com/en/live-manual/12/clip-envelopes/ |
| AL-rn | Live 12 release notes, 12.0 to 12.4.17 (searched for Main, returns, sends, groups, sidechain, latency, routing) | https://www.ableton.com/en/release-notes/live-12/ |
| AL-kb-pdc | Knowledge base "Delay Compensation FAQ" ("Live Versions: All"), whole article | https://help.ableton.com/hc/en-us/articles/209072409-Delay-Compensation-FAQ |
| AL-kb-rlwm | KB "Reduced Latency When Monitoring FAQ", whole article | https://help.ableton.com/hc/en-us/articles/209072249-Reduced-Latency-When-Monitoring-FAQ |
| AL-kb-sc | KB "Sidechaining a third party plug-in" (Live 10.1 and later; earlier method), whole article | https://help.ableton.com/hc/en-us/articles/209775325-Sidechaining-a-third-party-plug-in |
| AL-kb-mc | KB "Multi-core performance in Ableton Live FAQ", routing, summing points and group sections | https://help.ableton.com/hc/en-us/articles/209067649-Multi-core-performance-in-Ableton-Live-FAQ |
| AL-kb-merge | KB "Merging Live Sets" (Live 12 / 11 table) | https://help.ableton.com/hc/en-us/articles/360001830524-Merging-Live-Sets |
| AL-lom-mixer | Live Object Model (Max for Live API, Cycling '74, an Ableton company), MixerDevice. No Live version stated (page copyright 2024) | https://docs.cycling74.com/apiref/lom/mixerdevice/ |

### Bitwig Studio

| tag | what, sections read | URL |
|---|---|---|
| BW-mix | User guide (5.3), ch. 7 The Mix View: track headers, devices, Send Section, Track I/O, channel strip, crossfader | https://www.bitwig.com/userguide/latest/the_mix_view |
| BW-other | Guide (5.3), Other Mixing Interfaces: secondary mixer, mixing in the Inspector, "Inspecting FX Tracks, and FX Track Sends" | https://www.bitwig.com/userguide/latest/other_mixing_interfaces |
| BW-tracks | Guide (5.3), Intro to Tracks: Track Types, Creating and Selecting, Deactivating Tracks | https://www.bitwig.com/userguide/latest/intro_to_tracks |
| BW-io | Guide (5.3), Recording Clips > Track I/O Settings | https://www.bitwig.com/userguide/latest/recording_clips#track_io_settings |
| BW-master | Guide (5.3), Master Track Routing, Output Monitoring Panel, Multichannel Audio Interface | https://www.bitwig.com/userguide/latest/master_track_routing |
| BW-dev | Guide (5.3), ch. 8 The Device Panel: Track Headers in the Device Panel, FX Tracks and Send Amounts | https://www.bitwig.com/userguide/latest/introduction_to_devices |
| BW-sig | Guide (5.3), Devices, Modulators, and Other Signal Achievements | https://www.bitwig.com/userguide/latest/devices_modulators_and_other_signal_achievements/ |
| BW-mod | Guide (5.3), The Unified Modulation System: modulator devices, track- and project-level modulation | https://www.bitwig.com/userguide/latest/the_unified_modulation_system |
| BW-modlist | Guide (5.3), Device Descriptions > Modulators: Audio-driven and Envelope categories | https://www.bitwig.com/userguide/latest/modulator |
| BW-route | Guide (5.3), Device Descriptions > Routing: Audio Receiver, Note Receiver | https://www.bitwig.com/userguide/latest/routing |
| BW-dyn | Guide (5.3), Device Descriptions > Dynamics: Compressor+, Gate, Dynamics | https://www.bitwig.com/userguide/latest/dynamic |
| BW-vst | Guide (5.3), Plug-ins: Multi-out chain button and selector | https://www.bitwig.com/userguide/latest/vst_plug-ins |
| BW-grid | Guide (5.3), The Grid > Special Connections: thru signals, "Making Feedback with Long Delay" | https://www.bitwig.com/userguide/latest/special_connections |
| BW-auto | Guide (5.3), Automation: automation lanes, parameter chooser | https://www.bitwig.com/userguide/latest/automation |
| BW-proj | Guide (5.3), Working with Projects and Exporting: project files, templates | https://www.bitwig.com/userguide/latest/working_with_projects_and_exporting |
| BW-sc-tut | Bitwig's own "Sidechaining Tutorial" (vendor learning article, 1 April 2019, no version stated) | https://www.bitwig.com/learnings/sidechaining-tutorial-49/ |
| BW-rn11 | Release notes 1.1 to 1.1.2 (Nov–Dec 2014) | https://downloads.bitwig.com/stable/1.1.2/Release-Notes-1.1.2.html |
| BW-rn13 | Release notes 1.2 to 1.3.16 (Sep 2015 – Mar 2017), cumulative | https://downloads.bitwig.com/stable/1.3.16/Release-Notes-1.3.16.html |
| BW-rn33 | Release notes 3.3 to 3.3.5 (Nov 2020 – Mar 2021) | https://downloads.bitwig.com/stable/3.3.5/Release-Notes-3.3.5.html |
| BW-rn43 | Release notes 4.3 (28 June 2022): FX track sends, send toggling | https://downloads.bitwig.com/4.3/Release-Notes-4.3.html |
| BW-rn50 | Release notes 5.0 (29 June 2023) | https://downloads.bitwig.com/5.0/Release-Notes-5.0.html |
| BW-rn50b | Beta notes 5.0 Beta 1–8 (Apr–May 2023) | https://downloads.bitwig.com/5.0%20Beta%208/Release-Notes-5.0%20Beta%208.html |
| BW-rn51 | Release notes 5.1 (6 Dec 2023) | https://downloads.bitwig.com/5.1/Release-Notes-5.1.html |
| BW-rn60 | Release notes 6.0 (11 March 2026) | https://downloads.bitwig.com/6.0/Release-Notes-6.0.html |
| BW-rn61 | Release notes 6.1 (26 August 2026) | https://downloads.bitwig.com/6.1/Release-Notes-6.1.html |
| BW-dawp | DAWproject repository README (Bitwig's GitHub, MIT, format 1.0) | https://github.com/bitwig/dawproject |
| BW-dawp-xsd | DAWproject schema `Project.xsd`: `channel`, `send`, `mixerRole`, `sendType` | https://raw.githubusercontent.com/bitwig/dawproject/main/Project.xsd |

### Logic Pro

| tag | what, sections read | URL |
|---|---|---|
| LP-new13 | What's new in Logic Pro 13 (whole page) | https://support.apple.com/guide/logicpro/whats-new-in-logic-pro-13-lgcp4a62a494/mac |
| LP-cstypes | Channel strip types (all sections, incl. Delete channel strips) | https://support.apple.com/guide/logicpro/channel-strip-types-lgcpbc2192ea/mac |
| LP-mixov | Overview of mixing (Single/Tracks/All) | https://support.apple.com/guide/logicpro/mixing-overview-lgcpbc219818/mac |
| LP-sends | Route audio via send effects (whole page) | https://support.apple.com/guide/logicpro/route-audio-via-send-effects-lgcp8ea0091c/mac |
| LP-sendpan | Adjust panning for sends independently (whole page) | https://support.apple.com/guide/logicpro/adjust-panning-for-sends-independently-lgcp434ffa19/mac |
| LP-auxov | Overview of aux channel strips | https://support.apple.com/guide/logicpro/aux-channel-strips-overview-lgcp8e7db552/mac |
| LP-subgroup | Create mix subgroups | https://support.apple.com/guide/logicpro/create-mix-subgroups-lgcp8e8310ed/mac |
| LP-multidest | Send a mix to multiple destinations | https://support.apple.com/guide/logicpro/send-a-mix-to-multiple-destinations-lgcp8e8e6538/mac |
| LP-outcs | Use output channel strips | https://support.apple.com/guide/logicpro/use-output-channel-strips-lgcp8e86de98/mac |
| LP-stereoout | Define a channel strip's stereo output | https://support.apple.com/guide/logicpro/define-a-channel-strips-stereo-output-lgcp8ec19589/mac |
| LP-sigflow | Create tracks for signal flow channel strips | https://support.apple.com/guide/logicpro/create-tracks-for-signal-flow-channel-strips-lgcp15757aa8/mac |
| LP-vca | Use VCA groups | https://support.apple.com/guide/logicpro/use-vca-groups-lgcp4d50f425/mac |
| LP-stacks | Track stacks overview (folder stacks, summing stacks) | https://support.apple.com/guide/logicpro/track-stacks-overview-lgcp9bc4b63d/mac |
| LP-stackedit | Create and edit track stacks (add/remove, nest, convert, flatten) | https://support.apple.com/guide/logicpro/create-and-edit-track-stacks-lgcp5bafa811/mac |
| LP-stackmix | Track stacks and the Mixer | https://support.apple.com/guide/logicpro/track-stacks-and-the-mixer-lgcp1af4dc6b/mac |
| LP-latency | Work with plug-in latencies (PDC, Low Latency Monitoring) | https://support.apple.com/guide/logicpro/work-with-plug-in-latencies-lgcpe11997ba/mac |
| LP-audiogen | General Audio settings (Sample Accurate Automation, Automatic Bus Assignment, Compensation menu) | https://support.apple.com/guide/logicpro/general-settings-lgcp0ed343a9/mac |
| LP-mutesolo | Mute and solo channel strips | https://support.apple.com/guide/logicpro/mute-and-solo-channel-strips-lgcpbc21a09d/mac |
| LP-solotrk | Solo tracks | https://support.apple.com/guide/logicpro/solo-tracks-lgcp58240315/mac |
| LP-iolabels | Use the I/O Labels window | https://support.apple.com/guide/logicpro/use-the-io-labels-window-lgcp8ea31562/mac |
| LP-plugwin | Work in the plug-in window (side chain source, search) | https://support.apple.com/guide/logicpro/work-in-the-plug-in-window-lgcpbc21a1fd/mac |
| LP-compuse | Use Compressor ("Use a side chain with Compressor") | https://support.apple.com/guide/logicpro/use-compressor-lgcef1bec9f3/mac |
| LP-ducker | Ducker controls | https://support.apple.com/guide/logicpro/ducker-controls-lgce63fdf471/mac |
| LP-ultrabeat | Ultrabeat oscillator 1 side chain | https://support.apple.com/guide/logicpro/oscillator-1-side-chain-mode-lgsifdc03600/mac |
| LP-busobj | Bus channel strip in the Environment | https://support.apple.com/guide/logicpro/bus-channel-strip-lgcp252589e6/mac |
| LP-csobj | Channel strips in the Environment | https://support.apple.com/guide/logicpro/channel-strip-objects-lgcp46edc90d/mac |
| LP-mixview | Change the Mixer view | https://support.apple.com/guide/logicpro/change-the-mixer-view-lgcp583779d6/mac |
| LP-automodes | Choose automation modes (Trim, Relative) | https://support.apple.com/guide/logicpro/choose-automation-modes-lgcpb1a6ab26/mac |
| LP-projvol | Control the volume of a project (master, Output track) | https://support.apple.com/guide/logicpro/control-project-volume-lgcp4bf56954/mac |
| LP-outfmt | Set the channel strip output format | https://support.apple.com/guide/logicpro/set-the-channel-strip-output-format-lgcp31f53d21/mac |
| LP-import | Import data and settings from other projects (Track Import columns) | https://support.apple.com/guide/logicpro/import-data-and-settings-from-other-projects-lgcpce085447/mac |
| LP-sof | Apple Support article 101897, "Control sends on faders in Logic Pro for Mac", published 2026-05-27 | https://support.apple.com/en-us/101897 |
| LP-specs | Apple Support article 111899, "Logic Pro - Tech Specs". No version or date on the page; it lists macOS 14.4 as the minimum. Mixer and General sections read. | https://support.apple.com/en-us/111899 |
| LP-css | Control Surfaces Support Guide for Logic Pro, current web edition: Mackie Control Send Channel view, Send Mixer view, channel strip buttons; Euphonix Aux/Sends knobset | https://support.apple.com/guide/logicpro-css/ctls7222799a/mac ; https://support.apple.com/guide/logicpro-css/ctls72225376/mac ; https://support.apple.com/guide/logicpro-css/ctls722264b2/mac ; https://support.apple.com/guide/logicpro-css/ctls72ba367e/mac |
| LP-l9sends | **Legacy** Logic Pro 9 manual (URL path 9.1.6), "Learning About Effect Routings". Apple's own manual, but 15+ years old. Used only where the current guide is silent. | https://help.apple.com/logicpro/mac/9.1.6/en/logicpro/usermanual/chapter_10_section_9.html |

### Cubase Pro

`…/` stands for `https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/`.

| tag | what, sections read | URL |
|---|---|---|
| CB-new16 | New Features (16.0.0) | …/new_features/new_features.html |
| CB-new15 | New Features, Cubase Pro **15.0** (15.0.20 and 15.0.0 entries) | https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/new_features/new_features.html |
| CB-rel16 | Vendor forum post "Cubase 16 available now" (Steinberg Cubase team) | https://forums.steinberg.net/t/cubase-16-available-now/1044959 |
| CB-fxtrk | Effect Channel Tracks | …/tracks_and_channels/tracks_and_channels_fx_channel_tracks_c.html |
| CB-grptrk | Group Channel Tracks | …/tracks_and_channels/tracks_and_channels_group_channel_tracks_c.html |
| CB-folder | Folder Tracks | …/tracks_and_channels/tracks_and_channels_folder_tracks_c.html |
| CB-foldergrp | Enabling Group Channels for Folder Tracks | …/track_handling/track_handling_folder_tracks_group_channel_enabling_t.html |
| CB-vca | VCA Faders | …/vca_faders/vca_faders_c.html |
| CB-vcanest | Nested VCA Faders | …/vca_faders/vca_faders_nested_c.html |
| CB-vcaauto | VCA Fader Automation | …/vca_faders/vca_fader_automation_c.html |
| CB-vcamix | Creating VCA Faders in the MixConsole | …/vca_faders/vca_faders_creating_in_mixconsole_t.html |
| CB-linkset | Link Group Settings Dialog | …/mixconsole/mixconsole_link_group_settings_r.html |
| CB-prepost | Pre/Post Fader Sends | …/audio_effects/audio_effects_send_effects_fx_channel_tracks_pre_post_fader_sends_c.html |
| CB-sendpan | Setting Pan for the Sends | …/audio_effects/audio_effects_send_effects_setting_pan_t.html |
| CB-sendlvl | Setting the Level for the Sends | …/audio_effects/audio_effects_send_effects_setting_level_t.html |
| CB-sendsec | Sends Section (MixConsole) | …/mixconsole/mixconsole_sends_c.html |
| CB-sendadd | Adding Send Effects | …/mixconsole/mixconsole_adding_send_effects_t.html |
| CB-sendview | View Options for Send Effects | …/mixconsole/mixconsole_view_options_sends_r.html |
| CB-sendbyp | Bypassing Send Effects | …/mixconsole/mixconsole_bypassing_send_effects_c.html |
| CB-grpsel | Adding Group Channels to Selected Channels | …/audio_effects/audio_effects_group_channels_to_selected_adding_t.html |
| CB-usegrp | Using Group Channels | …/mixconsole/mixconsole_using_group_channels_t.html |
| CB-mixing | Settings dialog, Mixing page (Sends section) | …/settings_dialog/settings_dialog_mixing_page_r.html |
| CB-outbus | Output Busses (MixConsole) | …/mixconsole/mixconsole_output_busses_c.html |
| CB-mainmix | Setting the Default Output Bus (Main Mix) | …/audio_connections/audio_connections_default_output_bus_setting_t.html |
| CB-conn | Audio Connections | …/audio_connections/audio_connections_c.html |
| CB-crout | Output Routing (Control Room chapter) | …/control_room/control_room_output_routing_c.html |
| CB-dr | Direct Routing Section | …/mixconsole/mixconsole_direct_routing_c.html |
| CB-drsum | Feeding Signals to Multiple Destinations | …/mixconsole/mixconsole_feeding_signals_to_multiple_destinations_t.html |
| CB-drauto | Automating Destination Switches | …/mixconsole/mixconsole_automating_destination_switches_t.html |
| CB-surr | Surround Routing | …/surround_sound/surround_sound_routing_c.html |
| CB-sc | Side-Chaining | …/audio_effects/audio_effects_sidechain_input_c.html |
| CB-scpanel | Side-Chain Routing (panel reference) | …/audio_effects/audio_effects_side_chain_input_setup_r.html |
| CB-sccomp | Triggering a Compressor with Side-Chain Signals | …/audio_effects/audio_effects_sidechain_input_using_compressor_t.html |
| CB-scvsti | Side-Chaining for VST Instruments | …/vst_instruments/vst_instruments_side_chain_input_c.html |
| CB-pdc | Plug-In Delay Compensation | …/audio_effects/audio_effects_plugin_delay_compensation_c.html |
| CB-cdc | Constrain Delay Compensation | …/vst_instruments/vst_instruments_constrain_delay_compensation_c.html |
| CB-dc | Delay Compensation | …/vst_instruments/vst_instruments_delay_compensation_c.html |
| CB-solo | Using Solo and Mute | …/mixconsole/mixconsole_using_solo_and_mute_c.html |
| CB-racks | Channel Sections | …/mixconsole/mixconsole_working_with_channel_racks_c.html |
| CB-savech | Saving MixConsole Settings | …/mixconsole/mixconsole_saving_and_loading_mixconsole_settings_t.html |
| CB-ports | Re-Routing Missing Ports (16.0, short link) | https://www.steinberg.help/r/FIBFjEGB5Vg5iWCRSEMhxw/fibzFdb_dPDIh5CcOelGjw?section=project_handling_missing_ports_rerouting_c |
| CB-show | Automation: Show Options | …/automation/automation_show_options_c.html |
| CB-mod | Modulators | …/modulators/modulators_c.html |
| CB-stack | Instrument stacks | …/vst_instruments/vst_instruments_instrument_stacks_c.html |
| CB-forum-fb | **Secondary**: user forum thread on FX-to-group routing being blocked (Cubase 14, 2025), no staff reply | https://forums.steinberg.net/t/routings-issues-with-groups-and-fx-tracks/970937 |

### REAPER

| tag | what, sections read | URL |
|---|---|---|
| RP-chg | Official changelog, v0.x to 7.86. Searched for: send, receive, routing, feedback, PDC, sidechain, parent/master send, routing matrix, wiring, solo, VCA, channel counts, hardware output, template, GUID. | https://www.reaper.fm/whatsnew.txt |
| RP-api | ReaScript API reference ("Generated by REAPER v7.86"). Read: GetTrackSendInfo_Value / SetTrackSendInfo_Value, CreateTrackSend, RemoveTrackSend, GetTrackNumSends, GetTrackSendName, GetMediaTrackInfo_Value (I_NCHAN, I_FOLDERDEPTH, I_FOLDERCOMPACT, B_MAINSEND, C_MAINSEND_OFFS/NCH, I_SOLO, B_SOLO_DEFEAT, I_PERFFLAGS), GetEnvelopeInfo_Value, GetSetTrackGroupMembership, TrackFX_GetNamedConfigParm (chain_pdc_mode, parallel, container_nch_feedback), GetTrackStateChunk | https://www.reaper.fm/sdk/reascript/reascripthelp.html |
| RP-about | Feature overview page (current) | https://www.reaper.fm/about.php |
| RP-wn7 | "REAPER 7.0: What's New" PDF (revised 26 Oct 2023, 1.2 MB). Read: Track Channels p.23, Master track p.14–15, FX Containers p.17–18, Track Folders p.25, the Preferences screenshot of Project > Track/Send Defaults p.30 | https://www.reaper.fm/userguide/WhatsNewReaper7Summary_r2.pdf (redirects to dlx.reaper.fm) |
| RP-u669 | Official "Update Summary Guide, main changes 6.69–6.73": the guide's pages that changed. Read: Project Settings: Advanced (p.32, including its screenshot), Section 17.17 "Multichannel Parent Child Relationships", FX chain menu (Chain PDC mode, Build multichannel routing), track manager PDC column | https://dlx.reaper.fm/userguide/REAPER%20main%20changes%20669%20to%20673.pdf |
| RP-u674 | Official "Update Summary Guide, main changes 6.74–6.79". Read: Section 2.24 "Routing Essentials" (p.49), Section 12.15 "REAPER's Routing Interface" (p.327), Section 26.1 "Audio Mute/Solo Preferences" (p.416) | https://dlx.reaper.fm/userguide/REAPER%20main%20changes%20674%20to%20679.pdf |
| RP-fx | "Cockos Effects Summary Guide" v3.04, Dec 2022 (REAPER 6.x). Read: pin connector p.7, ReaComp detector input p.9–10, §3 Sidechaining p.11 | https://www.reaper.fm/userguide/REAPEREffectsGuide2021.pdf |
| RP-sonar | "SONAR to REAPER Quickstart", ed. 2.00, Dec 2017 (REAPER 5 era). Read: track outputs p.9, the track management table (buses, sends, submixes, folders), shortcut table | https://www.reaper.fm/guides/SONARtoREAPER_2017b.pdf |
| RP-sos | **Secondary.** Sound On Sound, "Reaper: Feedback Loops", M. Houghton, May 2023. Used only to corroborate the feedback option. | https://www.soundonsound.com/techniques/reaper-feedback-loops |
| RP-wiki | **Secondary, search excerpts only.** The Cockos-hosted community wiki "State Chunk Definitions". The wiki is offline (it redirects to cockos.com), so only search-engine snippets were seen. No official .RPP specification was found. | https://www.cockos.com/wiki/index.php/State_Chunk_Definitions |

### FL Studio

| tag | what, sections read | URL |
|---|---|---|
| FL-mix | Mixer: track types (Insert, Master, Current), signal flow, docks, routing, Routing Iconography, sidechain, mute/solo, input/output selectors, track delay | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm |
| FL-io | Audio Input/Output Routing: How to Route Audio, Limitations of routing, internal/external routing notes | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_iorouting.htm |
| FL-menu | Mixer Menu: Routing, Group, Dock to, Insert/Delete, View, PDC, Solo, Mixer track states, Layout | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_mixermenu.htm |
| FL-props | Mixer Track Properties: Panel Controls, Plugin Delay Compensation (PDC), Guide to Manual PDC | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_trackprops.htm |
| FL-send | Fruity Send plugin page (whole page) | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Send.htm |
| FL-lim | Fruity Limiter: sidechain section | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Fruity%20Limiter.htm |
| FL-wrap | Plugin Wrapper: Settings tab (latency), Processing tab, Connections panel | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/wrapper.htm |
| FL-rack | Channel Rack: mixer track selectors, routing commands | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/channelrack.htm |
| FL-auto | Automation Clips: creating clips, target links | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_automationclip.htm |
| FL-export | Save/Export: split mixer tracks, render scope | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_save_export.htm |
| FL-new | What's new, FL Studio 2026.2 through 2026.2.3 (mixer, absolute routing, slots) | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/basics_new.htm |
| FL-new25 | What's new, FL Studio 2025.x (dynamic mixer, unroute, patcherize) | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/basics_new_25.htm |
| FL-log | Version history, entries 26.2.3 back to 21.0 (first ~400k of ~950k characters), searched for routing, send, sidechain, delay-compensation and deletion entries | https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/WhatsNew.htm |
| sec-payhip | **Secondary**, a third-party tutorial on automating send knobs. Used because no primary page read names the send knob as automatable | https://payhip.com/nspaceaudio/blog/music-production-tips-tricks-in-flstudio/automating-reverb-and-delay-sends-in-fl-studio-for-depth-and-space |

### Pro Tools

`base` stands for `https://apps.avid.com/ProToolsHelp/version2026.4/enu/Content/Pro%20Tools%20Reference%20Guide/`. avid.com refuses automated fetchers; these pages were read in a browser.

| tag | what, sections read | URL |
|---|---|---|
| PT-sends | Sends (all sections) | base + `Part9_Mixing/Sends.htm` |
| PT-outwin | Output Windows for Tracks and Sends (Pre/Post, FMP, linking) | base + `Part9_Mixing/Output_Windows_for_Tracks_and_Sends.htm` |
| PT-editsends | Editing Sends in the Mix and Edit Windows (status, inactive, move/copy, FMP, pre/post colour) | base + `Part9_Mixing/Editing_Sends_in_the_Mix_and_Edit_Window.htm` |
| PT-sendview | Sends View Options; Configuring Sends View | base + `Part9_Mixing/Sends_View_Options.htm`, `Part9_Mixing/Configuring_Sends_View_in_the_Mix_and_Ed.htm` |
| PT-autosend | Automating Sends; Copy to Send | base + `Part9_Mixing/Automating_Sends_.htm` |
| PT-mixpref | Mixing Preferences (Setup, Automation, Delay Compensation) | base + `Part2_System_Configuration/Mixing_Preferences.htm` |
| PT-adc | Delay Compensation (whole page) | base + `Part9_Mixing/Delay_Compensation.htm` |
| PT-sc | Side-Chain Input | base + `Part9_Mixing/Side_Chain_Input.htm` |
| PT-plugwin | Plugin Windows: Key Input Selector | base + `Part9_Mixing/Plug_In_Windows.htm` |
| PT-plugbus | Plugin Bus Outputs | base + `Part9_Mixing/Plug_in_Bus_Outputs.htm` |
| PT-types | Signal Flow by Track Type; Audio, Auxiliary Input, Instrument and Master Fader Tracks and Signal Flow | base + `Part9_Mixing/Signal_Flow_by_Track_Type.htm` and siblings |
| PT-vca | VCA Master Tracks | base + `Part9_Mixing/VCA_Master_Tracks.htm` |
| PT-inserts | Plugin and Hardware Inserts (intro) | base + `Part9_Mixing/Plug_In_and_Hardware_Inserts.htm` |
| PT-folders | Folder, Routing Folder, Basic Folder tracks; Convert Aux; Adding/Removing tracks | base + `Part3_Sessions_Projects_Tracks/Folder_Tracks.htm` and siblings |
| PT-buses | Configuring Buses; Software Signal Paths | base + `Part2_System_Configuration/Configuring_Busses.htm`, `.../Pro_Tools_Software_Signal_Paths.htm` |
| PT-ioopt | I/O Setup Options (Default Output Bus, AFL/PFL, Monitor path) | base + `Part2_System_Configuration/I_O_Setup_Options.htm` |
| PT-iopaths | Audio Input and Output Paths (multiple outputs, inactive, No Output) | base + `Part9_Mixing/Audio_Input_and_Output_Paths.htm` |
| PT-assign | Assigning Audio Inputs and Outputs to Tracks (incl. pan data) | base + `Part3_Sessions_Projects_Tracks/Assigning_Audio_Inputs_and_Outputs_to_Tr.htm` |
| PT-submix | Signal Routing for Monitoring and Submixing | base + `Part9_Mixing/Signal_Routing_for_Monitoring_and_Submix.htm` |
| PT-solo | Soloing and Muting Tracks | base + `Part3_Sessions_Projects_Tracks/Soloing_and_Muting_Tracks.htm` |
| PT-strips | Track Channel Strips in the Mix Window | base + `Part3_Sessions_Projects_Tracks/Track_Channel_Strips_in_the_Mix_Window.htm` |
| PT-busint | Bus Interrogation Options | base + `Part9_Mixing/Bus_Interrogation_Options.htm` |
| PT-groups | Setting Group Attributes (send attributes) | base + `Part3_Sessions_Projects_Tracks/Setting_Group_Attributes.htm` |
| PT-pan | Stereo Pan Depth | base + `Part9_Mixing/Stereo_Pan_Depth.htm` |
| PT-session | Session Files and Folders; Session Interchange and I/O Mapping; I/O Settings Files; Templates and I/O Settings | base + `Part3_Sessions_Projects_Tracks/Session_Files_and_Folders.htm`, `Part2_System_Configuration/Session_or_Project_Interchange_and_I_O_M.htm`, `.../I_O_Settings_Files.htm`, `.../Pro_Tools_Session_Templates_and_I_O_Sett.htm` |
| PT-limits | Sharing Sessions… (limits table) | base + `Part3_Sessions_Projects_Tracks/Sharing_Sessions_Created_on_Different_Pr.htm` |
| PT-help | Online help version picker | https://apps.avid.com/ProToolsHelp/ |
| PT-wn2611 | What's New 2026.11 (3 MB PDF): feature list | https://resources.avid.com/SupportFiles/PT/Whats_New_in_Pro_Tools_2026.11.pdf |
| PT-ug | Avid beginner "Pro Tools User Guide" (no version given): Creating Busses, Aux Tracks, Creating a Master Bus, Solo Safe, Sidechaining, Assigning I/O | https://www.avid.com/pro-tools/user-guide/creating-busses (also `/aux-tracks`, `/create-master-bus`, `/solo-safe`, `/sidechain-compression`, `/assign-input-output`) |
| PT-duc | **Secondary.** Avid user-forum threads, seen only as search excerpts (bot challenge) | https://duc.avid.com/showthread.php?t=356852 ; https://duc.avid.com/showthread.php?t=321924 ; https://duc.avid.com/showthread.php?t=277402 |

### Studio One (Fender Studio Pro)

Paths after `https://fenderstudiopromanual.fender.com/en/Content/`, all version 8.2.

| tag | what, sections read | URL |
|---|---|---|
| FS-routing | Effects Signal Routing: Inserts, Mix Engine FX, Hardware Inserts, Configuring Sends, Send Level and Pre/Post Fader, Channel Pan Lock, Sidechaining, Sending Signals to Busses, copy/move sends, FX and Solo Safe, Busing, Transforming Buses to Rendered Audio, spatial remapping | `Mixing_Topics/Effects_Signal_Routing.htm` |
| FS-console | The Console: Channel Features, Panner/Fader, Mute/Solo, Solo Safe, Copy/Paste, Device Racks, Channel Types, Console Options, Bus Settings, Dim Solo, Instrument panel | `Mixing_Topics/The_Console.htm` |
| FS-vca | VCA Channels (all) | `Mixing_Topics/VCA_Channels.htm` |
| FS-listen | The Listen Bus (all) | `Mixing_Topics/Listen_Bus.htm` |
| FS-chedit | Channel Overview and Editor: Sends column, Routing view, Splitter, Macro Controls | `Mixing_Topics/Channel%20Overview%20and%20Editor.htm` |
| FS-flip | Fader Flip (all) | `Mixing_Topics/Fader%20Flip.htm` |
| FS-pdc | Automatic Plug-In Delay Compensation (all) | `Mixing_Topics/Automatic_Plug-In_Delay.htm` |
| FS-adc | Automatic Delay Compensation (fundamentals overview) | `Fundamentals_Topics/Automatic_Delay_Compensation.htm` |
| FS-mixdown | Mixing Down: output selection, Bypass Master Effects | `Mixing_Topics/Mixing_Down.htm` |
| FS-folder | Folder Tracks: create, grouping, busing, nesting | `Arranging_Topics/Folder_Tracks.htm` |
| FS-cue | Cue Mixes and Low-Latency Monitoring (all) | `Recording_Topics/Cue_Mixes_and_Low-Latency_Monitoring.htm` |
| FS-io | Audio Device Input/Output Setup | `Setup_Topics/Audio_Device_Input_Output.htm` |
| FS-auto | Automation Types; Automation Modes | `Automation_Topics/Automation_Types.htm`, `Automation_Topics/Automation_Modes.htm` |
| FS-mef | Mix Engine FX (all) | `Built-In_Effects_Topics/Mix_Engine_FX.htm` |
| FS-save | Saving Options | `Saving,%20Import%20and%20Export/Saving%20Options.htm` |
| FS-browse | Browsing Session content; Files Tab: Show Package Contents | `The_Browser_Topics/Browsing_Session_and_Project.htm`, `The_Browser_Topics/Files_Tab.htm` |
| FS-help | Manual build metadata (version and build time) | `https://fenderstudiopromanual.fender.com/en/Data/HelpSystem.xml` |
| FS-forum | **Secondary**: user forum thread on PDC failures, Jan–Apr 2026, Studio One/Studio Pro 8, no vendor staff replied. Used only because no primary page covers sidechain PDC | `https://studiooneforum.com/threads/be-aware-of-these-plugin-delay-compensation-fails.1916/` |

### Plugin standards

| tag | what, sections read | URL |
|---|---|---|
| VST3-comp | `ivstcomponent.h`: BusTypes, BusInfo, BusFlags, `IComponent` bus methods | https://github.com/steinbergmedia/vst3_pluginterfaces/blob/master/vst/ivstcomponent.h |
| VST3-proc | `ivstaudioprocessor.h`: `setBusArrangements`, `getBusArrangement`, `getLatencySamples`, `getTailSamples`, `ProcessData`, `AudioBusBuffers`, `IAudioPresentationLatency` | https://github.com/steinbergmedia/vst3_pluginterfaces/blob/master/vst/ivstaudioprocessor.h |
| VST3-mdio | Portal, Change History "[3.0.0] Multiple Dynamic I/O Support" (whole page) | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Change+History/3.0.0/Multiple+Dynamic+IO.html |
| VST3-faqproc | Portal FAQ "Processing" (all questions; bypass, buffers for deactivated buses, latency change, tail) | https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Processing.html |
| VST3-latseq | Portal, Workflow Diagrams "Get Latency Call Sequence" | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Workflow+Diagrams/Get+Latency+Call+Sequence.html |
| VST3-busact | Portal, Change History "[3.6.8] Request Bus Activation" | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Change+History/3.6.8/IComponentHandlerBusActivation.html |
| VST3-apl | Portal, Change History "[3.1.0] Audio Presentation Latency" | https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical+Documentation/Change+History/3.1.0/IAudioPresentationLatency.html |
| CLAP-ports | `ext/audio-ports.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/ext/audio-ports.h |
| CLAP-pcfg | `ext/audio-ports-config.h` (whole file, incl. config-info) | https://github.com/free-audio/clap/blob/main/include/clap/ext/audio-ports-config.h |
| CLAP-cfgp | `ext/configurable-audio-ports.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/ext/configurable-audio-ports.h |
| CLAP-act | `ext/audio-ports-activation.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/ext/audio-ports-activation.h |
| CLAP-lat | `ext/latency.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/ext/latency.h |
| CLAP-tail | `ext/tail.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/ext/tail.h |
| CLAP-buf | `audio-buffer.h` (whole file) | https://github.com/free-audio/clap/blob/main/include/clap/audio-buffer.h |
| AU-enabled | `AUAudioUnitBus.isEnabled` | https://developer.apple.com/documentation/audiotoolbox/auaudiounitbus/isenabled |
| AU-setfmt | `AUAudioUnitBus.setFormat(_:)` | https://developer.apple.com/documentation/audiotoolbox/auaudiounitbus/setformat(_:) |
| AU-ctxlat | `AUAudioUnitBus.contextPresentationLatency` | https://developer.apple.com/documentation/audiotoolbox/auaudiounitbus/contextpresentationlatency |
| AU-lat2 | `kAudioUnitProperty_Latency` | https://developer.apple.com/documentation/audiotoolbox/kaudiounitproperty_latency |
| AU-tail3 | `AUAudioUnit.tailTime` | https://developer.apple.com/documentation/audiotoolbox/auaudiounit/tailtime |
| AU-guide | Audio Unit Programming Guide, chapter "The Audio Unit" (scopes, elements, channel configs, latency, tail, connections); archived, updated 2014-07-15 | https://developer.apple.com/library/archive/documentation/MusicAudio/Conceptual/AudioUnitProgrammingGuide/TheAudioUnit/TheAudioUnit.html |
| AU-forum | **Secondary.** Apple Developer Forums thread "v3 Audio Units and Sidechain on iOS & OSX" (2016–2022); the accepted answer carries no Apple-staff badge. Used because no Apple reference page says which bus a host uses as a sidechain. | https://developer.apple.com/forums/thread/50979 |
