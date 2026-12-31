# Grilling: hosting VST3 plugins as nodes

Status: done. Every question is answered, and the user confirmed the shared understanding
below on 2026-12-16 ("Yes, that's it"). Round 6 (2026-12-18) placed plugins in the Device
tab the user agreed to in the automation session. The spec is [spec.md](spec.md)
(2026-12-18), written on the user's word without waiting for their try of a real
plugin, with sixteen tickets under `issues/`.

The decision tree for hosting VST3 plugins as nodes and for what a DAW user gets from
them. Answers, recommendations, prerequisites and open facts are kept apart. The
provisional work is on draft PRs 57 and 62 (`.scratch/plugin-hosting/research.md` on
those branches, decisions D1 to D7). It becomes accepted direction when the user merges
the planning PR that carries it.

## Facts gathered

- PRs 57 and 62 are drafts, 55 commits behind `main` (forked at walking skeleton 07).
  They add `Vst3InstrumentNode`, the SDK fetch, a fixture plugin and `track plugin`.
  No third-party plugin has been run.
- The VST3 header (`ivstparameterchanges.h`) sends a jump as two points: the old value,
  then the new value at the next sample position. ADR-0012's consequence line says "two
  VST3 points at one offset", and the SDK's queue replaces a point at an equal offset.
  PR 57 sends the old value at k − 1 and the new at k, which matches the header.
- `IComponentHandler2::setDirty` lets a plugin tell the host that something besides its
  parameters changed. `performEdit` gives a param id and a normalized value, bracketed
  by `beginEdit` and `endEdit`. All on the UI thread.
- The DAW's window (`daw_gui`) is Windows-only (Win32).
- **Threads in the DAW.** `Playback` builds, recompiles and destroys every Engine on the
  session thread; only `process()` runs on the device thread, and every command runs
  between two blocks under `hold()`. Bounce builds its Engine on the session thread. So
  under the DAW, a plugin's load, setup, state calls and teardown already share one
  thread, and research D4 is moot there. In `daw_gui` that thread is the console's
  worker, not the window's thread. `GraphExecution` (graph editor only) still prepares
  on its own worker.
- **Controls** come from a compile-time table (`apps/daw/Controls.cpp`). The
  `instrument.*` rows (sustain, mod-wheel, volume, pan, expression, pitch-bend,
  pressure) find a value input by name on the instrument supernode's face, so any
  instrument with those face ports gets them. No path exists for a per-instance list
  such as a plugin's params.
- **Controllers** reach the soundfont only through those value inputs, fed by the
  track's `ControllerNode`; the soundfont ignores CCs on its MIDI input, which still
  carries them.
- **Instrument role** check: one `event<midi>` input, one audio output of any width.
  `track add` and `track sound` build soundfont instruments only; nothing replaces an
  instrument with another kind.
- **No effects exist**: no insert slot, no effect node, no sends or buses. The strip is
  fixed: instrument, volume gain, pan, gate, meter.
- **Nothing reads `latencySamples()`**; `Node` has no `tailSamples()`. Bounce rings out
  up to 2 s past the last clip and trims below −80 dBFS.
- **Audition** renders a private copy of the track's soundfont offline and adds it at
  the device; it never touches the track's own instrument node, and is soundfont-only.
- **Persistence**: a node record is a kind, settings text and stored bytes (hex), in a
  file capped at 256 MiB; format version 3. The link loader returns bytes for a
  relative path.
- **Block-size invariance** is stated in `docs/project-foundations.md` as "timing and
  output must not change with block size", with one exception: a `valueAt(0)` reader.

The DAW survey behind the questions is [daw-survey.md](daw-survey.md).

## Decided by this session (node and build policy, reported to the user)

- **N1 (D2).** The SDK comes as three Steinberg repositories at a pinned tag, compiled by
  Modular's own CMake; on for the Windows build, absent from `web`.
