# MIDI files and Windows audio output

Status: MIDI playback and Windows output integrated by graph-editor ticket 02.

The original code was written provisionally on 2026-09-12. Ticket 02 was explicitly
invoked on 2026-09-14 and integrated it with the agreed playback contracts. See
[the app guide](graph-editor.md) for the GUI and current verification. Media policy
remains in these reusable nodes; the kernel only gains generic release/error hooks.

## Try the complete graph

Build and test using the command in [windows.md](windows.md), then run:

```powershell
.\build\windows\Debug\midi_cli.exe tests/fixtures/one-note.mid demo.wav --play
```

Use a fresh output name; this CLI refuses to overwrite an existing file. Remove
`--play` for offline rendering. Both paths produce a 48 kHz mono PCM16 WAV. Windows
file arguments accept Unicode paths. The CLI buffers its capture in memory and
limits input duration to ten minutes; that limit belongs to this example app.

Its graph is:

```text
TriggerAt(0) -> MidiFile -> VoiceAllocator(8) -> eight SineSynths -> Mix
                                                                  |
ConstFloat(0.15) -----------------------------------------------> Gain
                                                                  |
                                                    +-------------+-----+
                                                    |                   |
                                                 Capture           AudioOutput
                                                    |              (--play only)
                                                  WAV
```

WAV saving in this CLI still happens after processing. It is not the proposed
Start/Stop-controlled recording node. The file-end event is dispatched by rendering
one extra frame after the MIDI duration, so a one-second file produces 48,001 frames.

The existing instrument plays up to eight sine voices. It ignores instrument/program
changes, sustain and other controllers, pitch bend, and percussion kits. The existing
voice allocator also identifies notes by pitch without separating MIDI channels.
The importer preserves channel messages; these limitations belong to this instrument.

## MidiFileNode

Include `modular/nodes/MidiFileNode.h` and link `modular_midi`.

| Surface | Behavior |
| --- | --- |
| Construction | Empty/unready, a filesystem path, or an already parsed `MidiFile` |
| `import(path)` / `import(bytes)` | Edit-only replacement from a file or its bytes; a failed import throws, records its message and preserves previous content |
| `ready()` / `importError()` | Readiness and latest import failure |
| `trigger()` input | `event<trigger>` starts/restarts the file from the beginning |
| `stop()` input | Releases held notes and cancels future events; wins same-frame Start |
| `midi()` output | `event<midi>` emits channel messages at sample offsets |
| `prepare()` | Converts absolute file times to frames at the Engine sample rate |
| `durationFrames()` | Duration including end-of-track silence, available after prepare |
| `file()` | Parsed events, duration in seconds, and skipped SysEx/escape count |

File reading and parsing happen during construction or Edit import, with no file access in
`process()`. Loading alone does not play: a graph connection must deliver a trigger.
Events are rounded from absolute times, keeping results independent of processing
block size. Simultaneous events retain track order, then event order within a track.

Supported: Standard MIDI File formats 0 and 1 with PPQ timing, tempo changes,
track-local running status, and all MIDI 1.0 channel messages. Without a tempo event,
the tempo is 500,000 microseconds per quarter note. Format 1 tempo events must be in
the first track. Unknown chunks and metadata are skipped by their declared lengths.

Format 2 and SMPTE division are rejected with explicit errors. SysEx and escape
events are skipped and counted: the current `MidiMsg` payload only carries channel
messages. Text, signatures, and markers are not projected as graph events. Malformed
chunks, statuses, tempo events, missing track endings, and invalid frame conversions
throw before processing. Timing follows the file; there is no external tempo input.

The node shares `MidiBlockNode`'s Start/Stop contract. Restart releases held notes
and replaces pending events from that instant, preserving earlier events in the
block. Completion releases remaining notes. File completion uses the EOT duration;
bare MIDI blocks complete at their last entry. Seek and loop remain deferred.

