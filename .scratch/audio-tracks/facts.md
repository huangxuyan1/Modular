# Audio tracks and recording: what Modular has today

Type: research (facts for the audio-tracks grilling)
Date: 2026-12-18

What exists on `main` (at `ab4d9b3`, automation 19) and on draft PR 119's branch
(`planning/plugin-hosting`) that an audio-tracks-and-recording claim builds on or runs
into. Facts only, each with the file that says so. Nothing here is decided. The survey of
eight DAWs is [research.md](research.md); the questions are [questions.md](questions.md).

## 1. The claim and the milestone

- **The roadmap entry.** "Audio tracks and recording" sits in the tail, unsized, after
  plugin hosting (`docs/roadmap.md`, "Tail — ordered, unsized", last paragraphs). PR 119's
  branch orders it: automation, plugin hosting, then audio tracks and recording, sends and
  buses, the callback-driven backend; "surviving missing plugins" follows audio tracks.
- **The milestone's task** asks for "one audio track" in a recorded 1–2 minute song, and
  lists recording, multitrack arrangement of MIDI *and audio* clips, loop playback,
  offline bounce and undo; it leaves out punch-in, freeze, comping and time-stretching
  (`docs/roadmap.md`, "First-users milestone"). Its scale bar: 16 tracks, 8 plugin
  instances, 5 minutes at 48 kHz with a 256-sample buffer, edits heard within a few blocks.
- **Two notes for recording** are written into the roadmap's tail by PR 119
  (`docs/roadmap.md` on that branch): low-latency monitoring, which drops delay
  compensation for a track being played live, waits for recording; a plugin whose latency
  changes while playing is realigned at the next recompile.
- **The surviving-missing-plugins claim needs this one.** It writes "a shared copy of the
  project with each plugin track's audio beside it, which a missing plugin plays instead
  of silence, so it needs the audio tracks' file player" (`docs/roadmap.md` on PR 119;
  `.scratch/plugin-hosting/grilling.md` R5 Q19 (b) and Q20 there).
- **The metronome is out of every claim so far.** The automation spec lists "a metronome,
  and anything else that follows bars" as out (`.scratch/automation/spec.md`, Out of
  Scope); the walking skeleton and the DAW GUI spec did the same
  (`.scratch/walking-skeleton/spec.md`, `.scratch/daw-gui/spec.md`). ADR-0006 notes that a
  metronome would read the timer's list of time signatures
  (`docs/adr/0006-the-transport-is-a-timer-node-on-a-beat-timeline.md`). Nothing counts in.

## 2. The graph editor's WAV takes

The only recording Modular has. It is the graph editor's, not the DAW's.

- **`WavRecorderNode`** (`nodes/include/modular/nodes/WavRecorderNode.h`,
  `nodes/src/WavRecorderNode.cpp`): one audio input of 1–64 channels and two event inputs,
  `start` and `stop`. Start includes its sample, Stop excludes its sample and wins a tie;
  a Start while capturing and a Stop while idle are ignored (`docs/graph-editor.md`,
  "Recording takes").
- **Capture is in memory.** The node appends samples to a `std::vector<float>` while
  recording and writes the WAV after Stop on the processing worker, which "can delay graph
  processing"; the doc says it is not a disk-streaming recorder and gives no low-latency
  guarantee (`docs/graph-editor.md`, "Recording takes").
- **Files.** A completed take becomes `prefix-1.wav`, then the next unused number, in the
  node's output directory. It is written to a temporary owned subfolder and published by a
  rename that refuses to replace an existing path. Interleaved 16-bit PCM at the graph's
  rate; samples past full scale saturate and NaN becomes silence
  (`nodes/include/modular/nodes/WavFile.h`, `writeWav16`).
- **Failure.** A failed write keeps the take in memory and blocks new capture until
  **Retry** (next unused name) or **Discard**; these are runtime controls, not authored
  edits.