- **N2 (D6).** Tests use Modular's own fixture plugins, built against the MIT SDK.
- **N3 (D7).** Docs say "VST3 plugin hosting"; no app or product name carries "VST"; no
  logo until a release ships a binary.
- **N4 (revised 2026-12-16, on the user's remark about more formats).** One node class
  hosts every plugin of every format, its ports built from the plugin's buses, saved as
  `modular.plugin/1` with the format as a field, not as one node kind per format. Inside
  the node, everything a format does differently sits behind one interface, with VST3 the
  only implementation in this claim; the later sandbox (R1 Q8) needs the same seam.
  Instrument or effect is the DAW's role on the supernode around it, not the node's
  class.
- **N5.** The plugin's state (processor and controller chunks) is stored in the node as
  authored data, as bytes in its format's own layout (`.vstpreset` for VST3). A missing
  plugin keeps it byte for byte.
- **N6.** A plugin instrument takes the same seven instrument controls as a soundfont
  (sustain, mod wheel, volume, pan, expression, pitch bend, pressure), each passed
  through the plugin's own MIDI mapping; CCs on its MIDI input are ignored. Forced by
  the automation claim: a controller reaches an instrument only by a way a lane can take.
- **N7.** Load errors are worded from the plugin's name, never from the SDK's text, which
  carries absolute paths.

- **N8.** The plugin node, the plugin list and scanning are portable C++; only the plugin
  window's glue in `daw_gui` is Win32, so a Mac session can build the rest (R1 Q10).
- **N9.** A plugin whose processing fails plays silence and raises a node warning; the
  rest of the project plays on. A plugin is not a reason to stop the run.
- **N10.** Widths: the node asks the plugin for the track's width. A plugin that refuses
  gets mono input as the average of both sides, and its mono output goes to both sides.
- **N11.** An instrument plugin's extra output buses, and any MIDI a plugin sends, are left
  unused until buses exist (R1 Q1).
- **N12.** An installed plugin older than the saved version loads, with a warning naming
  both versions, as Bitwig flags it [BW4]. A newer one loads silently.
- **N13.** The thread that makes the plugin calls pumps the plugins' own window messages
  between commands, in `daw_cli` as in `daw_gui`, since many plugins post work to
  themselves that way. A plugin asking the host to restart (new latency, new param list)
  is answered with a recompile between commands.

## Round 1 (asked and answered 2026-12-14)

1. **Accepted.** Plugin hosting is the claim after automation, ahead of sends and buses.
   It covers plugin instruments and effects on tracks, their params as controls, save and
   open, and a missing plugin that leaves the rest playing.
2. **Accepted.** Effects: an ordered effect chain per track, between its instrument and its
   mixer strip, and one for the song before the main output.
3. **Accepted.** A plugin's own interface opens in a floating window, one per plugin;
   whether it is open is not saved.
4. **Accepted, with a note the user asked to keep.** Automatic delay compensation in this
   claim. *Note:* a plugin that changes its latency while playing is realigned at the next
   recompile, with the brief interruption VST3 allows; low-latency monitoring (dropping
   compensation for a track being played live) waits for recording. Carry both into the
   spec and into the recording entry of the roadmap.
5. **Accepted, as ADR-0013.** A plugin is named by class id, with bundle name, name, vendor
   and version, never by a path; found by class id in the VST3 folders, honouring
   replaced-id lists; missing means silence, a warning naming it, and its state saved
   back unchanged.
6. **Researched, asked again in round 2.** The user asked whether other DAWs have the
   problem; if not, "the engine changes as need differs". Findings below.
7. **Accepted.** Bounce prepares plugins in offline mode, Play in realtime. The user asked
   whether the bounce node must change: there is no bounce node. `renderSong`
   (`apps/daw/Bounce.cpp`) stops the project and runs the project's own nodes through a
   fresh `Engine`, which prepares every node with `PrepareInfo`; one media-free field
   there carries "offline". The plugin instances are the project's own, so a bounce
   reloads nothing.
8. **Accepted.** In-process hosting in this claim, the node shaped so a sandbox can
   replace its inside later, as its own claim. Scanning runs out of process.
9. **Accepted, "for now".** VST3 only; the saved reference carries a format tag.
10. **Accepted.** Windows only in this claim. The user: the Mac version "is for mac
    sessions", so a macOS build is done later by sessions on the Mac (N8).
11. **Accepted.** The milestone's half (b) becomes "the DAW stores nothing outside the
    authored graph, and every view is derived from it". To write into `docs/roadmap.md`.
12. **Not understood; asked again in round 2 in plainer words.**
13. **Accepted.** The engine keeps running while stopped: the timeline halts, instruments
    and effects keep processing, the piano roll's keys play the live track, tails ring
    after Stop. Fact: `Playback`'s device is already "always on" by default, open and
    playing silence while stopped; it would play the project instead.
14. **Accepted.** PRs 57 and 62 stay as evidence, the first tickets port their node,
    fixture and SDK build, then the user closes them; the user runs `try-it.md` with one or
    two plugins before `/to-spec`.

### Q6 findings: do other DAWs have it?

Yes. No DAW promises that a plugin's output is the same at any block size, or the same
between two runs:

- VST3 itself lets the block size change from call to call and asks nothing about the
  output being the same at another size (VS3).
- Cubase users report exported automation whose shape changes with the buffer size, in
  Export Audio as well as realtime, and that a render matches what was heard only at the
  playback buffer size [NT1] [NT2].
- A 2010 comparison (Live 8, Logic 9, Cubase 5, REAPER 3) found plugin automation applied
  once per buffer in Live, Cubase and REAPER, up to about 46 ms late at 2048 samples in
  Live, while Live's own params were sample-accurate and Logic updated every 32 samples
  whatever the buffer [NT3]. Old, but the mechanism is the same today: VST3 lets a plugin
  read its param queue once per block.
- Plugins whose LFOs do not restart with the transport, that randomise, or that rotate
  samples never null between two passes, in any host [NT4].
- Hosts that pin the render's block size: REAPER has a "block size to use when rendering",
  blank by default, meaning the device's last size [NT5]; Digital Performer feeds plugins
  2048-frame blocks on tracks not played live [NT6].

Modular already does what those hosts do: `renderSong` always cuts 512-frame blocks,
whatever the device uses (`kBounceBlockFrames`), so a bounce of a plugin without
randomness repeats on any machine and device setting. Play cuts the device's blocks. And
Modular sends a lane's steps on their own frames (ADR-0012), where Cubase and Ableton
apply plugin automation once per block. The user's earlier remark about the engine
changing as needs differ was not found in the saved transcripts; read here as "the engine
picks its block cut for the purpose", which it already does.

Sources: NT1 https://forums.steinberg.net/t/automation-bug/70984 ; NT2
https://forums.steinberg.net/t/buffer-size-for-exporting/133484 ; NT3
https://forum.ableton.com/viewtopic.php?t=145382 ; NT4
https://www.soundonsound.com/sound-advice/q-why-arent-my-rendered-and-live-plugin-sounds-nulling ;
NT5 https://www.cockos.com/wiki/index.php/Preferences_Audio (read through a search
summary; the page itself redirected) ; NT6
https://forum.juce.com/t/changing-the-buffer-size-in-digital-performer-has-no-effect-blocksize-is-always-2048/66990 .
NT1–NT3 and NT6 are forum posts: practitioner reports, not vendor statements. Not read:
the Admiral Bumblebee "DAW v DAW" automation tests and a REAPER forum thread (both refused
automated reading).

