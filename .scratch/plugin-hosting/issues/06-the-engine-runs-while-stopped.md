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
      *Done but for Stop. `Playback` builds the Engine whenever the device is open
      (`runIfOpen`, after each command, and at Play and audition), and it runs while
      stopped, for the keys. Stop keeps daw-gui ticket 24's cut, as the hub ruled on
      2026-12-21: it drops the device's queue, keeps the playhead where it was pressed,
      and releases the Engine, so the song's instruments and effects do not keep
      processing past it; a fresh Engine runs on. `new`, `open` and `bounce` call
      `halt()` just before they replace or render the project. Off, Stop closes the
      device; an audition while stopped keeps it open until quiet. See "Decided here".*
- [x] Each track gains a live-notes source merged with its clips: a media-neutral event
      source the session writes between blocks, with no saved content. `track add` builds
      it; an older project gains it on open, as older projects gained strips.
      *`LiveEventNode` (`nodes/include/modular/nodes/LiveEventNode.h`), codec
      `modular.live-events/1`; `buildTrack` adds it on the merge's first input. An
      older project gains it at its first audition, not at Open: see "Decided here".*
- [x] `audition <track> <key> [velocity]` sends its note, and its release, through that
      source into the track's own instrument, for any instrument; the private soundfont
      render goes. A key held while a command runs sounds as long as the command allows.
      *`auditionKey` (Audition.h) sends a note-on now and a note-off 24000 frames later;
      `renderKey` and `Playback::sound` are gone. An edit elsewhere carries the key over;
      removing its track, `track sound`, Stop, `new`, `open` and `bounce` end it.*
- [x] Edits while stopped are taken between two blocks, as while playing (ADR-0011).
      *`follow()` recompiles whenever the Engine runs, playing or not; the session already
      took every edit under `hold()`.*
