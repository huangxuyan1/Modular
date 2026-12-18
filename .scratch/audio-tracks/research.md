# Audio tracks, clips, recording and project media in eight DAWs

Type: research (survey for the audio-tracks-and-recording grilling)
Date: 2026-12-18

Facts only, from the vendors' own manuals, help centres and release notes, summarized in
our words. Nothing here is a recommendation for Modular; the questions that draw on it
are [questions.md](questions.md), and what Modular has today is [facts.md](facts.md).
Read: Ableton Live 12, Bitwig Studio (5.3 guide with the 6.x release notes), Logic Pro
13.0, Cubase Pro 16.0, REAPER 7.86, FL Studio 2026, Pro Tools 2026.11 (largely through
older official guides) and Fender Studio Pro 8.2, which is Studio One renamed.

**In short.** Every DAW treats a clip as a window onto an untouched file and can keep a
clip's start on its beat while its unstretched audio plays at its own speed; three also
offer clock-time tracks, and Pro Tools makes them its default for audio. Fades,
crossfades and clip gain are clip properties computed while playing. Recording is arm,
input and an automatic monitoring mode; loop recording makes takes; a user offset,
beside the driver's reported latency, moves recordings into place. Files live in a
project folder, a collect step gathers outside files, and a missing file leaves the
project open with its clips offline. They part ways on what a file at another sample
rate does (resampled while playing, or converted), whether import copies files, whether
overlapping clips mix, and whether loop passes share one file. No DAW documents a content
hash for a linked file; only Pro Tools matches files by an id as well as a name.

**How this was read.** Eight research agents each read one DAW's pages on 2026-12-18.
Their notes cite every point; this file condenses them. Access limits, each noted again
where it matters:

- Apple's Logic guide pages put the article after about 2 MB of navigation, so they were
  fetched whole and their text extracted.
- help.ableton.com and PreSonus's help centre refused direct fetches; their articles
  were read through the help centres' public article API.
- The REAPER User Guide is one 4.7 MB HTML page, read by section.
- Pro Tools' full Reference Guide is a PDF beyond the fetch limit and Avid's HTML help
  refused fetches, so its section rests on Avid's smaller What's New guides, Read Mes,
  Knowledge Base articles and the 2011 guides, each tag naming its version.