## Round 2 (asked 2026-12-14, answered 2026-12-16)

The user named only Q5 (and round 3's Q15) to change, in reply to "yes to all, or give the
numbers you'd change", so Q1–Q4 and Q6–Q8 are read as **accepted**. Q5: "for supporting
more plugin format might need to change a little"; asked again in round 4 as Q16.

1. [Modular] R1 Q6 again: keep Modular's own invariance, state that a plugin's sound may
   depend on the block cut and on its own randomness, and keep the bounce's fixed cut.
2. [Modular] R1 Q12 again, plainly: amend ADR-0012's VST3 sentence.
3. [Modular / GUI app] Params: every automatable param listed; one becomes a control when
   a lane, modulator or `set` first uses it; named `"Synth:Cutoff"`; values 0 to 1, shown
   in the plugin's own text; last touched offered first.
4. [Modular] The effect role: one audio in, one audio out, before the fader; a bypass
   that is a control.
5. [Modular / GUI app] Commands that add, swap, move and remove plugins, named by name
   (and vendor), never by path; a plugin list panel in the window.
6. [Modular / GUI app] Presets: `.vstpreset` files load into the project's state and save
   from it; the plugin's own browser works through its window.
7. [GUI app] The console's worker is the plugin thread; plugin windows freeze while a
   command runs, the main window does not.
8. [Modular] Delay compensation lines up audio, events and values at every node; the
   playhead shows what is heard.

## Round 2, continued (asked 2026-12-14, once the survey's second pass came back)

Q9–Q12 answered 2026-12-14.

9. **Accepted.** A knob drag in a plugin's window is sent as gesture `set` lines (one undo
   step); a change that is not a param is sent as one line carrying the plugin's state
   (one undo step); a knob on an automated param overrides its lane.