The file rules follow the [Standard MIDI Files specification](https://midi.org/standard-midi-files-specification).

## TimerNode and ClipNode

Status: walking-skeleton ticket 04
(`.scratch/walking-skeleton/issues/04-a-timer-and-a-clip-play-a-timeline.md`). The
decisions are in [ADR-0006](adr/0006-the-transport-is-a-timer-node-on-a-beat-timeline.md)
and the walking-skeleton spec.

Include `modular/nodes/TimelineNodes.h`; both nodes are header-only. They know musical
time, a timeline in beats and a tempo, so they sit apart from the medium-neutral nodes in
`BasicNodes.h`. The kernel is unchanged. A beat is one quarter note and the tempo is beats
per minute. `MidiBlockNode` and `MidiFileNode` are unchanged and keep their trigger
contract and the file's own tempo.

### The transport message

A transport wire is `event<transport>` (`subtype::Transport` in `Payloads.h`) and carries
one payload, `TransportAnchor`: a kind, a beat, a tempo and a time, all 32 of the event's
bytes. An anchor says "at this event's frame the timeline is at beat B and moves at
tempo T".

Its time, `seconds` (automation ticket 21), is the timeline's time at the anchor: on a
`PlayFrom`, where B falls had the timeline played from beat 0 at the tempos it plays
now, so through a tempo line too; on any other anchor, that time counted on by the
frames since the anchor that last jumped. The timer and the loop node say it on every
anchor they send. An anchor made with three fields says none, a not-a-number, and a
follower then counts B at T from beat 0. A follower that starts from an anchor counts
its time on from it by frames, so a tempo changes how fast beats pass and never how
fast time does; an LFO in milliseconds keeps its time so.

| Kind | Meaning for a follower |
| --- | --- |
| `PlayFrom` | The timeline jumped, by Play or a seek: release held notes, go on from B |
| `Tempo` | The tempo changed and the timeline did not jump: keep held notes and your place |
| `Stop` | Release held notes; B is the beat that was reached |
| `Place` | Nothing changed; the timeline is at B. One that follows nothing starts from B, and one that follows keeps its anchor |

`Place` is for a node that joins while the timeline runs, as a clip added to a playing
graph does (ADR-0011, DAW GUI ticket 09). A follower that already has an anchor ignores
it altogether, so its frames stay exactly what they were.

Nothing is sent between anchors. A follower works out the frame of beat b from the last
anchor, which arrived at stream frame F:

```
frame = F + round((b − B) × frames per beat)      frames per beat = sample rate × 60 ÷ T
```

Nothing is added up block by block, so timing does not depend on block size.

### TimerNode

| Surface | Behavior |
| --- | --- |
| Construction | `TimerNode(graph, tempo = 120)`; no inputs |
| `transport()` output | `transport`, `event<transport>`: the anchors |
| `play()` / `stop()` / `playing()` | What is wanted; safe beside `process()` |
| `setPosition(beat)` / `position()` | The timeline position in beats; safe beside `process()` |
| `setTempo(tempo)` / `tempo()` | Beats per minute; safe beside `process()` |
| `announce()` | Asks for a `Place` anchor at the next block; safe beside `process()` |

Each anchor it sends says the time: a `PlayFrom` the time from beat 0 to its beat at the
tempo, the beat times frames per beat over the sample rate, and every other anchor that
time counted on by the frames since the last `PlayFrom`.

- **When a call takes effect.** At the first frame of the next block, as
  `ManualTriggerNode::press()` does. The calls set what is wanted; the block compares
  that with what is running and sends at most one anchor.

  | Wanted at the block | Sent |
  | --- | --- |
  | Play, while stopped | `PlayFrom` at the position |
  | A new position, while playing | `PlayFrom` at the new position |
  | A new tempo, while playing | `Tempo` at the beat reached |
  | Stop, while playing | `Stop` at the beat reached |
  | A new position or tempo, while stopped | nothing; the next Play uses them |
  | `announce()`, while playing with no `PlayFrom` or `Stop` | `Place` at the beat reached, after a `Tempo` if one is sent |

  Calls made together before one block coalesce: Play then Stop sends nothing, Stop then
  Play keeps playing, and a seek made with a tempo change is one `PlayFrom` carrying the
  new tempo. A Stop made with a seek stops at the beat reached and then moves. An
  `announce()` made with a `PlayFrom` or a `Stop` sends nothing more: that anchor says
  as much. A `Tempo` starts nobody following, so the `Place` is sent after it.
  The timer's own anchor does not move for a `Place`, so its later anchors and its
  position are the same to the last bit whether or not it was asked.
- **Position.** After Stop it is the anchor's beat plus the frames since it divided by
  frames per beat, and the next Play starts there. While playing, `position()` is the
  beat at the end of the last block; after `setPosition()` it is the beat just set, until
  a block plays on from it. Reset
  is `setPosition(0)`.
- **Across Engines.** The position, the tempo and a wanted Play are the node's own and
  outlast an Engine. A new Engine is a new stream, so its first block sends `PlayFrom`
  from the kept position when Play is still wanted, and nothing when it is not.
- **Refusals.** A tempo that is not finite and positive, and a position that is not
  finite or is below zero, throw `std::invalid_argument` and change nothing. `prepare()`
  refuses a sample rate that is not finite and positive.
- **Not here.** No loop and no position output (ADR-0006). The loop is
  [its own node](#loopnode), after the timer.
- **Time signatures.** `setSignatures(list)` and `signatures()` hold a list of
  `TimeSignature` changes: a beat, a numerator and a denominator, a bar being
  numerator × 4 / denominator beats (`barBeats()`). It is 4/4 from beat 0 until set.
  `checkTimeSignatures` says what a list must be: the first at beat 0; numerators from
  1 to 64 and denominators 1, 2, 4, 8, 16 or 32; each beat a whole number of 32nd notes,
  as every bar line is, below 2^50; the beats in order, one change to a beat. A change
  need not fall on a bar line of the one before it, so a short bar may come before it.
  A list refused throws and leaves the one held. They are authored data for an app's
  bars, and nothing the timer sends depends on them: `process()` never reads them (see
  [Time signatures](daw.md#time-signatures)).
- **Saving.** `modular.timer/1` saves the tempo and not the position;
  `modular.timer/2` saves the time signatures too, and a timer in 4/4 alone still
  saves version 1; see
  [the timeline representation](graph-persistence.md#timeline-representation).

### ClipNode

| Surface | Behavior |
| --- | --- |
| Construction | `ClipNode(graph, start, length, entries, offset = 0)`, all in beats |
| `transport()` input | `transport`, `event<transport>`: the anchors it follows |
| `midi()` output | `midi`, `event<midi>`: its messages at sample offsets |
| `start()` / `setStart(beat)` | Where the window sits on the timeline; set between blocks |
| `length()` | How long the window is |
| `offset()` | Where in the content the window begins |
| `setWindow(start, length, offset)` | All three at once; set between blocks |
| `releases()` | The note-offs that would release what it holds now; read between blocks |
| `entries()` / `setEntries(entries)` | `(beat in the content, MidiMsg)`, in beat order; the setter replaces the content whole, set between blocks |

Status of the window: DAW GUI ticket 11
(`.scratch/daw-gui/issues/11-clip-window-and-clip-commands.md`).
Status of the chase: automation ticket 04
(`.scratch/automation/issues/04-a-clips-controllers-by-command.md`).

- **The window.** A clip plays a window of its content: from `offset()` into it, for
  `length()`, placed at `start()`. A message at content beat b has the timeline beat
  `start + b − offset`, which with no offset is `start + b` exactly. A message before
  the offset is not sent on its beat, so a note begun before the window is not sounded;
  the controllers set there are chased at the window's start (below). At the
  window's end the messages there are sent, but not a note-on, which would end on its
  own frame; then every note still held is released on the end's frame, after them.
  Nothing past the end is sent. A clip made from a MIDI file has the whole file as
  its window, so the file's last note-offs, at its end, are sent as before.
- **Edits.** `setStart()`, `setWindow()` and `setEntries()` are made between two
  blocks, as every edit is. A clip that is following finds its place again at its next block: on that
  block's first frame it releases what it holds, then goes on with the entries of its
  window not yet due there under its anchor; a window whose end is already behind
  that frame has ended. So no note that began earlier is sounded, and none is sent
  twice. A clip that follows nothing is only changed. A window moves without moving a
  message, so trimming an edge keeps every message, and moving it back gives the clip
  back. `prepare()` starts a clip afresh without sending note-offs, as `MidiBlockNode`
  does.
- **Taken away while it runs.** A clip removed from a running graph gets no more blocks,
  so it cannot release what it holds. Whoever removes it reads `releases()` first and
  sends those note-offs where the clip's output went; see `sendNext()` on
  [the merge](#eventmergenode).
- **Content.** Construction, `setWindow()` and `setEntries()` refuse a start, a
  length, an offset or an entry beat that is not finite or is below zero, entries out of beat order, and a
  message that is not a valid MIDI channel message, and change nothing. The clip never
  knows a tempo.
- **Play from.** It releases what it holds, then sends every message of the window
  whose timeline beat is at or after the anchor's beat. A message due on the anchor's
  own frame under the old anchor is not sent. From past the window's end it sends
  nothing.
- **The chase.** A clip that starts playing from a beat in its window, at a `PlayFrom`
  or, following nothing, at a `Place`, first sends on the anchor's frame, after the
  note-offs that release what it held and before any message at the beat, the last
  message of each controller and channel its content sets before that beat: each
  control change by its number, the pitch bend and the channel pressure, in the
  content's order. So a passage reached by Play, a seek or a loop's wrap hears what its
  clips set before it, as when played through. A beat on the window's end counts as in
  it. The content before the window counts too: a controller is a value, and a clip
  trimmed at its start, or the second half of a `clip split`, which is a copy trimmed
  there, keeps in force at its start what its content set before it (user, held-pedal
  question). A clip played into from before its window sends that chase on reaching
  the window's start, on the start's frame and before the messages there. A window
  that has ended before the beat sends nothing, as for its notes; what a clip leaves
  set past its end is not chased by it. With nothing set before the beat nothing more
  is sent, so a clip with no content before its window, played from beat 0, sends what
  it did. Where two clips chase one controller, the merge's input order decides, as
  for any tie. An edit while following finds the clip's place again without a chase;
  only a window's start still ahead of the playhead chases when it is reached. The
  chase's room is made between blocks, when the content is set, so `process()` does
  not allocate for it.
- **Starting inside a note.** A note whose note-on lies before the anchor's beat is not
  sounded, and its note-off is not sent. The count below decides that, so where two notes
  of one key overlap and only the second is sounded, the first note-off to come releases
  it.
- **Tempo.** Messages before the anchor's beat leave under the old anchor and the rest
  under the new one, and so does the window's end. The choice is made by beat, not by frame, so no message is sent
  twice or lost at the change, and held notes stay held. A tempo anchor before any
  `PlayFrom`, or after a `Stop`, is ignored.
- **Stop.** It releases what it holds and sends nothing more until the next `PlayFrom`.
- **Place.** A clip that follows nothing starts as at a `PlayFrom` at that beat, with
  nothing held to release, and chases. One that follows ignores it.
- **Held notes.** Counted per channel and key. A release sends one note-off per count,
  so two of one key are both released, by channel and then by key. A note-off with
  nothing to release is not sent, whatever the reason its note-on was not.
- **Unusable anchors.** `process()` does not throw. A `PlayFrom` or `Tempo` anchor whose
  beat is not finite, or whose tempo is not finite and positive, is ignored.
- **Several clips.** Each clip takes the timer's wire; an `EventMergeNode` of the MIDI
  subtype brings their outputs to one consumer, ties going by the merge's input order.
- **Saving.** `modular.clip/2` saves the window and every entry, and `modular.clip/1`,
  saved before the offset, opens with none; see
  [the timeline representation](graph-persistence.md#timeline-representation).

### A clip from a MIDI file

Status: walking-skeleton ticket 05
(`.scratch/walking-skeleton/issues/05-clips-come-from-midi-files-and-are-saved.md`).

`MidiFile` hands out the same messages on a timeline of beats beside the seconds it
already gives. The seconds, `MidiFileNode`, what it saves and the web render are
unchanged and keep the file's own tempo.

| Surface | Behavior |
| --- | --- |
| `beats()` | The beat of `entries()[i]` at index `i`: its tick divided by the file's division |
| `durationBeats()` | The end of the last track to end, in beats |
| `hasBeats()` | True for a parsed file; false for one rebuilt by `fromEntries`, which keeps no ticks |

A beat is one quarter note, so a tick divided by the ticks per quarter is the beat, and
tempo events do not move it. Files with SMPTE timing are refused when parsed, as before.

`ClipNode(graph, start, file)` builds a clip of a parsed file: each message at its beat,
simultaneous ones in the file's order, and the file's end as the clip's length. The
file's tempo is ignored and the clip plays at its timer's, so two clips of one file
under timers at 120 and 90 play the same notes at speeds four to three. The messages are
copied into the clip, so the file can be moved or deleted afterwards, and a saved clip
keeps them. A file rebuilt by `fromEntries` has no beats, and the constructor refuses
it with `clip: the MIDI file has no beat positions`.

## LoopNode

Status: DAW GUI ticket 06 (`.scratch/daw-gui/issues/06-the-loop-node.md`). The design
is in the DAW GUI spec, "The loop and the transport"; the user accepted it as one that
"might work", and the ticket records what the tests found.

Include `modular/nodes/TimelineNodes.h`; the node is header-only. It sits between a
timer and the clips: the timer feeds it, it feeds every clip, and no wire runs back to
the timer, so there is no cycle and the kernel is unchanged.

| Surface | Behavior |
| --- | --- |
| Construction | `LoopNode(graph, start, end, on = false)`, the range in beats |
| `transportIn()` input | `transport`, `event<transport>`: the timer's anchors |
| `transportOut()` output | `transport`, `event<transport>`: the anchors the clips follow |
| `start()` / `end()` / `setRange(start, end)` | The range, half-open: `end` is not inside |
| `on()` / `setOn(on)` | Whether it loops; off by default |
| `position()` | The beat heard at the end of the last block, or where the last stop left it, or the beat last set |
| `setPosition(beat)` | Sets what `position()` reports until a block runs: the app's word for what is heard next, such as the timer's beat before Play or a seek while playing. Sends nothing |
| `kShortestRange` | 1/16 beat, the shortest range |
| `tempoLine()` / `setTempoLine(points)` | The tempo line: `LinePoint`s ([the line node](#the-line-node)) whose values are tempos in beats per minute; none when empty |
| `tempoLineOn()` / `setTempoLineOn(on)` | The line's switch: a line switched off is kept and not played. On by default |
| `playsTempoLine()` | The line has points and is switched on, so its tempo is heard rather than the timer's |
| `checkTempoLine(points)` | Static: throws unless the points are none, or a line whose every tempo is finite and positive |
| `framesToBeat(tempo, beat, sampleRate)` | The frames after a play from beat 0 on frame 0 at which a beat falls, not rounded: through the tempo line's steps while it plays, at `tempo`, the timer's, otherwise |

- **Off.** With no tempo line, or its line switched off, every anchor passes through
  unchanged, so a graph with the loop off renders the same bytes as the same graph
  without it.
- **The time it says.** Every anchor it sends of its own, and every anchor it sends while
  its tempo line plays, says the time as the line plays it: a `PlayFrom`, the timer's or
  a wrap, says where its beat falls from beat 0, `framesToBeat` over the sample rate, and
  any other anchor that time counted on by the frames since the last `PlayFrom` out. An
  anchor passed on unchanged keeps the timer's. So Play at bar 9, a seek and each wrap
  start an LFO in milliseconds where the song played from bar 1 would have it. A wrap's
  time is worked out again only when the range's start, the line, its switch or the
  timer's tempo changed.
- **On.** When the position reaches the end, the node sends `PlayFrom` at the start, on
  the frame `F + round((end − B) × frames per beat)` for its last anchor out (F, B): the
  frame on which a clip would send a note at the end's beat. Each pass starts from the
  wrap before it, so every pass is the same whole number of frames at one tempo, and
  wraps do not depend on block size. A clip releases its held notes on that frame and
  strikes the notes at the start; a message at the end's beat, or one that rounds onto
  the wrap's frame, is not sent.
- **Where it loops.** A position before the start plays into the range and loops. One at
  or beyond the end plays on without looping, and so does one the range was moved
  behind or that was beyond the end when the loop was switched on. A seek inside the
  range loops from there; a seek on a wrap's own frame is sent alone, without the wrap.
- **The heard position.** The timer counts straight on and does not know the loop. After
  a wrap, until the timer's next `PlayFrom`, the node sends the timer's `Tempo` and
  `Stop` anchors at the beat heard rather than the timer's beat, so a tempo change keeps
  the music where it is and switching the loop off goes on from what is heard, with no
  jump. `position()` publishes that beat for views; an app that stops sets the timer to
  it, so the next Play continues from what was heard.
- **Place.** A `Place` anchor passes on at the beat heard, and the node keeps its own
  anchor, so no wrap moves. A node that follows nothing starts from it.
- **The shortest range.** 1/16 beat, a 64th note. Several wraps may fall in one block,
  each computed from the last, so the shortest range is about meaning, not exactness. A
  pass is at least one frame whatever the tempo, so the node always moves on; that floor
  matters only where the range is shorter than a frame.
- **The tempo line** (automation ticket 08,
  `.scratch/automation/issues/08-the-tempo-lane.md`). The timer keeps the tempo set by
  hand and counts by it; while the line plays, the node sends the line's tempo instead,
  as tempo steps, each an ordinary `Tempo` anchor
  ([ADR-0012](adr/0012-value-wires-carry-steps-and-lines-are-drawn-above-the-kernel.md)),
  worked out by `TempoSteps` in the same header. An anchor that starts the node, the
  timer's `PlayFrom`, a `Place` while it follows nothing, or a wrap, goes out at the
  line's tempo at its beat, and the grid counts from its frame. From the anchor in force
  (F, B, T), the next step is the first point after B, on its beat's frame
  `F + round((beat − B) × frames per beat)`, as a tempo anchor at that beat exactly and
  the line's tempo there; or, sooner, inside a straight or curved segment between two
  different tempos, the next frame of the grid after F, every millisecond's worth of
  frames rounded (48 at 48 kHz), at the beat that frame falls on under T and the line's
  tempo at that beat. A point wins a frame it shares with the grid; a held segment, and
  one between two equal tempos, steps only on its points. No node that follows the beat
  changes, nothing depends on how frames are cut into blocks, every pass of a loop over
  a tempo change steps alike, and a seek lands at the line's tempo. The timer's `Tempo`
  anchors are not sent while the line plays. Once the node has sent a tempo of its own
  it sends the timer's `Tempo`, `Stop` and `Place` anchors at the beat heard, at its own
  tempo for `Stop` and `Place`, as after a wrap. `framesToBeats(line, tempo, beats,
  sampleRate)` and `framesToBeat` walk the same steps from beat 0 on frame 0, for an
  app's seconds, a song's length and the time a `PlayFrom` says, once for beats in
  ascending order; `framesToBeat` allocates nothing, so a node may ask it while it
  runs, no further
  than 2^30 frames, over six hours at 48 kHz, and not past a step that does not move
  the beat, so the walk ends whatever tempos a file holds.
- **Edits.** The range, the switch, the tempo line and its switch are authored and set
  between blocks, as every edit is; the next block uses them. When the tempo line or its
  switch changed, a node that runs finds the tempo again on the next block's first
  frame, after the timer's anchors on that frame: it sends a `Tempo` anchor at the beat
  heard there, at the line's tempo at that beat, or the timer's while the line does not
  play, if that tempo differs from the one in force or a step the edit made would fall
  before that frame. So the line switched off with a change of the timer's tempo sends
  the timer's anchor alone.
- **Across Engines.** A new Engine is a new stream, as for the timer: the node follows
  again from the next `PlayFrom`. `position()` outlasts the Engine.
- **Refusals.** A range that does not start at a finite beat from zero, or whose end is
  not at least 1/16 beat after its start, throws `std::invalid_argument` and changes
  nothing; so does a tempo line `checkLine` refuses, or one with a tempo that is not
  finite and positive. `process()` does not throw; an unusable anchor passes through
  unchanged.
- **Saving.** `modular.loop/1` saves the range and the switch, not the heard position,
  for a node with no tempo line and its line switched on; `modular.loop/2` adds the
  tempo line and its switch; see
  [the timeline representation](graph-persistence.md#timeline-representation).

## EventMergeNode

Status: event-merge-node ticket 01
(`.scratch/event-merge-node/issues/01-event-merge-node.md`), which holds the decisions.

Include `modular/nodes/BasicNodes.h`; the node is header-only. It is the event
counterpart of `MixNode`: an input takes one wire, so several event streams reach one
consumer, such as a track's clips reaching its instrument, through this node. It never
reads a payload, so it is medium-neutral and merges any event subtype.

| Surface | Behavior |
| --- | --- |
| Construction | `EventMergeNode(graph, subtype, inputCount = 2)`; zero inputs is allowed |
| `in(i)` inputs | `in`, `event<subtype>` each, in the node's order |
| `out()` output | `out`, `event<subtype>`: every input's events, merged |
| `eventSubtype()` | The subtype, fixed at construction |
| `inputCount()` | How many inputs the node has now |
| `appendInput()` | Edit-only; adds one input after the others with a new id |
| `sendNext(payload)` | Between blocks only; sends the payload first in the next block |
| `graph.removePort(id, port)` | Removes any input, a middle one included; refused while it is wired |

- **Subtype.** Fixed at construction and shared by every input and the output. There is
  no setter: changing it would retype every wired port, so a different subtype is a new
  node.
- **Arity.** Variable while the graph is authored (ADR-0004). Two inputs to start, the
  fewest for which merging does anything. A merge with no inputs emits nothing, the
  state a track reaches when its last clip goes, so construction, removal and Save/Open
  all accept zero. The order is the order inputs were added in, less the removed ones.
  Every input is named `in`: a number in the name would go stale once a middle input is
  removed, and a view showing them as one port group reads their order.
- **Ordering.** Each block, the output carries every input's events by sample offset.
  Ties go by input order first, then by each input's own order. Offsets and payloads
  pass through unchanged. So the output depends on the input streams and the node's
  input order alone, never on block size, wiring order or node ids, and an unconnected
  input adds nothing.
- **Capacity.** Nothing is dropped, cut or delayed: no node downstream can recover a
  lost event (a lost release is a held sound), and a delayed one changes timing. The
  output `EventBuffer` has no fixed capacity, so a block's merged events, at most the
  sum of its inputs', all fit. Its growth is the block loop's documented exception,
  `EventBuffer::push`; the engine clears each buffer before a block and keeps its
  storage, so it grows only in a block busier than any before. The node allocates
  nothing else in `process()`: one cursor per input is sized between blocks, in
  `prepare()` and, when an input is added or removed while the node runs, in
  `portsChanged()` (ADR-0011). The merge reads each input with its cursor
  and appends in final order, so `push` never inserts in the middle. A bounded,
  preallocated event buffer for a realtime engine would be the kernel's decision; the
  merge pushes as every producer does.
- **Sent between blocks.** `sendNext(payload)` queues one event of the merge's subtype,
  which leaves on the first frame of the next block, before anything the inputs carry
  there, and once. It is for whoever takes a source away while the merge runs and has to
  finish what that source began: the DAW releases a removed clip's held notes this way
  (ADR-0011). The queue grows where it is called, never in `process()`, and is not
  saved.
- **Saving.** Codec `modular.event-merge/1`, from `eventMergeCodecs()` in
  `modular_primitive_persistence`, which a client passes beside `primitiveCodecs()`. It
  keeps the subtype, the inputs in order with their port ids and names, and the output.
  The Windows editor has no presentation for the node and passes only
  `primitiveCodecs()`, so its Open refuses a graph holding one, as it refuses a
  soundfont node. See
  [graph-persistence.md](graph-persistence.md#owned-event-merge-representation).

## LiveEventNode

Status: plugin-hosting ticket 06
(`.scratch/plugin-hosting/issues/06-the-engine-runs-while-stopped.md`), which holds the
decisions.

Include `modular/nodes/LiveEventNode.h`; the node is header-only. It is an event source
its client writes between blocks: each event goes out a chosen number of frames after
the first frame of the next block. It never reads a payload, so it is medium-neutral and
serves any event subtype. The DAW puts one in every track, merged with its clips, and
sends a key's note-on and note-off through it ([daw.md](daw.md#notes)).
`live_event_node_tests` (`tests/test_live_event_node.cpp`) covers it and its codec.

| Surface | Behavior |
| --- | --- |
| Construction | `LiveEventNode(graph, subtype)` |
| `out()` output | `out`, `event<subtype>`: what was sent, each on its frame |
| `eventSubtype()` | The subtype, fixed at construction |
| `send(payload, after = 0)` | Between blocks only; queues the payload to go `after` frames from the next block's first frame |
| `flush()` | Between blocks only; everything queued goes on the next block's first frame instead, in its order |
| `pending()` | Between blocks only; what is queued and not yet sent, in its order, for whoever takes the node away and must finish what it began |

- **Frames.** `after` counts the frames the node processes, from the first frame of the
  block after the call, so where an event lands does not depend on how the stream is cut
  into blocks. Events due on one frame leave in the order they were sent. An event due
  past a block waits for the block that holds its frame.
- **Allocation.** The queue grows where `send()` is called, between blocks, never in
  `process()`, which only takes the events due from its front.
- **Execution state.** What it holds is never authored content: a new running life
  (`prepare()`) starts with nothing queued, since what was sent for an earlier life was
  meant for nodes that have since been prepared again. So a bounce, which prepares every
  node afresh, hears nothing a client sent before it.
- **Saving.** Codec `modular.live-events/1`, from `liveEventCodecs()` in
  `modular_primitive_persistence`, which a client passes beside `primitiveCodecs()`. It
  keeps the subtype in SETTINGS and the output through the saved port list, and stores
  nothing: a node is saved the same whatever it was sent. The Windows editor has no
  presentation for the node and passes only `primitiveCodecs()`, so its Open refuses a
  graph holding one, as it refuses a merge.

## SoundFontNode

Status: soundfont-node ticket 01, the tracer, ticket 02, loops and the piano's tone,
ticket 03, the voice policy, ticket 04, the rest of the voice and the ignored list,
ticket 05, the file's own modulators and exclusive class, ticket 06, persistence,
and ticket 08, portable maths. See `.scratch/soundfont-node/spec.md` for the end
state. Walking-skeleton ticket 06 added the link to a file and the warning, and
automation ticket 05 the [control inputs](#control-inputs).

Include `modular/nodes/SoundFontNode.h` and link `modular_soundfont`. That library
holds the SoundFont 2 reader (`SoundFont`) and the node, and links only the
header-only node library. The node is one polyphonic primitive with its own voices.

**Words.** A *soundfont* is a SoundFont 2 file. A *preset* is what a player selects,
numbered by a *bank* and a program. A preset's *zones* point to instruments, and an
instrument's zones point to samples. Each zone has key and velocity ranges and
*generators*, the settings a sample plays with. *Modulators* adjust generators from
the note or controllers: the specification's default ones, and the file's own. A
*voice* is one sounding sample. The *voice limit* sizes the node's fixed pool of
voices. A note-off starts a voice's *release*. An *exclusive class* is a group of
zones, such as a kit's hi-hats, of which one sounds at a time.

| Surface | Behavior |
| --- | --- |
| Construction | Empty and not ready, or holding an already parsed `SoundFont`; with `Controls::kInputs` as the last argument, with its seven control inputs |
| `load(bytes)` / `load(path)` | Edit-only; parses and checks the whole file |
| `loadLinked(file, bytes)` | Edit-only; as `load(bytes)`, and links the node to `file` |
| `linked()` / `linkedFile()` | Whether the node is linked, and where its file is; the second throws while not linked |
| `restoreLink(file, bytes or nothing, bank, program)` | Edit-only; what Open uses. Never fails for the file's sake: see Linking |
| `warnings()` | One text while a linked file cannot be played; otherwise none |
| `ready()` | Whether the node holds a soundfont |
| `soundFont()` | The loaded file, whose `bytes()` are the node's content; throws while empty. Copies of a `SoundFont` share its bytes, so loading a copy into another node neither parses nor copies the file |
| `midiIn()` input | `midi`, `event<midi>`: notes on every channel |
| `hasControlInputs()` | Whether the node was built with its control inputs |
| `controlIn(control)` inputs | Seven `value<float>` inputs after `midi`, on a node built with them: `sustain`, `mod-wheel`, `volume`, `pan`, `expression`, `pitch-bend` and `pressure`. `kNoPort` on a node without. See [Control inputs](#control-inputs) |
| `out()` output | `out`, `audio<2>`: the voices' sum, dry |
| `setPreset(bank, program)` | Edit-only; throws for a preset the file lacks |
| `bank()` / `program()` | The selected preset; zero while empty; the wanted preset while a linked file cannot be played |
| `setVoiceLimit(n)` / `voiceLimit()` | 1 to 65535, default 256; throws otherwise |
| `ignored()` | What the loaded file uses that the node ignores or skips; empty while empty |
| `prepare()` | Resets the pool for the sample rate; each note-on derives its voices at that rate |

A load reads the file into the node, which keeps it whole as its content. A failed
load throws and keeps the previous content. A successful load selects the lowest
bank, then the lowest program in it, and keeps the voice limit. A path is read once:
the node renders after the file is deleted. `prepare()` never reads the soundfont
again, so a fresh `Engine` on the same graph renders from a clean start. It throws
`soundfont: load a soundfont first` while empty and not linked, and when the voice
limit is below the most voices one note of the preset can start.

**Linking.** A soundfont is source material, so a graph that follows ADR-0007 names
the file and does not hold it. A linked node remembers where its file is. It never
opens the file: whoever links it reads the bytes and hands them over, so the node
stays free of file access and a test or a web client can supply bytes from anywhere.
`loadLinked` is the strict form for an edit, such as choosing a file: bad bytes
throw and the previous content and link stay. `restoreLink` is the tolerant form for
Open. Given bytes that parse and hold the wanted preset, it leaves the node ready.
Given nothing, or bytes that do not parse or lack the preset, it leaves the node
linked and not ready: `prepare()` succeeds, every block is silence, `bank()` and
`program()` still report the wanted preset, and a Save writes the link back
unchanged. A plain `load` ends a link, and the node owns the file whole again.

**Warning.** While a linked file cannot be played, `warnings()` returns one text
that names the file and says why:

| Warning | When |
| --- | --- |
| `soundfont: cannot find <file>` | The file was missing or could not be read |
| `soundfont: cannot use <file>: <reason>` | The file no longer parses, or lacks the wanted preset; the reason is the load error without its `soundfont:` prefix |

`<file>` is `linkedFile()` in UTF-8 with forward slashes. `warnings()` is the
kernel's `Node::warnings()` (ADR-0008): every node has it and returns none by
default, the kernel never calls it, and it is read on the authoring thread, never
from `process()`, reading only authored state that stays stable while processing.
A warning is derived on each call and never saved, and the run goes on: the other
nodes play. A client collects every node's warnings, those inside supernodes
included, with `nodeWarnings(graph)` from `modular/NodeWarnings.h` in
`modular_workspace`; each comes with its graph path, the ids of the supernodes
enclosing the node from the outside in, and the node's id. A node never given a
file has no warning: it is an authoring mistake and still refuses to prepare. The
`ignored()` list stays its own call.

**Saving.** A graph saves the node with its codec, `modular.soundfont/1`, from
`soundFontCodecs()` in `modular_primitive_persistence`, which a client passes
beside `primitiveCodecs()`. It keeps the file's bytes whole, the preset and the
voice limit, so the graph reopens and plays after the file is deleted. An empty node
reopens empty. The Windows editor passes only `primitiveCodecs()`, so its Open
refuses a graph holding the node. See
[graph-persistence.md](graph-persistence.md#owned-soundfont-representation).
A client that links soundfonts passes `soundFontLinkCodecs(...)` instead, codec
`modular.soundfont-link/1`: it saves the file's path relative to the graph file, the
preset and the voice limit, and no bytes, and a graph whose file is missing still
opens. See
[graph-persistence.md](graph-persistence.md#linked-soundfont-representation).
A node with control inputs saves as version 2 of either codec,
`modular.soundfont/2` or `modular.soundfont-link/2`, which holds the same settings
and has the seven inputs in its saved port list. A node without them still saves as
version 1.

**Errors.** Authoring errors throw `std::invalid_argument` with a short
`soundfont: ...` message. A load refuses:

- a malformed RIFF structure, a truncated chunk, a missing or duplicate list, and a
  missing or wrong-size `ifil` version. Bytes after the RIFF chunk are ignored;
- a hydra list of the wrong size, including one with records no index reaches;
- an index or a sample pointing outside its list or the sample data;
- a file with no preset;
- `ifil` major version 3, or a sample with the compressed bit:
  `soundfont: compressed samples (sf3) are not supported`. Other versions than 2
  are refused too.

The reader reads 16-bit sample data. An `sm24` chunk is skipped, so a 24-bit file
plays at 16 bits.

**What a load skips, ignores and lists.** A file the node only partly reads still
loads. The load leaves a read-only list, `ignored()`, of what the file uses that the
node ignores or skips, each kind once, in the errors' short form and in this order:

| Entry | When |
| --- | --- |
| `soundfont: reverb and chorus sends are ignored` | A zone at either level sets `chorusEffectsSend` or `reverbEffectsSend` above 0, or has a legal modulator with an amount to either. The output is dry; reverb is wiring after the node |
| `soundfont: link modulators are ignored` | A modulator's source is another modulator's output (the link source, 127), or its output feeds another modulator (a destination with bit 15 set) |
| `soundfont: zones playing a sample in rom are skipped` | An instrument zone's sample has the ROM bit (`0x8000`) |
| `soundfont: zones playing an empty sample are skipped` | An instrument zone's sample starts where it ends |
| `soundfont: zones playing a sample with no sample rate are skipped` | An instrument zone's sample has a sample rate of 0 |
| `soundfont: loops outside their sample play unlooped` | A zone that would loop (`sampleModes` 1 or 3) has a loop with a point outside the points it plays |
| `soundfont: empty loops play unlooped` | A zone that would loop has a loop whose end is not after its start |

- A skipped zone is left out of every preset that plays it, and the rest of the file
  plays. A ROM sample that no zone plays is neither refused nor listed.
- A loop is checked against the points the zone plays, after its address offsets. A
  zone that does not loop plays its sample to its end, so its loop is not listed.
- The list covers the whole file, every preset and instrument, not only the selected
  preset. A failed load keeps the previous content and its list. `process()` never
  reads it.
- Ignored as the specification says, and not listed: unknown, unused and reserved
  generators (14, 18 to 20, 42, 49, 55, 59, 60 and from 61 up), instrument-only
  generators at the preset level, and modulators the specification calls illegal
  (**Modulators**, below).

**Zones.** The first zone at either level without a terminal generator is that
level's global zone. A note plays every instrument zone whose key and velocity
ranges, at both levels, contain it. Preset-level values add to instrument-level
ones, and instrument-only generators at the preset level are ignored. Each final
value is clamped to the specification's range. Generators after a zone's terminal
generator are ignored, and a repeated generator keeps its last value.

**Generators.** The node honours every generator that shapes one voice's sound
(map ticket 09, D1):

| Group | Generators | The node |
| --- | --- | --- |
| Zone selection | `instrument` 41, `keyRange` 43, `velRange` 44, `sampleID` 53 | Honoured at both levels |
| Sample addressing and loops | offsets 0 to 4, 12, 45 and 50; `sampleModes` 54 | Honoured |
| Pitch | `overridingRootKey` 58, `coarseTune` 51, `fineTune` 52, `scaleTuning` 56, `keynum` 46; the header's pitch, correction and rate | Honoured |
| Volume envelope | 33 to 38, and their key scaling, `keynumToVolEnvHold` 39 and `keynumToVolEnvDecay` 40 | Honoured |
| Modulation envelope | 25 to 30, `keynumToModEnvHold` 31, `keynumToModEnvDecay` 32; `modEnvToPitch` 7, `modEnvToFilterFc` 11 | Honoured |
| Modulation LFO | `delayModLFO` 21, `freqModLFO` 22, `modLfoToPitch` 5, `modLfoToFilterFc` 10, `modLfoToVolume` 13 | Honoured |
| Vibrato LFO | `delayVibLFO` 23, `freqVibLFO` 24, `vibLfoToPitch` 6 | Honoured |
| Filter | `initialFilterFc` 8, `initialFilterQ` 9 | Honoured |
| Level and placement | `initialAttenuation` 48, `pan` 17, `velocity` 47 | Honoured |
| Exclusive class | `exclusiveClass` 57 | Honoured |
| Effects sends | `chorusEffectsSend` 15, `reverbEffectsSend` 16 | Ignored and listed |
| Unused, reserved and unknown | 14, 18 to 20, 42, 49, 55, 59, 60, and 61 up | Ignored, not listed |

`keynum` and `velocity`, when set, replace the note's key and velocity within the
zone: in its pitch, its key scaling and its modulators. The note's own key and
velocity still choose the zones.

**The voice:**

- pitch from the root key (`overridingRootKey`, else the header's original pitch,
  where 255 or an illegal value means 60) and the sample's rate against the graph's.
  In cents it is `scaleTuning * (key - root) + 100 * coarseTune + fineTune` plus the
  header's pitch correction, plus the modulation envelope's and the LFOs' terms
  below, and the sample is read at `2^(cents / 1200) * sample rate / graph rate`
  points per frame. A modulated pitch is recomputed every frame;
- linear interpolation, with the sample silent past its last point;
- the points played: the sample header's start, end and loop points, each plus the
  zone's address offsets, the fine offset plus 32768 times the coarse one. The start
  and end stay within the header's sample;
- loops, by `sampleModes`. 0 and 2, and any value but 1 and 3, play to the sample's
  end. 1 loops for the voice's whole life, its release included, as on the
  default piano. 3 loops while the note is held, then plays on through the loop's end
  to the sample's end. While a voice loops, interpolation follows the loop's last
  point with its first, so no point past the loop is read. Loops shorter than 32
  points, or closer than 8 points to an end of the sample, play as given. A loop that
  is empty or lies outside the points the zone plays plays unlooped, and is listed;
- `initialAttenuation` plus its modulators' attenuation, in centibels, the total
  clamped to 0 to 1440 cB, so no voice is louder than its sample. The modulation
  LFO's volume term and the filter's gain at DC come on top;
- equal-power `pan`: a centred zone is 3 dB down on each side, and +-500 is fully
  one-sided. A stereo pair is two voices;
- the volume envelope: delay is silent and holds the sample back, the attack rises
  linearly in amplitude, hold is flat, and decay and release fall at a constant rate
  in decibels, a stage's time being a full 100 dB fall. Sustain is an attenuation in
  centibels. A release starts from the current level, so it ends sooner the lower it
  starts;
- key scaling, for both envelopes: `keynumTo...Hold` and `keynumTo...Decay` take
  their timecents off the hold or the decay for every key above 60 and add them for
  every key below, so 100 halves the stage an octave up. The result stays within the
  stage's own range, -12000 to 5000 for a hold and -12000 to 8000 for a decay;
- the filter: the specification's two-pole low-pass, before the volume envelope as
  in its synthesis model. At `initialFilterQ` 0 cB it is a Butterworth response,
  3 dB down at the cutoff, as FluidSynth reads the specification's "not resonant".
  Each centibel of `initialFilterQ` raises the gain at the cutoff a tenth of a
  decibel above that: its Q is `10^(dB / 20) / sqrt(2)`, FluidSynth's, so the
  response has FluidSynth's shape at every Q. 100 cB puts the gain at the cutoff
  10 dB above the Butterworth response's, 7 dB above DC where the specification's
  text says 10. The gain at DC falls by half the decibels, as the specification
  says, so it is unity at 0 cB; FluidSynth's is 1.5 dB higher at every Q. Its
  cutoff in cents is `initialFilterFc`, plus its modulators, the velocity-to-cutoff
  default among them, plus `modEnvToFilterFc` times the modulation envelope, plus
  `modLfoToFilterFc` times the modulation LFO. The filter follows it frame by frame
  in whole cents, and keeps it below 0.45 of the graph's rate;
- the modulation envelope: the volume envelope's stage timing, with its own
  generators. Its level rises linearly from 0 to 1 in the attack, holds at 1, and its
  decay and release move linearly, a stage's time being a full change between 1 and
  0. Sustain is a decrease in 0.1 % steps. A release starts from the current level.
  It moves the cutoff by `modEnvToFilterFc` and the pitch by `modEnvToPitch` cents at
  its full level;
- the two LFOs, each the specification's triangle: silent through its delay from the
  note-on, then rising from 0 to 1, falling to -1 and rising back to 0 every period,
  advanced every frame. Their frequencies are absolute cents, in which 0 is 8.176 Hz.
  The modulation LFO moves the pitch by `modLfoToPitch` cents, the cutoff by
  `modLfoToFilterFc` cents and the volume by `modLfoToVolume` centibels at its peak:
  a positive depth raises each as the LFO rises. The vibrato LFO moves only the
  pitch, by `vibLfoToPitch` cents. Neither decides when a voice ends.

**Modulators.** On a node without control inputs, a voice's modulators are
evaluated once, at its note-on (map ticket 09, D2). Such a node follows no
controller, so every source is constant for a note's life, and each modulator is a
fixed offset to its destination generator: nothing is evaluated per frame. A note-on
adds each modulator's output to the zone's generator and derives the voice from the
sums. A node with [control inputs](#control-inputs) evaluates them the same way at a
note-on, and again on each sounding voice when a controller they read steps.

- *Sources:* the note's velocity and key number (the zone's, where `velocity` or
  `keynum` replaces them), no controller, which is the constant 1, and controllers
  held at General MIDI's power-on value: CC7 at 100, CC10 at 64, CC11 at 127, the
  pitch wheel centred, its sensitivity at 2 semitones, and every other one at 0,
  the sustain pedal included. Controllers in the MIDI stream change nothing. On a
  node with control inputs, CC1, CC7, CC10, CC11, the pitch wheel and channel
  pressure are as its inputs have them; the others stay held.
- *Curves:* linear, concave, convex or switch, each unipolar (0 to 1) or bipolar
  (-1 to 1), rising or falling. Concave and convex are the specification's 96 dB
  curves: concave is `-20/96 log10((1 - x)^2)` and convex `1 + 20/96 log10(x^2)`,
  each reaching 1 at its end and capped there. A linear or switch source is
  normalized by its range (128 values, or the pitch wheel's 16384), as FluidSynth
  does, so a centred controller is exactly half and the switch is on from 64. A
  unipolar concave or convex curve runs over a 7-bit source's values 0 to 127, so
  127 gives 1. A bipolar one runs from the centre out each way, by the distance
  from the centre over half the range, as FluidSynth's does: a centred controller
  gives exactly 0 and 0 gives -1, but 127 falls short of 1 (0.75 on the concave
  curve).
- *Output:* the amount times the source and the amount source, each on its curve,
  then the transform: linear, or 2, the absolute value.
- *Levels:* within one zone, the last modulator wins when the source, destination
  and amount source match, even if the transform differs. Across zones, identity
  also requires the same transform: a local zone's modulator supersedes an
  identical global one. An identical preset modulator adds its amount to the
  instrument modulator's before the transform; otherwise their outputs add.
- *Default modulators* (below) run through the same evaluation. An instrument-level
  modulator replaces a default one when their source, destination and transform
  match, **whatever their amount sources**. So FluidR3's amount-0 modulators, note-on
  velocity to `initialFilterFc` with a velocity switch as their amount source, switch
  the velocity-to-cutoff default off. A preset-level modulator never replaces one.
- *Ranges:* a file modulator's destination is clamped after combining the
  instrument value, preset offset and modulator outputs. The cutoff keeps its
  existing policy: its modulators sum with its envelope and LFO terms, and the
  filter keeps the total below 0.45 of the graph's rate.
- *Ignored, unlisted:* a modulator the specification calls illegal: a source or
  amount source that is a MIDI controller it forbids (0, 6, 32 to 63, 98 to 101 and
  120 to 127), a general controller it does not list, or a curve type past switch;
  the link as an amount source; a transform other than 0 and 2. Also one that moves
  nothing in a voice: to an unused, reserved or unknown generator, to one that
  chooses zones or names what they play (`instrument`, `keyRange`, `velRange`,
  `sampleID`), or to `keynum` or `velocity`, which modulators read. Sample
  Generators (the eight address offsets, `sampleModes`, `overridingRootKey` and
  `exclusiveClass`) are not modulator destinations at either level. A link is
  ignored and listed, and so is a modulator with an amount to an effects send.

**Default modulators.** The specification's defaults, read at the held controllers:

- velocity to attenuation, 960 cB on a concave curve: a gain of
  `40 log10(velocity / 127)` dB, so -3.3 dB at 105, -7.0 at 85 and -11.9 at 64;
- velocity to cutoff, -2400 cents times `(128 - velocity) / 128`: linear at every
  velocity, with no velocity switch, so a softer note is never brighter;
- the controller defaults: CC7 at 100 attenuates every voice by a constant 4.2 dB on
  the same concave curve. CC11 to attenuation, CC10 to pan, and CC1 and channel
  pressure to the vibrato LFO add nothing at their power-on values. The defaults to
  the effects sends, which the node does not have, are left out. So is the pitch
  wheel's, whose destination is the pitch itself and which adds nothing with the
  wheel centred, on a node without control inputs; a node with them plays it;
- CC10's amount is 500 tenths of a percent, FluidSynth's reading of section 8.4.6.
  The specification's 1000, on a source that runs from -1 to 1, would reach each
  side at a quarter of the controller's travel. With 500, pan 0 is the left, 64 the
  centre and 127 just short of the right, as General MIDI pans. At the power-on 64
  either amount adds nothing.

A voice ends once its volume envelope has fallen 96 dB below its peak after its
attack, held or released, or when, with no loop left, it passes its sample's end. A
voice on a mode 1 loop ends only by its envelope. After the last voice the output is
exact zeros, and its slot is free from the frame after its last sound.

**Notes.** Every channel, channel 10 included, plays the one preset. Velocity is the
note-on's byte, and velocity 0 is a note-off. Program changes, controllers, pitch
bend and note-off velocity do nothing, and neither does a message with a data byte of
128 or more, which is not MIDI. That holds for a node with control inputs too: a
controller reaches it through its inputs and never through its MIDI. A key is a
channel and a key number. A key
struck again starts a new note beside the old one, so two parts in unison, on one
channel or two, both sound.

A note-off ends its key's oldest held note: it releases every voice of that note
still sounding. The node counts each key's held notes whatever has become of their
voices. So when that note was taken (below), or its voices ended by themselves while
it was held, its note-off is spent on it and releases no other note. A note-on that
matches no zone is a held note of its key too. A note-off with no held note on its
key does nothing, and the node keeps no credit for a later note-on.

**The pool.** The voice limit counts voices, so a note on a stereo pair takes two. A
note-off frees nothing: a voice is busy until it ends by itself. When a note-on finds
too few free voices, the node takes whole notes, every voice one note-on started,
until the new note has the voices it needs. A zone with no playable frames does
not need a slot and cannot cause a take. A stereo pair or a layered note never
loses one side to a take.

- *Which note goes:* released notes first, the one whose note-off came first. Only
  when none is left, held notes, the one whose note-on came first. Every note-on and
  note-off is numbered in stream order, so there are no ties. A note whose note-off
  the sustain pedal holds is a held note.
- *The fade:* a taken voice ramps linearly to zero over 6 ms, rounded to whole
  frames at the graph's rate, from full on the new note's frame. The new note starts
  at its own frame.
- *Tails:* each slot of the pool carries one fading tail beside its voice, and a tail
  does not count against the limit. A slot taken again within 6 ms stops its older
  tail at once.

**Exclusive class** (map ticket 09, D8). When a note starts a zone whose
`exclusiveClass` is not 0, every other sounding voice of that class ends, held or
released, on any channel: the scope is the whole node. The note's own voices are
spared, so a pair's two sides survive, and a hi-hat struck again ends the one before
it. An ended voice fades as a taken voice does, linearly to zero over 6 ms from the
new note's frame, in its slot's tail, and its slot is free at once: the class ends
its voices before the pool takes any note for the new one.

Taking and ending depend only on the event stream, so the output stays bit-identical
at every block size while the pool turns over, also when a class's end and a take
land on one slot.

**Known limitation: `MidiBlockNode`'s held flag.** `MidiBlockNode`, and
`MidiFileNode` with it, keeps one held flag per channel and key. So at Stop,
retrigger or a file's end it sends one note-off per key, and a second held note on
the same key and channel, such as a unison on one channel, keeps sounding. A
whole-clip render never depends on this, since every note gets its own note-off from
the file: it bites only under a realtime transport. The ticket that first gives the
node one, such as the editor's, counts held notes per channel and key in
`MidiBlockNode`.

`process()` allocates nothing: `prepare()` allocates the voices, their tails, room
for the most voices one note starts and the counts of held notes, 16 channels of 128
keys. Each zone's list of modulators is made when the preset is chosen. Voices and
tails render in slot order between events and control steps, so the output is
bit-identical at every block size, also while the controls move.

**Portable maths.** The node computes its output without the platform's maths
library. Maths libraries disagree on `exp2`, `pow`, `log10`, `sin` and `cos` in the
last place: MSVC's with Emscripten's, and even MSVC's Debug build with its Release
build, which rendered the default piano differently at 44.1 kHz. Map ticket 08
decided that a browser render matches the native one bit for bit, so every
transcendental value that reaches the output, whether computed at load, in
`prepare()`, at a note-on or per frame, comes from one internal header,
`nodes/src/SoundFontMaths.h`. Its `exp2`, `exp10`, `log10`, `sin` and `cos` are
built only from operations IEEE 754 makes exact or correctly rounded (`+ - * /`,
`floor`, `ldexp`, `frexp` and conversions), and no build fuses them (see
[project-foundations.md](project-foundations.md#implementation-conventions)). So the
same graph, soundfont, notes and sample rate render the same bits in every build.
The routines are within three units in the last place of the true values, far
inside the node's tolerances. A source check, CTest's `soundfont_portable_maths`,
fails when any other soundfont node source calls a maths-library transcendental
(`exp`, `exp2`, `pow`, `log`, `log10`, `sin`, `cos`, `tan` and their kin, in `std::`
or C form); `floor`, `ceil`, `fmod`, `llround`, `isfinite`, `ldexp`, `frexp` and
`sqrt` are exact or correctly rounded, and allowed. Golden tests in `soundfont_tests`
pin the bits: three clips that between them take every maths path the node has (the
second the LFOs, resonance, tuning and key scaling, the third file modulators and
exclusive classes), at 44.1, 48 and 22.05 kHz, as each render's frame count and a
hash of every 4,096 frames (`tests/GoldenRender.h`). A fourth plays the third's notes
on a node with [control inputs](#control-inputs) while the pedal and every controller
move, and pins the paths the controls add.
A change that alters them, such as a new maths path, updates their values in the
same commit, so review sees every change to the node's rendered bits. The web render
surface's [golden clips](web.md#golden-clips) pin the node's output through the render
core too, in every build: a change to what the node renders updates their values in
that same commit as well.

### Control inputs

A node built with `SoundFontNode::Controls::kInputs` has seven `value<float>` inputs
after `midi`, and follows them. The DAW builds every new soundfont instrument so, and
gives an older one a node with them at `track sound` ([daw.md](daw.md#the-instruments-controls)).
A node built without them, as `midi_cli`, the graph editor, the web render and every
project saved before automation build it, has none and plays exactly as before: every
controller held at its power-on value and the pedal not followed.

| Input | `Control` | Units and range | Rests at |
| --- | --- | --- | --- |
| `sustain` | `kSustain` | a flag, on from 0.5 | off |
| `mod-wheel` | `kModWheel` | CC1, 0 to 127 | 0 |
| `volume` | `kVolume` | CC7, 0 to 127 | 100 |
| `pan` | `kPan` | CC10, 0 to 127 | 64 |
| `expression` | `kExpression` | CC11, 0 to 127 | 127 |
| `pitch-bend` | `kPitchBend` | -8192 to 8191 | 0 |
| `pressure` | `kPressure` | channel pressure, 0 to 127 | 0 |

The resting values are General MIDI's power-on values. With every input at rest the
node renders the bits a node without inputs renders. A value past a controller's
range is held at its end, a value need not be whole, and a non-number is the resting
value. The flag is read as the mixer's flags are: anything below 0.5, a non-number
included, is off.

**An unwired input reads zero**, as every value input does. That is the resting
value for the pedal, the mod wheel, the pitch bend and the pressure. For `volume` and
`expression` it is 96 dB down each, all but silence, and for `pan` the left, so whoever
builds the node wires those three, as the DAW wires every control.

**Steps.** Each input is read with its steps (Buffers.h), so a change is heard from
its own frame at any block size. On one frame the controllers are taken first, then
the pedal, then that frame's MIDI: a note-on or a note-off on a step's frame sees the
new values.

**The sustain pedal** follows SoundFont 2.04, section 9.2. While it is on, a
note-off that finds a held note on its key is held: it is spent on that note, which
keeps sounding, loops on if its loop lasts while held, and counts as held when the
pool takes notes. On the frame the pedal goes off, every held note-off runs, in the
order they came. A note released before the pedal went on keeps releasing, and a
note-off with no held note on its key is dropped as ever. The render is the one a
node without inputs gives the same notes with each held note-off moved to the pedal's
last frame. The pedal is no modulator source: CC64 as a source stays 0.

**The six controllers** are the sources of every modulator that reads them, the
default ones and the file's own, as a source or as an amount source. The default
ones are CC7 and CC11 to attenuation, each `40 log10(value / 127)` dB; CC10 to pan;
CC1 and channel pressure to the vibrato LFO's depth, 50 cents each at 128; and the
pitch wheel to the pitch, 12700 cents scaled by its sensitivity of 2 semitones:
198.4 cents at the wheel's full travel. When a controller steps, each sounding voice
whose modulators read it works out its generators again, summing in the note-on's
order, and plays on from them:

- its pitch, its filter's cutoff and resonance, its LFOs' rates and what its
  envelopes and LFOs move, from the step's frame. A voice's sample on that frame is
  where it already was; the new pitch is in how far it moves on;
- its gain (attenuation and the filter's gain at DC) and its place (pan), in a
  straight line over 5 ms from the step's frame, the mixer gain's ramp
  ([ValueRamp](#mixer-nodes)), so a step in the volume does not click. A new step
  starts a new line from wherever the last one reached. A note-on takes the values in
  force at once;
- the time and level of each stage of an envelope that has not yet begun. A stage
  takes them when it begins, so a release already under way keeps its time, and one
  that begins after the step has the new one;
- not what its note-on settled: the points it plays, its exclusive class, a stage
  already begun and the LFOs' delays.

Once its gain and place have arrived, a voice moved to a controller's value plays what
a voice struck under that value plays. A voice begun under a preset that `setPreset`
or a load has since replaced, on a node that runs on, has no zone left to be worked
out from: it plays on as the controllers last left it.
Per-voice modulation is not followed: polyphonic pressure stays 0. The other
controllers stay held, sostenuto, soft pedal and the effects sends among them.

## Mixer nodes

Status: DAW GUI ticket 05 (`.scratch/daw-gui/issues/05-mixer-nodes.md`), which holds
the decisions.

The small nodes a mixer strip is made of. The value source and the gain are in
`modular/nodes/BasicNodes.h`; the pan node, the gate's two pieces and the level meter
are in `modular/nodes/MixerNodes.h`. All are header-only and know no DAW word: a strip
is wired from them by the app that names it. Every control is a value input, so
whatever drives it, a value source, a [line node](#the-line-node) or a
[modulator](#modulator-nodes), changes nothing in the node, and a value change never
needs a compile.

| Node | Ports | Behavior |
| --- | --- | --- |
| `ConstFloatNode(graph, v)` | `value` out | The value source: writes its value every block; `setConstant` between blocks is read by the next block |
| `GainNode(graph, channels)` | `in`, `gain` in; `out` | `out = in * gain`, smoothed |
| `PanNode(graph)` | `in` `audio<2>`, `pan` in; `out` `audio<2>` | A stereo balance, smoothed |
| `AnySetNode(graph, inputCount)` | `in` ×n in; `out` | 1 when any input is set, else 0 |
| `MuteSoloGateNode(graph)` | `mute`, `solo`, `any solo` in; `sounds` | 1 when the strip sounds, else 0 |
| `LevelMeterNode(graph, channels)` | `in`; `out` | Audio through unchanged; `takePeak()` |

- **The value source.** `ConstFloatNode` is it: no second node does the same job. Its
  setter refuses a non-finite value and is not thread-safe; whoever runs the block loop
  calls it between blocks, never beside `process()`, as for every edit while playing.
- **Following steps.** A value wire carries steps
  ([the kernel contract](project-foundations.md#kernel-contract), ADR-0012), and every
  node here that reads a value input follows them, in runs: a run is a stretch of the
  block over which none of the node's value inputs steps. `forEachRun`
  (`modular/nodes/ValueRuns.h`) cuts a block into its runs, and the node acts on
  `valueAt` at each run's first frame, so a step is heard on its own frame and a render
  does not depend on the block size. The node acts on the value and not on the run: a
  block's first run starts where the block does, whether or not anything changed
  there. None of these nodes reads only `valueAt(0)`, which would leave it
  block-latched. A render with no step inside a block is what it was before steps
  existed, bit for bit.
- **Smoothing.** A change lands on a frame: a block's first frame when a value source
  is set between two blocks, the step's own frame when the wire steps inside a block.
  The gain and the pan node move from the old value to the new one in a straight line
  over 5 ms from that frame, frame by frame (`ValueRamp.h`), counted in time and not
  in frames, so a ramp lasts 240 frames at 48 kHz and 480 at 96 kHz. A change during a
  ramp starts a full ramp from where the last one reached. The ramp's state moves one
  frame at a time, so a render depends on the frames the changes land on and never on
  the block size. Each `prepare()`, so each new Engine, starts at the input's value
  with no ramp. At rest the node multiplies by the value itself, so a render through a
  constant gain is what it was before smoothing existed, bit for bit. A value that is
  not finite, and the first change away from one, is taken at once with no ramp; the
  value source refuses one, so only another driver can send it.
- **Pan.** From -1, full left, through 0, the centre, to 1, full right. Left of centre
  the right channel falls linearly to silence and the left passes untouched; right of
  centre the reverse. The centre passes both channels bit for bit. A value past either
  end is held there; a non-number is the centre.
- **Flags.** A flag on a value wire is set when its value is at least 0.5; anything
  below, a non-number included, is not. The flag nodes write exactly 1 or 0.
- **Any set.** Its inputs are a value input set, as the sum's are
  (`modular/nodes/ValueInputSet.h`, `ValueInputSetNode`): every input is named `in`,
  `appendInput()` adds one after the others and `graph.removePort()` removes any one, a
  middle one included, unless it is wired; undoing the removal puts it back where it
  was. The two nodes share that code and each has only its own `process()`; their
  codecs share theirs too. With no inputs it writes 0. Its output steps on the frames
  its inputs step, when that changes what it says.
- **The gate.** A strip sounds when it is not muted and either nothing is soloed or it
  is: `sounds = !mute && (!anySolo || solo)`. Unwired, it sounds. Its output steps on
  the frames its inputs step, and feeds a gain, whose smoothing turns a mute into a
  5 ms fade from that frame rather than a click.
- **The meter.** `takePeak()` returns the largest magnitude of any sample on any
  channel since it was last called and starts the next peak at zero. It is read
  between blocks on the thread that runs the Engine. The peak is execution state: each
  `prepare()` starts it at zero and it is never saved.
- **Saving.** The value source and the gain keep their codecs in `primitiveCodecs()`,
  unchanged. The others are in `mixerCodecs()`, outside `primitiveCodecs()` for the
  soundfont codec's reason; see
  [graph-persistence.md](graph-persistence.md#mixer-representation).

## Value nodes

Status: automation ticket 01 (`.scratch/automation/issues/01-controls-the-table-the-chain-controls-and-set.md`).

Small nodes that work on value wires alone, in `modular/nodes/ValueNodes.h`, all
header-only. An app puts them between a value source and the value input it feeds, so
that something else can take the source's place, be added on top, or be written in
other units, while the input reads one wire as before; the DAW builds a control's chain
from them ([daw.md](daw.md#controls)). They know no DAW word. Each follows the steps on
its inputs in runs, as [the mixer nodes do](#mixer-nodes), and writes its output's steps
on the frames they fall on (automation ticket 02), so a step passes through a chain of
them on its own frame and a gain at the chain's end starts its ramp there.

| Node | Ports | Behavior |
| --- | --- | --- |
| `SelectNode(graph, pick)` | `first`, `second` in; `out` | Passes the input its switch picks, byte for byte, with its steps |
| `SumNode(graph, inputCount)` | `in` ×n in; `out` | The first input, plus each other in input order; steps wherever an input steps |
| `DecibelsToGainNode(graph)` | `decibels` in; `gain` out | 10^(dB / 20), held at +6 dB; minus infinity and a non-number give 0; turns each step |
| `ProductNode(graph)` | `in`, `by` in; `out` | `in` times `by`, worked out in double; a zero is +0; steps wherever either steps |

- **The select.** Its switch, `SelectNode::Pick::First` or `Second`, is a setting, set
  between blocks with `setPick` as every edit is, and saved. The input it picks passes
  byte for byte, minus zero and a non-number included, and each of its steps passes
  on its frame; an unwired input passes as an empty value, which reads as zero. The
  other input's steps do not reach `out`.
- **The sum.** It starts from its first input as it is and adds the others in input
  order, so one input passes bit for bit and the result never depends on block size.
  It steps on every frame one of its inputs steps, unless the total stays what it was.
  With no inputs it writes 0, and an unwired input reads zero. Its inputs are a value
  input set, as the [any-set node](#mixer-nodes)'s are: every input is named `in`,
  `appendInput()` adds one after the others and `graph.removePort()` removes any one, a
  middle one included, unless it is wired; undoing the removal puts it back where it
  was.
- **Decibels to gain.** `DecibelsToGainNode::gainOf(decibels)` is what it writes:
  `10^(dB / 20)` worked out in double and written as a float, with a level above +6 dB
  held at +6 dB, and minus infinity, or a non-number, giving 0. An app that writes a
  gain itself for a level in decibels calls the same function, so a gain fed straight
  and one fed through the node are heard the same. A step in decibels becomes a step
  of the factor on the same frame.
- **The product** (automation ticket 09). `ProductNode::productOf(value, by)` is what
  it writes: the two floats multiplied in double and written as a float, a zero always
  as +0, so a product with 0 added to a sum passes the sum's other inputs bit for bit.
  The DAW multiplies a [controller node](#controller-node)'s signal by a modulation's
  depth with one; a signal of a whole value as a share of its span, 127 or 8192, times
  that span comes back to the whole value exactly.
- **Saving.** Their codecs are in `valueCodecs()`, outside `primitiveCodecs()` for the
  soundfont codec's reason; see
  [graph-persistence.md](graph-persistence.md#value-representation).

### The transport follower

`modular/nodes/TransportFollower.h` is what a node that writes values over a timeline
shares with a clip: it follows the anchors on a transport input as `ClipNode` does,
and gives the beat at any frame and a grid of frames to step on. A node keeps one,
calls `prepare(sampleRate)` from its own `prepare()`, and feeds it its transport
input's events each block; it writes nothing itself and nothing of it is saved. The
line node, the LFO, the envelope follower and the controller node use it. The loop
node's tempo line works its steps out by itself ([LoopNode](#loopnode)), on a grid of
the same spacing counted from the same anchors. So a lane, a modulator and the tempo
that start together step on the same frames.

- **Anchors.** A play-from anchor (Play, a seek, a loop's wrap) starts it from its beat,
  on its frame. A place anchor starts one that follows nothing and is ignored by one
  that follows, as a clip ignores it. A tempo anchor re-anchors one that follows,
  without starting it. A stop stops it at its beat. An anchor naming no finite beat or
  no positive tempo is ignored, but a stop. `take(anchor, frame)` takes one and says
  whether it started the follower; `walk(events, blockStart, frames, run)` takes a
  block's anchors in order and calls `run` for each stretch of the block between them,
  with the follower as it stands there and whether an anchor started it on the
  stretch's first frame.
- **The beat.** `beatAt(frame)` comes from the last anchor alone, as a clip's frames
  do; stopped, it is the beat it stopped at. `frameOf(beat)` is the frame a clip would
  send a message at that beat: the anchor's frame plus the beats after it in frames,
  rounded.
- **The time.** `secondsAt(frame)` is the time the anchor that last started the
  follower says ([the transport message](#the-transport-message)), or its beat at its
  tempo from beat 0 where it says none, plus the frames since over the sample rate. A
  tempo anchor does not change it; stopped, it is the time it stopped at, and 0 before
  any anchor.
- **The grid.** Every millisecond's worth of frames, the sample rate's frames in a
  millisecond rounded (48 at 48 kHz, 44 at 44.1 kHz), counted from `startFrame()`, the
  frame of the last anchor that started the follower, or frame 0 before any.
  `gridAtOrAfter(frame)` is the first grid frame at or after a frame. A tempo anchor
  does not move the grid. So where the grid falls never depends on how frames are cut
  into blocks, and a passage played from the same anchor steps alike every time.

### The line node

Status: automation ticket 06 (`.scratch/automation/issues/06-lanes-and-overrides.md`).

A line drawn through points, and the node that plays one on a value wire as steps
(ADR-0012). The DAW's lane is a line node ([daw.md](daw.md#lanes)); the words lane and
automation are the DAW's, and the node knows nothing of what it feeds.

| Header | What it holds |
| --- | --- |
| `modular/nodes/Line.h` | `LinePoint`, `LineShape`, `curveShare`, `segmentValue`, `lineValueAt`, `checkLine`: the line itself, shared by whoever plays or draws one |
| `modular/nodes/LineNode.h` | `LineNode(graph, points, floor)`: `transport` event in; `out` value out (float) |

- **Points.** A point has a beat, zero or later, a value, and the shape of the segment
  that leaves it toward the next point: `Straight`, the default, `Hold`, or `Curve` with
  a tension from -1 to 1 (0 for the other two). Points are kept in beat order, and
  several may share a beat. A line has at least one. `checkLine(points, floor)` throws,
  saying why, for anything else, and the node's constructor and `setPoints` refuse
  what it refuses, changing nothing.
- **The line's value at a beat** (`lineValueAt`). Before the first point, the first
  point's value; after the last, the last one's; on a point's beat, its value, the last
  one's where several share the beat. Between two points:
  - straight: `a + (b - a) · x`, where `x` is how far along the segment the beat is, in
    beats, from 0 to 1;
  - held: `a`;
  - curved: `a + (b - a) · share(x)`, where, for `k = 6 · tension`,

    `share(x) = (1 - e^(-k·x)) / (1 - e^(-k))`, and `share(x) = x` for a tension of 0.

    A positive tension moves fast at first and settles into the next value; a negative
    one starts slowly and moves fast at the end. A tension and its negative mirror each
    other about the segment's middle, `share_t(x) = 1 - share_-t(1 - x)`, and at the
    middle `share(1/2) = 1 / (1 + e^(-3 · tension))`, about 0.95 for a tension of 1.
    `curveShare` works it out with `expm1`.
- **Minus infinity.** A point's value may be minus infinity, as a level in decibels may
  be silence. It is minus infinity on its own beat and through a held segment, and
  counts as the line's **floor**, a finite value the node holds as a setting, inside a
  straight or curved segment, so a ramp to or from it is a ramp to or from the floor.
  The DAW gives a volume lane a floor of -96 dB, and any other lane the bottom of its
  control's range.
- **Steps.** The node follows its transport input with a
  [transport follower](#the-transport-follower). While it follows, every point's value
  is a step on its own beat's frame, the frame a clip would send a message at that beat,
  and the last of several points on one frame holds. A straight or curved segment adds
  a step at each frame of the follower's grid strictly between its two points' frames,
  at the line's value at that grid frame's beat; a held segment adds none. So the value
  at a frame is the line's value at the later of the last grid frame and the last point
  frame at or before it. The grid counts from the frame of the anchor that started the
  follower, Play, a seek or a loop's wrap, so a play and a bounce from the same start
  step alike, every pass of a loop steps alike, and nothing depends on how the frames
  are cut into blocks. A tempo anchor moves the frames of the points after it with the
  beat, and the beat of a grid frame is read from the anchor in force, so a tempo
  anchor that lands between two grid frames, a tempo typed while playing, steps a ramp
  there to its value under the new tempo. Tempo steps made on the grid land on grid
  frames.
- **Stopped**, or before any anchor, it writes the line's value at the beat the
  follower stands at: beat 0 before Play, the beat it stopped at after a stop.
- **Editing.** `setPoints` replaces the points whole, between blocks, as every setting
  is set: no recompile. The next block works its value out again from the anchor it
  follows, so a play edited part way through is, from that block on, the play of the
  new points from the same start.
- **Saving.** Its codec, `modular.line/1`, saves its floor and its points as drawn,
  never the steps; it is in `lineCodecs()`, outside `primitiveCodecs()` for the
  soundfont codec's reason; see
  [graph-persistence.md](graph-persistence.md#line-representation).

## Modulator nodes

Status: automation ticket 07 (`.scratch/automation/issues/07-modulators-the-lfo-and-the-envelope-follower.md`);
an LFO's length and phase, ticket 21 (`.scratch/automation/issues/21-an-lfos-length-and-phase.md`).

Nodes that move a value by themselves, in `modular/nodes/ModulatorNodes.h`, both
header-only: an LFO that follows the beat or keeps its own time, and an envelope
follower that hears audio. An
app wires one's output into whatever value it moves, such as an input of a sum after a
value source; the DAW makes them a control's modulators
([daw.md](daw.md#modulators)). They know no DAW word.

| Node | Ports | Behavior |
| --- | --- | --- |
| `LfoNode(graph, wave, length, phase)` | `transport` event, `rate`, `depth` in; `out` | The wave at the beats, or the time, times the rate over the length, turned by the phase, times the depth |
| `EnvelopeFollowerNode(graph, channels, attack, release)` | `transport` event, `in` audio, `depth` in; `out` | The envelope of the input's largest magnitude, times the depth |

- **Following the transport.** Each keeps a [transport follower](#the-transport-follower)
  on its `transport` input, as a clip follows the timer. While it follows, it writes a
  step at each frame of the follower's grid, every millisecond counted from the anchor
  that started it, and at each frame one of its value inputs steps, so a step of its
  depth or its rate is taken on its own frame. A block's first value is the one it last
  wrote, and a wave set between blocks is taken from the next block's first frame. So
  where it steps never depends on how frames are cut into blocks. Before any anchor it
  writes 0, and while stopped it holds what it last wrote. Its output is its signal
  times its depth, written without the sign of a zero, so a modulator at depth 0 writes
  +0 alone and a sum it feeds passes its other inputs bit for bit.
- **The LFO's length**, a setting, is how long a cycle takes: `LfoNode::Length::beats(n)`,
  from 1/16 to 64 beats, follows the beat; `Length::milliseconds(n)`, from 10 to 60000,
  keeps its own time. One beat is the default. Its rate counts the cycles in each
  length, so its **speed** is the rate over the length, cycles per beat, or the rate
  times 1000 over the milliseconds, cycles per second: `LfoNode::speedOf(length, rate)`.
- **The LFO's place**, in cycles, is the beats, or in milliseconds the time
  ([the transport follower](#the-transport-follower)), times its speed. At an anchor
  that starts it following (Play, a seek, a loop's wrap) it takes the beat, or the time,
  the anchor gives times the speed it reads there; from there it moves on by the beats,
  or the time, that pass times the speed it reads, so a rate or a length that changes
  changes the speed from its frame, not the place in the wave, and a length switched
  between beats and milliseconds goes on from the place reached. A passage played from
  the same beat at the same speed moves alike every time, and with a speed that never
  changes the place is the beat, or the time, times the speed exactly. A tempo anchor
  changes how fast beats pass, and so how fast an LFO in beats moves; it changes neither
  the time nor an LFO in milliseconds. Since an anchor's time is where its beat falls
  from beat 0 as the timeline plays, Play, a seek and every pass of a loop start an LFO
  in milliseconds where the timeline played from beat 0 would have it, through a tempo
  line too.
- **The LFO's phase**, a setting in degrees from 0 to 360, 0 by default, turns the wave
  along its cycle: the signal at a place `x` is the wave's at `x + phase / 360`
  (`LfoNode::signalAt`). A phase that changes moves the wave from the next block's
  first frame. `setLength` and `setPhase` refuse what the LFO does not take, changing
  nothing (`validLength`, `validPhase`). A window drawing the curve ahead works the
  same: for an LFO at rate r, length L and phase φ, the signal at beat b is the wave's
  at b · r / L + φ / 360 in beats, and at t · r · 1000 / L + φ / 360 in milliseconds,
  where t is the time the timeline reaches b from beat 0, `framesToBeat` over the
  sample rate.
- **The LFO's waves**, at a phase `p` in the cycle (its fraction), from -1 to 1:
  `sine` is sin(2πp); `triangle` rises from 0 to 1 at a quarter, falls to -1 at three
  quarters and back to 0; `square` is 1 for the first half and -1 for the second;
  `rising-saw` is 2p - 1 and `falling-saw` 1 - 2p. So at the start of each cycle a sine,
  a triangle and a square are at 0, 0 and 1, and the saws jump there. Sine is the
  default; the wave is a setting, `setWave` between blocks. `LfoNode::nameOf` and
  `waveNamed` spell the waves as the codec and the DAW do.
- **The LFO's rate** is in cycles a length, held from 1/64 to 16 (`LfoNode::kSlowest`
  and `kFastest`); a non-number reads as 1. One beat long, as every LFO was before it
  had a length, it is in cycles per beat, and the LFO moves to the bit as it did.
- **The follower's envelope** follows the largest sample magnitude across the channels
  of `in`, a louder sample than 1 counting as 1 and a non-number as silence, so the
  signal runs from 0 to 1. Each frame moves it 1 - e^(-1 / (time in frames)) of the way
  to that frame's magnitude: the attack's time toward a louder one, the release's toward
  a quieter one, 10 ms and 150 ms by default and from 0 to 10000 ms, a time of 0 taking
  it at once. They are settings, `setAttack` and `setRelease` between blocks, which
  the DAW's `mod attack` and `mod release` call; each refuses a time out of range,
  changing nothing, and a change is taken from the next block's first frame. At each
  anchor that starts it the envelope starts at rest, 0, before that frame's sample, so
  a bounce does not depend on what was played before it. While stopped it neither
  hears nor moves.
- **Saving.** Their codecs are in `modulatorCodecs()`, outside `primitiveCodecs()` for
  the soundfont codec's reason; see
  [graph-persistence.md](graph-persistence.md#modulator-representation). The LFO's
  wave, length and phase are saved; its place in the wave, the envelope and what they
  write are execution state and never saved.

## Controller node

Status: automation ticket 09 (`.scratch/automation/issues/09-controllers-reach-the-instrument.md`).

`ControllerNode(graph, followed)`, in `modular/nodes/ControllerNode.h`, header-only,
follows controllers in the MIDI on its `midi` input, each on a value output of its own,
so that whatever a value wire feeds can move with a clip's pedal, mod wheel or pitch
bend. The DAW feeds it a track's clips through their merge and makes each output a
control's modulation through a [product](#value-nodes) with a depth
([daw.md](daw.md#the-instruments-controls)). It knows no DAW word.

| Ports | Behavior |
| --- | --- |
| `transport` event, `midi` event in; one `out` per controller followed, named as it is | Each followed controller's signal, stepping on each message's frame |

- **Controllers.** A control change, `cc0` to `cc127`, the pitch bend, `pitch-bend`,
  and the channel pressure, `pressure`: places 0 to 127, `kPitchBend` (128) and
  `kPressure` (129). `ControllerNode::nameOf` and `controllerNamed` spell them, as the
  DAW's clip commands and the codec do; `cc064` and `cc128` name none.
- **Signals.** A controller's signal is its value less its resting value, as a share of
  its span, 127, or 8192 for the pitch bend, worked out in double and written as a
  float, so it runs within -1 and 1: `signalOf(controller, value)`. A controller rests
  at General MIDI's power-on value: `cc7` at 100, `cc10` at 64, `cc11` at 127, the
  pitch bend at its centre and every other at 0, so its signal at rest is 0. `cc64`,
  the sustain pedal, is followed as a switch, 0 below 64 and 1 from 64, as SoundFont
  2.04 section 9.2 reads it. A pitch bend's value is its 14 bits less 8192.
- **Every channel alike.** It follows a controller on every channel alike, as the
  soundfont node plays every channel alike, and the latest message wins, of several on
  one frame the last. A message that is no well-formed control change, pitch bend or
  channel pressure, a note included, moves nothing.
- **Steps.** Each message of a followed controller is a step on its own frame. Each
  output holds from a block's first frame what its controller held at the end of the
  block before, so where it steps never depends on how frames are cut into blocks.
- **Back to rest at an anchor.** It follows its `transport` input with a
  [transport follower](#the-transport-follower): at each anchor that starts it following
  (Play, a seek, a loop's wrap), every controller goes back to rest on that frame
  before the messages there, so a passage never inherits what an earlier play left, and
  a clip's chase on that frame sets what came before. As the value wire keeps the last
  step on a frame, a controller put back to rest and chased to the value it already had
  makes no step there.
  It takes a message whether or not it follows: a stop leaves every controller where it
  is.
- **Following.** The controllers it follows are a setting, in its outputs' order.
  `follow(controller)` adds one, on a new output after the others, edit-only; it refuses
  a controller that is none or one it follows already. `graph.removePort()` takes one
  off with its output, unless it is wired, and `reinsertPort()` puts it back where it
  was. It keeps every controller's value, followed or not, so one it starts following
  while the song plays starts from where the music has it.
- **Saving.** Its codec is in `controllerCodecs()`, outside `primitiveCodecs()` for the
  soundfont codec's reason; see
  [graph-persistence.md](graph-persistence.md#controller-representation). What its
  controllers hold is execution state and never saved.

## PluginNode

Status: plugin-hosting tickets 01, 03, 04, 05 and 12. See `.scratch/plugin-hosting/spec.md`
("The plugin node") for the end state: ticket 03 added [the plugin list](#the-plugin-list)
a project's plugins are found in, ticket 04 the saved form, ticket 05
[plugin windows](#plugin-windows) and ticket 12 the node in the graph editor
([graph-editor.md](graph-editor.md#host-a-plugin)); later tickets add the tail and
offline mode.

Include `modular/nodes/PluginNode.h` and link `modular_plugin`, which every build has.
The node hosts a plugin of any format in process: VST3 plugin hosting is the only
format built, behind a format seam (`modular/nodes/PluginFormat.h`) that a later format
or a sandbox fills the same way, and only with `MODULAR_VST3` on
([windows.md](windows.md#vst3-plugin-hosting)). A build without it, the `web` build
among them, has no format, so every plugin node there is missing. The node names no
format's type; only `nodes/src/Vst3Format.cpp` reads the SDK.

**Words.** A *plugin* is a class a *bundle* holds: VST3 lays a bundle out as a folder,
`Synth.vst3/Contents/x86_64-win/Synth.vst3`. A *reference* names the class by what it
is, never by where it is installed (ADR-0013): its format, its class id (VST3's 32
hex digits), its bundle's file name, its name, vendor and version. A *resolver* finds
where the class a reference names is installed; the apps pass the plugin list, tests
one over the fixture folder (`tests/PluginFixtures.h`). A plugin's *state* is the
bytes it saves of itself. A *missing* node holds a reference its resolver cannot find
or load.

| Surface | Behavior |
| --- | --- |
| Construction | `graph.addNode<PluginNode>(resolver, setup)`: the setup's reference, its kind (absent: the plugin's own), its width (1 or 2), its state (empty: the plugin's defaults), its param inputs and the sound sheet a missing node keeps. Throws for another width, a param named twice, or a missing plugin with no kind |
| `reference()` | What a project saves: the installed class's own once loaded, the given one byte for byte while missing |
| `kind()` / `channels()` / `loaded()` | Instrument or effect, the audio ports' width, and whether the plugin loaded |
| `midiIn()`, `controlIn(control)` inputs | An instrument's: `midi`, `event<midi>`, then seven `value<float>` inputs, `sustain`, `mod-wheel`, `volume`, `pan`, `expression`, `pitch-bend`, `pressure`; `kNoPort` on an effect |
| `audioIn()` input | An effect's: `in`, `audio<width>`; `kNoPort` on an instrument |
| `out()` output | `out`, `audio<width>` |
| `params()` | The automatable params in the plugin's order: id, name, default and whether it is the bypass; none while missing |
| `paramValue(id)` / `paramText(id, value)` | A param's value, 0 to 1, and the plugin's own text for a value ("-6.0 dB") |
| `setParam(id, value)` / `setValues()` | Edit-only: sets a param, clamped, and keeps the value; see Params |
| `addParamInput(id)` / `paramInput(id)` / `paramOf(port)` / `paramInputs()` | Edit-only: a `value<float>` input for a param, named by it, after the others; `graph.removePort()` removes one |
| `lastTouched()` / `bypassParam()` | The param the plugin's own window touched last, and the plugin's bypass param |
| `onEdit(handler)` | Each edit the plugin's own window makes, and each `edit()`: a param's begin, values and end, and "changed" for a change that is no param |
| `edit(edit)` | An edit made in a window an app draws for the plugin, the generic one: taken as the plugin's own window's edits are (see [Plugin windows](#plugin-windows)). Throws while missing, and for a begin or a value of a param it lacks or a value that is no number; an end is never refused |
| `editsUnderWay()` | The params whose edit the plugin itself began and nobody has ended: a gesture under way in its own window |
| `state()` / `setState(bytes)` | The plugin's state now, a `.vstpreset`'s bytes for VST3; a missing node's as it was given. `setState` throws for another plugin's state, bytes not in the layout, or while missing |
| `sheet()` | The sound sheet: the preset the plugin says it is on, and each listed param moved from its default, with its value and text; a missing node's as it was given. See Saving |
| `latencySamples()` | What the plugin last said it lags by: 37 for Test Delay |
| `restartWanted()` / `restart()` | The plugin asked to be set up again, and the answer, between blocks |
| `openOwnWindow(parent)` | The plugin's own window (its interface) in a native parent window an app made; null while missing or when it has none, and `std::runtime_error` when it has one that would not open, saying why. Close it before the node goes; [Plugin windows](#plugin-windows) wrap it |
| `thread()` | The thread that made the node, and so its plugin |
| `warnings()` | Why it is missing or silent: see Missing and failing |

**Ports.** An instrument has `midi`, its seven control inputs, then its param inputs,
and `out`; an effect has `in`, its param inputs, and `out`. The node asks the plugin
for its width on its main buses. A plugin that refuses takes what it will: a mono
plugin hears the average of the node's channels and is heard on every one. A
side-chain bus hears silence and has no port. An instrument's other outputs and any
MIDI a plugin sends go unused, until buses exist.

**Notes and controls.** Note-ons, note-offs and a key's pressure reach the plugin at
their frames. Controllers, channel pressure, pitch bend and program changes in the
MIDI are ignored: a controller reaches an instrument only by a way a lane can take, its
control inputs. Each control input is in a soundfont's units
([Control inputs](#control-inputs)) and reaches the plugin through its own MIDI mapping,
as a step of the param it maps that MIDI controller to on any channel: the sustain as
on (1) or off (0) from one half, 0 to 127 as that over 127, the bend's -8192 to 8191
as 0 to 1 with its centre exactly 0.5. A non-number is the control's resting value. A
plugin that maps a controller to nothing hears nothing of that control.

**Params.** A param input carries the param's value, 0 to 1, clamped; a non-number is
0. A step at frame k reaches a VST3 plugin as two points, the old value at k - 1 and the
new at k, since VST3 reads a param's points as a line from each to the next
(ADR-0012); a step at a block's first frame is the new value alone. A control or param
input with nothing wired to it carries no value, so its param keeps the value it has,
where a soundfont's unwired volume is silence. A param with no input keeps the value
`setParam` gave it: the plugin's controls take it at once, its processor at the start
of its next block, so a value set while no Engine runs is heard from the next run's
first frame, and `state()` holds it only once a block has run. An edit in the plugin's
own window reaches the processor the same way. Every run starts the same: the plugin
is activated afresh and its first block sends each wired input's value at frame 0, so
a second Engine on the graph renders what the first did.

**State.** For VST3 the state is a `.vstpreset`: the processor's chunk and the
controls' chunk under the class id, laid out by the SDK's preset file, so a preset
file and a saved state are the same bytes. A state given at construction may carry
the id of a class the installed one replaces. One the plugin refuses leaves the node
missing, with the state kept, so nothing the user did is lost.

**Latency and restarts.** `latencySamples()` is what the plugin said when it loaded,
then when each run started. A plugin may know it only once set up for the rate: a run
that finds another sets the restart request, so a client that compiled with the old
one compiles again. A plugin asks for a restart itself when its latency, buses, params
or MIDI mapping change; VST3's `restartComponent` sets the request. A client answers
between blocks with `restart()`, which sets the plugin up again, running or not, and
reads its latency and params afresh; it recompiles after. Test Delay's `Long` param
asks for one from a Windows timer, as a plugin posting work to itself does.

**Missing and failing.** A class its resolver cannot find makes a missing node, whose
one warning names it: `cannot find Synth (Vendor 1.2)`. One that will not load is
missing too: `cannot load Synth (Vendor 1.2): Synth.vst3 is not a plugin: it has no
plugin factory`, or another reason in Modular's own words, never the SDK's or the
system's, and never a folder. A missing node keeps its reference, its state and the
ports it was given (a param input it could not name is `param <id>`), keeps the values
`setParam` gives it, and is otherwise inert: a missing instrument plays silence and a
missing effect passes its input through. A plugin that refuses the rate or block size,
that fails while processing, or that is prepared on the wrong thread does the same for
the rest of its run, with its own warning (`Test Synth failed while processing; it is
silent`), and the run goes on; the next run tries it again. An installed version older
than the reference's loads with a warning naming both (`Synth is version 1.1 here,
older than the 1.2 it was saved with`); a newer one loads silently, and so does a
class that replaces the saved one.

**Saving.** The codec `modular.plugin/1`, from `pluginCodecs(resolver)` in
`modular_plugin_persistence`, saves the reference, the state, the param inputs, the
values `setParam` gave and the sound sheet, and opens a plugin the resolver cannot find
as a missing node that saves all of it back byte for byte; see
[graph-persistence.md](graph-persistence.md#plugin-representation). The sheet is worked
out from the plugin at every Save: the preset's name, which a VST3 plugin reports
through its root unit's program list (`IUnitInfo`), and every param `params()` lists
whose value is not its default, in the plugin's order, with `paramText`.

**Threads.** Every call that reaches the plugin but `process()` is made on the thread
that made the node: an Engine is built and released there, as the DAW's `Playback`
does. A node prepared on another thread is silent with a warning. That thread also
pumps its window messages between its other work, with `pumpPluginMessages()`, since
plugins post work to themselves that way. The graph editor's `GraphExecution` builds
its Engine on the window's thread, hands it to its worker for `process()` alone and
releases it on the window's thread, whose message loop pumps the plugins' messages
([graph-editor.md](graph-editor.md#run-and-edit)). A plugin that crashes takes the
process with it: hosting in process cannot contain that.

**Block size.** The node hands the plugin the Engine's blocks unchanged, so it is
block-size invariant exactly when its plugin is. The fixtures are; the SDK's Note
Expression Synth is not.

**The fixture plugins** are Modular's own, built from the fetched SDK into the build
folder and never installed (`tests/fixtures/plugins/`, each documented in its source):
Test Synth, an instrument whose output is a formula of its notes, its `Level` param and
the seven controls, with a minimal window of its own; Test Delay, an effect delaying by
37 frames; Test Gain, with a gain, a bypass and a side-chain; Test Mono, with mono buses
only; Test Big State, whose state is as big as a test chooses and which names its
preset; Test Params, passing its input through, with 1,800 params; and Not a plugin.
Fixture.h gives each bundle hooks a test calls in place of a person at the plugin's own
window.
`plugin_node_tests` drives them through the node, and `plugin_persistence_tests`
through Save and Open, every sound case at block sizes 1, 7, 64, 97, 509 and 512. The
SDK's own example plugins were run through the node by hand: see the ticket,
`.scratch/plugin-hosting/issues/01-the-plugin-node-plays-fixture-plugins.md`.

## The plugin list

Status: plugin-hosting ticket 03
(`.scratch/plugin-hosting/issues/03-the-plugin-list-and-its-scan.md`). The graph
editor keeps one and scans it at start ([graph-editor.md](graph-editor.md#host-a-plugin),
ticket 12); the DAW's `plugins` commands (ticket 07) and its window's panel (ticket 13)
read it later.

Include `modular/nodes/PluginList.h` and link `modular_plugin_list`, which the build has
with `MODULAR_VST3` on. The list is every plugin class installed on this machine, found
by a scan and kept in a file outside any project that every app shares, and it is the
resolver an app hands a [plugin node](#pluginnode). It is portable C++: only the formats
behind the seam load bundles, and running the helper has a Windows branch and a POSIX
one, which no build compiles yet.

| Surface | Behavior |
| --- | --- |
| `pluginPlaces()` | Where the list looks and keeps itself: each format's standard folders, in the formats' order, and `plugin-list.txt` in a `Modular` folder of the user's local application data folder (`%LOCALAPPDATA%` on Windows), unless the two variables below say otherwise |
| `PluginList(places, helper)` | Reads the list kept in the places' file, if there is one. `helper` is the `plugin_scan` program, which the apps ship beside them |
| `scan()` | What a start does: scans each bundle new or changed since its last scan, skipped or not, keeps what it knew of the rest, forgets those no longer there, writes the file and returns the bundles it scanned |
| `rescan()` | Scans every bundle again, those skipped included |
| `entries()` | Each class listed: its reference (format, class id, bundle name, name, vendor, version), its kind, the ids it replaces, its bundle's path on this machine and whether it has a window of its own |
| `skipped()` | Each bundle, or class of one, the scan could not list, with why |
| `find(reference)` | The resolver's answer: see Finding a class |
| `named(name, vendor, format)` | The class a command line names: see Finding a class |

**Bundles.** The list searches its folders and their subfolders, eight deep, for what a
format calls its bundle, by name alone: VST3's are files or folders named `Name.vst3`,
which are not searched further. VST3's folders are the user's own,
`%LOCALAPPDATA%\Programs\Common\VST3`, then the shared `Common Files\VST3` under
Program Files, as the SDK's own host searches them, and no other (the spec's R2 Q11).
Bundles are listed folder by folder, each folder's in the order of their paths.

**The scan.** Each bundle is scanned by one run of the helper, `plugin_scan <format>
<bundle> <out>`, in a process of its own with no window: it lists the bundle's classes,
loads each to ask whether it has a window of its own, and writes what it found to
`<out>`. That runs the plugin's own code, so a plugin that crashes or hangs takes only
the helper with it. A run that crashes, fails or runs past 10 s (`kPluginScanLimit`)
leaves its bundle skipped with its reason: `Synth.vst3 crashed its scan (exception
0xC0000005)`, `Synth.vst3 failed its scan (exit code 3)`, `Synth.vst3 took longer than
10 s to scan`, or the format's own (`NotAPlugin.vst3 is not a plugin: it has no plugin
factory`). A class that will not load is skipped by itself (`Synth would not load: it
would not initialize`) and the bundle's others are listed. A helper that will not start
throws and changes nothing; a file that cannot be written throws after the scan.

**What changed.** A bundle's signature is a digest of each of its files' modified time
and place in it, and their sizes together, each read from the file itself: Windows'
folder listings can lag until a file is next opened, as a scan opens a plugin's library.
A file put back with an older time counts as a change, as an installer may put one. A
start scans a bundle whose signature differs from its last scan's, so a plugin
installed, updated or replaced is scanned, and a skipped bundle stays skipped until it
changes or a rescan.

**Its file.** Text, a header line and then each bundle's line followed by what its scan
found, fields separated by tabs, with a tab, a line end or a backslash in a field
escaped as `\t`, `\n`, `\r` or `\\`, and paths written with `/` (the tabs shown here as
spaces):

```text
modular.plugin-list/1
bundle  VST3  C:/Program Files/Common Files/VST3/Synth.vst3  134420590955418018  6539776
class   VST3  <class id>  Synth.vst3  Synth  Vendor  1.2  instrument  window  <old id>…
skipped <reason>
```

The helper writes the same `class` and `skipped` lines, then `end`. The list is written
beside its file and moved into place, so it is never half written. It only saves
scanning again: a file that is no such list is read as an empty one, which the next
scan rewrites. No project names it or anything in it (ADR-0013).

**Finding a class.** `find()` answers a saved reference, within its format: the class
with its class id, compared in either case, else the first class listing that id among
those it replaces, which VST3 reads from the `Compatibility` of the bundle's
`Contents/Resources/moduleinfo.json`. Of two bundles holding one class, the first listed
is found, so the user's own folder comes before the shared one. A format this build
lacks finds nothing. `named()` matches a name exactly, a vendor and a format narrowing
it: plugins of one name by two vendors with no vendor given throw `plugin list: plugins
by more than one vendor are named Echo (Acme, Beta): name the vendor`; with no format,
the first format in the fixed order (`pluginFormats()`, VST3 first) that has the plugin,
so a line keeps its meaning when a format is added (the spec's R4 Q16).

**Two variables, for tests and scripts only.** `MODULAR_PLUGIN_FOLDERS` replaces the
folders searched (separated as in `PATH`: `;` on Windows, `:` elsewhere) and
`MODULAR_PLUGIN_LIST` the list's file, so a test never scans or writes the user's own.
Set to nothing, each counts as unset. They are not a setting for musicians: Modular
reads the standard folders only.

**Tests.** `plugin_list_tests` copies the fixture bundles into a folder of its own and
runs the real helper over them. Two fixtures are the scan's own: Crashes on scan
(`CrashesOnScan.vst3`, whose plugin factory crashes whoever asks for it) and Hangs on
scan (`HangsOnScan.vst3`, whose factory never returns), built apart under
`MODULAR_PLUGIN_SCAN_FIXTURES` so nothing that loads bundles in its own process meets
them. Test Gain's `moduleinfo.json` says it replaces the id an older Test Gain had.

## Plugin windows

Status: plugin-hosting ticket 05. The graph editor opens them
([graph-editor.md](graph-editor.md#host-a-plugin), ticket 12), owned by its window; the
DAW's window opens them in a later ticket of `.scratch/plugin-hosting/`.

Include `modular/nodes/PluginWindow.h` and link `modular_plugin_window`, built with
`MODULAR_VST3` and so on Windows alone: the windows are plain Win32
(`nodes/src/PluginWindowWin32.cpp`), so both apps use them whatever draws their own.
A plugin window is a floating window of its own for one [plugin node](#pluginnode),
holding the plugin's own interface or the *generic window*: a slider per automatable
param under a box that filters them by name.

| Surface | Behavior |
| --- | --- |
| `PluginWindow(node, kind, title)` | Opens and shows a window for the node's plugin, titled `title` or else the plugin's name: `kOwn` the plugin's own, `kGeneric` the generic one. Throws on another thread than the node's, while the node is missing (`plugin window: Synth (Vendor 1.2) is missing`) and while the kind that would open is open (`plugin window: Synth has its own window open already`, `... has its generic window open already`, or `plugin window: Gain has no window of its own, and its generic window is open already`) |
| `kind()` / `notice()` | Which window opened, and why the plugin's own did not: `Test Gain has no window of its own`, or `Synth's own window would not open: it refused the window it was given` |
| `isOpen()` / `handle()` / `close()` | Open until `close()`, a person at its close box or its destruction closes it; its HWND while open |
| `rows()` | The generic window's sliders after the filter: each param's id, name, value and the plugin's own text for it |
| `sliderArea(id)` | Where a param's slider lies in the list while its row is in view: a press at x gives the value (x - left) / (right - 1 - left), clamped |
| `kFilterBox` / `kParamList` | The generic window's filter box and list, as a person finds them: child control ids of `handle()` |

**One of each per plugin, on its thread.** A plugin has at most one window of each kind
open, so its own window and its generic one may stand side by side, and a plugin view
is never opened twice; once one is closed, another may open. A window is made, used and
destroyed on the thread that made its node, which pumps its messages with
`pumpPluginMessages()`, and goes before the node.
It is a top-level window with no owner: a window owned across threads joins the two
threads' input, so a plugin window owned by the DAW's window would freeze that window
while a command runs (the spec's R2 Q7). An app that opens one on its own window's
thread may give it an owner through `handle()`.

**The plugin's own window.** The plugin draws in the window, which is sized as the
plugin says. When the plugin asks for another size, the window takes it. When the
plugin says it can be resized, a person may drag the window's edge: as the edge moves
the plugin takes each size or the nearest it allows (VST3's `checkSizeConstraint`), and
the edge holds to what it took. Closing the window removes the plugin's view first and
leaves the plugin loaded and as it was.

**Asking for the plugin's own window** gets the generic window in its place, with a
notice above its filter box that names the plugin, when the plugin has none here or its
own will not open. A plugin whose own window draws in no Windows window has none here,
as [the plugin list](#the-plugin-list) also says; one that refuses the window it is
given will not open.

**The generic window.** A row per automatable param in the plugin's order: its name, its
slider and the plugin's own text for its value (`-6.0 dB`). A param is listed when its
name holds each word typed in the filter box, case aside: `osc 2 lev` finds
`Osc 2 Level`. The list draws only the rows in view, so 1,800 params cost the same three
child windows as two. It scrolls by its scroll bar, the wheel (three rows a notch) and
the arrow, Page Up, Page Down, Home and End keys. Ten times a second it reads the params
afresh, as after a restart, and draws again when a value it shows was changed elsewhere,
by a command or the plugin itself.

A press on a slider begins its param's edit and moves the param to where it was
pressed; each move while pressed moves it again when that changes the value, even off
the row; the release ends the edit. So a drag is one begin, its values and one end, as
an edit in a plugin's own window is.

**Edits.** Whichever window makes them, a person's edits reach the node's `onEdit()`
handler, in order, on the node's thread: a param's begin, its values and its end, and
"changed" for a change that is no param (VST3's dirty flag), so that an app turns them
into what it keeps, such as command lines. The generic window's go through
`PluginNode::edit()`, which the plugin takes as an edit in its own window: the param
moves in the plugin at once and in its processor at its next block, and becomes the
last touched, with `setValues()` left as it is. Every begin gets its end: a window
closed mid-drag ends its edit, and a plugin's own window that goes with an edit the
plugin left open (`editsUnderWay()`) ends that too; an end is never refused, so a
gesture whose param a restart took away still ends. The handler runs inside the
window's message handling: it may queue work, but it must not close or destroy the
window there.

**Nothing saved.** Neither window is part of a project: opening or closing one changes
neither the plugin's state nor its node.

**Tests.** `plugin_window_tests` opens Test Synth's own window (laid out in
`tests/fixtures/plugins/TestSynth.cpp`), the generic windows of Test Gain, Test Synth and
Test Params, and Test Synth's own refusing to open, on a private desktop, and acts as a
person does: by messages to the windows a person would press, drag, type into or
scroll. `rows()` and `sliderArea()` are what a test reads there in place of the pixels;
an app's own tests can drive the windows the same way. See
[windows.md](windows.md#vst3-plugin-hosting).

## MainOutputNode

Include `modular/nodes/MainOutputNode.h`; the node is header-only. It is where a
project's sound leaves the graph: one `in`, `audio<2>`, no output, and no device.
Whatever runs the Engine takes each block from it after `engine.process()`:
`frames()` is the last block's frame count, and `left()` and `right()` its samples,
valid until the next block and read on the thread that runs the Engine. `prepare()`
sizes its two buffers to the maximum block, so `process()` only copies; a new Engine
starts it with no block. An unwired input hands over silence. It knows neither a
sound card nor a file, so the graph a DAW bounces is the graph it plays (see
[daw.md](daw.md)). The web render keeps its own sink and does not use it.

Codec `modular.main-output/1`, from `mainOutputCodecs()` in
`modular_primitive_persistence`, outside `primitiveCodecs()` for the soundfont
codec's reason; see
[graph-persistence.md](graph-persistence.md#main-output-representation).

## AudioOutputNode

Include `modular/nodes/AudioOutputNode.h` and link `modular_windows_audio` on Windows.
It has one `audio<1>` or `audio<2>` input (`in()`), selected at construction, and no
output ports. It plays every received block, including silence on a disconnected
input. Device output is independent of MIDI parsing and WAV capture.

`prepare()` opens the Windows default output device and preallocates eight buffers.
It accepts integer rates from 1,000 to 384,000 Hz, subject to device support, and
maximum block sizes between one frame and one second. Device-open and preparation
failures throw. Processing interleaves the audio into PCM16, clamps finite samples
to [-1, 1], replaces non-finite samples with silence, and submits the buffers.

The adapter uses the Windows SDK's buffered WinMM `waveOut` API to keep this first
Windows implementation contained and dependency-free. Microsoft classifies it as a
legacy API and recommends WASAPI for modern Windows audio; a later backend can
replace the private implementation without changing graph ports. See
[waveOutOpen](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutopen)
and [Microsoft's waveform-audio guidance](https://learn.microsoft.com/en-us/windows/win32/multimedia/processing-the-mm-wom-done-message).

Run the Engine on an application worker thread: this sink waits when its queue fills.
It is not a hard-realtime callback implementation. At 48 kHz with 512-frame blocks,
the eight buffers hold about 85 ms; actual speaker latency includes Windows/device
buffering and is not measured or compensated. Device selection, hot-plug recovery,
input recording, ASIO, and multiple-device synchronization are not implemented.

Runtime write failures and bounded wait timeouts are stored rather than thrown by
`process()`. The host must check `failed()`; `errorMessage()` supplies details outside
processing. Call `drain()` on the processing thread after the final block to finish
queued playback. `queued()`, on the processing thread, counts the blocks written
that the device has not yet played: a host finds the position heard from it.
`drop()`, on the processing thread, discards those blocks at once with `waveOutReset`
and returns how many, keeping the device open for the next block: a host stops what
is heard with it, or moves it, as the DAW does at a seek while playing. The reset takes about 10 ms, and the device starts playing again
about 30 ms after it, so what is written next is heard after a gap. Engine teardown
calls `release()`, which resets playback and closes the device while retaining the
authored node. Destruction also releases it. Preparing, processing, draining,
dropping and destruction must not run concurrently; failure reporting can be read
from another thread.

Prepared storage remains stable until Windows returns its headers, following
[waveOutPrepareHeader](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutprepareheader)
and [waveOutReset](https://learn.microsoft.com/en-us/windows/win32/api/mmeapi/nf-mmeapi-waveoutreset).

## Historical provisional verification (2026-09-12)

Debug and Release pass 58 doctest cases (15,904 assertions), the CLI smoke test, and
kernel purity. The MIDI tests cover formats 0/1, tempo changes, ordering, running status, metadata
and SysEx handling, malformed and truncated data, actual file loading, exact trigger
timing at 44.1/48 kHz and multiple block sizes, and retriggers inside a single block.
The CLI test covers Unicode file arguments, WAV output, and refusing to overwrite
existing files. CTest does not require speakers. The Windows device smoke check is the CLI command
above: it exercises buffer reuse, a short final block, drain, and WAV output.

On the development PC, the mono device check returned success and produced a
48,001-frame WAV. Playback and offline captures matched byte for byte, as did
Debug and Release, with audio in the first half-second and silence afterward.
This confirms API completion, not a listening assessment. Stereo,
device removal, and other sound hardware still need manual coverage.
