# 06: The engine runs while stopped, the keys play the track, the playhead shows what is heard

**What to build:** the project's Engine keeps running whenever the device is open. Stop
halts the timeline while instruments and effects keep sounding, so a tail rings after
Stop. `audition` plays through the track's own instrument. The playhead shows the
position heard, behind the timeline by the main output's path latency. See the
[spec](../spec.md): "Sound".

**Musician.** I press Stop and the last chord's release rings out. I click a key in the
piano roll while stopped and hear the track's own sound. With a 37-frame delay on the
drums, the playhead shows where I am in what I hear.

**Blocked by:** 02 (Delay compensation, tails and offline in the kernel).

**Status:** done

**Suggested model:** Opus.

**Files:** `apps/daw/Playback.{h,cpp}`, `apps/daw/Audition.{h,cpp}`, `apps/daw/Project.{h,cpp}`
(the live-notes source in the track template and for older projects),
`apps/daw/Session.cpp` (audition and status only), `apps/daw/ViewData.{h,cpp}` (the
playhead heard), a live event source node in `nodes/` (new, media-neutral),
`tests/test_daw_playback.cpp` (new or the nearest existing test file), `docs/daw.md`
("Play", "The sound device"), `docs/node-io.md`.

- [x] While the device is open the project's Engine runs: Stop halts the timeline and the
      clips, and instruments and effects keep processing. `new`, `open` and `bounce` still
      stop it first. With "always on" off, behaviour while stopped is the ticket's to
      choose and document, keeping today's promise that the device closes.
      *`Playback` keeps the Engine from the first Play or audition until `halt()`; Stop
      only halts the timer. `new`, `open` and `bounce` call `halt()` first. Off, the
      device closes once the main output has been quiet for 0.1 s after Stop, 30 s at
      most. See "Decided here".*
- [x] Each track gains a live-notes source merged with its clips: a media-neutral event
      source the session writes between blocks, with no saved content. `track add` builds
      it; an older project gains it on open, as older projects gained strips.
      *`LiveEventNode` (`nodes/include/modular/nodes/LiveEventNode.h`), codec
      `modular.live-events/1`; `buildTrack` adds it on the merge's first input;
      `openProject` calls `ensureLiveNotes`.*
- [x] `audition <track> <key> [velocity]` sends its note, and its release, through that
      source into the track's own instrument, for any instrument; the private soundfont
      render goes. A key held while a command runs sounds as long as the command allows.
      *`auditionKey` (Audition.h) sends a note-on now and a note-off 24000 frames later;
      `renderKey` and `Playback::sound` are gone. An edit elsewhere carries the key over;
      removing its track, `track sound`, `new`, `open` and `bounce` end it.*
- [x] Edits while stopped are taken between two blocks, as while playing (ADR-0011).
      *`follow()` recompiles whenever the Engine runs, playing or not; the session already
      took every edit under `hold()`.*
- [x] The playhead in `status` and the view data is the timeline's position less the main
      output's path latency (02), in beats at the tempo heard.
      *`Playback::heard()` reads the timeline at the frame heard (frame made, less the
      device's queue, less `Engine::pathLatency` of the main output) from the beats each
      block began and ended at.*

**Proof**

- [x] A test song whose last note's release rings past Stop, heard sample for sample as
      a bounce of the same notes with a stop.
      *`daw_playback_tests`: "a note's release rings past Stop, heard sample for sample as
      a bounce of the same note stopped there, at every block size" (1, 7, 64, 97, 509,
      512), the device holding four blocks.*
- [x] `audition` on a soundfont track sounds the track's own preset through its strip
      (volume, pan and mute heard).
      *"audition sounds the track's own preset through its strip: its volume, pan and
      mute heard", against the bounce of a one-beat note on the same strip.*
- [x] With a test node delaying one track, the playhead reported lags by its latency.
      *"the playhead is the beat heard: …", a 37-frame delay on one track, at tempos 120
      and 60, with and without a queue, and after Stop. On `Playback` itself: see
      "Decided here".*
- [x] `docs/daw.md` follows.
      *"The project's shape", "Notes" (Audition), "Play", "The sound device", "Editing
      while playing" and "Verification"; also `docs/node-io.md` (LiveEventNode),
      `docs/daw-gui.md` (Stop, the keyboard) and `CONTEXT.md` (Live notes).*

## Decided here