10. **Accepted.** MIDI-effect plugins (arpeggiators, chord plugins) stay out of this claim.
11. **Accepted.** Scanning: new or changed bundles at start, in a helper process, into a
    list kept outside any project; a plugin that crashes or hangs it is skipped until
    `plugins rescan`; the standard VST3 folders only.
12. **Accepted, and the user added: "allow bounce range".** Bounce rings out at least 2 s
    and up to the longest tail a plugin reports, at most 30 s, still trimmed below
    −80 dBFS. A bounce may also cover a range instead of the whole song (round 3).

## Decided by this session after round 2

- **N14.** Save asks every plugin for its current state, as every DAW does, so a plugin
  that changed without saying so is still saved as it is.
- **N15.** A missing plugin keeps the params it exposed as ports, so its lanes, modulators
  and wires stay and save unchanged.

## Round 3 (asked 2026-12-14, answered 2026-12-16)

Q13 and Q14 are read as **accepted**, as above.

13. [Modular / GUI app] Bounce range: `bounce <file> [<start> <end>]`, starting as Play
    from `start` does; the tail rings out after the end unless `exact` cuts there; the
    window's Bounce offers the whole song or the loop range.
    **Changed by the user on 2026-12-31:** a range ends exactly at its end, and `tail`
    asks for the ring-out: "for bouncing within the range, you typically cut it off right
    there instead of adding the tail", with Ableton Live as the reference. A whole-song
    bounce still rings out. The spec's "Bounce" says it as it now stands.
14. [GUI app] A generic window, a slider per listed param, for a plugin with no window of
    its own, and on request for any plugin.
