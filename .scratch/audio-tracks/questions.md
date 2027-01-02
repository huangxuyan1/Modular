# Grilling prep: audio tracks and recording

Type: research (the ready frontier for a grilling that has not started)
Date: 2026-12-18
Status: nothing here is decided. Every recommendation is a leaning for the user to
accept, change or reject.

The questions a grilling of the roadmap's "audio tracks and recording" claim would put
first, in the form `AGENTS.md` asks for: numbered, each with a musician's scenario and a
recommendation, labelled `[Modular]` (the DAW system, proved through `daw_cli`) or
`[GUI app]` (the DAW's window). Prerequisites and unresolved facts are kept apart at the
end. The survey behind each "Survey:" line is [research.md](research.md); what Modular has
today is [facts.md](facts.md). Section and tag references point there.

The scope leads, and it leads big: the user rejects minimal first cuts, so Q1 proposes
the largest claim that can still be specified in full and split into tickets that run in
parallel. A smaller cut is offered only as the alternative.

## Decision tree

```
Q1 scope ─┬─ signal path:  Q2 backend ── Q3 input ── Q4 capture ──┬─ Q5 alignment
          │                                                       └─ Q6 monitoring
          │                Q7 metronome and count-in
          ├─ the clip:     Q8 track kinds ── Q9 time base ──── R1 time in the anchor
          │                Q10 overlaps ── Q11 fades ── Q12 gain ── Q13 looping
          │                Q14 one clip node
          ├─ media:        Q15 formats ── Q16 sample rate ── Q17 copy on import
          │                Q18 what a link holds ── Q19 missing and moved files
          │                Q20 collect and clean up ── Q21 memory or disk
          ├─ recording:    Q22 commands ── Q23 loop takes ── Q24 recorded format
          │                Q25 a recording the tests can replay
          ├─ window:       Q26
          └─ words:        Q27
```

Questions marked R in the last section open only once their parent is answered; their
recommendations are drafted so the second round can go fast.

## Round 1: the ready frontier

### Scope

**❓ Q1. [Modular] How big is the claim?**

*Scenario.* A guitarist opens an empty project, drags in a drum loop at 44.1 kHz,
records three passes of a guitar part over bars 9–16 with the loop on and a one-bar
count-in, hears themself through the track while recording, keeps the second pass,
fades it out, saves, zips the folder and sends it to a friend, whose machine plays it
exactly as heard and lets them move the clip.

➡️ *Recommendation: one ambitious claim with all of that in it,* split into about twenty
tickets: audio clips (play, trim, split, copy, fades, gain, loop), import of the common
formats at any rate, recording with arming, input choice, monitoring, count-in and
metronome, loop recording into takes, latency alignment, a project folder that collects
its media, missing and moved files, and the window's views of all of it. It brings the
callback-driven backend forward (Q2), since recording cannot be aligned or monitored
without it. Proposed claim:

> Audio recorded or imported into a project plays back on the timeline exactly where it
> was heard, at every block size, and the project folder alone is enough for another
> machine to play and edit it.

Proposed falsifier: a test signal fed as the sound card's input and recorded through a
simulated device with a known round-trip latency lands off its beat by even one frame; a
looped recording's takes differ at two block sizes; a bounce changes after save and
reopen in a fresh process, or after the project folder is moved; an imported file at
another rate plays at the wrong speed; a linked file is written as an absolute path or
outside the project folder without a warning; a recorded or imported file is read as
project state rather than source material; a DAW word reaches the kernel or the
workspace.

*Alternative:* two claims, "audio clips and import" first, then "recording", which keeps
the backend out of the first. *Out, as the milestone says:* time-stretching, punch-in,
comping; also freeze, a sampler, multichannel beyond stereo, ASIO and a Mac build.

### Signal path

**❓ Q2. [Modular] Does recording bring the callback-driven backend with it?**

*Scenario.* A singer monitors their voice through the track while recording. With
today's output (WinMM `waveOut`, eight 512-frame buffers, about 85 ms queued; facts §4)
they hear themself a tenth of a second late, and nothing knows the device's latency, so
the take cannot be placed where they sang it.

➡️ *Recommendation: yes.* WASAPI, shared mode and event-driven, with capture and render
on one device driven from one thread; IAudioClient3's smaller shared periods where the
driver offers them. Map ticket 08 already drove the shipped Engine from a WASAPI
callback bit-exactly (facts §4). The roadmap's separate backend entry shrinks to what is
left: the lock-free swap under the callback and the milestone's 256-sample bar. ASIO and
exclusive mode wait (unresolved fact U2). *Survey:* seven of the eight give recordings a
user offset beside the driver's latency, and seven offer a low-latency monitoring mode
(Bitwig's was not found); Live and REAPER document applying the reported latency
automatically (research.md, pattern 11).

**❓ Q3. [Modular] Where does the sound card's input enter the project?**

*Scenario.* A track records input channels 3 and 4 of an eight-input interface while
another records channel 1.

➡️ *Recommendation: a main input node in the project graph that holds no device,* the
mirror of today's main output: whatever runs the Engine fills it with each block's input
before `process()`, as Play reads the main output after it (facts §4). It has one audio
output per input channel; a track's input chooser is a small node inside the track
picking one channel or a pair from it. The device stays outside the graph, as the
foundations ask. A test fills the same node from a file, so recording runs offline and
bit-exactly (Q25). *Alternative:* the app captures from the device and writes files
itself, outside the graph; simpler, but recording then has no frame in the graph's time
and is not testable through the Engine.

**❓ Q4. [Modular] What records: a node in the track, or the app?**

*Scenario.* While a take records, the user adds a clip to another track, which
recompiles the graph (ADR-0011). Not one input frame may be lost, and the take must start on the frame
of the beat it was armed for.

➡️ *Recommendation: a recorder node inside each armed track,* following the transport as
clips do, so it starts and stops on exact frames and survives a recompile as a running
node. It hands blocks to a writer off the block loop, which streams them to a file in
the project folder as they come (a crash keeps what was recorded, as Cubase does), and
the session adds the take as a clip by command when recording stops. The graph editor's
`WavRecorderNode`, which holds a whole take in memory and writes it on the processing
thread (facts §2), is not reused as it is.

**❓ Q5. [Modular] How does a recorded take line up with what was heard?**

*Scenario.* A drummer plays along to the song through a plugin-heavy mix with 20 ms of
delay compensation; the interface adds 6 ms out and 5 ms in. Their snare must land on
the beat in the arrangement.

➡️ *Recommendation: shift every take by the whole round trip,* computed, not guessed:
the device's reported input and output latency, plus the delay compensation in force on
the path the player heard, plus a manual offset in samples per machine and device, kept
with the machine's settings and never in the project, as the sound device's setting is
the session's today (facts §4, §7); the DAW has no settings file that outlives a
session yet. A
`device measure` command plays a click and listens for it through a loopback cable to
set that offset. The shift goes into the take clip's start and content offset, so the
file holds the raw input and the shift is visible and editable. *Survey:* Live applies
the reported latency plus Driver Error Compensation, measured by a built-in lesson, and
its default Keep Monitoring Latency places a take where the performer heard it through
Live; REAPER applies driver-reported latency plus manual offsets measured with a loopback
ping, and can keep the delay-compensated monitoring in the take; Cubase has Record Shift;
Logic a Recording Delay; Studio One a Record Offset in samples; Bitwig a Recording
Offset; FL Studio an input delay compensation measured by recording the metronome
(research.md, Alignment).

**❓ Q6. [Modular] How does a player hear themself?**

*Scenario.* A guitarist with an amp-simulator plugin wants to hear the amp while
recording, and to hear the previous take, not the guitar, when the song plays back
before the punch.

➡️ *Recommendation: software monitoring through the track's own chain and strip,* with
three modes per track, **off**, **auto** and **on**, auto by default: auto hears the
input while armed and stopped or recording, and the track's clips during playback
(Live's and Bitwig's Auto, Logic's Auto Input Monitoring, Cubase's tape machine style,
REAPER's tape auto, Pro Tools' Auto Input, FL Studio's When armed). A session-wide
**low-latency monitoring** switch drops delay compensation, and any effect above a
threshold, on armed tracks only, as PR 119's note promised for this claim, and as
Live's Reduced Latency When Monitoring, Logic's Low Latency Monitoring, Cubase's
Constrain Delay Compensation and Studio One's Native Low-Latency Monitoring do. Hardware
direct monitoring is the interface's business and needs nothing from Modular.

**❓ Q7. [Modular] Is there a metronome and a count-in?**

*Scenario.* A bassist presses record at bar 9 and wants one bar of clicks first, in the
song's 6/8, and no clicks in the bounce.

➡️ *Recommendation: yes, both, in this claim.* A metronome node that follows the
transport and reads the time signatures (ADR-0006 already says a metronome would read
them), sounding through the device beside the song as an audition does, never through
the main output, so a bounce never holds it. Its on/off, level and count-in bars are
project settings, so a project reopens counting in as it was left. The count-in is
pre-roll of whole bars before the record beat, with the transport running from that
earlier beat. *Survey:* Live, Logic, Cubase, REAPER, FL Studio and Studio One count in
by bars and Pro Tools has a count-off; Bitwig has pre-roll only (research.md,
Recording).

### The clip

**❓ Q8. [Modular] Is an audio track a new kind of track, or can any track hold audio
clips?**

*Scenario.* A producer bounces a MIDI drum part to audio and wants the audio on the same
track, through the same effects, with the MIDI clip muted beside it.

➡️ *Recommendation: any track can hold audio clips.* A track's audio clips are mixed and
added to its instrument's output before its effect chain and strip; a track with no
instrument simply has no MIDI clips. So the Track role stays as it is, and only rule 2
(the instrument's shape) and rule 4 (clips found by type) learn the second clip node
(facts §5). *Survey:* REAPER has no track types at all; Bitwig has hybrid tracks; Live,
Logic, Cubase, Pro Tools and Studio One keep audio tracks and instrument tracks apart.
*Alternative:* separate audio tracks with no instrument, as most DAWs do.

**❓ Q9. [Modular] What does a tempo change do to an audio clip?**

*Scenario.* A vocal recorded at 120 bpm sits at bar 17. The user then slows the song to
100 bpm.

➡️ *Recommendation: its start stays on its beat and its audio plays at its own speed,*
so its end moves to a later beat. The clip keeps its start in beats, like every other
position (ADR-0006), and its content offset and length in the file's frames: positions
in source material, not on the timeline. No linear (seconds) time base in this claim;
locking a clip to clock time is a later option. *Survey:* all eight can do this: Live
with Warp off, Bitwig's Raw, Logic with Flex off, Cubase's musical tracks, REAPER's
"Beats (position only)", FL Studio's default (inferred), Pro Tools' tick-based tracks and
Studio One's default Follow. Pro Tools' audio tracks default to clock time instead, and
Cubase, REAPER and Pro Tools offer a clock-time base per track (research.md, pattern 2).
ADR-0006's "nothing saved holds … a time in seconds" needs a sentence saying an offset
into source material is not a time on the timeline (facts §10).

**❓ Q10. [Modular] What plays where two audio clips on one track overlap?**

*Scenario.* The user drags take 2 so that it overlaps the end of take 1 by half a beat.

➡️ *Recommendation: the later-starting clip wins over the overlap,* the earlier one
falling silent under it, and a crossfade over the overlap is one command away (Q11).
Overlapping MIDI clips keep mixing as they do today. *Survey:* Live, Logic, Cubase and
Pro Tools play one audio clip at a time, the front or later one heard, and so does Studio
One unless a track's Play Overlaps is on; REAPER makes it a per-project choice; FL Studio
crossfades overlaps (research.md, pattern 3).

**❓ Q11. [Modular] Which fades and crossfades?**

*Scenario.* A recorded take starts in the middle of a breath and clicks at its cut.

➡️ *Recommendation: per clip, a fade-in and a fade-out, each a length in beats and a
shape (linear, equal power, S-curve, or a curve with a tension, like the lanes'), plus a
short automatic anti-click fade at every clip edge that a fade does not cover* (a few
milliseconds, a node policy). `clip crossfade` sets matching fades across an overlap.
Fades are computed while playing, block-size invariant, and saved in the clip. *Survey:*
fades are clip properties in every DAW; Live's 4 ms edge fades, Cubase's auto fades
(1–500 ms), REAPER's default fades on new items, Bitwig's Auto-Fade and FL Studio's
10 ms declick cover clicks automatically (research.md, pattern 4).

**❓ Q12. [Modular] Clip gain: one value, or a curve?**

*Scenario.* A loud chorus take needs 4 dB less, and one plosive needs a dip.

➡️ *Recommendation: one gain value per clip, in dB, in this claim;* a curve inside a clip
waits. A dip is made with a split and a second gain, or with the track's volume lane,
which the automation claim built. *Survey:* Logic and FL Studio have one value per clip;
Live (whose envelope can only reduce), Bitwig, Cubase, REAPER, Pro Tools and Studio One
add an envelope (research.md, pattern 5). *Alternative:* a gain curve now, drawn with the
lane machinery.

**❓ Q13. [Modular] Can a clip loop its content?**

*Scenario.* A two-bar drum loop should fill bars 1–16 without sixteen copies.

➡️ *Recommendation: yes.* A clip whose window is longer than its file plays the file again
from its loop start, sample-exact; with looping off, the clip ends at its file's end. The
same switch on MIDI clips is a separate, small question. *Survey:* Logic, Bitwig, REAPER,
Pro Tools and Studio One loop inside a clip; Live only when the clip is warped; Cubase and
FL Studio make copies (research.md, Comparison).

**❓ Q14. [Modular] One clip node, or small nodes?**

*Scenario.* A later claim plays a rendered file in place of a missing plugin (PR 119's
"surviving missing plugins"); it needs a file player too.

➡️ *Recommendation: one primitive audio clip node* that follows the transport and plays a
window of a linked file with its fades, gain and loop, beside the MIDI clip node, because
a split or a copy must carry all of it and every DAW treats them as one clip. The stand-in
for a missing plugin is the same node with a window over the whole song. The user's lean
toward small primitives, from the walking-skeleton grilling, is met by keeping the
track's mixing, input and recorder in their own nodes. *Alternative:* a file player node
plus fade and gain nodes, grouped in a clip supernode.

### Media

**❓ Q15. [Modular] Which file formats can be imported?**

*Scenario.* A collaborator sends an MP3 reference, a FLAC loop and a 24-bit WAV vocal.

➡️ *Recommendation: WAV (PCM 8–32-bit, 32/64-bit float, extensible, BWF), AIFF, FLAC,
MP3 and Ogg Vorbis,* decoded by small permissive libraries (dr_wav, dr_flac, dr_mp3,
stb_vorbis; U3), and each written into the project folder as a WAV at import (Q16, Q17),
so a receiver needs no decoder and the player reads one format. *Survey:* all eight take
WAV, AIFF and MP3; all but Pro Tools take FLAC (FL Studio's by a secondary source); six
take Ogg Vorbis. Cubase, Pro Tools and Studio One convert compressed files into the
project at import, and Live decodes them to a cache (research.md, pattern 6).

**❓ Q16. [Modular] What happens to a file at another sample rate, and does a project have
a rate?**

*Scenario.* A 44.1 kHz drum loop goes into a 48 kHz project.

➡️ *Recommendation: convert at import, never while playing.* The copy written into the
project folder (Q17) is resampled once, with a high-quality converter, to the project's
rate, so playback is a plain frame read and bit-exact at every block size. The project
keeps 48 kHz in this claim, but stores its rate, so a later claim can offer others and
convert on open. *Survey:* Live and REAPER resample while playing, and Live says its
playback is then not bit-transparent and recommends converting before import; Logic,
Cubase and Pro Tools convert at import (an option in the first two), and Logic and Cubase
say an unconverted file plays at the wrong pitch; Studio One flags such clips and
converts on request (research.md, pattern 7). *Alternative:* resample while playing and
keep the original file untouched.

**❓ Q17. [Modular] Does import copy the file into the project folder?**

*Scenario.* The user imports a sample from a library on another drive, then sends the
project folder to a friend.

➡️ *Recommendation: always copy.* Import writes the converted WAV into the project
folder's `audio/` and recording writes into `recordings/`, so every link a project makes
is inside its own folder and a received folder is complete, which is the user's own
pain point (facts §8). A project not yet saved keeps its media in a session folder of
its own until the first Save, which moves it beside the project file. *Survey:* Logic,
Cubase, REAPER and Pro Tools offer copy-on-import as a setting; Live, Bitwig, FL Studio
and Studio One reference imported files by default; all record into a folder inside the
project, and Live keeps an unsaved project's recordings in a temporary folder until the
first save. Avid advises keeping all media inside the session folder (research.md,
patterns 8 and 12). *Alternative:* reference in place, with a collect command (Q20).

**❓ Q18. [Modular] What does a link to an audio file hold?**

*Scenario.* A receiver's project folder has a different `take-3.wav` than the sender's,
from another song.

➡️ *Recommendation: the relative path, plus the file's frame count, rate, channel count
and a content hash.* Open compares them and, on a mismatch, warns and plays silence, as
for a missing file, instead of playing the wrong audio. The clip's window keeps its
length in frames, so a clip whose file is missing can still be drawn, moved, trimmed and
saved back unchanged (ADR-0007). *Survey:* no surveyed DAW documents a content hash. Pro
Tools alone relinks by a File ID as well as the name; Live does not check that a relinked
file is the original; REAPER checks peak files by modification time; Cubase's Pool shows
each clip's length, rate and origin time (research.md, pattern 13).

**❓ Q19. [Modular] What happens when a file is missing or has moved?**

*Scenario.* The user renames the project's `audio/` folder by mistake and reopens the
song.

➡️ *Recommendation: the project opens, the clip plays silence and says so* (ADR-0007),
then a `media` view lists every linked file with its state, and `media find <folder>`
searches a folder by name and accepts a candidate only when its hash matches; `media
relink <file> <new file>` replaces one by hand. Found files are copied into the project
folder (Q17). *Survey:* Live's automatic search, Cubase's Resolve Missing Files,
Bitwig's Files tab, Pro Tools' Relink window, FL Studio's search folders and REAPER's
prompt all search by name; Cubase maps the rest once one is found; Live's offline clips play silence
(research.md, pattern 13).

**❓ Q20. [Modular] Collecting and cleaning up.**

*Scenario.* An old project links a soundfont in `../shared/`; another holds forty
discarded takes.

➡️ *Recommendation:* `media collect` copies every linked file outside the project folder,
soundfonts included, into it and relinks them; Save warns, without refusing, while any
link leaves the folder. `media unused` lists files in the project's media folders that no
node links, and `media clean` sends them to the recycle bin after one confirmation.
**Undo never deletes a file:** undoing a recording removes its clip and leaves the file.
*Survey:* Live's Collect All and Save, Logic's Consolidate, Cubase's Prepare Archive,
Bitwig's Collect and Save, Studio One's Copy External Files, REAPER's Save As with media,
Pro Tools' Save Copy In and FL Studio's zip; every DAW finds unused files; undo of a
recording keeps its file in Cubase (the Pool's Trash), Logic and FL Studio (until quit)
(research.md, patterns 8 and 14).

**❓ Q21. [Modular] Does audio live in memory or stream from disk?**

*Scenario.* The milestone's scale: 16 tracks of 5 minutes, at 48 kHz.

➡️ *Recommendation: in memory in this claim,* each file loaded once and shared by every
clip on it (ADR-0007 left sharing undesigned), as 32-bit float: about 115 MB per stereo
track for 5 minutes (facts §10). Streaming from disk with read-ahead, which a loop's wrap
and a seek make hard, is a later claim with its own falsifier. *Survey:* Live streams
from disk with a per-clip RAM mode; FL Studio loads into RAM with a keep-on-disk option.

### Recording

**❓ Q22. [Modular] Which commands record?**

*Scenario.* A user arms two tracks on different inputs, sets one to monitor, and records
from bar 9 with a count-in.

➡️ *Recommendation:* `track arm <track> [on|off]`, `track input <track> <channels>`,
`track monitor <track> off|auto|on`, `record` (from the playhead, after the count-in;
while playing, it starts at once on every armed track), `stop`, and `metronome
[on|off]`, `count-in <bars>`. When recording stops, the session adds each take with one
undoable command naming its file, which is the line the console log keeps (Q25). Arming
and monitoring are project settings saved with the track; the device, its input
channels and its offset are the machine's (Q5).

**❓ Q23. [Modular] What does recording with the loop on make?**

*Scenario.* A singer records three passes over bars 9–16 with the loop on and wants the
second.

➡️ *Recommendation: one file for the whole recording, and one take clip per pass,* each a
window into that file; the last pass plays and the earlier ones are kept as muted take
clips on the same track, and `take play <track> <take>` swaps which one sounds. An
incomplete last pass is kept as a take. Comping across takes stays out, as the milestone
says. *Survey:* every DAW makes takes of loop passes: Live's one long sample with take
lanes, REAPER's takes in one file (since 1.843), Cubase's lanes (one file, by a forum
report), Logic's take folders, Studio One's takes in one event, Bitwig's comping takes,
Pro Tools' alternate playlists; FL Studio alone writes a new file per pass (research.md,
pattern 10).

**❓ Q24. [Modular] What format is a recording written in?**

*Scenario.* A loud kick drum peaks above full scale through an input effect.

➡️ *Recommendation: 32-bit float WAV at the project's rate,* named after the track and a
number (`Bass take 3.wav`), never overwriting a file. Float keeps peaks above full scale
that a 24-bit file would clip. *Survey:* Logic, Cubase, Bitwig, Pro Tools, FL Studio and
Studio One offer 32-bit float, FL Studio's default since 2026.2.1; Cubase recommends float
when recording through effects and Live 32-bit for internal sources; Studio One records
Broadcast Wave only (research.md, Recording).

**❓ Q25. [Modular] How do tests, and the log's replay, record without a sound card?**

*Scenario.* The claim's demo must show a take landing on its frame at every block size,
and `daw_cli --script` must replay a window session that recorded.

➡️ *Recommendation:* a session setting `device input <WAV file>` plays a file as the
sound card's input, and a simulated device reports chosen latencies; a script records
through them bit-exactly. The window's console keeps the take-adding command with the
recorded file's name (Q22), so a replay finds the file beside the project and gives the
same project and bounce; recording itself is not replayed from text (facts §7).

### The window

**❓ Q26. [GUI app] What does the window show?**

*Scenario.* A user records and wants to see the waveform grow, the input level, and
which tracks are armed.

➡️ *Recommendation:* waveforms drawn from peaks computed in memory at load and while
recording (never saved, since a view is derived; facts §7); arm, monitor and input
controls in each track header; an input meter; record, metronome and count-in on the
transport bar; take clips drawn on the track with the playing one in front; fade and
gain handles on clips; a missing file drawn as an empty clip with its warning. Each
gesture is a command line (ADR-0009).

### Words

**❓ Q27. [Modular] Which words go into `CONTEXT.md`?**

*Scenario.* A ticket says "take" and means one loop pass; the glossary's **Take** names
the graph editor's recorder (facts §2).

➡️ *Recommendation:* **Take** widened to "the audio of one recording pass, kept as its own
clip", the graph editor's recorder becoming one case of it; **audio clip** as the second
kind of clip, its window in beats over a file's frames; **recording** and **input** as
DAW words; **media** for the linked files of a project, under **linked file**; and
**round trip** or **record offset** for the alignment. "Region", "event" and "item" go
under _Avoid_.

## Round 2, behind the frontier

These open when their parent is answered. Recommendations are drafted.

- **R1 (after Q9). [Modular] How does an audio clip know the seconds since its start
  under a tempo ramp?** A follower knows only the last anchor's tempo (facts §5); a seek
  into the middle of an audio clip under a tempo curve needs the time between the clip's
  start beat and the seek beat. ➡️ The transport anchor carries it: the loop node, which
  plays the tempo lane, writes "seconds since beat 0 at this beat" into the anchor's free
  eight bytes. One field, no node outside the timeline changes.
- **R2 (after Q3). [Modular] A mono input on a stereo track.** ➡️ The input chooser node
  copies a mono channel to both sides; panning is the strip's job.
- **R3 (after Q4). [Modular] Arming while playing, and disarming mid-take.** ➡️ An arm
  during a take starts that track's take on the next beat after the command, a timeline
  position rather than a block boundary, so the take does not depend on where blocks are
  cut; a disarm ends it on the next beat. REAPER records a track armed mid-recording from
  that point.
- **R4 (after Q6). [Modular] What a bounce does with armed tracks.** ➡️ It plays their
  clips and never their input.
- **R5 (after Q16). [Modular] Which converter.** ➡️ A vendored permissive one
  (libsamplerate BSD-2 or r8brain-free MIT; U3), at its highest quality, offline only.
- **R6 (after Q17). [Modular] The untitled project's folder.** ➡️ A per-session folder in
  the user's temporary files, as Live's Temporary Folder; the first Save moves its media
  beside the project file, and quitting without saving asks before deleting it.
- **R7 (after Q23). [GUI app] How takes are drawn.** ➡️ Stacked lanes under the track,
  folded by default, the playing take in front, as Cubase's lanes and Bitwig's take lanes.

## Candidates for the grilling session's own policy

Node-specific choices the user delegates (`AGENTS.md`); listed so the grilling can decide
and report them, not decided here: the anti-click fade length (a few milliseconds); the
fade shapes' formulas; the take file name pattern; how a WAV reader treats odd chunks and
`WAVE_FORMAT_EXTENSIBLE`; the peak resolution kept for drawing; the wording of missing,
changed and unreadable file warnings, which never print an absolute path (as N7 did for
plugins); the codec names (`modular.audio-clip/1`, `modular.audio-input/1`) and their
settings layout; the recorder's writer thread and its buffer size.

## Prerequisites

- **P1. Plugin hosting lands first** (draft PR 119, not merged). It brings delay
  compensation at compile and the effect chain the audio clips feed (Q8), and its
  low-latency monitoring note is this claim's (Q6).
- **P2. The roadmap's order** puts sends and buses and the callback-driven backend after
  this claim; Q2 moves part of the backend into it. That is a roadmap change the user
  makes, on a planning branch of its own.
- **P3. Milestone half (b)'s wording** is PR 119's; this claim reads linked media as
  source material under either wording (facts §7). The user has not ruled on audio.
- **P4. The surviving-missing-plugins claim** after this one needs this claim's file
  player to play a whole-song rendering (Q14).

## Unresolved facts

- **U1. The user's interface and driver.** Whether WASAPI shared mode, IAudioClient3's
  small periods and capture plus render on one device run cleanly on the user's machine,
  and at what round-trip latency. Settled by a probe like map ticket 08, with capture.
  Microsoft documents IAudioClient3's shared-mode periods as whole multiples of the
  engine's period, down to its minimum, on Windows 10 and later
  (https://learn.microsoft.com/en-us/windows/win32/api/audioclient/nf-audioclient-iaudioclient3-initializesharedaudiostream).
- **U2. ASIO.** Steinberg added GPLv3 as a second licence for the ASIO SDK in October 2025
  beside its proprietary licence, according to news coverage of its announcement
  (https://heise.de/-10963451) and Steinberg's licensing FAQ thread
  (https://forums.steinberg.net/t/asio-sdk-proprietary-licensing-faq/1044024); the
  licence texts themselves were not read. Modular's repository states no licence, so
  which ASIO licence could apply is open.
- **U3. Library licences, to confirm against the files when vendoring:** dr_wav, dr_flac,
  dr_mp3 (public domain or MIT-0, per their headers; https://github.com/mackron/dr_libs),
  libsamplerate (BSD-2-Clause since 0.1.9; https://github.com/libsndfile/libsamplerate),
  r8brain-free-src (MIT; https://github.com/avaneev/r8brain-free-src). stb_vorbis's
  licence was not checked.
- **U4. Memory at scale.** The 1.8 GB figure for 16 five-minute stereo tracks in float is
  arithmetic, not measured (facts §10).
- **U5. Clock drift** between capture and render on two different devices; one device
  shares its clock, two do not. Out if Q2's one-device rule holds.

## The ten to ask first

Q1 scope, Q2 backend, Q3 input node, Q4 recorder node, Q5 alignment, Q9 time base,
Q16 sample rate, Q17 copy on import, Q18 what a link holds, Q23 loop takes. They decide
the claim's shape; the rest follow from them or are small.