Nobody could be asked while this was built (the user's word of 2026-12-18). Each choice
below is the ticket's, for the user's review.

- **Stop plays out what the device queued; it no longer drops it.** This reverses
  daw-gui ticket 24, which made Stop drop the queue after the user's by-hand finding that
  the sound went on "for a little while". The Engine has already made those blocks, and a
  release or a tail can only ring on from the last block made: a drop would cut the song
  and then ring on from a beat never heard, and the proof asks for the bounce, sample for
  sample. So the notes end about 100 ms after the press on Windows (waveOut's queue) and
  then ring. The playhead does not jump: it goes on with what the device plays and stops
  where the timeline stopped. The fix for the 100 ms is a device with a shorter queue, a
  later claim's. **For the user's review**, since it undoes a by-hand finding.
- **Stop halts at the beat made**, not the beat heard: `stopped at` prints it, and the
  next Play continues from it, so nothing is skipped or heard twice. It is read from the
  beats the blocks made, not from the loop node, so a bounce run on the same nodes in a
  test cannot move it.
- **The playhead after Stop** follows what the device plays out until it reaches the
  first block made after Stop, then is the timer's. A seek while stopped moves it at once.
- **The playhead** is the timeline's beat at the frame heard: frames made, less the
  blocks the device queues, less the main output's path latency, looked up in the beat
  each block began and ended at and spread evenly within the block, so it is "at the
  tempo heard" across tempo changes and the lane; a block that wrapped or jumped back
  reads as its first beat. 1024 blocks are kept (over 10 s at 512 frames, the path
  latency's bound); further back reads the oldest kept.
- **The Engine starts at the first Play or audition**, not when the device opens as a
  program starts: before either there is nothing for it to sound, and a program that
  never plays builds none. From then it runs while the device is open, and `new`,
  `open`, `bounce`, `quit` or a failure release it, on the session's thread.
- **With "always on" off,** stopped, the device plays out what rings and closes once
  the main output has stayed below -80 dBFS (the bounce's threshold) for 0.1 s, or
  after 30 s of ringing (the spec's bounce bound). The Engine stays built while the
  device is closed and goes on from where it was at the next opening. Turned off while
  stopped, the device closes at once only if it is quiet.
- **A key is held for half a second at 48 kHz**, a beat at 120 beats per minute, as the
  rendered key was, then released and rung out as the instrument rings.
- **A new key on a track releases the keys that track still holds**, on the new key's
  frame (`LiveEventNode::flush`); keys on other tracks go on. A key is no clip's, so Stop
  does not end it.
- **A seek while playing still drops the queue**, as before: a seek is a jump, and the
  beat sought is heard next.
- **The live-notes source** is a new node, `LiveEventNode`: header-only, media-neutral
  (`send(payload, after)`, `flush()`, `queued()`), its queue cleared at `prepare()`, so
  a bounce hears nothing sent before it. It feeds the merge's first input and is added
  last in the track template, so earlier ids stay and a clip's id is three higher than
  before (`#164` became `#167` in the session tests' song).
- **An older project gains live notes at Open**, through edit calls outside a batch on
  the fresh workspace: nothing to undo and nothing unsaved, and Save writes them. A track
  without exactly one MIDI merge is left without; an audition on it says
  `the track has no live notes`.
- **`audition` no longer checks for a soundfont**: any instrument takes the key, and a
  missing soundfont is silent, as it is when the song plays.
- **Meters are read while the song plays only**, as before; a tail after Stop is not
  metered, and the window's meters rest once stopped.
- **A device that fails while stopped** closes and says so in `device`; nothing is
  reaped, since nothing played. While playing, it stops Play as before.
- **The playhead proof runs on `Playback` itself.** The session snapshots the project
  through its codecs before every command, so a test-only delaying node cannot sit in a
  session's project; `status` prints what `heard()` gives, as the session tests check
  with a queue. Ticket 07's fixture plugins will let a session test do it.
- **Files beyond the list**, each small: the codec in
  `nodes/{include/modular/nodes,src}/PrimitivePersistence.*`; the codec and the Open
  repair in `apps/daw/ProjectFile.{h,cpp}`; comments in `apps/daw/Session.h`; one test
  target in `CMakeLists.txt`; ids and codec lists in `tests/test_daw_rules.cpp` and
  `tests/test_daw_controllers.cpp`; `docs/daw-gui.md` and `CONTEXT.md`. `Session.cpp`
  changed beyond audition and status in three places: `new`, `open` and `bounce` halt
  the Engine, a seek tells the play loop while stopped too, and the view reads the
  playhead heard after Stop.