Tags such as `[AL-files 5.6]` are cited inline and listed with their URLs under
[Sources](#sources). "(inferred)" marks an agent's inference; "secondary" marks a
non-vendor source, used only where no vendor page covered a point.

## 1. Ableton Live 12

Live 12, from the Reference Manual (which names no point release), the release notes up
to 12.4.17 (2026-12-10) and help-center articles, each scoped in the source list. Its word
is **clip**: an audio clip holds no audio; it refers to a sample file and says which part
to play and how, computed while playing `[AL-concepts 3.9]`. The Max for Live API gives a
clip a file path, a length in samples, start and end markers and warp markers `[AL-lom]`.

**Clips.**

- Clips snap to the grid (adaptive or fixed), other clips' edges, locators and
  time-signature changes; a modifier bypasses snap `[AL-arr 6.7, 6.10]`. Start and end
  markers set the region that plays `[AL-clip 9.2.1]`. Split is seamless and
  sample-accurate `[AL-arr 6.12]` `[AL-fact 40.2.10]`.
- **A track plays one clip at a time** `[AL-concepts 3.7]`.
- **Fades** on Arrangement clips: fade-in and fade-out with a curve handle; dragging a fade
  over a neighbour's edge, or Create Crossfade, makes a crossfade; fades belong to the clip
  `[AL-arr 6.8]`. **"Create Fades on Clip Edges"** adds fades of up to 4 ms at clip edges
  and 4 ms crossfades between adjacent clips `[AL-arr 6.8]` `[AL-fact 40.3.8]`.
- **Gain**: one slider per clip in dB; a clip-gain envelope can only reduce from it
  `[AL-clip 9.4.7]` `[AL-env 28.3]`.
- **Looping**: a loop switch with position and length, **only with Warp on**, so unwarped
  audio cannot loop `[AL-clip 9.9]`.
- Crop, Reverse and Consolidate write new files under `Samples/Processed/`
  `[AL-clip 9.11]` `[AL-arr 6.13]`. RAM mode holds a clip in memory instead of streaming
  it from disk `[AL-clip 9.4.7]`.

**Time base.**

- An Arrangement clip's position is kept in beats `[AL-lom]`. The time base is per clip,
  through **Warp**: on, the clip follows the tempo, stretched; off, it plays at its own
  speed whatever the tempo `[AL-clip 9.4.1]` `[AL-warp 10.2]`. An unwarped clip's region is
  shown in minutes and seconds, and in the API its loop points are seconds from the first
  sample `[AL-clip 9.2.1]` `[AL-lom]`. A forum user reports an unwarped clip keeping its bar
  while the tempo drops (secondary) `[AL-forum-tempo]`.
- Long samples are warped automatically by default `[AL-warp 10.2.1]`.
- **Sample rate.** Live runs at the rate set in Audio settings `[AL-hc-sr]`. A file at
  another rate is **resampled in real time** as it plays, which is not bit-transparent;
  the Hi-Q switch improves it, and Ableton recommends converting files before import
  `[AL-fact 40.2.2, 40.3.2]` `[AL-clip 9.4.6]`. Whether a Set stores its own rate is not
  stated.

**Import.**

- WAV, AIFF, AIFF-C, FLAC and Ogg Vorbis directly; MP3 and M4A (macOS) decoded into a
  Decoding Cache; 8 to 24 bits and 32-bit float WAV, up to 192 kHz `[AL-files 5.1]`
  `[AL-hc-formats]`. Opus and files with more than two channels are refused
  `[AL-hc-formats]`. A mono source is copied to both channels `[AL-io 18.2.1]`.
- **Import references the file where it is**; Save stores references; Collect All and
  Save copies files in `[AL-hc-manage]` `[AL-hc-collect]`. A first import runs an analysis
  before the file plays `[AL-warp 10.2.2]`.

**Recording.**

- Arm per track, exclusive by default `[AL-rec 20.2]`. Inputs: Ext. In and a channel, mono
  or stereo pairs as Audio settings define; a track can also record another track or the
  main output `[AL-io 18.2, 18.4]`. A mono input records a mono file `[AL-io 18.2.1]`.
- Monitoring **Auto, In or Off**; Auto monitors while armed and not playing clips
  `[AL-io 18.1]`. **Reduced Latency When Monitoring** drops delay compensation on
  monitored tracks `[AL-fx 24.3]`.
- Count-in beside the metronome; the metronome can sound only while recording
  `[AL-rec 20.6, 20.4.1]`.
- **Loop recording** keeps every pass in one long sample, with the loop on the last pass;
  undo unrolls the passes. With take lanes (Live 12), each pass over existing material
  gets a lane and the newest is copied to the main lane `[AL-rec 20.3.1]` `[AL-comp 22.3]`.
- File type and bit depth are settings; the manual advises at least the converter's depth,
  and 32-bit for internal sources `[AL-rec 20.7]` `[AL-fact 40.2.5]`. Recordings go to
  `Samples/Recorded`; **before the first save they sit in a Temporary Folder** and saving
  copies them into the Project `[AL-rec 20.8]` `[AL-hc-storage]`.

**Alignment.** The interface reports its latency and Live shifts recordings by it;
**Driver Error Compensation** corrects a wrong report, positive or negative, measured with a
built-in lesson `[AL-hc-dec]`. With monitoring off, the take moves earlier by reported
latency plus that correction; with monitoring on, the per-track **Keep Monitoring
Latency** option, on by default, places the take as the performer heard it through Live
`[AL-hc-latency]` `[AL-mixer 19.6.2]`. Ableton advises against recording with Reduced
Latency on `[AL-hc-sync]`.

**Files and the project.**

- Saving a new Set creates a **Project folder** with the `.als`, a Project Info marker, a
  Backup folder and `Samples` (`Recorded`, `Collected`, `Processed/…`) `[AL-files 5.5.1]`
  `[AL-hc-collect]`.
- **Collect All and Save** copies every outside file into `Samples/Collected`; plug-ins are
  never copied `[AL-files 5.7]`. **Create Pack** archives a Project folder `[AL-files 5.9]`.
- **Missing file**: a warning, and its clips show **Offline and play silence**. A file
  dropped on the missing entry relinks every clip using it, and Live does not check that
  it is the original. Automatic search looks in a folder, the Project or the Library
  `[AL-files 5.6, 5.4.6]`.
- Manage Project lists unused files for deletion `[AL-files 5.8]`.
- The Set refers to audio and never holds it `[AL-hc-manage]`. An **`.asd`** analysis file
  beside each sample holds warp analysis and waveform data; with analysis files off, a
  sample is re-analysed at each load `[AL-files 5.1.2]`. Path form and what automatic
  search matches on are not stated.

**Outside the milestone.** Six warp modes `[AL-warp 10.3]`; punch-in and out at the
loop's ends `[AL-rec 20.3.1]`; comping from take lanes into the main lane, with 4 ms
crossfades at joins `[AL-comp 22.6]`.

## 2. Bitwig Studio

The online guide is the 5.3 edition; the 6.0 (2026-03-11) and 6.1 (2026-08-26) release
notes say it is being reworked, and the 6.2 public beta (2026-12-08) adds more. Changes
since 5.3 come from release notes. Two levels: a **clip** placed on a track holds one or
more **audio events**; events never sound past the clip's edges `[BW-events]`.

**Clips.**

- Snap to grid, to the grid with a clip's offset kept, or to other clips' edges; Shift
  inverts snapping; since 6.0 edges also snap to onsets `[BW-clips]` `[BW-rn6.0]`.
- Trimmed audio is kept and can be revealed; Consolidate discards it `[BW-clips]`. The
  clip Inspector has Time, Length and **Offset**, which slides the content inside a fixed
  window `[BW-clipinsp]`.
- **Fades**: a length in musical time, linear or S-curve, and a level at the midpoint; a
  **pre-fade** fades in material from before the clip's start `[BW-clipinsp]`
  `[BW-rn3.3]`. A crossfade is a fade-out plus a fade-in over overlapping clips that have
  hidden material `[BW-clips]`. Auto-Fade and Auto-Crossfade add short anti-click fades;
  a setting adds fades at cuts; 6.0 adds short fades when the transport stops
  `[BW-clipfn]` `[BW-eventfn]` `[BW-rn6.0]`. No default length is stated.
- **Gain**: a handle on the clip or event (4.0), and a point-based **gain expression**
  in dB acting on the source before the track's devices; Normalize adds a gain point
  rather than changing the file `[BW-events]` `[BW-clipfn]`.
- **Looping**: drag the clip's corner to repeat it; the Inspector has a loop switch,
  start and length. With loop off nothing sounds past the content `[BW-clipinsp]`.

**Time base.**

- Positions are bars, beats and ticks; clip time, offset, loop and fade lengths are in
  beat notation `[BW-timing]` `[BW-clipinsp]`. No per-track or per-clip linear time base
  was found; the choice is each event's stretch **mode** `[BW-eventinsp]`.
- **Raw** plays a file at its own speed whatever the tempo. A raw event's end is kept in
  beats, and a separate **Play Stop** point is kept in clock time, which tempo changes do
  not move; the event never plays past it `[BW-rn2.2]` `[BW-eventinsp]`. So a raw event's
  start stays on its bar and its audio keeps its speed (the agent's inference).
- Import's default speed is a Behavior setting: sync to project tempo, original speed
  that still follows later tempo changes, or original speed raw `[BW-dash]`.
- **Sample rate.** One engine rate, set in Dashboard > Audio; no project-level rate was
  found `[BW-dash]` `[BW-projpanel]`. How a file at another rate is played is not stated.

**Import.**

- WAV, AIFF, MP3, FLAC, OGG, Opus "and more" `[BW-browsers]`; 8-bit to 64-bit float WAV
  `[BW-rn4.3]`. Until 6.2, MP3, Ogg and Opus were converted to 16-bit WAV on import,
  which clipped peaks; 6.2 plays them directly `[BW-rn6.2b]`.
- Import analyses onsets and tempo; tempo is read from the file name, ACID chunks and
  other metadata `[BW-events]` `[BW-rn5.2]`.
- No page says imports are copied: the Project Panel marks files outside the project
  folder as external, so they are referenced in place (inferred) `[BW-projpanel]`.

**Recording.**

- Record Arm per track; selected tracks can auto-arm `[BW-arrview]` `[BW-dash]`. The
  input chooser lists device inputs (mono paths or stereo pairs) and other tracks'
  outputs `[BW-rec]` `[BW-dash]`.
- Monitoring is **Off, Auto or On**, Auto by default `[BW-rec]`. No low-latency mode was
  found.
- Pre-roll with or without the metronome; no separate count-in is described
  `[BW-transport]`.
- **Loop recording** in the Arranger adds each pass as a **comping take** in the clip and
  plays the newest; recording over a looping clip replaces it `[BW-rec]`. 6.0's Arranger
  Overdub adds new takes to existing clips `[BW-rn6.0]`. Whether takes share a file is
  not stated.
- The bit depth for recording, including 32-bit float, is a setting since 5.0
  `[BW-rn5.0]`. Recordings go to the project folder's `recordings` subfolder
  `[BW-projects]`. The file format and naming are not stated.

**Alignment.** A **Recording Offset** (1.1) corrects a wrongly reported round trip;
positive values mean earlier `[BW-rn1.1]` `[BW-rn2.2]`. Driver-reported latency is
subtracted automatically (inferred from a 4.3.2 note) `[BW-rn4.3.4]`; forum users
describe a recording latency compensation switch and an offset in samples
`[BW-kvr-rlc]`. Delay compensation runs throughout; deactivating a track removes its
latency `[BW-rn5.2]` `[BW-tracks]`.

**Files and the project.**

- A saved project is a folder with `samples`, `plugin-states`, `recordings`,
  `master-recordings` and `bounce` subfolders and auto-backups `[BW-projects]`
  `[BW-rn6.0]`.
- The Project Panel's Files tab lists every audio file, marked inside, **external**
  (yellow) or **missing** (red). **Collect and Save** moves external files in. Missing
  files can be searched for in a chosen folder, all at once, or replaced; **Delete
  Unused** cleans the folder `[BW-projpanel]`.
- Projects with missing files open (inferred from fixes); what plays meanwhile is not
  stated `[BW-rn6.2b]`.
- `.bwproject` holds project settings and mappings; its format and path form are not
  documented. Bitwig's open exchange format is DAWproject `[BW-projects]`
  `[BW-dawproj]`. Where waveform caches live is not stated.

**Outside the milestone.** Per-event stretch modes, Quantize Audio `[BW-eventinsp]`;
punch-in and out at the loop's ends (6.0) `[BW-rn6.0]`; comping in take lanes inside the
clip since 4.0 `[BW-events]` `[BW-rn4.0]`.

## 3. Logic Pro

Logic Pro for Mac 13.0, the newest entry in the User Guide's version picker `[LP-guide]`.
Its word is **region**: a region plays part of an audio file, any number of regions can
share one file, and none can be longer than its file `[LP-addfiles]` `[LP-resize]`.

**Clips.**

- Snap values run from Smart and Bar down to ticks (1/3840 beat), SMPTE frames and single
  samples; snapping is absolute or relative to the grid `[LP-snap]` `[LP-move]`. Nudge
  steps run from a tick to 10 ms `[LP-move]`.
- Slip moves the audio inside fixed region edges; Move to Recorded Position puts a region
  back where it was recorded, using the timestamp of files recorded in the project or of
  imported Broadcast Wave files `[LP-move]`.
- **One region at a time per track**: where regions overlap, the later one is heard. Drag
  modes Overlap, No Overlap, X-Fade and Shuffle decide what a drag does `[LP-drag]`.
- Tracks-area edits are non-destructive; only the separate Audio File Editor changes the
  file, keeping a `.dup` backup `[LP-ate]` `[LP-afe]` `[LP-afebak]`.
- **Fades** are region parameters, each with a curve; the fade-out can instead be a
  crossfade (linear, equal power or S-curve) with the next region. In X-Fade drag mode,
  overlapping regions get crossfades automatically, with a default crossfade time set in
  Settings `[LP-fades]` `[LP-editfades]` `[LP-xfade]` `[LP-audedit]`. Automatic anti-click
  fades and the default times are not stated.
- **Gain** is one dB value per region, set in the inspector or with the Gain tool; the
  pages read describe no gain envelope on a region `[LP-regparam]` `[LP-gain]`.
  Normalize Region Gain is non-destructive `[LP-norm]`.
- **Looping**: the Loop tool extends a region into repeats of its trimmed part, or the
  Loop checkbox repeats it up to the next region `[LP-loop]`. Repeat pastes real copies
  `[LP-repeat]`.

**Time base.**

- Positions and lengths show in bars, beats, divisions and ticks `[LP-regparam]`. Region
  positions follow the bars: a tempo change moves placed regions in absolute time, unless
  a region is locked to its SMPTE position `[LP-protect]`.
- With **Flex** off, an audio region plays at its recorded speed; Smart Tempo settings
  decide whether recorded and imported audio follows the project tempo `[LP-regparam]`
  `[LP-stset]` `[LP-stproj]`. An unflexed region's length in bars therefore changes with
  the tempo (the agent's inference).
- **Sample rate.** Setting the project rate sets the device's; a device that cannot run
  at it gets real-time conversion `[LP-sr]`. A file at another rate "may play at the
  wrong pitch" unless converted on import or later; the formats page says Logic can use
  a file's own rate or convert it in real time. The pages disagree `[LP-sr]`
  `[LP-assets]` `[LP-formats]`. Changing the project rate after recording is warned
  against `[LP-audproj]`.

**Import.**

- WAVE, AIFF, Broadcast Wave, CAF, MP3, AAC, Apple Lossless, FLAC, QuickTime audio and
  Apple Loops; 16, 20, 24 and 32 bits; 44.1 to 192 kHz `[LP-formats]`. Compressed files
  are played as they are and can be converted to PCM `[LP-compressed]`.
- Two Assets project settings: **Copy audio files into project** (else they stay where
  they are, and show missing on another computer; the copy is made at Save) and
  **Convert audio file sample rate when importing** `[LP-assets]` `[LP-manage]`. By
  default project assets are saved in the project `[LP-pmo]`.
- Each imported file gets one region spanning the whole file `[LP-addfiles]`. Split
  stereo `.L`/`.R` pairs are joined into one interleaved file `[LP-splitkb]`.

**Recording.**

- Arm with each track's R button; with nothing armed, the focused track records. The
  Input slot picks a device input or a bus, and Channel Mode picks mono, stereo, left,
  right or surround `[LP-recready]` `[LP-strip]` `[LP-inputfmt]`.
- Software monitoring is one global setting; Apple recommends the interface's direct
  monitoring unless effects must be heard `[LP-audgen]` `[LP-before]`. A per-track Input
  Monitoring button always plays the input; **Auto Input Monitoring**, on by default,
  plays it only while actually recording `[LP-inmon]` `[LP-punch]`.
- Audio Devices settings show the round-trip and output latency for the buffer size
  `[LP-devices]`. **Low Latency Monitoring** bypasses plug-ins on live tracks that would
  push latency past a limit of up to 30 ms, and turns off their sends `[LP-pdc]`
  `[LP-latkb]`.
- Count-in of 1–6 bars or in beats, or a pre-roll of up to 60 s; the metronome can click
  in recording, playback or count-in only `[LP-recproj]` `[LP-metro]`.
- Recording over existing audio, set separately for cycle off and on: a **take folder**,
  new tracks (muted), or track alternatives. A cycle recording becomes a take folder from
  the second pass `[LP-recset]` `[LP-takes]`. Whether a pass is its own file is not
  stated.
- AIFF, WAVE (BWF) or CAF; 16-bit, 24-bit or 32-bit float `[LP-recset]`. Recordings go
  inside the project unless a recording path is set `[LP-recproj]`. Names come from the
  track's name (inferred from renaming) `[LP-renametrack]`. Deleting a recorded region
  keeps its file in the project `[LP-delrec]`.
- Flashback Capture keeps up to a minute of input heard during playback without
  recording `[LP-flashback]`.

**Alignment.**

- A **Recording Delay** slider shifts recordings for driver delays; Apple says it is
  normally not needed. Whether the reported latency is subtracted automatically is not
  stated `[LP-devices]`.
- Plug-in delay compensation: Off, audio and instrument tracks, or All (recommended), also
  covering automation and side-chains `[LP-pdc]`. Low Latency Monitoring is the
  documented answer for a track being recorded `[LP-pdc]`.

**Files and the project.**

- Save as a **package** (one file in the Finder) or a **folder** with subfolders for
  audio and other assets `[LP-save]`. **Consolidate** copies external assets into the
  project's Media folder `[LP-consol]`. **Save a Copy As** brings assets along; copying a
  project in the Finder does not bring external ones `[LP-copymove]`.
- **Clean Up** deletes unused and unreferenced audio files and backups, with a list to
  spare files `[LP-cleanup]`. The Project Audio Browser lists every file and region;
  Optimize destructively trims files to what regions use `[LP-pab]` `[LP-addfiles]`.
- **Missing files**: uncopied files show missing on another computer `[LP-assets]`. The
  current dialog is not described; Logic 9's offered Skip, Search (by name on a volume)
  and Locate, and skipped regions showed blank `[LP-lp9]` (old manual, secondary).
- The project stores region parameters; MIDI and plug-in settings always live in it.
  Smart Tempo analysis, the tempo list of recorded files and exported region information
  are written into the audio files themselves `[LP-manage]` `[LP-stedit]`
  `[LP-tempoinfo]` `[LP-regioninfo]`. The path format and peak files are not described.

**Outside the milestone.** Flex Time and Smart Tempo; Quick Punch-In (records from the
start of playback in the background) and Autopunch; take folders with Quick Swipe Comping
`[LP-flex]` `[LP-punch]` `[LP-comp]`.

## 4. Cubase Pro

Cubase Pro 16.0, from the 16.0 edition of the online help; one page from 15.0. Its words:
an **audio file** on disk, an **audio clip** in the Pool that refers to it, an **audio
event** on the timeline that plays a section of the clip, and named **regions** inside a
clip `[CB-clips]` `[CB-events]` `[CB-regions]`.

**Clips.**

- An event plays its clip from its **Offset** for its **Length**; changing them leaves
  the clip alone `[CB-events]`. Snap types are Grid, Grid Relative, Events, Shuffle and
  Cursor; each event has a snap point `[CB-snaptypes]` `[CB-snappt]`. Nudging uses a
  linear time grid of its own `[CB-nudge]`. Sizing can show more or less of the clip, move
  the content with the edge, or time-stretch `[CB-size]` `[CB-sizemove]`.
- **Only one event sounds at a time** on an audio track; where events overlap, the one in
  front sounds `[CB-lanes]`.
- **Fades** are event-based, computed during playback, so two events on one clip can
  fade differently; the dialog offers spline or linear curves, presets and a numeric
  length `[CB-evfades]` `[CB-fadedlg]`. Clip-based fades are offline processing applied
  to every event on the clip `[CB-clipfades]`.
- **Crossfades** are event-based and need overlapping events or clips; the default is
  linear and symmetric `[CB-xfade]`. **Auto fades** of 1–500 ms, globally or per track,
  with equal-gain or equal-power crossfades, are computed in playback and not drawn
  `[CB-autofade]` `[CB-set-autofade]`. Snap to Zero Crossing keeps cuts from clicking
  `[CB-zero]`.
- **Gain** is one event volume offset plus an optional event volume curve, both part of
  the event `[CB-evvol]` `[CB-envelope]`.
- **Looping** inside an event is not documented; Repeat makes real or **shared** copies,
  which are edited together `[CB-repeat]` `[CB-shared]`.

**Time base.**

- Per track: on a **musical** track events sit in bars and beats, and a tempo change
  moves them; on a **linear** track they sit in time and stay `[CB-tb-set]`
  `[CB-timebase]`. On a musical audio track a tempo change moves only the event's start;
  the audio is neither sped up nor stretched `[CB-timebase]`. New tracks take a default
  time base, which can follow the main display `[CB-tb-default]`.
- **Follow Tempo** (formerly Musical Mode), per clip, stretches the audio to the tempo in
  real time `[CB-follow]`.
- **Sample rate.** Cubase imports files at any rate, but a file whose rate differs from
  the project's "plays at the wrong speed and pitch"; no real-time conversion is
  described `[CB-impmedia]`. Import can convert to the project's settings, and the Pool
  can convert later `[CB-impopt]` `[CB-convert]`. The project rate is meant to be set at
  creation; changing it later means converting every file `[CB-v15-setup]`. Cubase sets
  the device to the project's rate where it can `[CB-set-setup]`.

**Import.**

- WAV and Broadcast Wave, AIFF, REX, FLAC, MP2/MP3, AAC, Ogg Vorbis, WMA (Windows) and
  Wave 64; mono or stereo; 8 to 32 bits, 32- and 64-bit float `[CB-impmedia]`
  `[CB-compressed]`. Compressed files other than FLAC are converted to WAV or AIFF on
  import `[CB-import]`.
- The Import Options dialog, or its saved defaults: **Copy File to Project Folder** (else
  the clip refers to the file in place and the Pool marks it External), **Convert to
  Project Settings**, and **Split Channels** into mono files on their own tracks
  `[CB-impopt]` `[CB-set-ev]`.

**Recording.**

- Record-enable per track, no fixed cap on simultaneous tracks; each track picks an input
  bus mapped to hardware ports; its channel configuration sets the recorded file's layout
  `[CB-recenable]` `[CB-inbus]` `[CB-chconf]`.
- Monitoring through Cubase, an external mixer, or ASIO Direct Monitoring `[CB-monitor]`
  `[CB-adm]`. **Monitoring Mode**: Manual, While Record-Enabled, While Record Running, or
  **Tape Machine Style** (on when stopped and recording, off in playback) `[CB-set-rec]`.
  Monitoring through Cubase is delayed by the hardware latency plus added delay
  compensation `[CB-monvia]`. ASIO-Guard keeps armed and monitored tracks on the real-time
  path at the interface's buffer `[CB-kb-asioguard]`.
- Count-in in bars, with its own time-signature choice; click in recording, playback or
  both `[CB-set-metro]`. **Audio Pre-Record** keeps up to 60 s of input `[CB-prerec]`.
- **Audio Record Mode** for overlaps: Keep History, Cycle History + Replace, or Replace.
  In cycle recording each lap is a take; with lanes shown each take is on its own lane
  and only the front one sounds `[CB-recmodes]` `[CB-lanes]`. A forum user says a cycle
  recording is one file with each lap an event into it (secondary) `[CB-fx-cyclefile]`.
- The recorded file's type and bit depth (16, 24, 32, 32- or 64-bit float) come from the
  project settings; float is recommended when recording through effects `[CB-set-setup]`
  `[CB-recfx]`. Files over 4 GB split or become RF64 `[CB-set-rec]`.
- On stop: a file in the Audio folder, a clip in the Pool and an event playing the whole
  clip `[CB-recaudio]`. **Undo** of a recording moves its clips to the Pool's Trash; the
  files stay until the Trash is emptied `[CB-undo]`. After a crash the audio up to the
  crash is normally kept `[CB-crash]`.

**Alignment.** The driver's input and output latency are shown read-only. **Adjust for
Record Latency** compensates plug-in latency in recordings, and **Record Shift** shifts
them by a value whose unit the page does not give `[CB-set-adv]`. **Constrain Delay
Compensation** switches plug-ins to their low-latency mode, or off, on record-enabled and
live tracks, above a threshold `[CB-constrain]` `[CB-set-gen]`.

**Files and the project.**

- One folder per project with Audio, Edits, Images, Track Pictures and Auto Saves
  subfolders; recordings and copied imports go to Audio, and a track can have its own
  record folder `[CB-projfiles]` `[CB-recfolder]`.
- **Prepare Archive** copies external files into the Audio folder; **Back up Project**
  copies the project and its media to a new folder, optionally minimized `[CB-archive]`
  `[CB-backupopt]`. **Remove Unused Media** sends unused clips to the Pool's Trash;
  emptying it deletes files and clears the undo history `[CB-unused]` `[CB-delfiles]`.
- **Missing files**: on open, a **Resolve Missing Files** dialog locates a file by hand,
  points to a folder, or searches by file name; once one is found Cubase maps the rest.
  Close opens the project without them; the Pool marks them `[CB-missing]`
  `[CB-resolve]`. What plays in their place is not stated.
- The `.cpr` holds references to media, never the media `[CB-projfiles]`. The Pool shows
  each clip's rate, bit depth, channels, length and **origin time** `[CB-poolcols]`.
  Editing never changes the source file; partial processing writes new files to Edits,
  and the clip switches between them `[CB-clips]` `[CB-dop]`. The path form is not stated.

**Outside the milestone.** Follow Tempo and offline stretch algorithms `[CB-follow]`
`[CB-algos]`; punch in and out markers `[CB-punch]`; comping on lanes with the Comp tool
`[CB-comp]`.

## 5. REAPER

REAPER 7.86 (User Guide v7.86, November 2026; changelog 13 November 2026). The guide is
one HTML page, cited as `[RP §section]`. Its word is **media item**: an item holds one or
more **takes**, each pointing at a source.

**Clips.**

- Every item edit is non-destructive and lives in the project `[RP §7.2]`. The item holds
  position, length, snap offset, fades, item volume, a loop-source flag and its timebase;
  each take holds its source, its start offset into the source in seconds, rate, pitch,
  take volume, pan and channel mode `[RP-api]`. Since 7.29 the start offset can be typed
  in samples `[RP-wn 7.29]`.
- Snap to grid, markers and nearby items, or to whole samples at the project rate;
  Shift-drag ignores snap `[RP §7.26–7.27]`. Lower-edge drags trim; Alt-drag slides the
  content inside the item `[RP §7.13, 7.2.2]`.
- **Overlaps** follow a per-project "item mix behaviour" an item can override: enclosed
  items replace enclosing ones, items always mix, or later items replace earlier ones
  `[RP §2.2]` `[RP-api I_MIXFLAG]`. Free item positioning lets items stack and play
  together `[RP §7.28]`.
- **Fades.** Every item has a fade-in and fade-out with a length and one of seven shapes;
  the default crossfade shape has been equal power since 4.30 `[RP §7.31–7.32]`
  `[RP-wn 4.30]`. Auto-crossfade makes a crossfade when one item is dragged over another.
  Preferences set default fade and crossfade lengths, automatic fades on new, imported,
  recorded and split items, and crossfade placement `[RP §22.3.3]`. Automatic fades are
  stored apart from manual ones `[RP-api]`. A playback option adds tiny fades when
  playback starts or stops `[RP §22.6.4]`. The default lengths are not stated.
- **Gain**: a volume line along the item's top edge, above 0 dB with Shift; item volume
  and take volume are stored separately, linear; take envelopes give a gain curve
  `[RP §7.9, 7.8]` `[RP-api D_VOL]`.
- **Looping**: items loop their source by default; dragging the end past the source
  repeats it with a notch at each loop point `[RP §9.1]`. Which new items loop (imported,
  recorded, glued) is a preference `[RP §22.3.4]`.

**Time base.**

- Per project, overridable per track and per item: Time; Beats (position, length, rate);
  Beats (position only); and, for items, Beats with auto-stretch at tempo changes
  `[RP §2.2, 2.32, 7.16]`. The project default is Beats (position, length, rate), and the
  guide says to choose it before recording or importing `[RP §2.2]`.
- Under Beats (position, length, rate) a tempo change resizes items and changes their
  play rate; under Beats (position only) the start stays on its beat and the content is
  untouched `[RP §9.16.1]`. Under Time the item keeps its length and rate (secondary
  source) `[RP-tuts]`.
- **Sample rate.** Project Settings hold the project rate and separate resample modes for
  playback and for render, from point sampling to 768-point sinc, with an r8brain mode
  `[RP §2.2]` `[RP-wn 1.846, 6.47]`. Files at another rate are converted per item while
  playing, by changelog wording rather than a manual statement `[RP-wn 3.0, 7.74]`. The
  project rate may be left unset, in which case the device's rate is used `[RP-wn 7.43]`.

**Import.**

- AIFF, CAF, FLAC, MP3, Ogg Vorbis, Opus, WAV/W64/BWF, WavPack, SD2, raw PCM, REX, CD
  audio, video containers, MIDI `[RP §4.8]`.
- A preference, overridable per project, copies imported media into the project's media
  folder; folders on a "never copy" list (sample libraries) are left alone `[RP §22.9.4,
  22.2.5]`. Copied media records its original file name (7.56) `[RP-wn 7.56]`. Its
  default is not stated.
- A multichannel file is one item carrying every channel; an action explodes it into
  mono items `[RP §4.7]`. A take's channel mode plays a stereo file as mono, left, right
  or swapped `[RP §7.30]`.

**Recording.**

- Arm per track; tracks can arm on selection or be armed after recording has started
  `[RP §3.5–3.7]`. The track's Input menu picks mono inputs, stereo pairs, multichannel
  (up to 128) or MIDI: no mono or stereo track type exists `[RP §3.4, 3.9]`.
- A track can record its input, or its own output pre- or post-FX, with or without delay
  compensation `[RP §3.27, 3.29]`. An input FX chain is printed into the recording
  `[RP §3.26]`.
- Monitoring is on/off plus "tape auto style", which hears the input only when stopped or
  recording `[RP §3.4, 3.14]`. Its latency follows the block size, and the guide suggests
  the interface's direct monitoring `[RP §3.14]`.
- Metronome during playback and/or recording; count-in in measures; pre-roll; audio is
  captured during pre-roll and revealed by extending the item `[RP §3.8]`.
- **Loop recording** adds the recorded media on stop, can start a new file at each loop,
  and can discard an incomplete first or last pass (complete at 90 % by default)
  `[RP §22.6.7, 3.35]`. One file for the whole recording has been the default since 1.843;
  each pass becomes a take pointing into it (inferred from a changelog fix)
  `[RP-wn 1.843, 7.67]`.
- Recording over material splits it and adds takes by default; it can instead trim
  ("tape mode"), add lanes, or layer. REAPER 7 has up to 256 fixed lanes per track and
  comp areas `[RP §3.16–3.23, 8.12]`.
- Recorded format per project (WAV, AIFF, FLAC, WavPack, MP3, Ogg…), overridable per
  track; files named from a wildcard pattern, by default track number and date and time
  `[RP §3.2, 3.37, 3.39]`. Stopping with Space asks whether to keep each new file;
  stopping with Record keeps them `[RP §3.5]`.

**Alignment.**

- "Use audio driver reported latency" shifts recorded media by what the driver reports;
  manual input and output offsets are added for inputs through hardware (units only in a
  secondary blog), measured with ReaInsert's ping `[RP §3.37]` `[RP-blog]`.
- PDC is on by default; a track's media is read ahead, but input monitoring is delayed
  `[RP §6.15]`. "Preserve PDC delayed monitoring in recorded items" puts the take where
  the player heard it `[RP §3.28]`. The nearest thing to a low-latency mode bypasses
  plug-ins above a PDC threshold on armed tracks `[RP §22.6]`.

**Files and the project.**

- Project Settings name the media and recording folders, relative to the project folder;
  blank means the project folder `[RP §2.2]`. Unsaved projects have their own default path
  `[RP §1.31]`.
- Save As can create a project folder and copy or move all media into it, converting the
  format on the way `[RP §3.3, 3.43]`. File > Clean current project directory lists unused
  files in the folder and sends them to the recycle bin `[RP §22.11]`. The Project Bay
  lists every source with its usage count `[RP §12.6]`.
- **Missing media**: the item shows offline `[RP §2.31]`; the changelog adds a prompt with
  Search, extra search folders, and a replacement applied to every use of that file
  `[RP-wn 3.2, 3.52, 1.833]`. Whether offline items play silence is not stated.
- The `.RPP` is plain text with tracks, media references and settings `[RP §1.25]`; no
  format specification is published `[RP-sdk]`. A preference saves relative paths
  `[RP §22.3]`. No checksum or size for a media file was found; peak caches are checked
  against the file's modified time `[RP §22.9.2]`.
- Peaks: a `.reapeaks` file per source, beside the media by default, or in a `peaks/`
  folder or an alternate path `[RP §1.25, 22.9.2]`. No way to embed audio in the project
  was found; MIDI can be embedded `[RP §22.9.1]`.

**Outside the milestone.** Per-item rate with or without pitch preservation, stretch
markers `[RP §10.5, 10.7]`; time-selection auto-punch and punch into empty items
`[RP §3.16, 3.25]`; comping by takes or by REAPER 7's comp lanes `[RP §3.20, 8.12.3]`.

## 6. FL Studio

FL Studio 2026: the manual's What's New page lists 2026.1 to 2026.2.3 (17 December 2026);
manual pages carry no version `[FL-new]`. Its word is **Audio Clip**: a special Sampler
channel holding one sample, each placed copy on the Playlist an instance of it
`[FL-clip]`.

**Clips.**

- Snap to the global value, lines, cells, step or beat fractions, bars or neighbouring
  clips; Alt suspends snap `[FL-playlist]`. A WAV with a downbeat marker aligns to bars on
  drop `[FL-clip]`.
- Trimming is non-destructive: the clip is a window onto the whole sample; the Slip tool
  moves audio inside fixed edges `[FL-playlist]`. A channel-wide Start Offset knob sets
  where the file starts `[FL-sampler]`.
- **Fades** per instance: length (typable in ms) and tension, S-shaped or single curves; a
  new handle starts at no fade `[FL-clip]`. Overlapping clips with default fades get
  automatic crossfades holding 0 dB, a project option on for new projects `[FL-clip]`
  `[FL-projset]`.
- **Declicking** is a channel setting; the default fades out over 10 ms; other modes run
  from 20 ms to a 200 ms crossfade for butted slices `[FL-sampler]`.
- **Gain** is one value per instance, +36 dB to silence; a curve needs a volume
  automation clip `[FL-clip]`.
- **No loop points** in Audio Clips: repeats are copies `[FL-clip]`.
- Sample data sits in RAM by default; **Keep on disk** streams 16- or 32-bit WAVs instead,
  up to 2 GB per channel `[FL-sampler]`.

**Time base.**

- The Playlist is in bars at the project's PPQ (96 by default); a third-party parser
  reports positions stored as ticks `[FL-projset]` `[FL-pyflp-pl]`. With the stretch TIME
  setting at none, the default, a clip keeps its pitch and duration whatever the tempo
  `[FL-sampler]`, so its start stays on its bar and its length in bars changes (inferred;
  a forum user reports it) `[FL-fstretch]`. Locking to tempo is opt-in, with Resample
  (tape) or Stretch modes `[FL-sampler]`.
- **Sample rate.** The mixer runs at the rate set in Audio Settings and renders use it; no
  project rate is described `[FL-audioset]` `[FL-export]`. A sample at another rate can
  use the Sampler's **Resample** option; without it the manual is silent, and a forum reply
  says FL resamples on the fly `[FL-sampler]` `[FL-frate]`.

**Import.**

- WAV: PCM 8–32-bit and 32-bit float, mono and stereo, about 6 to 192 kHz `[FL-wav]`; the
  browser previews MP3, OGG and M4A `[FL-browser]`; AIFF opens through ffmpeg since 2024.1
  `[FL-rel24]`; FLAC since 12.1 (secondary) `[FL-kvr121]`. A multichannel WAV gives an
  empty clip, per forum replies `[FL-fmulti]`.
- Samples stay where they are, copied only by a zip save or the project's "copy used
  samples" option `[FL-projset]`.

**Recording.**

- Producer Edition and an ASIO driver on Windows `[FL-recaudio]`. A Mixer track's
  disk-record switch arms it; a Playlist track in Audio Track mode shows input, record
  location, monitoring and arm `[FL-mixer]` `[FL-playlist]`. One input per Mixer track,
  mono entries feeding both sides; a pickup point sets what is captured `[FL-trackprops]`
  `[FL-io]`.
- Monitoring per track: **Off, When armed, or On** `[FL-trackprops]`.
- Count-in in bars; Wait for input holds playback until sound arrives; no pre-roll was
  found `[FL-toolbar]`.
- **Loop recording** writes a **new WAV for each pass** and drops it as a clip at the
  loop's end; Blend keeps earlier passes audible; takes can be grouped on child tracks.
  Edison instead makes one recording with a marker at each loop `[FL-recaudio]`
  `[FL-mixmenu]` `[FL-edison2]`.
- WAV at 16-bit, 24-bit or **32-bit float, the default since 2026.2.1** `[FL-releases]`.
  Deleted recordings stay on disk for undo until FL quits `[FL-mixmenu]`.

**Alignment.** "Latency compensation" for disk recording removes the input latency, tied
to the ASIO buffer, from the start of recorded clips; per-track input delay compensation
adds to it in ms, samples or beats, measured by recording the metronome through a
microphone `[FL-mixmenu]` `[FL-trackprops]`. Automatic PDC is on for new projects. Per
track, PDC can be bypassed always, never, or when recording `[FL-trackprops]`.

**Files and the project.**

- Recordings go to a default Recorded folder in the user data folder, or to the
  **project data folder** when one is set: a folder named after the `.flp` with Audio,
  Renders and Backups subfolders `[FL-recaudio]` `[FL-projset]`.
- **Zipped loop package** bundles the `.flp` with its samples; Export > Project data files
  copies samples, presets and plugin data to one folder `[FL-flp]` `[FL-filemenu]`.
- **Missing files**: FL searches the project's folder, its sample folder, then the
  browser's extra search folders; unfound channels turn red; a Missing Samples window
  can locate a file `[FL-openflp]` `[FL-missing]` `[FL-releases]`.
- **Delete unused files and save project** deletes unused files in the project's Audio
  and Samples folders `[FL-tools]`.
- The `.flp` holds no audio `[FL-flp]`; a third-party parser reports absolute sample
  paths with a placeholder for factory samples `[FL-pyflp-smp]`.

**Outside the milestone.** Realtime and offline stretch modes `[FL-sampler]`; recording
markers that switch recording on and off `[FL-playlist]`; no comping was found (a 2026
forum request asks for it) `[FL-fcomp]`.

## 7. Pro Tools

Pro Tools 2026.11 where Avid's 2024–2026 documents speak. The full Reference Guide (a PDF
over the fetch limit) and Avid's HTML help (HTTP 403) could not be read, so much comes
from smaller official documents of older versions, each tag naming its version; a bullet
cited only to a 2011 guide describes 2011 behaviour. Its word is **clip** ("region" before
version 10): a pointer to a stretch of an audio file, a **whole-file clip** when it spans
the file `[PT-gloss10]`.

**Clips.**

- Each clip records where it starts and ends in its file, an Original Time Stamp fixed at
  creation and an editable User Time Stamp; Spot can put a clip back at its original time
  `[PT-menus10]`.
- Edit modes Slip, Grid, Shuffle and Spot `[PT-intro]`. Nudge commands move a clip, or the
  audio inside it, or its edges `[PT-sc2510]`. Trimming is non-destructive `[PT-intro]`.
- **Fades** from the Fades dialog: fade-in, fade-out or crossfade, with standard,
  S-shaped and preset curves and Equal Power or Equal Gain links; **Batch Fades** sets
  many at once `[PT-menus10]` `[PT-sc2510]`. Since version 10 fades are computed while
  playing and no fade files are written `[PT-wn10]`. Automatic edge fades are not stated.
- **Clip gain**, −144 to +36 dB, static or a **Clip Gain Line** of breakpoints, applied
  before the track's plug-ins and fader, travelling with the clip `[PT-wn10]`.
- **Looping**: Clip > Loop makes a looped clip, Unloop turns it back; Duplicate and Repeat
  make copies `[PT-menus10]`. Layered editing (12.6) keeps a partly covered lower clip
  `[PT-rn126]`.

**Time base.**

- Per track, **samples or ticks**, chosen at creation and changeable; audio tracks are
  sample-based by default, so a clip keeps its sample position when the tempo changes
  `[PT-intro]`. On a tick-based audio track the clip's start is locked to its bar and beat
  and moves with the tempo, while its length and speed stay without Elastic Audio
  `[PT-intro]`. Ticks are 960 per beat and positions round to samples `[PT-kb-round]`.
- **Sample rate.** A device that cannot run at the session's rate is an error
  `[PT-kb-engine]`. Changing the session's rate means Save Copy In or Import Session Data
  with conversion `[PT-kb-atmos]`. Import Audio is how incoming files are converted to the
  session's rate; what a mismatched file does in playback is not stated `[PT-intro]`.

**Import.**

- The session's file type, WAV (BWF) or AIFF, is fixed at creation; recordings use it and
  other formats convert to it `[PT-kb-types]`. Added without conversion: WAV PCM (RF64,
  BW64, ADM BWF), AIFF, MXF OP-Atom. Converted on import: AAC, Apple Lossless, MP3, MOV,
  MXF OP1a, ACID WAV, REX. FLAC, Ogg and CAF are not on Avid's list `[PT-kb-types]`.
- Since version 10 a session holds mixed formats and bit depths, 32-bit float,
  interleaved and multichannel files `[PT-wn10]`. The Import Audio dialog imports a file
  as it is, or converts and imports it `[PT-sc2510]`.
- Alt-dragging a file copies it into the session's Audio Files folder, so a plain drag
  references it (inferred) `[PT-sc2510]`; an "Automatically Copy Files On Import"
  preference exists (secondary) `[PT-sos-missing]`.

**Recording.**

- Record Enable per track, then the transport's Record and Play `[PT-intro]`. Each track's
  Input Path picks interface inputs; Avid suggests mono tracks for single mics
  `[PT-intro]`.
- Monitoring: **Auto Input** (input while stopped and punched in, the track otherwise),
  **Input Only**, and a per-track **TrackInput** button `[PT-menus10]` `[PT-intro]`.
  Armed tracks run at the hardware buffer in a low-latency domain while playback uses a
  larger one `[PT-kb-atmos]`. **Low Latency Monitoring** bypasses armed tracks' plug-ins and
  sends on interfaces with their own mixer `[PT-wn10]`.
- Click with a count-off, pre- and post-roll `[PT-menus10]`.
- Record modes: normal, Destructive, Loop, QuickPunch, TrackPunch, DestructivePunch
  `[PT-menus10]`. **Loop Record** records take after take over a range of at least one
  second; a preference moves each previous pass to an **alternate playlist**
  (secondary) `[PT-sos-rec]`. All tracks recorded in one pass share a take id (2026.11)
  `[PT-wn2611]`.
- Recordings take the session's file type, bit depth and interleaving; names come from
  the track name; each track can record to a chosen drive `[PT-kb-types]`
  `[PT-menus10]`.

**Alignment.** Delay Compensation delays every track by plug-ins' reported delay and the
routing `[PT-menus10]`. Hardware insert latency is measured with a test signal and entered
in I/O Setup `[PT-kb-hwi]`. Instrument monitoring is either compensated or not
`[PT-wn2410]`. How driver latency is applied to recorded audio, and any manual record
offset, are not stated.

**Files and the project.**

- A session is a file and its folder; **Audio Files** holds its audio. WaveCache.wfm in
  the session folder holds waveform data, and a second copy lives in a system database
  `[PT-kb-db]`. Other folders: Bounced Files, Rendered Files, Plug-In Settings, Session
  File Backups `[PT-wn2011]` `[PT-menus10]`.
- **Save Copy In** writes a copy with its audio files, optionally converted to another
  type, depth or rate; Avid's backup advice is to use it with the audio ticked `[PT-menus10]`
  `[PT-kb-upgrade]`. Avid advises keeping all media inside the session folder
  `[PT-kb-relink]`.
- **Missing files** on open: Automatically or Manually Find & Relink, or Skip All. The
  Relink window matches **by name and File ID** by default; Pro Tools gives each audio
  file a unique id so files of one name can be told apart `[PT-kb-relink]`
  `[PT-sos-missing]`. Offline clips show dimmed `[PT-menus10]`; what they play is not
  stated.
- Clip List clean-up: select unused clips, Clear deletes files permanently, Compact trims
  files to what clips use `[PT-menus10]`.
- `.ptx` sessions store clips (pointers into files), clip gain, fades and time stamps;
  edits never change the files except destructive recording and AudioSuite
  `[PT-gloss10]` `[PT-menus10]`. Whether paths are absolute or relative is not stated.

**Outside the milestone.** Elastic Audio `[PT-intro]`; QuickPunch, TrackPunch,
DestructivePunch `[PT-menus10]`; comping from playlists into a target playlist
`[PT-wn1801]`.

## 8. Studio One (Fender Studio Pro)

Fender Studio Pro 8.2, from its online manual; Studio One's manual now redirects there.
The 8.x manual says **Session** where Studio One said Song, and the file is still
`.song` `[FS-save]`. Older PreSonus knowledge-base articles fill gaps and are labelled by
version. Its words: an **Audio Event** is a placed instance; a **Clip** is the Pool's
entry for one file, carrying metadata such as the gain curve and bend markers; merged
Events form an **Audio Part** `[FS-clips]` `[FS-events]`.

**Clips.**

- Edits to a Clip reach every Event that uses it, unless a Clip Version or "Separate
  Shared Copies" gives an Event its own metadata over the same file `[FS-clips]`.
- Snap modes Adaptive (default), Bar, Quantize and Frames; Sync Points inside an Event
  snap instead of its edges; Spot places an Event numerically in samples, seconds, bars
  or frames `[FS-events]`.
- Trimming sizes an Event as a window onto the audio; slipping is limited to the clip's
  length `[FS-tools]` `[FS-common]`. No field shows the offset into the file
  `[FS-inspector]`.
- **Fades** are dragged from the Event's corners, linear until bent; lengths can be typed,
  0 ms meaning none `[FS-tools]` `[FS-inspector]`. X makes a linear crossfade over an
  overlap `[FS-common]`. Automatic crossfades appear only in Auto Punch, comping and
  slicing; no default length is stated `[FS-activrec]` `[FS-comping]`.
- **Overlaps**: the next Event cuts off the one under it unless the track's **Play
  Overlaps** is on `[FS-inspector]`.
- **Gain**: the Event's gain, −40 to +24 dB, and a Clip **gain curve**, an envelope whose
  first point sets the whole Event's gain `[FS-inspector]` `[FS-clips]`.
- **Looping** with the Loop tool repeats the Event at its length; Duplicate places a copy
  after it, and Duplicate Shared makes linked copies `[FS-common]` `[FS-duplicate]`.

**Time base.**

- No per-track timebase: each audio track has a **Tempo** mode. **Don't Follow** leaves
  position, length and speed alone; **Follow**, the default, locks starts to bars and
  beats while length and speed stay; **Timestretch** stretches Events to the tempo when
  the file's tempo is known `[FS-stretch]` `[FS-audiotracks]`. A session created with
  "Stretch Audio Files to Session Tempo" makes Timestretch the default `[FS-newsession]`.
- The Session **Timebase** (seconds, samples, bars, frames) only sets the display and the
  grid `[FS-grid]` `[FS-newsession]`.
- **Sample rate.** The Session rate defaults to the interface's; if they differ, every
  file is resampled to the hardware rate, which the manual advises against
  `[FS-newsession]`. An Event whose file has another rate shows a gear icon, and the
  Pool's **Convert Files** writes a converted file `[FS-events]` `[FS-pool]`. Whether such
  WAVs are converted while playing is not stated.

**Import.**

- WAV (with BWF and RF64), AIFF, REX, CAF (macOS), Ogg Vorbis, FLAC and MP3 `[FS-files]`.
  An MP3 "or any other file type" is converted to WAV in the Session's Media folder at the
  Session's rate and bit depth `[FS-files]`.
- Files outside the Session folder stay **external** and referenced; **Copy External
  Files** copies them in, and an option asks on every save `[FS-pool]` `[FS-save]`.
  Whether a dropped WAV is copied is not stated.
- A stereo file dropped on empty space makes a stereo track; multichannel files can be
  split to mono files or merged from them `[FS-files]`.

**Recording.**

- Arm with R or the track's button; "Audio Input follows Selection" arms the selected
  track `[FS-audiotracks]` `[FS-advanced]`. Inputs are software channels mapped to device
  channels in Audio I/O Setup, stored per Session, computer and driver `[FS-io]`.
- A Monitor button per track, turned on by arming by default; a tape-style option mutes a
  monitored track's playback `[FS-advanced]`. The device page shows input, output and
  round-trip latency `[FS-device]`.
- **Native Low-Latency Monitoring** keeps plug-ins of 3 ms or less in the monitoring path
  of armed channels and drops the rest; **Hardware Low-Latency Monitoring** uses the
  interface's DSP and skips inserts `[FS-device]` `[FS-cue]`.
- The Record panel holds Precount, Preroll, Postroll, Auto Punch and "Record Takes to
  Layers" `[FS-activrec]`. The metronome is off by default; "Click Only in Precount" is an
  option and the click can be rendered to a track `[FS-metro]`.
- **Loop recording**: each pass becomes a take inside one Audio Event; the last plays;
  splitting the Event lets pieces use other takes; takes can be unpacked to tracks or
  layers `[FS-looprec]`.
- Recordings are always **Broadcast Wave**, timestamped with their Session position, and
  switch to RF64 above 4 GB `[FS-recformat]`. Session resolution is 16, 24, 32 or 64-bit
  float `[FS-newsession]`. Recorded and imported media goes in the Session's **Media**
  folder, linked from the `.song` `[FS-save]`.
- **Pre-record Audio Input** buffers input while stopped; dragging an Event's start left
  reveals it `[FS-advanced]`.

**Alignment.** **Record Offset (Audio)**, in samples, shifts recordings for device or
driver latency `[FS-advanced]`. An option ignores device timestamps on Windows because some
ASIO drivers report bad ones `[FS-advanced]`. Delay compensation is automatic with no
settings `[FS-pdc]`. A per-track Delay of ±1000 ms offsets playback `[FS-delay]`.

**Files and the project.**

- **Save As** writes only the `.song`; media stays where it was. **Save to New Folder**
  copies the used media into a new Media folder. **Zip export** packs the Session and its
  media, optionally as FLAC `[FS-save]` `[FS-zip]`.
- **Missing files**: the Pool's Locate File and Locate Missing Files; the support article
  first advises deleting the song's cache folder `[FS-pool]` `[FS-kb-missing]`. What plays
  meanwhile is not described.
- Remove Unused Files takes clips out of the Pool without deleting them from disk
  `[FS-pool]`.
- Clip metadata (gain curve, bend markers) lives in the project; the Session tempo and a
  BWF timestamp are written into recordings `[FS-clips]` `[FS-advanced]`
  `[FS-recformat]`. The `.song` format and its path form are not documented.

**Outside the milestone.** Tempo modes with élastique and Audio Bend `[FS-stretch]`
`[FS-bend]`; Auto Punch with automatic edge crossfades `[FS-activrec]`; comping on layers
`[FS-comping]`.

## Comparison

Rows are the brief's topics; "n/s" means not stated in the pages read, "(i)" an agent's
inference, "(2nd)" a secondary source.

| topic | Live | Bitwig | Logic | Cubase | REAPER | FL Studio | Pro Tools | Studio One |
|---|---|---|---|---|---|---|---|---|
| clip refers to | file + markers | file via event in clip (i) | part of a file | clip of a file, offset + length | take: source + start offset | sample, window | pointer into a file | Clip of a file |
| overlap on a track | one clip at a time | n/s | later region heard | front event heard | per project: mix, replace, later wins | crossfaded at 0 dB (project option, on) | layered, top clip | next cuts off; Play Overlaps per track |
| fades | per clip, curve handle | length in beats, shape, pre-fade | per region, curve | event fades, dialog, presets | per item, 7 shapes | per instance, tension | Fades dialog, Batch Fades | drag or typed, linear then bent |
| automatic anti-click fades | 4 ms edge fades and crossfades (setting) | Auto-Fade, fades at cuts, on stop | n/s | auto fades 1–500 ms | default fades on new items | declick 10 ms out by default | n/s | n/s |
| clip gain | one dB slider + envelope that only cuts | handle + gain expression | one dB value | volume + curve | item and take volume + envelope | one value, +36 dB | −144 to +36 dB, value or line | −40 to +24 dB + gain curve |
| loop inside a clip | only with Warp on | yes | yes (Loop tool) | no, copies | yes, by default | no, copies | yes (Clip > Loop) | yes (Loop tool) |
| time base of an unstretched clip | start in beats; Warp off plays own speed | start in beats, raw speed, Play Stop in time | start follows bars; SMPTE lock | per track: musical or linear | per project, track, item | start in ticks (i), own speed | per track: samples (default) or ticks | per track Tempo mode: Follow (default) |
| file at another rate | resampled while playing | n/s | convert on import (option); pages disagree on real time | wrong speed unless converted | resampled while playing | Sampler Resample option; else n/s | convert in Import Audio | gear icon, Convert Files |
| project sample rate | n/s (Settings rate) | no (engine rate) | yes, sets device | yes, at creation | yes, may be unset | no (mixer rate) | yes, fixed | yes, defaults to device |
| import formats beyond WAV/AIFF | FLAC, OGG; MP3, M4A decoded | MP3, FLAC, OGG, Opus, AAC | CAF, MP3, AAC, ALAC, FLAC | FLAC, MP3, AAC, OGG, WMA, W64, REX | FLAC, MP3, OGG, Opus, WavPack, CAF… | MP3, OGG, FLAC (2nd), M4A | MP3, AAC, ALAC, MXF (converted) | FLAC, MP3, OGG, REX, CAF |
| compressed files on import | decoded to a cache | played directly since 6.2 | played as they are | converted to WAV/AIFF (not FLAC) | played | decoded to 32-bit in RAM | converted to session type | converted to WAV in Media |
| copy on import | referenced | referenced (i) | setting, copied at Save | setting in Import Options | setting, per project | no; zip or "copy used samples" | Alt-drag; setting (2nd) | external; copy on request or at save |
| arming and input | arm; Ext. In channel | arm; mono or stereo inputs | R button; input + channel mode | arm; input bus | arm; any channels, no track types | mixer track arm, one input | arm; input path | arm; software inputs mapped |
| monitoring modes | Auto / In / Off | Off / Auto / On | input button; Auto Input Monitoring | Manual, armed, recording, tape style | on, off, tape auto | Off / When armed / On | Auto Input, Input Only, TrackInput | per track, follows arm; tape-style option |
| low-latency mode | Reduced Latency When Monitoring | n/s | Low Latency Monitoring (≤30 ms) | Constrain Delay Compensation | bypass high-PDC plug-ins on armed tracks | bypass PDC per track | Low Latency Monitoring; armed tracks at hardware buffer | Native Low-Latency (≤3 ms plug-ins) |
| count-in | yes | pre-roll only | 1–6 bars or beats | bars | measures | bars | count-off | Precount |
| loop recording makes | one long sample; take lanes | comping takes in the clip | take folder | takes on lanes; one file (2nd) | takes; one file since 1.843 | new WAV per pass, clips | alternate playlists (2nd) | takes in one event |
| recorded format | setting (choices n/s) | bit depth setting incl. 32 float | AIFF, WAV, CAF; up to 32 float | project type; up to 64 float | WAV, FLAC, … per project | WAV; 32 float default | session type; up to 32 float | Broadcast Wave; RF64 over 4 GB |
| record offset | Driver Error Compensation | Recording Offset | Recording Delay | Record Shift | driver latency + manual offsets | input delay compensation | hardware insert delay only | Record Offset (samples) |
| project folder | Project: Samples/Recorded, … | folder: samples, recordings, … | package or folder | folder: Audio, Edits, … | optional subfolder; media paths | project data folder | session folder: Audio Files | Session folder: Media |
| collect | Collect All and Save; Pack | Collect and Save | Consolidate; Save a Copy As | Prepare Archive; Back up Project | Save As with media | zip; project data files | Save Copy In | Copy External Files; Save to New Folder; zip |
| missing file | Offline, silence; search folder | Files tab: search folder, replace | Logic 9: Skip, Search, Locate (2nd) | Resolve dialog, search by name | offline; search prompt | search folders; channel red | Find & Relink by name and File ID | Locate Missing Files |
| file identity beyond name | none (no check on relink) | n/s | n/s | n/s (origin time shown) | peaks by modified time | n/s | File ID | n/s |
| unused-file cleanup | Manage Project unused list | Delete Unused | Clean Up | Remove Unused, Trash | Clean project directory | Delete unused files | Clear, Compact | Remove Unused (Pool only) |
| path form in the project file | n/s | n/s | n/s | n/s | relative, as an option | absolute (2nd) | n/s | n/s |
| peaks or waveform cache | .asd beside sample | n/s | n/s | Images folder (contents n/s) | .reapeaks beside media | n/s | WaveCache.wfm | cache folder (2nd) |

## Patterns most of them share

1. **A clip is a window onto a file.** In all eight a placed clip names a file and plays a
   stretch of it from an offset for a length; trimming, fades and gain never change the
   file. Only explicit commands write audio: consolidate, crop, render, destructive modes.
2. **Positions are musical; unstretched audio keeps its speed.** All eight can keep a
   clip's start on its beat while its audio plays at its own speed, so its end moves when
   the tempo changes: Live with Warp off, Bitwig's Raw, Logic with Flex off, Cubase's
   musical tracks, REAPER's "Beats (position only)", FL Studio's default (inferred), Pro
   Tools' tick-based tracks, Studio One's default Follow. The defaults differ: Pro Tools
   audio tracks are sample-based (clock time), REAPER's default also changes an item's
   rate, and Live warps long files by default. Cubase, REAPER and Pro Tools offer a
   per-track clock-time base; Logic locks a region to SMPTE time.
3. **One clip sounds at a time where clips overlap**, the later or front one: Live,
   Logic, Cubase, Pro Tools, Studio One by default. REAPER makes it a project choice; FL
   Studio crossfades overlaps.
4. **Fades are clip properties computed while playing**, with a length and a shape, and
   a crossfade is two fades over an overlap. Five add short fades automatically: Live
   (4 ms), Cubase (1–500 ms), REAPER, Bitwig and FL Studio (a 10 ms declick).
5. **Clip gain is one value per clip** everywhere; six add a gain curve inside the clip
   (Live's can only reduce). Logic has one value only; FL Studio uses automation.
6. **WAV and AIFF everywhere; most take FLAC and MP3.** Compressed formats are either
   converted into the project at import (Cubase, Pro Tools, Studio One; Live decodes to
   a cache) or played as they are (Logic, Bitwig since 6.2, REAPER).
7. **A file at another sample rate** is resampled while playing (Live, REAPER; FL Studio
   by a forum report) or converted, at import or later, with a warning that an
   unconverted file plays at the wrong pitch (Logic, Cubase, Pro Tools, Studio One). Live,
   which resamples, says its playback is then not bit-transparent and recommends
   converting first. Logic, Cubase, REAPER, Pro Tools and Studio One keep a project
   sample rate; Bitwig and FL Studio run at the engine's; Live's pages do not say whether
   a Set stores one.
8. **Import references the file by default** in Live, Bitwig, FL Studio and Studio One
   (WAVs); Logic, Cubase, REAPER and Pro Tools offer copy-on-import as a setting. **Every
   one has a collect step** that copies outside files into the project folder, and Avid
   advises keeping all media inside the session folder.
9. **Recording**: arm per track, an input per track, and monitoring with an automatic
   mode that hears the input while armed and stopped or recording and the track during
   playback (Live's Auto, Bitwig's Auto, Logic's Auto Input Monitoring, Cubase's tape
   machine style, REAPER's tape auto, Pro Tools' Auto Input, FL Studio's When armed,
   Studio One's tape-style option). Seven count in by bars; Bitwig has pre-roll only.
10. **Loop recording makes takes** in all eight: take lanes, folders, playlists or takes
    inside one clip. Live documents one long sample for all passes, REAPER one file since
    1.843, Cubase one file by a forum report; FL Studio writes a new WAV per pass.
11. **A user offset moves recordings into place** in seven: Live's Driver Error
    Compensation, Bitwig's Recording Offset, Logic's Recording Delay, Cubase's Record
    Shift, REAPER's input and output offsets, FL Studio's input delay compensation,
    Studio One's Record Offset. Live and REAPER state that the driver's reported latency
    is applied as well (Bitwig by inference; FL Studio applies the buffer length); Logic,
    Cubase, Pro Tools and Studio One do not say. Live and REAPER can also place a take where the performer
    heard it through the delay-compensated monitor path. A **low-latency monitoring** mode
    that drops delay compensation, or long-latency plug-ins, on live tracks exists in
    seven; Bitwig's was not found.
12. **Recordings go inside the project's own folder.** Before a first save, Live records
    to a temporary folder and copies into the Project when saved; REAPER has a default
    path for unsaved projects; FL Studio a default Recorded folder.
13. **A missing file does not stop the project opening.** Its clips show offline; Live
    states they play silence. Relinking searches folders **by file name**; only Pro Tools
    also matches a **File ID**, and none documents a content hash. Live does not check that
    a relinked file is the original.
14. **Every DAW lists unused files for deletion**, and undo of a recording keeps its file
    (Cubase moves it to the Pool's Trash; Logic keeps it in the project; FL Studio until
    quit).
15. **Waveform data is a cache**, beside the media (Live's `.asd`, REAPER's `.reapeaks`)
    or in the session folder (Pro Tools' WaveCache); Live re-analyses a sample when its
    analysis file is off.
16. **No project file embeds audio.** Bundling is a separate step: Live's Pack, FL
    Studio's zip, Studio One's zip, Pro Tools' Save Copy In.

## Points that stayed uncertain

The agents' "not found" lists, condensed to what bears on Modular's questions.

- **Unstretched audio under a tempo change.** Live, Bitwig, Logic and FL Studio state
  that unstretched audio keeps its speed, but no vendor page of theirs states that its
  start stays on its beat; that rests on inference or a forum report. Cubase, REAPER,
  Pro Tools and Studio One state both. Behaviour inside a tempo ramp is stated by none.
- **Files at another sample rate.** Not stated for Bitwig; FL Studio's rests on a forum
  reply; Logic's two pages disagree; Pro Tools' and Studio One's playback of an
  unconverted file is not stated. Whether Live and Bitwig store a project rate is not
  stated.
- **Copy on import by default.** The default of the copy setting is not stated for
  REAPER and rests on a secondary source for Pro Tools; Bitwig's referencing is inferred.
- **Loop passes in one file or many** is not stated for Logic, Bitwig, Pro Tools and
  Studio One, and rests on a forum report for Cubase.
- **How driver latency is applied** to recordings is not stated by Logic, Cubase, Pro
  Tools or Studio One; Bitwig's is inferred from a release note and forum posts. The units
  of Logic's Recording Delay and Cubase's Record Shift are not given.
- **Path form in the project file** (absolute or relative) is stated only by REAPER (an
  option) and, through a third-party parser, FL Studio (absolute). File identity beyond
  the name is documented only by Pro Tools (File ID), whose make-up is not described.
- **What a missing clip plays** is stated only by Live (silence).
- **Default fade lengths and shapes** are stated by none, except Live's 4 ms edge fades,
  Cubase's 1–500 ms auto-fade range and FL Studio's 10 ms declick.
- **Recorded file naming** is stated only by REAPER (a pattern) and Pro Tools (the track
  name); Logic's is inferred.
- **Not read:** the full Pro Tools Reference Guide, the Bitwig and REAPER PDF guides, any
  project-file format specification (none is published for `.als`, `.bwproject`,
  `.logicx`, `.cpr`, `.RPP`, `.flp`, `.ptx` or `.song`).

## Sources

Per DAW, the pages each tag above cites, as the agents recorded them. All read on
2026-12-18.

**Ableton Live.**

- `[AL-concepts]` Manual ch. 3 Live Concepts: 3.1 Control Bar, 3.5 Sets, 3.7 tracks, 3.9 Audio Clips and Samples: https://www.ableton.com/en/live-manual/12/live-concepts/
- `[AL-files]` Manual ch. 5 Managing Files and Sets: 5.1–5.1.3, 5.4–5.4.6, 5.5–5.5.3, 5.6–5.6.2, 5.7, 5.8, 5.9: https://www.ableton.com/en/live-manual/12/managing-files-and-sets/
- `[AL-arr]` Manual ch. 6 Arrangement View: 6.1, 6.5–6.13: https://www.ableton.com/en/live-manual/12/arrangement-view/
- `[AL-clip]` Manual ch. 9 Clip View: 9.1.1.4, 9.2.1, 9.4.1–9.4.7, 9.8–9.12: https://www.ableton.com/en/live-manual/12/clip-view/
- `[AL-warp]` Manual ch. 10 Audio Clips, Tempo, and Warping: 10.1.4, 10.2–10.2.5, 10.3: https://www.ableton.com/en/live-manual/12/audio-clips-tempo-and-warping/
- `[AL-io]` Manual ch. 18 Routing and I/O: 18.1 Monitoring, 18.2, 18.2.1, 18.4, 18.5.1: https://www.ableton.com/en/live-manual/12/routing-and-i-o/
- `[AL-mixer]` Manual ch. 19 The Mixer: 19.2, 19.6.1 Track Delays, 19.6.2 Keep Monitoring Latency: https://www.ableton.com/en/live-manual/12/the-mixer/
- `[AL-rec]` Manual ch. 20 Recording New Clips: 20.1–20.8: https://www.ableton.com/en/live-manual/12/recording-new-clips/
- `[AL-comp]` Manual ch. 22 Comping: 22.1–22.7: https://www.ableton.com/en/live-manual/12/comping/
- `[AL-fx]` Manual ch. 24 Working with Instruments and Effects: 24.3 Device Delay Compensation: https://www.ableton.com/en/live-manual/12/working-with-instruments-and-effects/
- `[AL-env]` Manual ch. 28 Clip Envelopes: 28.2–28.3, 28.5: https://www.ableton.com/en/live-manual/12/clip-envelopes/
- `[AL-fact]` Manual ch. 40 Audio Fact Sheet: 40.2–40.4: https://www.ableton.com/en/live-manual/12/audio-fact-sheet/
- `[AL-hc-formats]` Help: Supported Audio File Formats (Live 11 to 12.1 notes): https://help.ableton.com/hc/en-us/articles/211427589-Supported-Audio-File-Formats
- `[AL-hc-dec]` Help: Driver Error Compensation FAQ (Live 11 and 12): https://help.ableton.com/hc/en-us/articles/115000234830-Driver-Error-Compensation-FAQ
- `[AL-hc-sync]` Help: Recordings are out of sync (Live 12 Keep Latency): https://help.ableton.com/hc/en-us/articles/19450890686876
- `[AL-hc-latency]` Help: How Latency Works (all versions): https://help.ableton.com/hc/en-us/articles/360010545559-How-Latency-Works
- `[AL-hc-sr]` Help: Set plays at wrong tempo or pitch (all versions): https://help.ableton.com/hc/en-us/articles/209774965-Set-plays-at-wrong-tempo-or-pitch
- `[AL-hc-manage]` Help: Managing Audio Clips and Samples (Live 12 pages): https://help.ableton.com/hc/en-us/articles/5068208334226-Managing-Audio-Clips-and-Samples
- `[AL-hc-collect]` Help: Collect All and Save (all versions): https://help.ableton.com/hc/en-us/articles/209775645
- `[AL-hc-storage]` Help: External Storage and Backup: https://help.ableton.com/hc/en-us/articles/5809449695900-External-Storage-and-Backup
- `[AL-lom]` Max for Live API, Live Object Model, Clip class (Cycling '74, Ableton's Max subsidiary; vendor API reference, no Live point release named): https://docs.cycling74.com/apiref/lom/clip/
- `[AL-forum-tempo]` **secondary**: Ableton user forum thread on unwarped clips and tempo changes (2014, no version stated): https://forum.ableton.com/viewtopic.php?t=204623

**Bitwig Studio.**

- `[BW-dash]` User Guide 0, The Dashboard: Settings tab (Behavior, Audio, Recording, Locations, Plug-ins): https://www.bitwig.com/userguide/latest/the_dashboard
- `[BW-timing]` User Guide 1, A Matter of Timing: https://www.bitwig.com/userguide/latest/a_matter_of_timing
- `[BW-arrview]` User Guide 3, The Arrange View and Tracks: track headers: https://www.bitwig.com/userguide/latest/the_arrange_view_and_tracks
- `[BW-tracks]` User Guide 3, Intro to Tracks: track types, deactivating tracks: https://www.bitwig.com/userguide/latest/intro_to_tracks
- `[BW-transport]` The Window Menus/Transport Area: transport, Play menu, display section, File menu: https://www.bitwig.com/userguide/latest/the_window_menus_transport_area
- `[BW-browsers]` User Guide 4, Browsers in Bitwig Studio: sources, file types: https://www.bitwig.com/userguide/latest/browsers
- `[BW-clips]` User Guide 5, Arranger Clips: inserting, moving and snap, lengths, scaling, sliding, fades and crossfades, looping: https://www.bitwig.com/userguide/latest/arranger_clips_and_the_browser_panel
- `[BW-clipfn]` User Guide 5, Clip Functions: https://www.bitwig.com/userguide/latest/clip_menu_functions
- `[BW-clipinsp]` User Guide 5, The Inspector Panel on Arranger Clips: time, loop, fade, mute, seed: https://www.bitwig.com/userguide/latest/the_inspector_panel_on_arranger_clips
- `[BW-rec]` User Guide 5, Recording Clips: track I/O, recording audio clips, comp recording in the Arranger: https://www.bitwig.com/userguide/latest/recording_clips
- `[BW-events]` User Guide 10, Working with Audio Events: Detail Editor layout, expressions, comping: https://www.bitwig.com/userguide/latest/working_with_audio_events
- `[BW-eventfn]` User Guide 10, Audio Event Functions: https://www.bitwig.com/userguide/latest/event_menu_functions
- `[BW-eventinsp]` User Guide 10, Inspecting Audio Clips: timing, stretch, tempo, fades, expressions: https://www.bitwig.com/userguide/latest/inspecting_audio_clips
- `[BW-projects]` User Guide 14, Working with Projects and Exporting: project folder, templates: https://www.bitwig.com/userguide/latest/working_with_projects_and_exporting
- `[BW-projpanel]` User Guide 14, The Project Panel: Settings, Files and Plug-ins tabs: https://www.bitwig.com/userguide/latest/the_project_panel
- `[BW-dawproj]` Support: DAWproject File Format FAQs: https://www.bitwig.com/support/technical_support/dawproject-file-format-faqs-62/
- `[BW-rn6.2b]` Release notes, 6.2 Beta 1 (2026-12-08, public beta): https://downloads.bitwig.com/6.2%20Beta%201/Release-Notes-6.2-Beta-1.html
- `[BW-rn6.0]` Release notes 6.0 (2026-03-11): https://downloads.bitwig.com/6.0/Release-Notes-6.0.html
- `[BW-rn5.2]` Release notes 5.2: https://downloads.bitwig.com/5.2/Release-Notes-5.2.html
- `[BW-rn5.0]` Release notes 5.0: https://downloads.bitwig.com/5.0/Release-Notes-5.0.html
- `[BW-rn4.3]` Release notes 4.3: https://downloads.bitwig.com/4.3/Release-Notes-4.3.html
- `[BW-rn4.3.4]` Release notes 4.3.1–4.3.4: https://downloads.bitwig.com/4.3.4/Release-Notes-4.3.4.html
- `[BW-rn4.0]` Release notes 4.0–4.0.4 (comping introduced): https://downloads.bitwig.com/4.0.4/Release-Notes-4.0.4.html
- `[BW-rn3.3]` Release notes 3.3–3.3.5: https://downloads.bitwig.com/stable/3.3.5/Release-Notes-3.3.5.html
- `[BW-rn2.2]` Release notes 2.0–2.2: https://downloads.bitwig.com/stable/2.2/Release-Notes-2.2.html
- `[BW-rn1.1]` Release notes 1.0.x–1.1.2 (Recording Offset introduced): https://downloads.bitwig.com/stable/1.1.2/Release-Notes-1.1.2.html
- `[BW-kvr-rlc]` `secondary`: KVR forum thread on Audio Recording Latency Compensation (2015, users only): https://www.kvraudio.com/forum/viewtopic.php?p=6284072

**Logic Pro.**

- `[LP-guide]` User Guide welcome page: version picker, table of contents: https://support.apple.com/guide/logicpro/welcome/mac
- `[LP-regparam]` Audio region parameters (Region inspector): https://support.apple.com/guide/logicpro/audio-region-parameters-lgcpf7c0af60/mac
- `[LP-move]` Move regions (snap override, nudge, slip, rotate, recorded position): https://support.apple.com/guide/logicpro/move-regions-lgcpf7c0d489/mac
- `[LP-snap]` Snap items to the grid (Tracks area): https://support.apple.com/guide/logicpro/snap-items-to-the-grid-lgcpf7c0f66a/mac
- `[LP-drag]` Use drag modes: https://support.apple.com/guide/logicpro/control-positioning-with-drag-modes-lgcpf7c0a2ec/mac
- `[LP-resize]` Resize regions: https://support.apple.com/guide/logicpro/resize-regions-lgcpf7c0c964/mac
- `[LP-loop]` Loop regions: https://support.apple.com/guide/logicpro/loop-regions-lgcpf7c0e0db/mac
- `[LP-repeat]` Repeat regions: https://support.apple.com/guide/logicpro/repeat-regions-lgcpe51317b6/mac
- `[LP-gain]` Change the gain of audio regions in the Tracks area: https://support.apple.com/guide/logicpro/change-gain-audio-regions-tracks-area-lgcp8e4c781d/mac
- `[LP-norm]` Normalize audio regions in the Tracks area: https://support.apple.com/guide/logicpro/normalize-audio-regions-in-the-tracks-area-lgcp663fdd13/mac
- `[LP-fades]` Create fades on audio regions: https://support.apple.com/guide/logicpro/create-fades-on-audio-regions-lgcpf7c0ee6c/mac
- `[LP-editfades]` Edit fades: https://support.apple.com/guide/logicpro/edit-fades-lgcpf7c0cd53/mac
- `[LP-xfade]` Create automatic crossfades: https://support.apple.com/guide/logicpro/create-automatic-crossfades-lgcp9260fa9c/mac
- `[LP-audedit]` Audio Editing settings (Settings > Audio > Editing): https://support.apple.com/guide/logicpro/editing-settings-lgcp0d6a4f6f/mac
- `[LP-ate]` The Audio Track Editor (overview): https://support.apple.com/guide/logicpro/overview-lgcp650a7dcc/mac
- `[LP-afe]` Audio File Editor overview: https://support.apple.com/guide/logicpro/audio-file-editor-overview-lgcp21587d1c/mac
- `[LP-afebak]` Backup audio files in the Audio File Editor: https://support.apple.com/guide/logicpro/backup-audio-files-lgcp215861c8/mac
- `[LP-protect]` Protect the position of events (Event List, Lock SMPTE Position): https://support.apple.com/guide/logicpro/protect-the-position-of-events-lgcp21581f00/mac
- `[LP-stset]` Choose the Smart Tempo setting: https://support.apple.com/guide/logicpro/choose-the-smart-tempo-setting-lgcpb7abb9cc/mac
- `[LP-stproj]` Smart Tempo project settings: https://support.apple.com/guide/logicpro/smart-tempo-project-settings-lgcp6ad7156e/mac
- `[LP-stedit]` Work in the Smart Tempo Editor: https://support.apple.com/guide/logicpro/work-in-the-smart-tempo-editor-lgcp2a428fed/mac
- `[LP-tempoinfo]` Use audio file tempo information: https://support.apple.com/guide/logicpro/use-audio-file-tempo-information-lgcp31b25732/mac
- `[LP-sr]` Set the project sample rate (real-time sample rate conversion): https://support.apple.com/guide/logicpro/set-the-project-sample-rate-lgcpce0958b8/mac
- `[LP-audproj]` General Audio project settings (Sample Rate warning): https://support.apple.com/guide/logicpro/general-project-settings-lgcp4f230784/mac
- `[LP-formats]` Supported media and file formats: https://support.apple.com/guide/logicpro/media-and-file-formats-overview-lgcp32add66e/mac
- `[LP-compressed]` Import compressed audio files: https://support.apple.com/guide/logicpro/import-compressed-audio-files-lgcp4f68cbe3/mac
- `[LP-addfiles]` Add and delete audio files in the Project Audio Browser (incl. Optimize): https://support.apple.com/guide/logicpro/add-delete-audio-files-project-browser-lgcp1bb0ad7d/mac
- `[LP-splitkb]` Apple Support article 101881: Add split stereo audio files to Logic Pro for Mac projects (published 2025-03-20): https://support.apple.com/en-us/101881
- `[LP-inputfmt]` Set channel strip input format: https://support.apple.com/guide/logicpro/set-channel-strip-input-format-lgcp45c6e19a/mac
- `[LP-strip]` Channel strip controls (Input slot, Channel Mode, direct monitoring): https://support.apple.com/guide/logicpro/channel-strip-controls-lgcpbc219210/mac
- `[LP-before]` Before recording audio: https://support.apple.com/guide/logicpro/before-recording-audio-lgcpb19de615/mac
- `[LP-recready]` Make tracks ready for recording: https://support.apple.com/guide/logicpro/make-tracks-ready-for-recording-lgcp0c445ccf/mac
- `[LP-inmon]` Use input monitoring: https://support.apple.com/guide/logicpro/use-input-monitoring-lgcpbfbefa96/mac
- `[LP-takes]` Record multiple audio takes: https://support.apple.com/guide/logicpro/record-multiple-audio-takes-lgcpb19806af/mac
- `[LP-recset]` Recording settings (file type, bit depth, overlapping recordings): https://support.apple.com/guide/logicpro/recording-settings-lgcp411dd5c8/mac
- `[LP-recproj]` Recording project settings (count-in, pre-roll, recording path): https://support.apple.com/guide/logicpro/recording-project-settings-lgcpbc10f1ea/mac
- `[LP-metro]` Use the metronome: https://support.apple.com/guide/logicpro/use-the-metronome-lgcp0534986f/mac
- `[LP-punch]` Punch in and out of audio recordings (Auto Input Monitoring): https://support.apple.com/guide/logicpro/punch-in-and-out-of-audio-recordings-lgcpb19bfd0d/mac
- `[LP-delrec]` Delete audio recordings: https://support.apple.com/guide/logicpro/delete-audio-recordings-lgcpb19f9896/mac
- `[LP-flashback]` Capture a recent audio performance (Flashback Capture): https://support.apple.com/guide/logicpro/capture-a-recent-audio-performance-lgcpa5d2f9b8/mac
- `[LP-renametrack]` Rename tracks: https://support.apple.com/guide/logicpro/rename-tracks-lgcp591273b9/mac
- `[LP-devices]` Audio Devices settings (I/O buffer, Recording Delay): https://support.apple.com/guide/logicpro/audio-devices-settings-lgcpbb81aca5/mac
- `[LP-audgen]` General Audio settings (software monitoring, plug-in latency, Low Latency Monitoring): https://support.apple.com/guide/logicpro/general-settings-lgcp0ed343a9/mac
- `[LP-pdc]` Work with plug-in latencies: https://support.apple.com/guide/logicpro/work-with-plug-in-latencies-lgcpe11997ba/mac
- `[LP-latkb]` Apple Support article 105040: Manage input monitoring latency in Logic Pro for Mac (published 2026-05-27): https://support.apple.com/en-us/105040
- `[LP-save]` Save projects (package vs folder, Save a Copy As): https://support.apple.com/guide/logicpro/save-projects-lgcpce128e82/mac
- `[LP-pmo]` Project management overview: https://support.apple.com/guide/logicpro/project-management-overview-lgcp44abbe56/mac
- `[LP-manage]` Manage project assets: https://support.apple.com/guide/logicpro/manage-project-assets-lgcpce0d70e7/mac
- `[LP-assets]` Assets project settings: https://support.apple.com/guide/logicpro/assets-project-settings-lgcp58b54e81/mac
- `[LP-consol]` Consolidate project assets: https://support.apple.com/guide/logicpro/consolidate-assets-in-a-project-lgcpce09b9d8/mac
- `[LP-cleanup]` Clean up projects: https://support.apple.com/guide/logicpro/clean-up-projects-lgcpce0efc05/mac
- `[LP-copymove]` Copy and move projects: https://support.apple.com/guide/logicpro/copy-and-move-projects-lgcpce0b8cfc/mac
- `[LP-pab]` The Project Audio Browser (overview): https://support.apple.com/guide/logicpro/project-audio-browser-overview-lgcp4d74f378/mac
- `[LP-regioninfo]` Export and import audio region information: https://support.apple.com/guide/logicpro/export-and-import-audio-region-information-lgcpb9acc272/mac
- `[LP-flex]` Overview of Flex Time and Pitch: https://support.apple.com/guide/logicpro/flex-time-and-pitch-overview-lgcp15968647/mac
- `[LP-comp]` Comping overview (Quick Swipe Comping): https://support.apple.com/guide/logicpro/comping-overview-lgcp317d758e/mac
- `[LP-lp9]` **secondary**: Apple's Logic Pro 9 User Manual, ch. 20 "Managing Audio Files", p. 624, on a third-party manual mirror (old version, not the 13.0 guide): https://www.manualsdir.com/manuals/547962/apple-logic-pro-9.html?page=624

**Cubase Pro.**

- `[CB-events]` Parts and Events: Audio Events: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_audio_events_c.html
- `[CB-clips]` Parts and Events: Audio Files and Audio Clips: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_audio_files_c.html
- `[CB-regions]` Parts and Events: Audio Regions: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_audio_regions_c.html
- `[CB-shared]` Parts and Events: Shared Copies: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_creating_shared_copies_c.html
- `[CB-repeat]` Parts and Events: Repeating Events: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_repeating_t.html
- `[CB-size]` Resizing Events with the Object Selection Tool, Normal Sizing: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_resizing_events_with_the_object_selection_tool_normal_sizing_t.html
- `[CB-sizemove]` Resizing Events, Sizing Moves Contents: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_resizing_events_with_the_object_selection_tool_sizing_moves_contents_t.html
- `[CB-nudge]` Moving Events with the Nudge Buttons: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/parts_events/parts_and_events_moving_with_the_nudge_buttons_t.html
- `[CB-snaptypes]` Project Window: Snap Types Menu: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_window/project_window_snap_types_r.html
- `[CB-zero]` Project Window: Snap to Zero Crossing: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_window/project_window_snap_to_zero_crossing_c.html
- `[CB-snappt]` Project Window: Setting the Snap Point: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_window/project_window_snap_point_setting_t.html
- `[CB-evfades]` Event-Based Fades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_event_based_c.html
- `[CB-fadedlg]` Fade Dialogs for Event-Based Fades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_event_based_dialog_r.html
- `[CB-clipfades]` Creating Clip-Based Fades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_clip_based_fades_creating_t.html
- `[CB-xfade]` Crossfades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_crossfades_c.html
- `[CB-autofade]` Auto Fades and Crossfades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_auto_fades_and_crossfades_c.html
- `[CB-envelope]` Event Volume Curves: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_event_envelopes_c.html
- `[CB-evvol]` Adjusting the Event Volume: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/fades_crossfades_and_envelopes/fades_event_envelopes_adjusting_static_event_volume_changes_t.html
- `[CB-timebase]` Editing Tempo: Track Time Base: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/editing_tempo_and_signature/editing_tempo_track_time_base_c.html
- `[CB-tb-set]` Track Handling: Defining the Track Time Base: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/track_handling/track_handling_defining_the_track_time_base_t.html
- `[CB-tb-default]` Track Handling: Defining the Default Track Time Base: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/track_handling/track_handling_track_time_base_default_defining_t.html
- `[CB-follow]` Tempo Matching Audio: Follow Tempo (formerly Musical Mode; the old URL now serves this page): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/sample_editor_tempo_matching_audio/sample_editor_tempo_matching_audio_musical_mode_c.html
- `[CB-import]` Importing Audio Files: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/importing_audio_and_midi/importing_audio_and_midi_importing_audio_files_t.html
- `[CB-compressed]` Supported Compressed Audio File Formats: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/importing_audio_and_midi/importing_audio_and_midi_supported_compressed_audio_file_formats_r.html
- `[CB-impmedia]` Pool: Importing Media (supported formats and characteristics): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_media_importing_c.html
- `[CB-impopt]` Pool: Import Options Dialog: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_import_options_dialog_r.html
- `[CB-convert]` Pool: Convert Options Dialog: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_convert_options_dialog_r.html
- `[CB-set-ev]` Settings dialog: Editing - Events & Parts (Audio, Audio - Import): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_editing_events_parts_tab_r.html
- `[CB-set-setup]` Settings dialog: Project - Setup (sample rate, bit depth, file type): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_project_setup_tab_r.html
- `[CB-v15-setup]` Cubase Pro **15.0** edition: Project Setup Dialog (sample-rate change note): https://www.steinberg.help/r/cubase-pro/15.0/en/cubase_nuendo/topics/project_handling/project_handling_project_setup_dialog_r.html
- `[CB-recenable]` Recording: Record-Enabling Tracks: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_record_enabling_tracks_t.html
- `[CB-inbus]` Recording: Selecting an Input Bus for a Track: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_input_bus_for_track_selecting_t.html
- `[CB-chconf]` Recording: Setting the Channel Configuration: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_channel_configuration_setting_track_creating_t.html
- `[CB-recaudio]` Recording: Recording Audio: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_recording_audio_c.html
- `[CB-recmodes]` Recording: Audio Record Modes: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_record_modes_r.html
- `[CB-punch]` Recording: Activating Recording Automatically (punch in): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_activating_automatically_t.html
- `[CB-prerec]` Recording: Specifying an Audio Pre-Record Time: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_specifying_an_audio_prerecord_time_t.html
- `[CB-recfx]` Recording: Recording Audio with Effects: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_recording_with_effects_c.html
- `[CB-undo]` Recording: Undoing Recording: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_undoing_recording_t.html
- `[CB-crash]` Recording: Recovering Audio Recordings after System Failure: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_recovering_audio_recordings_after_system_failure_c.html
- `[CB-recfolder]` Recording: Setting the Audio Record Folder: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_audio_setting_the_audio_record_folder_t.html
- `[CB-monitor]` Recording: Monitoring (intro): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_monitoring_c.html
- `[CB-monvia]` Recording: Monitoring via Cubase: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_monitoring_via_cubase_t.html
- `[CB-adm]` Recording: ASIO Direct Monitoring: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/recording/recording_asio_direct_monitoring_t.html
- `[CB-set-rec]` Settings dialog: Transport - Recording: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_transport_recording_tab_r.html
- `[CB-set-gen]` Settings dialog: Transport - General (Constrain Delay Compensation, punch): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_transport_general_tab_r.html
- `[CB-set-metro]` Settings dialog: Transport - Metronome (count-in): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_transport_metronome_tab_r.html
- `[CB-set-adv]` Settings dialog: Audio - Advanced (latency, Adjust for Record Latency, Record Shift): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_audio_advanced_tab_r.html
- `[CB-set-autofade]` Settings dialog: Editing - Auto Fades: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/settings_dialog/settings_dialog_editing_auto_fades_tab_r.html
- `[CB-constrain]` VST Instruments: Constrain Delay Compensation: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/vst_instruments/vst_instruments_constrain_delay_compensation_c.html
- `[CB-kb-asioguard]` Steinberg Help Center article "Details on ASIO-Guard in Cubase and Nuendo" (vendor; no version or date stated): https://www.steinberg.help/r/details-on-asio-guard-in-cubase-and-nuendo
- `[CB-lanes]` Track Handling: Lanes, Takes, and Overlapping Events: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/track_handling/track_handling_lanes_working_with_c.html
- `[CB-comp]` Track Handling: Assembling a Perfect Take: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/track_handling/track_handling_perfect_take_assembling_t.html
- `[CB-algos]` Time Stretch and Pitch Shift Algorithms: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/time_stretch_and_pitch_shift_algorithms/time_stretch_and_pitch_shift_algorithms_about_c.html
- `[CB-dop]` Direct Offline Processing (chapter intro): https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/direct_offline_processing/direct_offline_processing_c.html
- `[CB-projfiles]` Project Handling: Project Files and Project Locations: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_handling/project_handling_about_project_files_c.html
- `[CB-archive]` Project Handling: Preparing Archives: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_handling/project_handling_preparing_archives_t.html
- `[CB-backupopt]` Project Handling: Back up Project Options Dialog: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/project_handling/project_handling_back_up_project_options_r.html
- `[CB-poolcols]` Pool: Pool Window Columns: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_window_columns_r.html
- `[CB-missing]` Pool: Missing Files: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_files_missing_about_c.html
- `[CB-resolve]` Pool: Resolve Missing Files Dialog: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_resolve_missing_files_dialog_r.html
- `[CB-unused]` Pool: Removing Unused Clips from the Pool: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_clips_deleting_removing_unused_clips_from_the_pool_t.html
- `[CB-delfiles]` Pool: Deleting Files from the Hard Disk: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/pool/pool_clips_deleting_deleting_files_from_the_hard_disk_t.html
- `[CB-fx-cyclefile]` `secondary`: Steinberg user forum thread "Cycle Recording Workflow and Confusing Results" (Cubase 15 Pro; a user's reply, no staff reply): https://forums.steinberg.net/t/cycle-recording-workflow-and-confusing-results/1039079

**REAPER.**

- `[RP]` REAPER User Guide 7.86, one HTML page; cited by section: https://dlx.reaper.fm/userguide/html/
- `[RP-wn]` Official changelog (whatsnew.txt), v0.x to v7.86; searched for paths, missing media, peaks, fades, timebase, sample rate, loop recording, lanes, Save As: https://www.reaper.fm/whatsnew.txt
- `[RP-api]` ReaScript API help: GetMediaItemInfo_Value, GetMediaItemTakeInfo_Value, GetSetMediaItemTakeInfo_String, GetMediaTrackInfo_Value (record and timebase fields), Get/SetItemStateChunk: https://www.reaper.fm/sdk/reascript/reascripthelp.html
- `[RP-sdk]` Developer/SDK index, checked for a .RPP format document (none linked): https://www.reaper.fm/sdk/
- `[RP-blog]` `secondary`: The REAPER Blog (unofficial), "Recording Latency Manual Offset in REAPER", 2018: https://reaper.blog/2018/11/rec_latency_offset/
- `[RP-tuts]` `secondary`: Envato Tuts+, "How to Use Reaper Tempo, Grid, and Snap Settings", 2023: https://music.tutsplus.com/how-to-use-reaper-tempo-grid-and-snap-settings--cms-107661t

**FL Studio.**

- `[FL-clip]` Manual, Playlist > Audio Clips: Audio Clip Focus, Working with Audio Clips, Clip Properties, Channel Settings, Volume Envelopes & Controls, Declicking Options: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist_audioclip.htm
- `[FL-sampler]` Manual, Channel Settings > Sampler: Content (Keep on disk, Resample, Load regions), Declicking, Tools, Precomputed effects, Time stretching / Pitch shifting, Sample View: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/chansettings_sampler.htm
- `[FL-playlist]` Manual, Playlist: snap, clip placing, resizing, slip and slice tools, Clip Menus, Playlist Clip Focus > Audio, consolidate/export, track modes, Time markers: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/playlist.htm
- `[FL-recaudio]` Manual, Audio Recording: prerequisites, Playlist recording procedure, Playlist Loop Recording, Edison procedure, internal recording: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/recording_audio.htm
- `[FL-trackprops]` Manual, Mixer Track Properties: recording pickup, input delay compensation, Delay audio output, Bypass track latency compensation, PDC: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_trackprops.htm
- `[FL-mixmenu]` Manual, Mixer Menu: Disk recording submenu, Plugin delay compensation: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_mixermenu.htm
- `[FL-mixer]` Manual, Mixer Functions: track arm switch: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer.htm
- `[FL-io]` Manual, Audio Input/Output Routing: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/mixer_iorouting.htm
- `[FL-audioset]` Manual, Audio Settings: device, sample rate, buffer, Playback tracking, Resample quality, Triple buffer: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/envsettings_audio.htm
- `[FL-toolbar]` Manual, Toolbar panels: Record button, Recording filter, Count-in, Metronome, Wait for input, Blend, Loop recording: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/toolbar_panels.htm
- `[FL-edison2]` Manual, Edison Recording Options (record modes, loop recording): https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/plugins/Edison_2.htm
- `[FL-wav]` Manual, MS Waveform File (*.wav): https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_sample_wav.htm
- `[FL-browser]` Manual, File Browser: file types, Current Project, extra search folders: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/browser.htm
- `[FL-export]` Manual, Save/Export file formats: sample rate, interpolation, bit depth, formats: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_save_export.htm
- `[FL-filemenu]` Manual, File Menu: Save, Save to new project folder, Export > Zipped loop package, Project data files: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/menu_file.htm
- `[FL-projset]` Manual, Project General Settings: Project data folder, Copy used samples, Time settings/PPQ, Playlist crossfades: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/songsettings_settings.htm
- `[FL-flp]` Manual, FL Studio Project File (.flp) and Zipped (.zip): https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_project.htm
- `[FL-openflp]` Manual, Open .flp (missing-file search order): https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/fformats_open_flp.htm
- `[FL-missing]` Manual, Troubleshooting: Missing Plugins or Files: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/app_files.htm
- `[FL-tools]` Manual, Tools menu: Macros, Delete unused files, Cancel recording: https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/menu_tools.htm
- `[FL-new]` Manual, What's New (FL Studio 2026.1–2026.2.3): https://www.image-line.com/fl-studio-learning/fl-studio-online-manual/html/basics_new.htm
- `[FL-releases]` Image-Line release history, 2026.2.1 back to 2025.1.x (first part of the page): https://www.image-line.com/fl-studio/releases
- `[FL-rel24]` Image-Line release history, FL Studio 2024.1 change list: https://www.image-line.com/fl-studio-news/history/fl-studio-2024-1
- `[FL-kvr121]` secondary: KVR Audio news on FL Studio 12.1.2 (new-in-12.1 list), 18 Aug 2015: https://www.kvraudio.com/news/image-line-updates-fl-studio-to-v12-1-2-30760
- `[FL-fmulti]` secondary: Image-Line user forum, multichannel WAV import thread, Nov 2024: https://forum.image-line.com/viewtopic.php?p=1975419
- `[FL-fstretch]` secondary: Image-Line user forum, audio clips and BPM change, Jul 2025: https://forum.image-line.com/viewtopic.php?p=2017303
- `[FL-frate]` secondary: Image-Line user forum, 44.1 vs 48 kHz thread, Jan 2024: https://forum.image-line.com/viewtopic.php?p=1925856
- `[FL-fcomp]` secondary: Image-Line user forum, comping / multi-take feature request, Aug 2026: https://forum.image-line.com/viewtopic.php?p=2069279
- `[FL-pyflp-smp]` secondary: PyFLP reference, Sampler channel (sample_path, content, stretching): https://pyflp.readthedocs.io/en/latest/reference/channel/sampler.html
- `[FL-pyflp-pl]` secondary: PyFLP reference, Playlist items: https://pyflp.readthedocs.io/en/latest/reference/arrangement/playlist.html

**Pro Tools.**

- `[PT-wn2611]` What's New in Pro Tools 2026.11 (created 2026-10-12): ch. 2 Extensions, ch. 3 Stem Separator, ch. 5 Auto-Color Alternate Takes: https://resources.avid.com/SupportFiles/PT/Whats_New_in_Pro_Tools_2026.11.pdf
- `[PT-sc2510]` Pro Tools Shortcuts Guide 2025.10: Recording, Editing/Nudging/Trimming, Clip Gain, Track Compositing, Fades, Fades Dialogs, Import Audio Dialog, Drag and Drop: https://resources.avid.com/SupportFiles/PT/Pro_Tools_Shortcuts_2025.10.pdf
- `[PT-wn2410]` What's New in Pro Tools 2024.10: ch. 4 drag clips to AAX plugins, ch. 5 MIDI Playlists, Input Monitoring on Instrument Tracks, MIDI Delay Compensation, ch. 7 Fades in Clip Groups: https://resources.avid.com/SupportFiles/PT/Whats_New_in_Pro_Tools_2024.10.pdf
- `[PT-intro]` Introduction to Pro Tools (Avid guide, 2021, part 9329-66262-00 REV A): Recording, Punching In and Input Monitor Modes, Importing, Editing Audio, Tick-Based and Sample-Based Time, Elastic Audio: https://resources.avid.com/SupportFiles/PT/Intro_to_Pro_Tools.pdf
- `[PT-wn2011]` What's New in Pro Tools 2020.11: Import QuickTime/AAC/MXF OP1a audio, Bounce Final Destination: https://resources.avid.com/SupportFiles/PT/Whats_New_in_Pro_Tools_2020.11.pdf
- `[PT-wn1801]` What's New in Pro Tools 2018.1: Target Playlist chapter: https://resources.avid.com/SupportFiles/PT/Whats_New_in_Pro_Tools_2018.1.pdf
- `[PT-rn126]` KB: Pro Tools 12.6 Release Notes (features and fixes): https://kb.avid.com/pkb/articles/ReadMe/Pro-Tools-12-6-Release-Notes
- `[PT-wn10]` What's New in Pro Tools 10.0 (2011): ch. 2 system capabilities, ch. 3 Save Session Copy, ch. 4 Real-Time Fades and Clip-Based Gain: https://resources.avid.com/SupportFiles/attach/Pro_Tools/10.0/ENGLISH/Whats_New_in_Pro_Tools_10.pdf
- `[PT-menus10]` Pro Tools Menus Guide 10.0 (2011): chs. 3 File, 4 Edit, 6 Track, 7 Clip, 10 Options, 11 Setup, 15 Clip List: https://resources.avid.com/SupportFiles/attach/Pro_Tools/10.0/ENGLISH/Menus_Guide.pdf
- `[PT-gloss10]` Pro Tools Glossary 10.0 (2011): clip, nondestructive editing, whole-file clips: https://resources.avid.com/SupportFiles/attach/Pro_Tools/10.0/ENGLISH/Glossary.pdf
- `[PT-kb-types]` KB: Pro Tools Audio File Type and Session Support (updated 2023-03-24): https://kb.avid.com/pkb/articles/en_US/Knowledge/Pro-Tools-Audio-File-Type-and-Session-Support
- `[PT-kb-relink]` KB: How to relink missing files in Pro Tools (updated 2022-06-20): https://kb.avid.com/pkb/articles/en_US/How_To/Relink-missing-files-in-Pro-Tools
- `[PT-kb-hwi]` KB: How to determine your Hardware Insert Delay (updated 2026-07-09): https://kb.avid.com/pkb/articles/en_US/How_To/How-To-Determine-Your-Hardware-Insert-Delay
- `[PT-kb-db]` KB: How to delete Pro Tools preferences and database files (updated 2026-08-01): https://kb.avid.com/pkb/articles/en_US/How_To/How-to-delete-Pro-Tools-preferences-and-database-files
- `[PT-kb-round]` KB: What is sample rounding in Pro Tools (updated 2025-11-12): https://kb.avid.com/pkb/articles/en_US/Knowledge/en430955
- `[PT-kb-engine]` KB: The current playback engine does not support a sample rate of... (updated 2022-10-14): https://kb.avid.com/pkb/articles/en_US/Knowledge/The-current-playback-engine-does-not-support-a-sample-rate-of
- `[PT-kb-atmos]` KB: Pro Tools and the Dolby Atmos Renderer FAQ (updated 2026-04-28): sample rates, latency domains: https://kb.avid.com/pkb/articles/en_US/Knowledge/Pro-Tools-and-the-Dolby-Atmos-Renderer-FAQ
- `[PT-kb-upgrade]` KB: Pro Tools Upgrade Best Practices (updated 2025-07-07): https://kb.avid.com/pkb/articles/en_US/Knowledge/Pro-Tools-Upgrade-Best-Practices
- `[PT-sos-missing]` secondary: Sound On Sound, "Pro Tools: Locating Missing Files" (Nov 2024): https://www.soundonsound.com/techniques/pro-tools-locating-missing-files
- `[PT-sos-rec]` secondary: Sound On Sound, Pro Tools record modes (Nov 2026; only the free part was readable): https://www.soundonsound.com/techniques/pro-tools-record-modes

**Studio One (Fender Studio Pro).**

- `[FS-audiotracks]` Audio Tracks: track creation, channel format, input selection, record enable, monitor enable, Tempo mode: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Audio_Tracks.htm
- `[FS-activrec]` Activating Recording: manual record, Record Panel, Precount, Preroll, Postroll, Auto Punch: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Activating_Recording.htm
- `[FS-looprec]` Loop Recording on Audio Tracks: takes, Record Takes to Layers, Unpack Takes: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Loop_Recording_on_Audio_Tracks.htm
- `[FS-recformat]` Audio Recording Format: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Audio_Recording_Format.htm
- `[FS-metro]` Metronome Control: setup window, Precount, click options, Render: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Metronome_Control.htm
- `[FS-cue]` Cue Mixes and Low-Latency Monitoring: cue mixes, Direct Monitoring on Main Output: https://fenderstudiopromanual.fender.com/en/Content/Recording_Topics/Cue_Mixes_and_Low-Latency_Monitoring.htm
- `[FS-device]` Set Up Your Audio Device: buffer sizes, Monitoring Latencies, Plug-in Use with Native Low-Latency Monitoring, Monitoring Mode Attributes, Process Precision: https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Set_Up_Your_Audio_Device.htm
- `[FS-io]` Audio Device Input/Output Setup: software I/O channels, Audio I/O Setup menu, default I/O setup: https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Audio_Device_Input_Output.htm
- `[FS-advanced]` Advanced Options: Editing, Automation, Audio, MIDI, Console: https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Advanced_Options.htm
- `[FS-newsession]` Creating a New Session: Session Location, Sample Rate, Resolution, Timebase, File Import, Stretch Audio Files to Session Tempo: https://fenderstudiopromanual.fender.com/en/Content/Setup_Topics/Creating_a_New_Session.htm
- `[FS-events]` Events: Tool and Event Snapping, Moving (Spot), Sync Points, Merging, Event Icons: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Events.htm
- `[FS-clips]` Clips and Clip Gain Curves: About Clips, Clip Versions, Clip Gain Curve: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Clips_and_Clip_Gain_Curves.htm
- `[FS-common]` Common Editing Actions: crossfades, slip, nudge, duplicate, Loop tool, Audio Parts: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Common_Editing_Actions.htm
- `[FS-tools]` Arrange View Mouse Tools: Arrow (fades, volume, sizing), Range, Split: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Arrange_View_Mouse_Tools.htm
- `[FS-inspector]` Track and Event Inspectors: Track Inspector, Event Inspector, File Tempo approval, Event Effects: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Track_and_Event_Inspectors.htm
- `[FS-grid]` The Grid; Quantize Panel: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/The_Grid.htm
- `[FS-stretch]` Timestretching: track Tempo modes, File Tempo, material modes, cache: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Timestretching.htm
- `[FS-bend]` Transient Detection and Editing (Audio Bend, quantize, slicing): https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Transient_Detection_and.htm
- `[FS-comping]` Comping: https://fenderstudiopromanual.fender.com/en/Content/Editing_Topics/Comping.htm
- `[FS-duplicate]` Quickly Duplicating Events: https://fenderstudiopromanual.fender.com/en/Content/Arranging_Topics/Quickly_Duplicating_Events.htm
- `[FS-pdc]` Automatic Plug-In Delay Compensation (Mixing chapter): https://fenderstudiopromanual.fender.com/en/Content/Mixing_Topics/Automatic_Plug-In_Delay.htm
- `[FS-delay]` Manual Audio Track Delay: https://fenderstudiopromanual.fender.com/en/Content/Mixing_Topics/Manual_Audio_Track_Delay.htm
- `[FS-files]` Files Tab: supported formats, drag to Arrange, Preview Player, file operations: https://fenderstudiopromanual.fender.com/en/Content/The_Browser_Topics/Files_Tab.htm
- `[FS-pool]` Pool Tab: navigation, file-management menu, importing to the Pool, backing up: https://fenderstudiopromanual.fender.com/en/Content/The_Browser_Topics/Pool_Tab.htm
- `[FS-save]` Saving Options: Save, Save As, Save to New Folder, Save New Version, Convert To, Autosave, Ask to Copy External Files: https://fenderstudiopromanual.fender.com/en/Content/Saving,%20Import%20and%20Export/Saving%20Options.htm
- `[FS-zip]` Zip export and import: https://fenderstudiopromanual.fender.com/en/Content/Saving,%20Import%20and%20Export/Zip_export_and_import.htm
- `[FS-kb-missing]` KB "Studio One 6: Why is my song telling me that there are missing files?" (updated 2025-12-30): https://support.presonus.com/hc/en-us/articles/9168067437069-Studio-One-6-Why-is-my-song-telling-me-that-there-are-missing-files
