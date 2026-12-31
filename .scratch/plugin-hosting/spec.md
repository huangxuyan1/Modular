# Spec: Plugin hosting

Status: ready-for-agent
Date: 2026-12-18

This spec covers the DAW's claim after automation: VST3 plugin instruments and effects as
nodes, in the DAW by commands and in its window, and in the graph editor. Its claim, as
the grilling settled it and `docs/roadmap.md` records it:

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
>
> **Falsified by** (spec, read from the demo): a delayed track heard out of line with the
> others by even one frame; two bounces of the song that differ, or a bounce that differs
> after Save and Open; a missing plugin that silences any other track, or whose saved
> reference or state changes by one byte; a window session whose console log, replayed,
> gives another project file or bounce; a plugin, format or SDK word in the kernel or the
> workspace; a plugin linked by a path in a project file.
>
> **Class.** Moderate (spec). The kernel's changes are three and media-free: delays added
> at compile, a defaulted tail length beside the latency, and an "offline" field in
> `PrepareInfo`. A defaulted hook churns no node, as the window claim's hooks did not.

It builds on these records and does not reopen them, except where
[Changes to earlier decisions](#changes-to-earlier-decisions) says so:

- [The grilling log](grilling.md), the authority for every answer below, and
  [the survey of seven DAWs](daw-survey.md) behind it;
- [ADR-0013](../../docs/adr/0013-installed-software-is-named-not-linked.md) (installed
  software is named, not linked), new with this claim, and
  [ADR-0012](../../docs/adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md)
  (value wires carry steps), whose VST3 line this claim's grilling amended;
- [The automation spec](../automation/spec.md), whose controls, lanes and modulators a
  plugin's params join, and its ticket 23, the window's Device tab, which this claim's
  window tickets build on;
- [The DAW's window](../daw-gui/spec.md), [the walking skeleton](../walking-skeleton/spec.md),
  [the DAW doc](../../docs/daw.md), [the window doc](../../docs/daw-gui.md),
  [the editor doc](../../docs/graph-editor.md) and
  [the persistence doc](../../docs/graph-persistence.md);
- [ADR-0005](../../docs/adr/0005-app-data-lives-on-nodes-and-app-rules-are-checks.md),
  [ADR-0007](../../docs/adr/0007-source-material-is-linked-and-authored-data-is-stored.md),
  [ADR-0008](../../docs/adr/0008-a-node-reports-its-own-warnings.md),
  [ADR-0009](../../docs/adr/0009-a-gui-changes-the-project-through-command-text-only.md),
  [ADR-0010](../../docs/adr/0010-undo-is-a-journal-the-workspace-keeps.md) and
  [ADR-0011](../../docs/adr/0011-a-recompile-carries-running-nodes-over.md);
- [Research 01](../roadmap/research/01-plugin-host-obligations.md), the plugin-host
  obligations, and the provisional work on draft PRs 57 and 62 (their
  `.scratch/plugin-hosting/research.md`, decisions D1 to D7), which
  [What the tickets reuse](#what-the-tickets-reuse-from-prs-57-and-62) sorts.

The user answered twenty-two questions in a grilling from 2026-12-14 to 2026-12-18 and
confirmed shared understanding on 2026-12-16; round 6 (2026-12-18) placed plugins in the
Device tab. Decisions marked **(user, Rn Qm)** are theirs. Decisions marked **(policy, Nn)**
are node and app policy the user delegated to the grilling session, which decided and
reported them. Decisions marked **(spec)** are details this spec had to fix itself, without
the user: they were away when it was written and had said to decide and record. Each
carries its reason, and [Decided while writing this spec](#decided-while-writing-this-spec)
lists them for the user's review.

Every example name below is made up. No song, plugin or file of the user's appears in this
spec, its tickets or its tests: the repository is public.

## Problem Statement

A DAW user cannot make most music in Modular yet, because the sounds they use live in
plugins. Their synths, samplers, reverbs, compressors and delays are VST3 plugins installed
on their machine, and Modular plays one soundfont per track and nothing after it but a
fader, a pan and a mute. There is no way to put an instrument they own on a track, to put
an effect after it, or to put one on the whole song. The first-users milestone names VST3
hosting, effects and 8 plugin instances as part of the song a person must be able to make.

When plugins do arrive, everything Modular already promises has to keep holding with them
in the project. Automation is one mechanism: a plugin's knobs must take a lane, a modulator
or `set` as the fader does. A project is nothing but its authored graph: a plugin's state
must be saved in the project and the plugin named, never linked, since it lives in a system
folder on another drive. Edits while playing must be heard within a few blocks. A window
session must replay through `daw_cli --script` to the same project and bounce. A plugin
that delays its sound must not put its track out of time. And the user has been burned by
the opposite: a project received from someone else that would not play, or could not be
edited, because a plugin was missing. A missing plugin must leave the rest playing and
keep everything that was done with it.

## Solution

Modular hosts plugins as nodes. One node class hosts a plugin of any format, VST3 being the
only one built in this claim; the kernel learns three media-free things and nothing about
plugins.

A user finds their plugins in a list Modular keeps by scanning the standard VST3 folders in
a helper process, so a plugin that crashes the scan never crashes the app. They put a
plugin instrument on a track, or swap a track's soundfont for one, and play it from clips
and the piano roll's keys. Each track has an ordered effect chain before its fader, and the
song has one before the main output; effects are added, moved, switched off and removed by
command and in the window. Every automatable param of a plugin is listed, and the first
lane, modulator or `set` that uses one makes it a control, named like `"Synth:Cutoff"`, with
everything a control already has.

In the DAW's window a track's chain is drawn in the Device tab: instrument, effects, then
fader. A plugin there shows its name, its on/off, the params the project uses and the last
one touched, a button for its own window and a button for a generic window of every
param. The mixer strip lists its effects' names. A plugin's own window floats beside the
DAW's; turning a knob in it is a gesture of `set` lines, one undo step, so the window's
console log still replays.

Every path is lined up whatever a plugin delays, the playhead shows what is heard, and a
bounce renders offline: the whole song with the plugins' tails rung out, or a range that
ends exactly at its end. The engine keeps running while stopped, so the keys sound
through the track's own plugin and a reverb's tail rings after Stop.

A project names each plugin by format, class id, name, vendor and version and stores its
state, with a readable description of each sound beside it. A project whose plugin is not
installed opens and plays the rest, shows the plugin as missing, keeps its lanes and wires,
and saves its reference and state back byte for byte; installing the plugin repairs it.

The graph editor hosts the same node: a palette entry opens a picker of installed plugins,
the plugin's window opens in Edit and in Run, and a param can be put on the node as a
value input.

## User Stories

### Finding plugins

1. As a musician, I want Modular to find the VST3 plugins installed in the standard VST3
   folders by itself, so that I never browse for a plugin's file.
2. As a musician, I want `plugins` to list every instrument and effect found, with its
   name, vendor, version, kind and format, so that I can see what I can use.
3. As a musician, I want a plugin that crashes or hangs while being scanned to be skipped
   and named, so that one broken plugin never stops Modular from starting.
4. As a musician, I want `plugins rescan` to scan every bundle again, including the ones
   skipped before, so that a plugin I reinstalled or updated is tried again.
5. As a musician, I want only new or changed bundles scanned at start, so that starting
   Modular stays fast once my plugins are known.
6. As a musician, I want the plugin list kept outside any project, so that every project
   on my machine shares it and no project carries my machine's folders.

### Plugin instruments

7. As a musician, I want to put a plugin instrument on a track by its name, so that I can
   play my own synths from clips.
8. As a musician, I want to name a plugin by name and vendor when two makers use the same
   name, so that I get the one I mean.
9. As a musician, I want to swap a track's soundfont for a plugin, and back, so that I can
   try a sound without remaking the track.
10. As a musician, I want a swap to keep the track's clips, fader, pan, mute, lanes on the
    instrument's controls and its place in the arrangement, so that only the sound changes.
11. As a musician, I want a plugin instrument to take the same seven instrument controls as
    a soundfont (sustain, mod wheel, volume, pan, expression, pitch bend, pressure), so
    that a clip's pedal and my lanes work on any instrument.
12. As a musician, I want a track to start with a plugin instrument as well as with a
    soundfont, so that I don't make a soundfont track first to get a plugin track.
13. As a musician, I want the piano roll's keys to sound through the track's own plugin, so
    that I hear the sound I am writing for.

### Effects

14. As a musician, I want an ordered chain of effects on each track before its fader, so
    that I can shape one track's sound.
15. As a musician, I want one chain of effects for the whole song before the main output,
    so that I can put a limiter or a reverb on everything.
16. As a musician, I want to add an effect at the end of a chain or at a position, so that
    I control the order.
17. As a musician, I want to move an effect within its chain, so that I can hear the order
    change the sound.
18. As a musician, I want to switch an effect off and on without removing it, so that I
    can compare with and without it.
19. As a musician, I want the on/off to be a control, so that I can automate it with a
    lane like any other control.
20. As a musician, I want to remove an effect, and have one undo bring it back with its
    state and its lanes, so that removing is never a loss.
21. As a musician, I want two of the same effect on one track named `Reverb` and `Reverb 2`,
    so that every command names one effect.
22. As a musician, I want a mono effect on a stereo track to just work, so that I never
    think about channel counts.
23. As a musician, I want to swap one effect for another in place, so that I can try
    alternatives without rebuilding the chain.

### Params and automation

24. As a musician, I want to list a plugin's automatable params with their current values
    in the plugin's own words, so that I know what I can move.
25. As a musician, I want to give any param a lane, a modulator or a `set` by the name
    `"Synth:Cutoff"`, so that a plugin's knob works like the fader.
26. As a musician, I want a param to become a control only when something first uses it,
    so that a plugin with 1,800 params does not flood my lists.
27. As a musician, I want a param's values from 0 to 1, shown in the plugin's own text, so
    that `set` is the same for every plugin and I still read "1.2 kHz".
28. As a musician, I want the param I last touched in a plugin's window offered first, so
    that automating what I just moved is one step.
29. As a musician, I want a lane on a param to be heard on its own frames, so that a plugin
    is automated as precisely as Modular's own nodes.
30. As a musician, I want a knob I turn on an automated param to override its lane until I
    re-enable it, as the fader does, so that a plugin knob behaves like every control.
31. As a musician, I want removing a plugin to remove the lanes and modulators on its own
    params in the same undo step, so that no lane points at nothing.

### Plugin windows

32. As a musician, I want to open a plugin's own interface in a floating window, so that I
    use it as its maker designed.
33. As a musician, I want one window per plugin, so that I can have a synth and its reverb
    open side by side.
34. As a musician, I want a generic window with a slider per param for a plugin that has
    no interface of its own, or when I ask for it, so that I can always reach every knob.
35. As a musician, I want a knob drag in a plugin's window to be one undo step, so that undo
    works on plugins as on the rest of the project.
36. As a musician, I want a change in a plugin's window that is not a param, such as a
    loaded sample or a chosen preset in its own browser, to be one undo step too, so that
    nothing I do in a plugin is lost to undo or to the replay.
37. As a musician, I want whether a plugin's window is open not to be saved, so that a
    project opens clean.
38. As a musician, I want the DAW's main window to stay responsive while a slow command
    runs, even if the plugins' windows pause, so that I am never locked out.

### The Device tab and the mixer

39. As a musician, I want the Device tab to draw a track's chain left to right, instrument,
    effects, then fader, so that I see what the track's sound is made of.
40. As a musician, I want to add a plugin from the plugin list into the chain shown, so that
    I build a chain where I see it.
41. As a musician, I want to switch, reorder by drag and remove plugins in the Device tab,
    so that editing a chain is direct.
42. As a musician, I want each plugin in the Device tab to show its name, its on/off, the
    params my project uses and the last one I touched, so that the tab stays readable
    with big plugins.
43. As a musician, I want to right-click a param in the Device tab to give it a lane, as
    I do for the instrument's controls, so that automating a plugin is the same gesture.
44. As a musician, I want buttons in the Device tab for a plugin's own window and for its
    generic window, so that I can reach every knob from the chain.
45. As a musician, I want each mixer strip to list its effects' names, and a click on one to
    open the Device tab at that effect, so that I see every track's effects while mixing.
46. As a musician, I want the song's chain shown the same way from the song's strip, so that
    the master effects are as easy to reach as a track's.
47. As a musician, I want a plugin list panel in the window with one row per plugin and its
    other formats in the row's menu, so that I find a plugin without typing.

### Sound

48. As a musician, I want every track lined up whatever its plugins delay, so that a
    lookahead limiter on the drums does not put them late.
49. As a musician, I want the playhead to show what I hear, not what is being computed, so
    that what I see and hear agree.
50. As a musician, I want a plugin that changes its delay to be lined up again at once, so
    that a track never drifts out of time.
51. As a musician, I want the instruments and effects to keep running while stopped, so
    that a reverb's tail rings out after Stop and the keys sound at any time.
52. As a musician, I want a plugin that fails while playing to go silent with a warning
    while the rest plays on, so that one plugin never stops the song.
53. As a musician, I want edits while playing, adding or moving an effect included, to be
    heard within a few blocks without a dropout I can avoid, so that I can work while the
    song loops.

### Bounce

54. As a musician, I want a bounce to render offline, with plugins told so, so that a
    plugin may use its best quality and the bounce does not depend on my machine's speed.
55. As a musician, I want a bounce of the whole song to ring out the plugins' tails, up to
    the longest one a plugin reports, so that a long reverb is not cut off.
56. As a musician, I want to bounce a range, from one position to another, so that I can
    export one section.
57. As a musician, I want a range to end exactly at its end, as Ableton Live's export of a
    selection does, unless I ask for its `tail`, so that a section has an exact length.
58. As a musician, I want bar 1 at the file's first frame whatever the plugins delay, so
    that bounces line up with each other in another program.
59. As a musician, I want the window's Bounce to offer the whole song or the loop range, so
    that exporting a section is one click.
60. As a musician, I want two bounces of the same project to be the same, so that I can
    trust a bounce as a check.

### Projects

61. As a musician, I want Save to store each plugin's state in the project, so that my sound
    comes back when I open it.
62. As a musician, I want a project to name each plugin by what it is and never by where it
    is installed, so that it opens on another machine with the same plugin.
63. As a musician, I want a newer version of a plugin that replaces the saved one to be
    accepted, so that updating a plugin does not break my projects.
64. As a musician, I want an older installed version than the one saved to load with a
    warning naming both versions, so that I know why it may sound different.
65. As a musician receiving a project, I want a plugin I don't have to be shown as missing,
    by name, while every other track plays, so that I can still work on the song.
66. As a musician receiving a project, I want a missing plugin's state, lanes and wires
    saved back unchanged, so that the sender gets their sound back if I return the project.
67. As a musician receiving a project, I want to read a description of each missing
    plugin's sound, its preset's name and every param moved from its default, so that I
    can rebuild it with what I have.
68. As a musician, I want installing a missing plugin to repair the project when it next
    opens, so that nothing needs fixing by hand.
69. As a musician, I want a project whose plugin states are too big to save to say which
    plugin is largest, so that I know what to change.
70. As a musician, I want to load a `.vstpreset` into a plugin and save one from it, so that
    I can bring sounds in and out of Modular.

### Commands and scripts

71. As a script writer, I want every plugin gesture to be a command line, so that a script
    can build any project a person can.
72. As a script writer, I want a command to name a plugin without a format and still mean
    the same plugin when a second format is added later, so that my scripts keep their
    meaning.
73. As a script writer, I want a load error to name the plugin and never a path, so that
    logs and test outputs carry no folder of mine.
74. As a script writer, I want `daw_cli` to keep plugins alive between commands, pumping
    their messages, so that a plugin that posts work to itself still works without a
    window.

### The graph editor

75. As a patcher, I want a Plugin entry in the editor's palette that opens a picker of
    installed plugins, so that I can host a plugin in any graph.
76. As a patcher, I want the node's ports to come from the plugin's buses, so that an effect
    takes audio and an instrument takes MIDI.
77. As a patcher, I want to open the plugin's window in Edit and in Run, and a knob turned
    in Run to mark the file unsaved, so that I can play with a plugin live.
78. As a patcher, I want to put a chosen param on the node as a value input, the last
    touched offered first, so that I can drive a knob from another node.
79. As a patcher, I want Save and Open to keep the plugin and its state, and a missing one
    to show its name and play silence, so that the editor keeps projects as the DAW does.

### Other builds

80. As a web user, I want a project with plugins to open with them missing, the rest
    playing, and Save to keep them, so that a project moves between the web and Windows.
81. As a Mac session, I want everything but the plugin windows' glue to be portable C++, so
    that a Mac build later adds a format and a window, not a rewrite.

### The claim itself

82. As the maintainer, I want the kernel and the workspace to learn no plugin, format or SDK
    word, checked on every build, so that hosting stays in `nodes/` and the apps.
83. As the maintainer, I want a test song with fixture plugins to prove the demo on every
    build, so that a regression is caught without a person.
84. As the maintainer, I want the claim to close on the user's tries of real plugins in both
    apps, so that the fixtures' success is checked against the plugins people use.

## Implementation Decisions

### Layers

- **Kernel.** Three media-free changes and nothing else: delay compensation at compile, a
  defaulted tail length beside `latencySamples()`, and an `offline` field in `PrepareInfo`.
  No plugin, format or SDK word enters the kernel or the workspace; the purity check's
  word list grows to say so (spec).
- **Nodes.** The plugin node, the format seam with its one VST3 implementation, the plugin
  list, the scan helper and the plugin window code. All portable C++ except the VST3
  module loading and the windows' Win32 glue (N8).
- **Workspace.** `GraphExecution` builds and releases its Engine on the caller's thread
  (Q15 findings). The size limit names the largest node, in media-free words.
- **The DAW library.** The plugin instrument, the Effect role and the effect chains, the
  plugin commands, params as controls, the running engine, the playhead, the bounce.
- **The DAW's window.** Builds on automation's ticket 23 (the Device tab): plugins in the
  chain, the plugin list panel, the mixer strip's effect names, plugin windows, the
  Bounce's range.
- **The graph editor.** A palette entry and a picker, the plugin's window, a param input,
  Save and Open.

### The rule: proved by the command line, drawn after it

As for automation (ADR-0009): every DAW behaviour lands as command text and views first,
proved through `daw_cli` and the session's tests; the window's tickets follow and only
send lines. The one exception is a plugin's own window, whose edits the session turns into
lines (below).

### The kernel

- **Delay compensation (user, R1 Q4; R2 Q8).** At compile the Engine reads every
  primitive's `latencySamples()`, works out for each node the latency of every path into
  it, and adds a delay on each input whose path is shorter than the node's longest, so
  every node hears its inputs lined up. Audio, events and values are all delayed: audio
  through a delay line per channel, events by moving their frames forward across blocks in
  their order, values by delaying the value and its steps (ADR-0012). The delays are the
  Engine's own buffers, allocated at compile on the thread that compiles, never nodes in
  the authored graph, never saved. The Engine reports the path latency into any node, so a
  client can ask what the main output lags behind the timeline. A path latency that does
  not fit the delay the Engine can allocate is a compile error naming the node (spec:
  the bound is the ticket's, at least 10 s at the rate).
- **A latency change** is noticed between blocks, never inside one. A node that reports a
  new latency asks for a recompile, which ADR-0011 makes carry every running node over;
  the delays start empty, which is the brief interruption VST3 allows (R1 Q4 note).
- **The tail (R2 Q12).** `Node` gains `tailSamples()`, defaulted to 0, beside
  `latencySamples()`. The Engine sums tails along each path and reports the longest sum
  into any node (spec: a delay after a reverb rings for both).
- **Offline (R1 Q7).** `PrepareInfo` gains `offline`, false unless the client sets it. A
  bounce sets it; Play does not.
- **Block-size invariance** holds for every node but a block-latched reader and a hosted
  plugin, as `docs/project-foundations.md` now says (R2 Q1).

### The plugin node

- **One node class hosts a plugin of any format (N4)**, its ports built from the plugin's
  buses, with everything a format does differently behind one interface: load a class
  from a bundle, list its params, read and write its state, report latency, tail and
  bypass, process, open an editor into a native window handle. VST3 is the only
  implementation; a later sandbox replaces what sits behind the same interface (R1 Q8).
- **A plugin is named, not linked (ADR-0013).** The node holds a reference: format, class
  id, bundle name, name, vendor and version. It is built by asking a resolver for the
  installed class, as a soundfont node asks the linked-file loader for bytes. The apps pass
  the plugin list as the resolver; tests pass one over the fixture folder.
- **Ports.** An instrument has a MIDI input and an audio output; an effect has an audio
  input and an audio output. The node asks the plugin for the track's width; a plugin that
  refuses gets mono input as the average of both sides, and its mono output goes to both
  (N10). A side-chain bus gets silence and has no port (N20); extra output buses and MIDI
  out are left unused (N11).
- **The seven instrument controls (N6).** A plugin instrument has the seven value inputs a
  soundfont has (sustain, mod-wheel, volume, pan, expression, pitch-bend, pressure), each
  passed through the plugin's own MIDI mapping as a param step. CCs arriving on its MIDI
  input are ignored, since a controller reaches an instrument only by a way a lane can
  take. PR 57 mapped the MIDI input's CCs; that changes.
- **Params.** The node lists a plugin's automatable params: id, name, default, value from
  0 to 1 and the plugin's own text for a value. A param gets a value input only when a
  lane or a modulator needs a wire; the input is added and removed by command while
  authoring (ADR-0004). A value step at frame k reaches the plugin as two points, the old
  value at k − 1 and the new at k (ADR-0012 as amended); a step on frame 0 sends only the
  new value. A param with no wire keeps the value last set, sent to the plugin between
  blocks.
- **State (N5, N14).** The node reads the plugin's state when asked and writes it at
  load. For VST3 the state is the processor and controller chunks in the `.vstpreset`
  layout, so a preset file and a saved state are the same bytes. Save asks every plugin
  for its current state.
- **A missing plugin (ADR-0013, N15).** A node whose class is not installed keeps its
  reference, its state, its sound sheet and the ports it had, byte for byte, raises a node
  warning naming it (`cannot find Synth (Vendor 1.2)`), and is otherwise inert: a missing
  instrument plays silence, and a missing effect passes its input through unchanged
  (spec, see [Changes to earlier decisions](#changes-to-earlier-decisions)).
- **Failure (N9).** A plugin whose processing fails plays silence (or, for an effect, passes
  its input through, as when missing) and raises a node warning; the run continues. A load
  error is worded from the plugin's name, never from the SDK's text (N7).
- **Versions (N12).** An installed version older than the saved one loads with a warning
  naming both; a newer one loads silently; a class that lists the saved id among the ids
  it replaces is accepted (ADR-0013).
- **Bypass (R2 Q4).** An effect's on/off uses the plugin's own bypass param when it has
  one, so the plugin keeps its latency and tail as its maker designed; otherwise the node
  passes its input through, delayed by its reported latency, so the chain stays lined up
  (spec). Switching is a value change and never recompiles.
- **Threads.** Every call but `process()` happens on the thread that made the plugin: in
  the DAW the session's thread, in the editor its window's thread. A free function pumps
  that thread's window messages, which the apps call between commands (N13).
- **Restart requests (N13).** A plugin asking the host to restart (a new latency, a new
  param list, new buses) sets a flag the node reports between blocks; the DAW answers with
  a recompile between commands, the editor at its next poll.

### The plugin list and the scan

- **One list, kept outside any project (R2 Q11)**, in the user's local application data
  folder, shared by both apps. An entry is one plugin class: format, class id, kind
  (instrument or effect, from its category), name, vendor, version, bundle, the ids it
  replaces, and whether it has an editor.
- **Scanning** runs in a helper program, one bundle per run, so a plugin that crashes or
  hangs the scan cannot take the app with it. At start only new or changed bundles are
  scanned (by modified time and size); `plugins rescan` scans every bundle. A bundle whose
  helper crashes, fails or runs past 10 s (spec) is listed as skipped, with the reason,
  until a rescan.
- **Folders**: the standard VST3 folders only (R2 Q11). Two environment variables, for
  tests and scripts only and documented as such, replace the folders and the list's file
  (spec: the tests must never scan or write the user's folders, and the replay test runs
  the real `daw_cli`).
- **Formats** are tried in a fixed order, VST3 first, so a line that names no format keeps
  its meaning when a format is added (R4 Q16).

### The saved form

- **`modular.plugin/1`** (N4): the reference, the state as stored bytes, the params that
  have a value input (id and port name) and the params' hand-set values, and the sound
  sheet. The codec refuses malformed content and changes nothing.
- **The sound sheet (R4 Q19a).** Every Save writes, beside the state, what a person can
  read: the preset's name when the plugin reports it, and every param moved from its
  default, with its name, its value and the plugin's own text. It is stored although it
  follows from the state, because only the plugin can work it out. A missing plugin's
  sheet is kept as loaded. `plugin sheet` prints it (spec).
- **Size (N18).** A project file is capped at 256 MiB and stored bytes are hex. Save past
  the cap fails with a message naming the largest node and its size, in the workspace's
  media-free words, so the DAW's error names the plugin. Ticket 01 prints the state sizes
  of the SDK's example plugins; tens of MiB would reopen how state is stored.
- **The `web` build (N19)** builds the node and the codec with no format, so every plugin
  is missing: the rest plays and Save keeps each plugin's reference and state.

### Roles, chains and tracks in the DAW

- **Instrument (user, R1 Q1).** A plugin instrument is a supernode with the Instrument role
  around a plugin node, whose face has the seven control inputs as a soundfont's does, so
  the automation claim's instrument rows find them by name. The Instrument check accepts
  it. A swap keeps the clips, the strip, the seven controls and their lanes, as `track
  sound` already does; it removes the lanes and modulators on the old plugin's own params
  in the same undo step (N16).
- **Effect (user, R2 Q4).** A supernode with the Effect role: one audio input, one audio
  output, a plugin node inside, and an on/off.
- **Effect chains (user, R1 Q2).** A track's chain sits between its instrument and its
  strip; the song's sits between the mix of all tracks and the main output. Order is an
  annotation on each effect (ADR-0005). Moving, adding and removing are structural edits
  taken between two blocks, as every edit while playing is (ADR-0011).
- **The song's mix is found by role, not by place (spec, prefactor).** Today several places
  find the mix as the node that feeds the main output, which a song chain breaks. They move
  to one query first.
- **Naming (N17).** An effect is named by its plugin's name, `Reverb`, and the second of
  the same on one chain `Reverb 2`. The instrument plugin is named by its plugin's name.
  Where a command takes a track, the word `song` names the song's chain (spec); a track
  may no longer be named `song`, and an older project's track of that name is a problem
  the `problems` view names.
- **A track can start with a plugin (spec):** `track add` takes `plugin <name>` in place of
  a soundfont file, since a plugin track should not need a soundfont first (PR 62 could
  not).

### Commands (user, R2 Q5, R4 Q16; syntax spec)

The commands say `plugin`, never `vst3`. Each takes `[vendor <vendor>] [format <format>]`
after a plugin's name; with no format the first format in the fixed order that has the
plugin is meant, and the window always writes the format.

| command | does |
|---|---|
| `plugins [instruments\|effects]` | lists the plugin list: name, vendor, version, kind, format, and skipped bundles with their reasons |
| `plugins rescan` | scans every bundle again |
| `track add <name> plugin <plugin> …` | adds a track playing a plugin instrument |
| `track plugin <track> <plugin> …` | swaps the track's instrument for a plugin |
| `track sound <track> <soundfont file> [preset]` | as today; swaps a plugin back to a soundfont |
| `effects <track\|song>` | lists the chain: place, name, on/off, latency, missing |
| `effect add <track\|song> <plugin> … [at <place>]` | adds an effect, at the end unless told |
| `effect move <track\|song> <effect> <place>` | moves it within its chain |
| `effect swap <track\|song> <effect> <plugin> …` | replaces it in place |
| `effect remove <track\|song> <effect>` | removes it, its lanes and its state, one undo step |
| `effect on\|off <track\|song> <effect>` | switches it, as the control `<effect>:on` does |
| `params <track\|song> <plugin> [text]` | lists the plugin's params, those whose names hold the text |
| `preset load\|save <track\|song> <plugin> <file>` | reads a `.vstpreset` into the state, or writes one from it |
| `plugin state <track\|song> <plugin> <hex>` | sets the plugin's whole state, the line a plugin's own change sends |
| `plugin sheet <track\|song> <plugin>` | prints the sound sheet |

A load error is one line naming the plugin, `error: cannot find Synth (Vendor 1.2)`, and
changes nothing.

### Params as controls (user, R2 Q3)

- Every automatable param is listed by `params`. One becomes a control when a lane, a
  modulator or `set` first uses it, named `"<plugin>:<param>"` (`"Synth:Cutoff"`), with
  values from 0 to 1 shown in the plugin's own text. The last param touched in the plugin's
  window is marked and offered first.
- **The control table gains per-instance rows (spec).** Automation's table is fixed; the
  plugin's params come from each plugin node's list of used params, and every other path
  (lane, modulator, override, `set`, `controls`, view data) takes them through the same code
  as the fixed rows, so no param needs code of its own (automation's falsifier).
- **A control's chain is built when a lane or modulator first needs it**, as automation's
  lanes do: `set` on a param with no wire is a value change on the node (no recompile);
  `lane add` adds the param's value input and its chain in one batch, the hand-set value
  becoming the lane's first point (spec, to keep knob drags from recompiling).
- **An effect's on/off is a control** too, `"<effect>:on"`, a flag control like mute.
- A knob turned on an automated param overrides its lane until `lane enable`, as a fader
  does (R2 Q9).

### A plugin's own window, and its edits as lines

- **Windows (user, R1 Q3; R3 Q14; N21).** A plugin's own editor opens in a floating window,
  one per plugin; a plugin with none, or any plugin on request, gets a generic window: a
  slider per automatable param with a box that filters by name (spec: a plugin may have
  1,800). The window code is shared by both apps, plain Win32. Whether a window is open is
  not saved.
- **Who owns them.** In the DAW the session's thread owns plugins and their windows, which
  in `daw_gui` is the console's worker: plugin windows freeze while a command runs, the
  DAW's window does not (R2 Q7). The window asks the session to open or close a plugin's
  window through a session call, not a command line, since where the user looks is not
  the project; the build check's allowed headers stay as they are.
- **Edits become lines (R2 Q9).** A knob drag in a plugin's window becomes a gesture of
  `set` lines, one undo step. A change that is not a param (a loaded sample, a preset
  chosen in the plugin's own browser) becomes one `plugin state` line, one undo step, sent
  once the plugin reports itself changed and no param edit is under way. The session
  queues these lines and the console runs and logs them as it does lines it sends, so the
  log replays. The console shows a state line shortened to its size; the log keeps it
  whole (spec).

### The Device tab and the mixer (user, R6 Q21, Q22)

Automation's ticket 23 settles the tab's name and how a control is drawn there; this claim
adds plugins to it.

- The tab draws the selected track's chain, or the song's when the song's strip is
  chosen: instrument, effects in order, then the fader.
- Adding from the plugin list, on/off, a drag to reorder and removing happen there, each
  gesture the command above.
- A plugin's device shows its name, its on/off, a button for its own window, the params
  the project uses (a lane, a modulator or a set value) and the last one touched, each with
  a right-click to add a lane, and a button for the generic window.
- Each mixer strip lists its effects' names; a click opens the Device tab at that effect.
  The song's strip does the same for the song's chain.
- A plugin list panel shows one row per plugin, its other formats in the row's menu (R4
  Q16).

### Sound

- **The engine runs while stopped (user, R1 Q13).** Today the project's Engine runs only
  between Play and Stop, and "always on" plays silence while stopped. From this claim the
  project's Engine runs whenever the device is open: Stop halts the timeline, and
  instruments and effects keep processing, so tails ring after Stop. A command that stops
  first (`new`, `open`, `bounce`) still stops the Engine.
- **The keys play the live track (user, R1 Q13).** `audition` sends its note into the
  track's own instrument through the running Engine, for any instrument, instead of
  rendering a private copy of a soundfont. Each track gains a small live-notes source merged
  with its clips, which the session writes between blocks and which saves no content;
  older projects gain it when opened, as they gained strips (spec).
- **The playhead shows what is heard (user, R2 Q8):** the timeline's position less the
  main output's path latency. `status` and the view data say so.
- **The plugin thread in `daw_cli`** pumps messages between commands and while it waits for
  input (N13).

### Bounce (user, R1 Q7, R2 Q12, R3 Q13, 2026-12-31; N25)

- `bounce <file> [<start> <end> [tail]]`. A range starts as Play from `start` does; with
  none, the whole song.
- The bounce prepares every node with `offline` set, and cuts the same blocks as today.
- After the whole song's end the bounce rings out at least 2 s and up to the longest path
  tail into the main output, at most 30 s, still trimmed below −80 dBFS.
- A range ends exactly at `end`: its file holds what is heard from `start` to `end` and
  nothing after (user, 2026-12-31, with Ableton Live as the reference). `tail` rings it
  out past `end` by the whole song's rule.
- Bar 1, or the range's start, is the file's first frame: the bounce drops the main
  output's path latency from the front (N25).
- The window's Bounce offers the whole song or the loop range; the loop range ends
  exactly at its end, and the window offers no `tail`.

### The graph editor (user, R3 Q15, R4 Q17)

- `GraphExecution` builds the Engine, and so prepares every node, on the caller's thread,
  hands it to its worker only for `process()`, and releases it on the caller's thread once
  the worker has ended, at the client's next poll.
- A **Plugin** palette entry opens a picker over the plugin list; the node's ports come
  from the plugin. The plugin's window opens in Edit and in Run; a knob turned in Run
  marks the file unsaved; the editor keeps no journal, so no lines are needed.
- **Add param input** puts a chosen param on the node as a value input, the last touched
  offered first.
- Save and Open use the codec with the plugin list as resolver; a missing plugin shows its
  name and plays silence.

### What the tickets reuse from PRs 57 and 62

PR 57 forked at walking skeleton 07 and PR 62 is stacked on it; `main` is 62 commits on.
The tickets port by hand onto current `main`; they never push to, merge or close either.

- **Reuse:** the SDK fetch (three Steinberg repositories by `FetchContent` at
  `v3.8.1_build_84`, compiled from a chosen file list), the `MODULAR_VST3` option, on in the
  `windows` preset; the third-party notice; the fixture plugins (a deterministic sine, a
  latent one at 37 frames with a 480-frame tail, an effect-only class, an empty DLL); the
  VST3 code inside `Vst3InstrumentNode`: module loading, the factory, connecting component
  and controller, handing over state, the MIDI mapping, events at their frames, the
  k − 1 / k param points, buses and `setupProcessing`; its 16 test cases as a starting
  list; PR 62's trial-graph check before a swap (`replaceInstrument`) and its tests of a
  bounce against the fixture's formula.
- **Replace:** loading by path (a reference and the resolver instead); CCs on the MIDI
  input as params (N6); one node kind per format (N4); `track plugin <track> <path>`; the
  `daw.plugin` path annotation; the refusal to save; the snapshot by class name; the
  refusal while playing (edits are taken between blocks now); prepare on `GraphExecution`'s
  worker (D4, fixed by the editor's ticket).

### Changes to earlier decisions

- **A missing effect passes its input through (spec).** ADR-0013 says a missing plugin
  plays silence. For an instrument it does. For an effect silence would mute its track,
  and on the song's chain the whole song, which the claim's "plays its other tracks with a
  plugin missing" forbids; REAPER keeps a missing effect in its chain offline. ADR-0013
  gains a dated line saying so.
- **The user's tries come after the spec**, not before it (R1 Q14), on the user's word of
  2026-12-18; see Further Notes.
- **`set` on a param makes it a control without a wire** (spec), refining R2 Q3: the wire
  comes with the first lane or modulator.
- **Automation's control table** gains per-instance rows (spec), where it was fixed.
- **ADR-0011's carry-over** now also meets a node whose latency changed: its delays start
  empty.

### Decided while writing this spec

Each is the spec's, decided while the user was away, for the user's review:

1. **Class moderate**, for the reason given under the claim.
2. **The falsifiers**, read from the demo.
3. **A missing effect passes its input through**, above.
4. **Two environment variables** replace the plugin folders and the list's file, for tests
   and scripts only.
5. **The scan helper** runs one bundle at a time with a 10 s limit.
6. **Tails sum along a path.**
7. **`set` without a wire** is a value change; the wire comes with a lane or modulator.
8. **`song`** names the song's chain in commands, and a track may no longer be named so.
9. **Command syntax**, the table above, with `effect` (not `fx` or `insert`, which the
   glossary avoids).
10. **`track add … plugin`**, so a plugin track needs no soundfont first.
11. **Bypass** uses the plugin's own bypass param when it has one.
12. **The generic window filters by name.**
13. **The keys** go through a live-notes source in each track; `audition` stops rendering a
    private soundfont.
14. **A state line** is shortened in the console and whole in the log.
15. **The purity word list** gains `plugin`, `vst`, `vst3`, `clap` and `steinberg`.
16. **The seams and fixture plugins** under Testing Decisions.
17. **A path latency's bound** is the ticket's to set, at least 10 s at the rate.
18. **Tickets list the files they touch**, though the ticket skill avoids paths, at the
    hub's request, so sessions that run at once never edit the same file.

## Testing Decisions

### What a good test is here

A test checks what a user or another layer can observe: the lines a command prints, the
view data, the bytes of a saved project, the samples of a bounce, the ports a node shows,
the lines a window gesture sends. It never reaches into a node's members or the SDK's
objects. A plugin is driven only through the node's own interface, and the DAW only
through command text, as the automation tests do. Frame offsets in tests are odd or prime
so that nothing lines up with a block by chance, and every sound test runs at block sizes
1, 7, 64, 97, 509 and 512, as the automation tests do.

### The seams (spec)

The user was away and the skill asks to check the seams with them; these are chosen as
the highest that exist, and none is new except the fixture plugins:

1. **The DAW session's command text, view data and bounce bytes**, for everything a DAW
   user does: the harness the automation tests use. The claim's demo and the replay test
   live here.
2. **The plugin node's interface with the fixture plugins**, for what a format does:
   loading, ports, notes, param steps, state, latency, tail, failure, missing.
3. **The kernel's compile and run with plain test nodes** that report a latency or a tail,
   for delay compensation and the tail: no plugin at all, so the kernel's tests stay
   media-free and plugin-free.
4. **The scan helper run as a process over a fixture folder**, for scanning, its crash
   and hang handling and the list it keeps.
5. **The window's plain C++ gesture tests**, each gesture one command line, and the
   claim's replay test, as `daw_gui`'s tests already are; the editor's existing tests for
   the editor.

### Fixture plugins

Modular's own fixture plugins, built against the MIT SDK as test-only bundles in the build
folder, never installed (N2). They grow from PR 57's three: each ticket adds the fixture
its tests need, documented beside them. The set the spec expects:

- **Test Synth** (instrument): a deterministic sine per note, as PR 57's, with an
  automatable `Level` param that scales its output by a known formula, the seven
  instrument controls mapped through its MIDI mapping, a state that holds its param values
  and a few made-up bytes, and its own minimal editor window.
- **Test Delay** (effect): delays its input by 37 frames and reports it, with a 480-frame
  tail, as PR 57's latent fixture; a param that changes its latency and asks the host to
  restart.
- **Test Gain** (effect): a gain param with a bypass param, no editor of its own (for the
  generic window), stereo.
- **Test Mono** (effect): a mono bus only, for the width rule (N10).
- **Test Big State**: a state of a chosen size, for the size limit (N18).
- **Not a plugin**, **Crashes on scan** and **Hangs on scan**: bundles for the scanner's
  refusals.

The VST3 SDK's own example plugins (built from the fetched SDK, MIT) are the stand-in for
third-party plugins until the user tries real ones: ticket 01 runs one instrument and one
effect example through the node by hand and records its state size.

### Modules tested, and prior art

- **Kernel:** delay compensation of audio, events and values; the tail summed along a path;
  the offline field; a recompile that changes a latency. Prior art: the kernel's
  block-size invariance tests and ADR-0011's carry-over tests.
- **The plugin node and VST3:** PR 57's `plugin_instrument_tests` (16 cases) are the
  starting list, ported to the format-neutral node and widened to effects, params, state
  and missing plugins.
- **The plugin list and scanning:** new tests over the fixture folder.
- **The saved form:** round trip, a missing plugin saved back byte for byte, every
  malformed field refused, the size limit. Prior art: the line codec's refusal tests.
- **The DAW:** chains, roles, commands, params as controls, bounce, the running engine,
  the playhead. Prior art: `daw_lanes_tests`, `daw_modulators_tests`, PR 62's
  `daw_plugin_tests` and the bounce tests.
- **The window:** gesture tests, the Device tab, the panel, plugin windows on the fixture's
  editor. Prior art: `daw_gui`'s window and lane tests and the replay test.
- **The editor:** `GraphExecution` building and releasing on the caller's thread, the
  palette's picker and Save/Open. Prior art: the editor's execution tests.
- **The web build:** a project with a plugin opens as missing and saves back unchanged.
  Prior art: the `web` preset's core tests.

### Builds and CI

Plugin hosting is on in the `windows` preset (`MODULAR_VST3`, PR 57's option) and absent
from `web`. Every plugin test is registered only when it is on. The Windows CI job fetches
and builds the SDK on every run, as PR 57 measured; a cache is a later choice. The purity
check's word list gains `plugin`, `vst`, `vst3`, `clap` and `steinberg`, so the kernel and
the workspace stay free of them (spec), unless a word already in their code says
otherwise, in which case the ticket narrows the word and says why.

## Out of Scope

From the grilling, each the user's or a reported policy:

- CLAP and Audio Unit; the format seam is built, VST3 is its only implementation (R1 Q9).
- A Mac build; the portable parts are written so a Mac session can add one (R1 Q10, N8).
- Running plugins in a separate process; a crashing plugin takes the app with it (R1 Q8).
- Side-chain inputs (fed silence, N20), an instrument's extra outputs and MIDI sent by
  plugins (N11), until buses exist.
- MIDI-effect plugins (R2 Q10).
- Low-latency monitoring, which waits for recording (R1 Q4).
- The shared copy with audio and the swap to another format, a claim of their own after
  audio tracks (R4 Q19, R5 Q20).
- A list of plugin-specific workarounds, unless the user's tries find a plugin that needs
  one (N23).
- Folders other than the standard VST3 folders (R2 Q11).
- Sends, buses, freeze and recording, which are other claims.

## Further Notes

- **The user's tries are an open fact.** The grilling had the user try one or two real
  plugins with PR 62's `try-it.md` before this spec. On 2026-12-18 the user asked for the
  spec, the tickets and implementation without waiting ("is grilling vst3 nodes done? why
  not to spec to ticket and implement"). So the spec does not wait: ticket 01 runs the
  SDK's example plugins as stand-ins and records their state sizes (N18), and the user's
  tries of real plugins in both apps close the claim (R4 Q18). If a real plugin's state
  runs to tens of MiB, how state is stored reopens (N18).
- **Under the user's 2026-12-04 approval**, sessions may fetch `steinbergmedia`'s SDK
  repositories from GitHub as a build dependency; nothing of the SDK is committed.
- **The automation claim is still open** on the user's window tries. This claim's tickets
  may start before it closes; its window tickets build on automation's ticket 23 (the
  Device tab) and wait for it.
- **Known limits** (from the grilling): a plugin that crashes takes the app with it; a
  plugin's sound may differ with the block cut or its own randomness; plugin windows freeze
  during slow commands.
- **Draft PRs 57 and 62** stay open as evidence until ticket 01 and ticket 07 have ported
  their work; then the user closes them (R1 Q14). No ticket pushes to, merges or closes
  them.