- [x] The playhead in `status` and the view data is the timeline's position less the main
      output's path latency (02), in beats at the tempo heard.
      *`Playback::heard()` reads the timeline at the frame heard (frame made, less the
      device's queue, less `Engine::pathLatency` of the main output) from the beats each
      block began and ended at.*

**Proof**

- [ ] A test song whose last note's release rings past Stop, heard sample for sample as
      a bounce of the same notes with a stop.
      *Not done, by the hub's ruling of 2026-12-21: Stop cuts the song at once, as daw-gui
      ticket 24 (the user's by-hand try) asks, so nothing of the song rings past Stop. A
      first version did this, and passed at the six block sizes; see "Decided here" for
      what the spec asks and the option left for the user. In its place:
      `daw_playback_tests`' "Stop cuts the song at once, at every block size: …", the
      song to the beat heard sample for sample as its bounce, nothing of it after Stop,
      and a key auditioned after Stop sample for sample as its bounce.*
- [x] `audition` on a soundfont track sounds the track's own preset through its strip
      (volume, pan and mute heard).
      *"audition sounds the track's own preset through its strip: its volume, pan and
      mute heard", against the bounce of a one-beat note on the same strip.*
- [x] With a test node delaying one track, the playhead reported lags by its latency.
      *"the playhead is the beat heard: …", a 37-frame delay on one track, at tempos 120
      and 60, with and without a queue, at the six block sizes, and Stop leaving it
      there. On `Playback` itself: see "Decided here".*
- [x] `docs/daw.md` follows.
      *"The project's shape", "Notes" (Audition), "Play", "The sound device", "Editing
      while playing" and "Verification"; also `docs/node-io.md` (LiveEventNode),
      `docs/daw-gui.md` (Stop, the keyboard) and `CONTEXT.md` (Live notes).*

## Decided here

Nobody could be asked while this was built (the user's word of 2026-12-18). Each choice
below is the ticket's, for the user's review.

- **Stop cuts the song at once, as daw-gui ticket 24 asks.** The hub ruled on
  2026-12-21 that the user's by-hand finding of 2026-12-09 ("Whenever I hit stop, the
  playhead kind of jumps forward a little bit... it kind of still going for a little
  while") outranks the ticket. Stop drops the device's queue, sets the timer to the beat
  heard, and releases the Engine, so no release or tail of the song, and no key still
  held, sounds after it; a fresh Engine then runs on in the open device, for the keys. A
  first version of this ticket kept the Engine and played the queue out, so tails rang
  after Stop as a bounce rings out; it is gone.
- **The conflict, for the user**, which the hub has since put to them as three options
  (2026-12-21): A, drop the queue but keep the Engine, so tails ring on from about 100 ms
  into their fade, perhaps faded in (the hub's recommendation); B, this ticket as it is;
  C, its first version. Stop is not changed again until they answer.
  The spec asks for tails after Stop: "Stop halts the
  timeline, and instruments and effects keep processing, so tails ring after Stop"
  (Implementation Decisions, Sound), user story 51 ("so that a reverb's tail rings out
  after Stop and the keys sound at any time"), and grilling R1 Q13, which the user
  accepted on 2026-12-14. Ticket 24's finding came first. Ringing after Stop cannot also
  cut at once: the Engine has made about 100 ms of song the device has not played yet
  (waveOut's queue), so a tail must either play that out, the notes ending about 100 ms
  late, or ring on from a beat never heard. Proposed for the user, not built: a setting,
  "ring out at Stop", off by default, that keeps the Engine and plays the queue out (the
  first version's behaviour); with a device of a short queue (a later claim) it could
  become the default. Ticket 10's bounce rings tails out whatever this setting.
- **Stop releases and rebuilds the Engine**, so each Stop prepares every node again, as
  every Play did before this ticket. With plugins (tickets 07 and 08) that is each
  plugin's activation once per Stop, on the session's thread.
- **The playhead**, while playing, is the timeline's beat at the frame heard: frames
  made, less the blocks the device queues, less the main output's path latency, looked
  up in the beat each block began and ended at and spread evenly within the block, so it
  is "at the tempo heard" across tempo changes and the lane; a block that wrapped or
  jumped back reads as its first beat. Stopped, it is the timer's.
- **The Engine starts when the device is open**: at Play, at an audition, or, since the
  device opens on its own thread, after the first command once it has opened. A first
  version started it only at Play or an audition; the review pointed out that a plugin
  played from its own window after Open (tickets 05 and 14) would then be silent.
  `new`, `open`, `bounce`, `quit` or a failure release it, on the session's thread, and
  it starts again for the project `new`, `open` or `bounce` leaves.
- **`new`, `open` and `bounce` halt the Engine just before they replace or render the
  project**, so one that fails (a missing file, a usage error) halts nothing.
- **With "always on" off,** Stop closes the device, as before. An audition while
  stopped opens it, and it closes once the main output has stayed below -80 dBFS (the
  bounce's threshold) for 0.1 s and the main output's path latency more, so a delayed
  sound is not cut, or after 30 s (the spec's bounce bound). The Engine stays built while the
  device is closed and goes on from where it was at the next opening. Turned off while
  stopped, the device closes at once only if it is quiet.
- **A key is held for half a second at 48 kHz**, a beat at 120 beats per minute, as the
  rendered key was, then released and rung out as the instrument rings.
- **A new key on a track releases the keys that track still holds**, on the new key's
  frame (`LiveEventNode::flush`); keys on other tracks go on. Stop cuts a key still held,
  with the song, as ticket 24 decided.
- **A seek while playing still drops the queue**, as before: a seek is a jump, and the
  beat sought is heard next.
- **The live-notes source** is a new node, `LiveEventNode`: header-only, media-neutral
  (`send(payload, after)`, `flush()`, `queued()`), its queue cleared at `prepare()`, so
  a bounce hears nothing sent before it. It feeds the merge's first input and is added
  last in the track template, so earlier ids stay and a clip's id is three higher than
  before (`#164` became `#167` in the session tests' song).
- **An older project gains live notes at its first audition, not at Open.** The ticket
  and the spec say "on open, as older projects gained strips", but strips are gained at
  the first mixer command, not at Open, and two accepted tests hold that a project saved
  before a feature opens, bounces and saves the bytes it was: automation's
  (`test_daw_controls.cpp`) and, merged during this ticket, automation 21's
  (`test_daw_modulators.cpp`). Gaining them at Open broke both (a first version did).
  So `ensureLiveNotes` runs in the first audition's own batch, labelled with its line:
  one step of undo, and the project then reads as changed, as with strips. The cost: in
  such a project an `undo` just after that first audition takes the live notes back
  instead of the user's last edit; a second `undo` reaches that. An `undo` while the key
  is held releases it: `follow()` sends the note-offs that live notes taken away still
  hold through their merge, as it does a removed clip's held notes. A track without
  exactly one MIDI merge is left without; an audition on it says
  `the track has no live notes`, and changes nothing. **For the user's review**, since
  it departs from the ticket's words.
- **A failure is never lost**: an Engine that failed and is released by `new`, `open`,
  `bounce` or an audition before `reap()` saw it keeps its message for the next reply.
- **The playhead's history** holds 11 s of blocks at the session's block size, at least
  1024 blocks, so the 10 s a path latency may reach is covered at any block size.
- **`audition` no longer checks for a soundfont**: any instrument takes the key, and a
  missing soundfont is silent, as it is when the song plays.
- **Meters are read while the song plays only**, as before; a tail after Stop is not
  metered, and the window's meters rest once stopped.
- **A device that fails while stopped** closes and says so in `device`; nothing is
  reaped, since nothing played. While playing, it stops Play as before.
- **The playhead proof runs on `Playback` itself.** The session snapshots the project
  through its codecs before every command, so a test-only delaying node cannot sit in a
  session's project; `status` prints what `heard()` gives, as the session tests check
  with a queue. No ticket checks the lag through `status` yet: ticket 08, whose effect
  chains can hold the latent fixture plugin, is the place, and the hub is told so.
- **Block sizes.** Every sound test in `daw_playback_tests` runs at 1, 7, 64, 97, 509
  and 512 frames but one: a second key releasing the first runs at 1, 7 and 64, the
  sizes at which it can begin on a block's edge, on a beat a double holds, within the
  first key's half second. The playhead's own test runs on `Playback` at all six.
- **For later tickets:** with the Engine running while stopped, an edit `follow()`
  refuses is refused stopped too, and only when an Engine runs: before the device first
  opens, as in a script before its first `play`, the same edit is taken. No command today
  can be refused so (`docs/daw.md`); a ticket that adds one, such as a plugin that fails
  to prepare, should make the refusal not depend on whether the Engine runs, or the
  window's log may replay differently through `daw_cli --script` (ADR-0009).
- **Files beyond the list**, each small: the codec in
  `nodes/{include/modular/nodes,src}/PrimitivePersistence.*`; the codec in
  `apps/daw/ProjectFile.cpp`; `audition`'s signature and comments in
  `apps/daw/Session.h`; one test
  target in `CMakeLists.txt`; ids and codec lists in `tests/test_daw_rules.cpp` and
  `tests/test_daw_controllers.cpp`, `tests/test_daw_mixer.cpp` (its audition steps the
  device), `tests/test_daw_tempo_lane.cpp` (an Engine count read before Stop, which now
  builds a fresh one); a node test target and
  `tests/test_live_event_node.cpp`; `apps/daw/ProjectCommands.cpp` (the halt before
  `new` and `open`); `.scratch/daw-gui/issues/24-stop-cuts-the-sound-at-once.md` (a dated
  line); `docs/daw-gui.md` and `CONTEXT.md`. `Session.cpp` changed beyond audition and
  status in four places: `bounce` halts the Engine, a seek tells the play loop while
  stopped too, the view reads the playhead heard after Stop, and each command ends by
  starting the Engine if the device is open.

## Delivery record

**Built.** Branch `claude/plugin-06-engine-stopped-8d8a7b`, from PR 129's branch
(`claude/plugin-02-kernel-pdc`) with `origin/main` merged in, and both merged again as
they moved (PR 129's web heap fix; automation 21, PR 126; automation 22, PR 131). PR 129
merged as `a499dd0`; its final branch and then `origin/main` (with PRs 128, 135 and 127)
were merged in, the second merge changing nothing.

- *The node.* `nodes/include/modular/nodes/LiveEventNode.h` (new, header-only):
  `send(payload, after)`, `flush()`, `pending()`; its queue cleared at `prepare()`.
  Codec `modular.live-events/1` in `PrimitivePersistence.{h,cpp}`.
- *The track.* `Project.{h,cpp}`: the live-notes source last in `buildTrack`,
  `liveNotesOf`, `ensureLiveNotes`; the soundfont template only `renderKey` used is
  gone. `ProjectFile.cpp` saves the node.
- *The play loop.* `Playback.{h,cpp}`: the Engine (`Run`) lives from `wake()`/`start()`
  or `runIfOpen()` to Stop or `halt()`; Stop drops the device's queue, sets the timer to
  the beat heard and releases the Engine, and the session starts a fresh one; off, the
  device closes at Stop, or once an audition has rung out; `heard()` reads the beats
  each block began and ended at, less the queue and the path latency; `follow()` runs
  stopped too and releases the keys live notes taken away still hold.
- *The keys.* `Audition.{h,cpp}`: `auditionKey` flushes and sends through the live notes.
- *The session.* `Session.{h,cpp}`: `audition` wakes the Engine, gives an older project
  its live notes in its own batch, and sends the key; `bounce` and (in
  `ProjectCommands.cpp`) `new` and `open` halt the Engine just before they act; a seek
  tells the play loop in any state; the view reads `heard()`; each command ends with
  `runIfOpen`.
- *Docs.* `docs/daw.md`, `docs/node-io.md`, `docs/daw-gui.md`, `CONTEXT.md` (Live notes),
  and a dated line in daw-gui ticket 24.
- *Tests.* `tests/test_daw_playback.cpp` (`daw_playback_tests`, 7 cases) and
  `tests/test_live_event_node.cpp` (`live_event_node_tests`, 5 cases), new;
  `tests/test_daw_session.cpp` (ticket 24's Stop cases as `main` has them, but for a
  stopped step now making a block; the audition cases rewritten for the live notes;
  clip ids; the merge's extra input), `test_daw_rules.cpp`, `test_daw_controllers.cpp`,
  `test_daw_mixer.cpp`.

**Red and green.** The code came first here and the ticket's tests after it, so most
were never seen red against the old code; that is a departure from test-first, recorded
as such. To check that the proofs can fail, three behaviours were broken on purpose and
the proofs run: with no latency in the playhead, with Stop releasing the Engine as before,
and with a new key not releasing the held one, five of the then eleven cases failed (the
tail at Stop, Play after Stop, the new key, the playhead, the halts), and all passed
once the code was put back. The old session tests went red where they pinned the old
behaviour (Stop dropping the queue, nothing made while stopped, the private audition),
and were rewritten to the new one. Among the review's fixes, the older-project test
uses the saved fixture and fails if an `undo` of the first audition leaves its key
sounding. After the hub's ruling on Stop, ticket 24's Stop cases were taken back from
`main`; they failed against the ringing Stop (the queue played out, the playhead
gliding) and pass against the restored one.

**Review** (`/code-review` over `git diff a81af6c..HEAD`, the ticket's own commits, two
independent reviewers). The findings and what was done are in the PR description:
four bugs fixed, the Engine started whenever the device is open, the halt moved to
just before `new`, `open` and `bounce` act so one that fails halts nothing, every sound test at the six block sizes but one, the node
tests moved to a node target, dead code removed, and the older project from its fixture.
Recorded rather than changed: copied test helpers, the repeated -80 dBFS constant, the
`status`-level latency check left to ticket 08, and the refusal that depends on whether
an Engine runs (above, "For later tickets").

**Checks.** On the tree after the hub's ruling (`origin/main` at `f2c3e8e`, PR
131 included, and PR 129's branch at `caa1863`, both merged in):

- `scripts/build_windows.ps1` in Debug built every target and ran 42 tests, the
  `desktop` ones included: 41 passed, and `daw_tempo_lane_tests` failed on an Engine
  count read after Stop, which now builds a fresh Engine. With that count read before
  Stop, its only change since, it passes (18 cases). Among the 41: `daw_tests` (115
  cases), `daw_playback_tests` (7), `live_event_node_tests` (5), the mixer, controls,
  lanes, modulators, automation demo, transport, CLI and both window suites, the kernel
  and delay compensation, and both purity tests.
- In Release: `live_event_node_tests` (5 cases, 85 assertions), `daw_playback_tests`
  (7 cases, 307575 assertions), `daw_tempo_lane_tests` (18 cases) and `daw_tests` (115
  cases) pass.
- Also passing: `check_docs.py`, `git diff --check`, `check_line_length.py origin/main
  HEAD` and `check_public_content.py origin/main HEAD`.

**Not run here.** The `web` build and its Node run, which CI's `web` job does: no clang
or Emscripten here. The new tests use stepped devices only, so they need no threads.
Release in full, which CI runs. Nothing was listened to: how a key sounds through a
track and how Stop sounds on the real device are the user's to try, and the playhead's
lag is checked through `Playback`, not through `status` with a latent node.