15. [GUI app] Plugins in the graph editor wait for a later claim. **Rejected by the user:**
    "i don't see that cost of doing that same thing that high. convince me if adding this
    extra module is costing too much". Checked in the code, and the user is right, so the
    graph editor hosts plugins in this claim (findings below; its shape is round 4's Q17).

### Q15 findings: what the graph editor costs

- **Threads.** `GraphExecution` (90 lines, `workspace/include/modular/GraphExecution.h`)
  builds the Engine, and so prepares and releases every node, on its worker. The change is
  to build it on the caller's thread, hand it to the worker for `process()`, and release
  it on the caller's thread once the worker has ended. `Playback` already works that way,
  so the nodes allow it. The one new piece is the release point: `stop()` returns at once,
  so the Engine is released when the client next polls, which `EditorWindow` already does
  every 30 ms. PR 57's research recommended this change on its own account (D4, option b).
- **The plugin thread is already there.** The editor creates, opens, edits and saves on its
  window's thread, which runs a message loop. So the plugin thread, its message pump and
  the window's thread are one, and R2 Q7's trade-off does not arise.
- **No undo.** The editor keeps no journal, so R2 Q9's gesture lines are not needed; a
  change in a plugin's window marks the file unsaved.
- **Shared with the DAW:** the node, its saved form, the plugin list, scanning, and the
  code that opens a plugin's window (plain Win32, so it fits either app).
- **Written for the editor alone:** a palette entry, a picker over the plugin list (Win32
  controls; `daw_gui` draws with Dear ImGui, so the panel is written twice), a picker that
  puts a param on the node as a value input, and the missing-plugin display.
- **Estimate:** two or three tickets, one of them the `GraphExecution` change. Not measured.
- **What it buys:** the node runs in an app with no track, clip or transport, which shows
  that hosting belongs to `nodes/` and not to the DAW, and it is the first place to try a
  real plugin by hand, before the DAW's commands exist.

## Decided by this session after round 3

- **N16.** Removing or replacing a plugin removes the lanes and modulators on that plugin's
  own params, in the same undo step, so one undo brings the plugin, its state and its lanes
  back. The seven instrument controls and their lanes stay through a swap, as they already
  do through `track sound`.
- **N17.** The same plugin twice on one track is named by order: `Reverb`, `Reverb 2`.
- **N18.** A project file is limited to 256 MiB and stored bytes are written as hex, so
  about 128 MiB of plugin state fits in all. Save past the limit fails with a message that
  names the largest plugin. PR 62's hand check cannot report a state's size, since its
  plugin tracks do not save, so the ticket that ports the node prints it, and the user's
  first try there tells. States in the tens of MiB would reopen how state is stored.
- **N19.** The `web` build opens a project with plugins as one whose plugins are missing:
  the rest plays, and Save keeps the plugins' references and states.
- **N20.** A side-chain input on an effect is fed silence until buses exist (beside N11).
- **N21.** The generic window (R3 Q14) is part of the shared plugin-window code, so both
  apps have it.
- **N22 (superseded by R4 Q19).** A project asks for a plugin in the format it was saved
  with. The reason first given, that formats cannot read each other's state, was too
  strong; see the Q19 findings.

## Round 4 (asked and answered 2026-12-16)

Q16, Q17 and Q18 **accepted** ("Yes to all"); Q19 accepted as noted there.

16. [Modular / GUI app] R2 Q5 again, with more formats in mind: the commands say `plugin`,
    never `vst3`; an optional `format <name>`; with none, the first in a fixed order that
    has the plugin, VST3 first, so a line keeps its meaning when a format is added; the
    window always writes the format; `plugins` has a format column; the panel shows one row
    per plugin, its other formats in the row's menu.
    Survey: REAPER's `TrackFX_AddByName` takes a format prefix on the name (`VST3:`, `AU:`
    and others; https://www.reaper.fm/sdk/reascript/reascripthelp.html); Bitwig hides a
    plugin's VST when its CLAP is installed [BW3]; Ableton allows one format per plugin per
    Set [AB5]. A prefix is not used here because `"Synth:Cutoff"` already gives the colon a
    meaning.
17. [GUI app] What the graph editor gets: a **Plugin** entry in the palette that opens a
    picker of installed plugins, the node's ports coming from the plugin; the plugin's
    window in Edit and in Run, a knob turned during Run marking the file unsaved; **Add
    param input**, which puts a chosen param on the node as a value input, last touched
    offered first; Save and Open; a missing plugin showing its name and playing silence.
18. [Modular] What closes the claim: a test song with Modular's own fixture plugins, an
    instrument with a lane on one param, a delaying effect on another track and an effect on
    the whole song. It lines up exactly despite the delay; bounces the same twice, and after
    Save and Open; plays its other tracks with a plugin missing and saves that plugin's
    state back unchanged; and its window session replays from the log through `daw_cli
    --script` to the same project and bounce. The same node plays in the graph editor. Then
    the user tries real plugins by hand in both apps, and the claim closes on their word.

19. [Modular / GUI app] Opening a project whose plugin is installed only in another format
    (asked by the user on 2026-12-16: "they actually share the same program state ... Do you
    think that's possible?"). Widened by the user the same day to a shared project: the
    person who receives it has only the project's files, so saving a preset in the old
    format is no help, since "you can never open it in the first place". Only what the
    project itself carries can help them, and the sender will not have prepared anything.
    Recommended, in three parts:
    - **(a) This claim: a sound sheet.** Every Save writes, beside each plugin's state, what
      a person can read: the preset's name when the plugin reports it, and every param
      moved from its default, with its name, value and the plugin's own text. The sender
      does nothing. A missing plugin shows it, so the receiver can rebuild the sound by hand.
      It is stored although it follows from the state, because only the plugin can work it
      out, and the receiver has no plugin. Limit: it says nothing of what is not a param (a
      loaded sample, a wavetable).
    - **(b) Later: a shared copy with sound** (with (c), a claim of its own since Q20). One command writes a copy of
      the project with its linked files collected and each plugin track's audio beside them;
      a missing plugin plays that audio instead of silence, and says it is stale once the
      track's notes or tempo are edited. It waits because nothing in `nodes/` plays an audio
      file yet, and that player is the audio-tracks claim's own work. It is made by a
      command, not by every Save, since every Save would render the whole song.
    - **(c) The claim that adds a second format: the swap**, as in the findings below.

    **Accepted 2026-12-16**, as "one of the pain points I've personally experienced before",
    with an addition: it "might still need like plugin to plugin level of like supervision",
    that is, plugin-specific behaviour, and plugin makers may later adapt to Modular. See
    N23 and Q20.

### Q19 findings: do formats share a plugin's state?

The plugin's own state is often the same; what each format wraps around it is not, and so
is the plugin's identity.

- **JUCE** (a widely used plugin framework): the VST3 and the Audio Unit both store the same
  `getStateInformation` bytes. The VST3 adds a trailer marked `JUCEPrivateData`; the Audio
  Unit puts the bytes in a dictionary under `JUCE_STATE_DICTIONARY_KEY`. Both can be
  recognised and unwrapped. [FS1] [FS2]
- **Steinberg's Audio Unit wrapper** for VST3 plugins stores the VST3's own two chunks, as
  `Processor State` and `Controller State`. [FS3]
- **CLAP** has a draft interface by which a plugin's maker ships a converter: it turns a
  saved state, and its automation's param ids and values, from one format into another, and
  names `vst3`, `vst2` and `au` as sources. It sits in the headers' `draft` folder. [FS4] [FS5]
- **VST2 to VST3** is the one official takeover: the VST3 takes an id derived from the VST2's,
  reads its old state and keeps its param ids. [FS6]
- **Nothing general:** no format defines reading another's state, and the same plugin has an
  unrelated id in each (a VST3 class id; an Audio Unit type, subtype and maker code), so a
  host can match them only by name and vendor. Bytes handed over blindly may be refused,
  ignored or misread.
- **What users do now** (forum reports, read through a search summary): save a preset in the
  plugin's own browser on the old format and load it in the new one. FabFilter's FAQ says
  its own presets menu works in any format. [FS7] Ableton's and Steinberg's help pages
  refused automated reading.

What the later claim would do, in order: use the maker's converter if there is one; else
unwrap a known container (JUCE, Steinberg's wrapper); else leave the plugin missing and say
so. The swap is a command the user accepts, never silent, and is one undo step. Lanes follow
by param number where the formats agree, otherwise by name. If the state cannot be carried,
the swap may still set the knobs from the sound sheet, by name, and says that only the knobs
came over. (An earlier draft refused that; the user's shared-project case changed it.)

**Shared projects.** Ableton's manual says a computer that lacks a device "can still play the
Set when the relevant device tracks are frozen", with mixer, clip moves and launching still
editable and device and clip settings not; the sender has to freeze them first [FS8]. Its
Collect All and Save copies outside files into the project; the part of the page read says
nothing about plugins [FS9]. Logic's freeze page and Bitwig's pages did not settle it. The
roadmap lists freeze as out for the milestone; (b) is a narrower form of it and would be
written into the audio-tracks entry.

Sources: FS1
https://github.com/juce-framework/JUCE/blob/master/modules/juce_audio_plugin_client/juce_audio_plugin_client_VST3.cpp ;
FS2
https://github.com/juce-framework/JUCE/blob/master/modules/juce_audio_plugin_client/juce_audio_plugin_client_AU_1.mm ;
FS3
https://github.com/steinbergmedia/vst3_public_sdk/blob/master/source/vst/auwrapper/auwrapper.mm ;
FS4
https://github.com/free-audio/clap/blob/main/include/clap/factory/draft/plugin-state-converter.h ;
FS5 https://github.com/free-audio/clap/blob/main/include/clap/universal-plugin-id.h ; FS6
https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Compatibility+with+VST+2.x+or+VST+1.html ;
FS7 https://www.fabfilter.com/support/faq ; FS8
https://www.ableton.com/en/manual/computer-audio-resources-and-strategies/ ; FS9
https://www.ableton.com/en/manual/managing-files-and-sets/ (read through a summary).

## Decided by this session after Q19

- **N23.** Plugin-specific handling lives in one list, an entry per plugin, never in
  scattered special cases. An entry can say which ids are the same plugin in each format,
  which wrapper its state uses, which params match when their names differ, and a known
  fault to work around. Each entry needs a named plugin that fails without it and a check
  made with that plugin installed in each format the entry covers. It comes last: the
  maker's own converter, then the known wrappers, then an entry, then the knobs alone. This
  claim ships no list unless the user's hand check finds a plugin that needs one.
- **N24.** Makers are met through open interfaces they can adopt for every host (CLAP's
  state converter, VST3's list of replaced ids), not through a Modular-only one.

## Round 5 (asked and answered 2026-12-16)

**Accepted.**

20. [Modular] Surviving missing plugins as a claim of its own on the roadmap: "a project
    opened without its plugins still plays as its maker heard it, and can be edited in
    another format of the same plugin". After audio tracks, whose file player it needs. It
    takes Q19's parts (b) and (c), and brings CLAP as the second format, since CLAP runs on
    Windows and Mac and has the converter interface; Audio Unit joins with the Mac version.

## Decided by this session when the questions ran out

- **N25.** A bounce drops the delay that compensation adds, so bar 1 is at the file's first
  frame whatever the plugins report; a bounced range starts on its first beat likewise.
- **N26 (superseded by R6 Q21).** In `daw_gui`, a track's mixer strip lists its effects in
  order, and the song's strip lists the song's: an on/off, a click to open the plugin's
  window, a drag to reorder, a menu to remove. The track's header opens its instrument's
  window. Each gesture is the command of R2 Q5 or R4 Q16. Survey: an instrument slot and an
  insert chain per track [LG8] [CU16] [AB1].

## Round 6 (asked and answered 2026-12-18)

In the automation session the user agreed to a **Device tab** in `daw_gui`'s bottom pane:
the selected track's chain drawn left to right, where a right-click on a control adds its
lane, with plugin instruments and effects joining the same chain (automation's draft
ticket 23, not yet on `main`). That replaces N26, so where plugins live in the window was
asked again. **Accepted** ("Yes to both").

21. [GUI app] Where a track's plugins live: in the Device tab, which draws the chain as
    instrument, effects in order, then fader. Adding from the plugin list, on/off, a drag to
    reorder and removing all happen there, each gesture the command of R2 Q5 or R4 Q16. The
    mixer strip keeps only a short list of its effects' names, so every track's effects can
    be seen while mixing; a click on a name opens the Device tab at that effect. The song's
    effects work the same way from the song's strip. Survey: Ableton draws the chain at the
    bottom and its mixer pages describe no list on the strips; Bitwig draws the same kind
    of chain and also lists each track's devices in its mixer (survey section N).
22. [GUI app] What a plugin shows in the Device tab, since it may have 1,800 params: its
    name, on/off and a button that opens its plugin window; the params the project already
    uses (a lane, a modulator or a set value) and the last one touched, each with a
    right-click to add a lane; and a button for the generic window of every param (R3 Q14),
    which stays because the graph editor has no Device tab.

*Naming, for ticket 23:* the glossary's **Plugin** entry avoids *device* because it is
Modular's word for the sound card. The tab's name is the user's choice from the
automation session and is kept here; ticket 23 settles the word.

## Shared understanding (confirmed 2026-12-16, round 6 added 2026-12-18)

**The claim.** Modular hosts VST3 instruments and effects as nodes; a DAW user plays,
automates, saves, reopens and bounces them; and the kernel learns nothing about plugins.
It follows automation and comes before sends and buses. Windows only.

**In it**

- *Tracks:* a plugin as a track's instrument, an ordered effect chain per track before its
  fader, and one for the song (R1 Q1, Q2; R2 Q4).
- *Windows:* each plugin's own interface in a floating window, or a generic window of
  sliders; a knob drag there is one undo step (R1 Q3; R2 Q9; R3 Q14).
- *Device tab:* in `daw_gui`, a track's or the song's chain left to right, where plugins
  are added, switched, reordered and removed; a plugin there shows the params the project
  uses and the last one touched; the mixer strip lists its effects' names (R6 Q21, Q22).
- *Params:* every automatable param can take a lane, a modulator or `set` (R2 Q3).
- *Sound:* every path lined up whatever a plugin delays; a running engine while stopped, so
  keys and tails sound; bounces of the song or a range, offline, with tails (R1 Q4, Q7, Q13;
  R2 Q8, Q12; R3 Q13).
- *Projects:* a plugin is named, never linked by path; a missing one plays silence and keeps
  its state; Save writes a readable description of each sound (ADR-0013; R4 Q19a).
- *Finding and presets:* scanning in a helper process; `.vstpreset` files (R2 Q6, Q11).
- *Both apps:* the DAW by commands and in its window, and the graph editor (R4 Q16, Q17).
- *Kernel:* three media-free changes: delays added at compile, a tail length beside the
  latency, and an "offline" field in `PrepareInfo`.

**Not in it:** CLAP and Audio Unit; a Mac build; running plugins in a separate process;
side-chains, extra outputs and MIDI from plugins; MIDI-effect plugins; low-latency
monitoring; the shared copy with audio and the format swap (a claim of their own, after
audio tracks, R5 Q20).

**Known limits:** a plugin that crashes takes the app with it; a plugin's sound may differ
with the block cut or its own randomness; plugin windows freeze during slow commands.

## Written into the accepted records

On the user's word of 2026-12-18, once automation ticket 16 had merged (PR 118), this
planning branch writes:

- `docs/project-foundations.md`: the second block-size exception (R2 Q1).
- `docs/roadmap.md`: this claim after automation, milestone (b)'s new wording (R1 Q11),
  the R1 Q4 notes for recording, and R5 Q20's claim after audio tracks. The roadmap has no
  recording entry of its own, so the notes sit in the tail, where recording waits.

Still to come: `.scratch/plugin-hosting/research.md` on PR 57's branch comes over with
the port.