- **What is saved.** `modular.wav-recorder/1` stores the channel count, the output
  directory and the prefix as typed; captures and failed takes are transient
  (`docs/graph-persistence.md`, "Recorder settings"). The directory is relative to the
  app's working directory, not to the saved graph (`docs/graph-editor.md`), so a saved
  recorder may hold an absolute path. That predates ADR-0007 and is the one place a path
  outside the link rule is saved.
- **Glossary.** CONTEXT.md defines **Take** as "the audio collected by the current WAV
  recorder between an accepted Start and Stop", each saved as its own WAV file
  (`CONTEXT.md`, **Take**). Every surveyed DAW uses "take" for one recording pass; the two
  meanings are compatible but the entry names the graph editor's recorder.
- **Tests** read real WAV headers and PCM at odd trigger frames across block sizes
  (`tests/WavTestFiles.h` has a test-only reader); `docs/graph-editor.md`, Verification.

## 3. Audio ports and their subtype

- A port type is `domain`, an opaque `sub` and, for audio, `channels`; connect is exact
  equality over all three. `PortType::audio(N)` takes an optional subtype, default 0,
  "unspecified audio", which is a concrete type, not a wildcard (ADR-0003,
  `.scratch/audio-subtype/spec.md`).
- No audio subtype id is defined anywhere: "the first surround node defines its layout ids
  and the first spectral node defines its own" (`.scratch/roadmap/map.md`, Node library
  growth). Every DAW port today is plain mono or stereo audio.
- A track has exactly one stereo audio output (`docs/daw.md`, "The project's shape";
  rule 1 in "Rules and problems"). The mix node and the main output are stereo.
- A recording input that is mono into a stereo track needs a node that maps 1 channel to 2
  (pan or copy); widths must match to connect.

## 4. Sound devices, input and the realtime probe

- **Output only.** `AudioOutputNode` plays through the Windows SDK's WinMM `waveOut`,
  PCM16, eight queued buffers, about 85 ms at 48 kHz and 512 frames; "Device selection,
  hot-plug recovery, input recording, ASIO, and multiple-device synchronization are not
  implemented" (`docs/node-io.md`, AudioOutputNode). There is no input node of any kind,
  and nothing measures or compensates the device's latency.
- **The DAW's Play** keeps the device out of the project graph: each block of the project's
  Engine is copied from the `MainOutputNode` into a private graph that holds the output
  node; the project gains no device node (`docs/daw.md`, Play). 48,000 Hz in 512-frame
  blocks (`apps/daw/Playback.h`, `kPlayRate`); the playhead shown is the beat the device
  plays now, "the beat the play loop has made, less the blocks the device still queues".
  Stop drops the queue with `waveOutReset` (`docs/daw.md`, The sound device).
- **`MainOutputNode`** holds no device: whatever runs the Engine reads each block from it
  after `process()` (`docs/node-io.md`, MainOutputNode). Nothing mirrors it on the input
  side.
- **The foundations' rule:** "A hardware boundary node marshals device data; device-ness is
  not part of a port type" (`docs/project-foundations.md`, Kernel contract).
- **Map ticket 08, the realtime callback probe**
  (`.scratch/roadmap/issues/08-realtime-callback-probe.md`): the shipped Engine, driven from a WASAPI shared-mode, event-driven callback (48 kHz,
  10 ms period, 22 ms buffer), at up to 438 distinct block sizes, stayed bit-identical to
  the offline render; the slowest callback used 1.3 % of its period; 0 underruns in 4,856
  callbacks. It drove output only: no capture, no duplex, no exclusive mode. Its recompile
  findings led to ADR-0011, which the DAW now follows between blocks of its buffered loop;
  "a lock-free swap under a callback is a later claim on the same contract"
  (`.scratch/roadmap/map.md`, ticket 10).
- **The backend claim.** "The callback-driven backend that the milestone's latency bar
  needs" is its own tail entry, after sends and buses (`docs/roadmap.md`). The automation
  spec also lists it as out (`.scratch/automation/spec.md`). The map names "full realtime
  device IO with JUCE" among unspecified candidates; JUCE, if used, is an implementation
  dependency (`docs/project-foundations.md`).

## 5. How a clip plays on the timeline

- **The timer and anchors** (ADR-0006, `docs/node-io.md` "TimerNode and ClipNode"). One
  transport wire per track carries `TransportAnchor` events: `PlayFrom`, `Tempo`, `Stop`,
  `Place`, each "at this frame the timeline is at beat B and moves at tempo T". A follower
  computes `frame = F + round((b − B) × frames per beat)` from the last anchor; nothing is
  accumulated per block, so timing does not depend on block size.
- **The anchor's size.** `TransportAnchor` is a one-byte kind and two doubles, 24 of the
  event's 32 inline bytes (`nodes/include/modular/nodes/Payloads.h`, `struct
  TransportAnchor`; `kernel/include/modular/Buffers.h`, `kInlineBytes = 32`). Eight bytes
  are free.
- **The tempo lane** is played by the loop node as tempo steps, each an ordinary `Tempo`
  anchor, about a millisecond apart on a curve (`docs/daw.md`, The tempo lane; ADR-0012).
  A follower knows only the last anchor's tempo, not the tempo map; a MIDI clip needs no
  more, because its content is in beats.
- **Everything saved is in beats.** ADR-0006: "Nothing saved holds a bar number or a time
  in seconds" (`docs/adr/0006-the-transport-is-a-timer-node-on-a-beat-timeline.md`, under
  the opening diagram). The user rejected a seconds timeline because a clip at bar 9 must
  start 15 s in at 128 bpm and 30 s in at 64 bpm.
- **`ClipNode`** (`nodes/include/modular/nodes/TimelineNodes.h`; `docs/node-io.md`
  ClipNode) plays a *clip window*: from `offset()` into its content, for `length()`, placed
  at `start()`, all in beats. Trimming moves an edge and keeps every message; `clip split`
  is a copy and two trims; a copy shares nothing with its source; clips on one track may
  overlap (`docs/daw.md`, The project's shape; `CONTEXT.md`, **Clip window**). A seek or a
  loop's wrap sends `PlayFrom`; the clip releases held notes and chases controllers.
- **A clip is MIDI only.** The DAW finds clips by type, `typeid(node) == typeid(ClipNode)`
  (`apps/daw/Rules.cpp`, rule 4), and every track is built by `makeTrack(project, name,
  instrument)` with an instrument supernode that must have one MIDI input and one audio
  output (`apps/daw/Project.h`; `docs/daw.md` rules 1 and 2). A track's clips feed an
  `EventMergeNode`, then the instrument, then the mixer strip (volume gain, pan, gate,
  meter). There is no track without an instrument.
- **Commands** are `clip import` (a MIDI file), `clip new`, `move`, `copy`, `split`,
  `trim`, `remove`, `rename` (`docs/daw.md`, the command table). In `daw_gui` a MIDI file
  dropped on a track becomes `clip import`; edges drag to `clip trim`
  (`docs/daw-gui.md`, The arrangement's gestures).
- **Nothing reads an audio file.** `WavFile.h` is "a minimal 16-bit PCM WAV writer … not a
  general audio-file library and not intended to become one"; the only WAV reader is the
  test helper `tests/WavTestFiles.h`. No node plays sampled audio from a file except the
  soundfont node, which reads 16-bit samples from an `.sf2` and interpolates linearly
  (`nodes/src/SoundFont.cpp`, `nodes/src/SoundFontNode.cpp`). There is no resampler, no
  fade, no file decoder for FLAC, MP3 or AIFF.

## 6. What Save/Open stores

- **`MODULAR_GRAPH 3`** (`docs/graph-persistence.md`): a text container with a graph part
  (every node with its codec kind, settings text, stored bytes as hex, ports, wires; nested
  supernodes) and an app part (annotations). Every version caps a file at 256 MiB. Open
  reads versions 1–3; the rule since the audio subtype is "versioned, with older versions
  still opening" (`docs/roadmap.md`, the subtype claim).
- **ADR-0007: source material is linked, authored data is stored.** "A node that plays
  source material, such as a soundfont today and recorded audio later, saves a linked file:
  a path relative to the project file." It states "audio will be linked when audio clips
  arrive" (`docs/adr/0007-source-material-is-linked-and-authored-data-is-stored.md`).
- **What a link holds:** a relative path with forward slashes; an absolute path is never
  written, because it would carry a user name and break when the folder moves; "Where no
  relative path exists, Save refuses and names the file" (e.g. a file on another Windows
  drive): `save: no relative path to linked file <file>` (`docs/graph-persistence.md`,
  Linked soundfont representation).
- **A missing file:** the project opens, the node plays silence and raises a node warning
  (ADR-0008), Save writes the link back unchanged, and returning the file repairs the
  project. Open reads each linked file once, not at every Play.
- **The loader.** A link codec is built with `LinkedFiles`: the folder of the graph file
  and a loader, "the bytes for this relative path, or nothing". It names no soundfont, "so
  another link codec can take the same value"; a test serves bytes from memory and a web
  client can fetch (`docs/graph-persistence.md`). Today the loader returns the whole file
  as bytes.
- **Not designed** (ADR-0007, Consequences; `docs/graph-persistence.md`, end of Linked
  soundfont representation): collecting linked files into the project folder, searching for
  a file that moved, noticing that a file's contents changed, and sharing one loaded copy
  between nodes in memory.
- **The DAW's project file** (`docs/daw.md`, Save, Open and linked files) is that container;
  three tracks on one soundfont name it three times. Unsaved changes are found by comparing
  a snapshot "as a save would hold it". An untitled project has no folder, so a relative
  path cannot be computed before the first save (inferred from the link rule; the DAW has
  no linked file before `track add`, which takes the file path as typed).

## 7. Milestone (b) and audio files outside the project file

- **The wording.** `main` says "(b) the DAW stores nothing that isn't derivable from the
  authored graph". PR 119 rewrites it, from the plugin grilling's R1 Q11 and ADR-0013:
  "(b) the DAW stores nothing outside the authored graph, and every view is derived from
  it". The falsifier, on both: "any DAW feature that … needed out-of-band storage".
- **How linked audio fits.** By ADR-0007 a recorded or imported audio file is source
  material: the graph holds its link (a node setting), the file holds the samples. The file
  is not DAW state kept beside the graph: no view reads it to learn the project's shape,
  and deleting it changes what is heard, not what the project is. So linked media does
  not falsify (b) under either wording, as linked soundfonts do not today. *(This reading
  is the survey's; the user has not ruled on audio.)*
- **Where it could falsify (b).** Each of these would be out-of-band storage if the DAW
  kept it and read it back as truth:
  - a media pool or file list saved beside the graph, rather than derived from the links
    the nodes hold;
  - take metadata (which takes belong to which pass, which is chosen) kept anywhere but in
    nodes and annotations;
  - waveform overviews or peak files *read as truth*. Kept as a cache that is rebuilt from
    the audio and never saved with the project, they are allowed: map ticket 06 allows "a
    cache rebuilt on every change" (`.scratch/roadmap/map.md`, ticket 06);
  - a record offset or device latency stored in the project. These belong to the machine,
    as the sound device's setting today belongs to the session (`docs/daw.md`, The sound
    device), unless a recorded clip's alignment is written into its own window.
- **What "every view is derived" asks of audio:** the arrangement's waveform, the clip's
  length on the timeline and any missing-file mark must come from the nodes and the linked
  files, so the save-reopen-compare test (`docs/roadmap.md`, milestone half (b)) can cover
  them. A file that is missing yields a view that says so, from the node warning.
- **The replay claim.** The DAW window's claim is that its console log, replayed by
  `daw_cli --script`, gives the same project and bounce (ADR-0009). A recording cannot be
  replayed from text: the log can hold only the command that adds the recorded file, so a
  replay needs that file on disk. Nothing has met this yet.

## 8. A received project: what the user's pain point means for media

The user's own pain point (PR 119's grilling, R5 Q19–Q20): a project someone else made must
play and stay editable on the receiver's machine, with no step the sender had to remember.
For audio files that means:

- **Every file the project links must travel with it.** ADR-0007 already refuses a link
  with no relative path, so a project can never point at another drive. It does not yet
  stop a project from pointing *outside its folder* (`../shared/take.wav`), which a sender
  zipping the project folder would leave behind. Only copy-on-import, recording into the
  project folder, or a collect step closes that.
- **The receiver must be able to tell a missing file from a wrong one.** Today a link is a
  path only; a different file with the same name plays as if it were the right one.
  Storing the file's frame count, rate, channels and a content hash in the link would let
  Open warn instead.
- **Missing must stay editable.** ADR-0007 keeps a missing file's link and settings, so the
  clip can still be moved, trimmed and deleted, and the file put back later. A clip whose
  length is in the file's frames needs that length saved in the clip, or a missing file
  leaves the clip with no length to draw or edit.
- **Format and rate.** A receiver at another sample rate, or without a decoder the sender
  had (MP3, FLAC), still has to hear it. Files stored in one plain format at the project's
  rate remove both risks.
- **The plugin tracks' audio** (the later claim) is the same mechanism: a rendered file
  linked beside the project and played by the audio file player.

## 9. Gaps, as a list

What an audio-tracks-and-recording claim has to add, from the facts above:

| gap | where it would land |
|---|---|
| A node that plays a linked audio file in a clip window, following the transport | `nodes/` |
| An audio file reader (WAV at least) and a writer above 16-bit | `nodes/` |
| Sample-rate conversion, at import or while playing | `nodes/` or the app |
| Fades, clip gain | in the clip node or small nodes beside it |
| A track with no instrument, and the rules that accept it | `apps/daw/` |
| An input from the sound card, in the project graph or the app | device code, `apps/daw/` |
| A capture path that writes takes to the project folder without stalling the block loop | `nodes/` or the app |
| Arming, monitoring and input choice as commands | `apps/daw/` |
| Record-latency measurement or setting, and alignment of recorded takes | the app |
| A metronome and a count-in | `nodes/` and `apps/daw/` |
| Collecting, finding and checking linked files | `workspace/` link codecs, `apps/daw/` |
| The window: waveforms, record buttons, input meters | `apps/daw_gui/` |
| A link codec for audio, and its versioned settings | `nodes/`, `docs/graph-persistence.md` |

## 10. Facts that the survey's common patterns run into

- **ADR-0006's "nothing saved holds … a time in seconds"** meets every DAW's unwarped audio
  clip, whose length is the file's length in time, not in beats (research.md, section 1b).
  An offset into a file is a position in source material rather than on the timeline, so it
  may not be what ADR-0006 meant; the ADR does not say.
- **A follower knows only the last anchor's tempo.** An audio clip entered by a seek in the
  middle of a tempo ramp needs the time in seconds between its start beat and the seek beat.
  The anchor's free 8 bytes could carry it (section 5).
- **Linked files are read whole at Open** (ADR-0007). At the milestone's scale a whole
  song's audio in memory is large: 16 stereo tracks × 5 minutes × 48 kHz as 32-bit floats is
  about 1.8 GB, or about 0.9 GB as 16-bit (arithmetic, not measured).
- **The DAW runs at 48 kHz only** (`kPlayRate`, `kBounceRate`); no project rate exists.
- **The device is session state, not project state** (`docs/daw.md`, The sound device),
  which is where input choice and record offset would also sit if the pattern holds.
