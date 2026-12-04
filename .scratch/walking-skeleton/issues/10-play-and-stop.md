# 10: Play and stop

**What to build:** the song playing in real time. See the [spec](../spec.md): "The main
output and how sound leaves" and "The DAW session and the program".

**Musician on Windows.** `play` starts real sound and gives the prompt back at once.
`stop` silences held notes and remembers where it stopped, so the next `play` continues
from there. `seek` moves the playhead while stopped or playing. `tempo` changes the speed
while it plays without cutting held notes. `status` says where the playhead is and whether
it is playing. An edit typed during playback answers "stop before editing".

**User on another system.** `play` says there is no sound device. Everything else works.

**Blocked by:** 07 (First song through `daw_cli`).

**Status:** done

**Behaviour**

- [x] `play`, `stop`, `seek <position>` and `status` work as described. `status` prints the
      position as bar and beat, the tempo, and playing or stopped.
- [x] While playing, `stop`, `seek`, `tempo`, `status`, `tracks`, `arrangement` and
      `problems` work. A command that changes the graph's shape, and `bounce`, `new` and
      `open`, answer `error: stop before editing`. That refusal is one check in one place.
- [x] `play` without exactly one timer and one main output does not start and says why.
- [x] Bounce leaves the playhead where it was.

**How sound reaches the device**

- [x] Play runs the project's Engine on a worker thread and passes each block from the
      main output into a private app graph that holds the existing Windows audio output
      node. The project graph gains no device node, and the private graph is never saved.
- [x] A device failure stops playback and prints the node's failure message.
- [x] On systems without the Windows audio node, `play` reports that there is no sound
      device.

**Proof without a sound card**

- [x] Session tests step the engine themselves: play for a while, stop, play again, and
      the samples match a bounce of the same passages.
- [x] A seek while playing releases held notes and continues from the new beat; a tempo
      change while playing matches the node-level result from ticket 04.
- [x] The position after Stop is where the next Play starts.
- [x] No test needs speakers. The check of real sound is ticket 12.

**Docs**

- [x] The DAW app's doc describes Play, the private device graph and the ban on editing
      while playing, with roadmap ticket 10 named as what lifts it.
- [x] The full suite passes on Windows.

## Comments

**2026-12-04 — implemented.** Branch `claude/skeleton-10-play-and-stop-8460e5`, cut from
`origin/main` at `8393897`.

- *Where it lives.* `apps/daw/Playback.{h,cpp}`: the `SoundDevice` seam, `OpenDevice`,
  and `Playback`, the play loop (one turn = the project's Engine for one block, then the
  main output's block to the device), on a worker thread or stepped by hand.
  `apps/daw/DefaultDevice.cpp`: on Windows a private graph, a block source node wired
  into the existing `AudioOutputNode` (stereo), run by its own Engine; elsewhere no
  device. `Session` gains `play`, `stop`, `seek`, `status`, the one guard
  `runsWhilePlaying`, `Options::device` and `Options::stepByHand`, and `step()`.
  No kernel, workspace or node file changed. `CMakeLists.txt` links
  `modular_windows_audio` into `modular_daw` on Windows.
- *Red.* The eleven session cases were written first; `daw_tests` failed to compile on
  the missing `SoundDevice`, `OpenDevice` and `step()`. After the code, one case failed
  on the test's own arithmetic (bar 4:4.5 is beat 15.5, not 13.5) and was corrected.
  The drain-on-stop assertions came with the review fix below, not before it.
- *Falsification.* With the guard disabled, the "stop before editing" case fails
  (it crashes: the edit reshapes the graph under the live Engine).
- *Evidence by item.* Play/stop/seek/status: "status says where the playhead is…".
  While playing, and the one refusal: "while playing, the timeline commands and views
  work and an edit answers stop before editing" (track add, clip import, new, bounce,
  a mistyped command; graph unchanged at every depth). No timer or main output: "play
  refuses…". Bounce and the playhead: "bounce leaves the playhead where Stop left it".
  Worker and private graph: "play gives the prompt back at once and runs on a worker
  until stop", "the project graph gains no node from playing". Device failure: "a
  device failure stops playback and the next reply prints its message", "a device that
  cannot open leaves the session stopped". No device: "play without a sound device says
  so" (the default session is checked off Windows only). Play, stop, play again equal a
  bounce sample for sample; a seek while playing falls silent and plays the new beat
  as the bounce does; the position after Stop is where Play starts. The tempo case
  checks the note-off and the next note-on land on the frames the timer's anchor
  formula of ticket 04 gives (19000 and 43000), and that the held note is not cut.
- *Decided here* (app policy):
  - the guard is an allow-list (`play`, `stop`, `seek`, `tempo`, `status`, `tracks`,
    `arrangement`, and `problems`, `save`, `help`, `quit` for tickets 08, 09 and 11),
    so any other command, a mistyped one included, answers `error: stop before
    editing`; a new command is refused while playing until it is listed;
  - a failure while playing is printed as `playback stopped: <message>` at the start
    of the next command's reply, since the prompt is waiting on input;
  - Play runs at 48,000 Hz in the session's block size (512); `play` while playing
    answers `already playing`; replies are `playing from bar B`, `stopped at bar B`,
    `at bar B` and `bar B, tempo T, playing|stopped`;
  - Stop lets the device's queue play out (`AudioOutputNode::drain`, at most eight
    blocks) before closing it, so the playhead is the beat last heard.

**2026-12-04 — review.** `/mattpocock-skills:code-review` over `git diff
origin/main...HEAD` at `0b481db`, Standards and Spec in parallel.

- *Standards.* No hard violation; threading and lifetimes checked (timer atomics, the
  failure hand-off, join before reset, playback destroyed before the project). Fixed:
  an exception on the worker would have terminated the program, now it stops playback
  with its message; an unused include; the comment naming roadmap map ticket 10.
  Declined: the allow-list beside the dispatch chain (the ticket asks for one check in
  one place), the second "no sound device" throw (a factory may return nothing), the
  `stepByHand` bool (named by `Options`).
- *Spec.* Fixed: Stop discarded the device's queue while the timer kept the beat it
  rendered, so on real hardware the next Play would skip under a tenth of a second;
  Stop now drains first. The doc now says `problems`, `save`, `help` and `quit` run
  while playing once their tickets add them. Kept and recorded above: the mistyped
  command answer and the next-reply failure message. Noted: the views read the graph
  while the worker runs it; they read only authored data that the guard keeps still.

**Open.** Real sound, the drain on Stop and a real device failure are the user's hand
check in ticket 12; this session did not hear anything. No test calls the views from
a second thread while the worker runs beyond the worker case's `status`.

**2026-12-04 — suites.** After the review fixes, `scripts/build_windows.ps1` passes in
Debug and in Release, desktop editor tests included, 16 of 16 each; `daw_tests` has 32
cases. `check_docs.py`, `check_line_length.py`, `check_public_content.py` and
`git diff --check` pass over `origin/main...HEAD`.

**2026-12-04 — merged with ticket 08.** `origin/main` at `0cc8ea0` (ticket 08, Save and
Open) merged into the branch, both sides kept: `run()` reaps a stopped play loop and
then runs `command()`, which holds ticket 08's armed-notice logic and the one guard
before `projectCommand`. `save` and `quit` now exist and run while playing; `new` and
`open` replace the project and are refused, repeated or not ("while playing, save runs
and new and open, even repeated, are refused"; it passed at once, since the guard
already refused them). `quit` while playing stops the play loop, letting the device
play out, before the program ends ("quit while playing stops the sound before the
program ends"; with that line removed the case fails). `daw_tests` has 34 cases.

**2026-12-04 — CI `web` fix.** The first CI run failed in the `web` job: under Node the
build has no threads, so the worker case's `play` got "thread constructor failed", and
the timer was left wanting Play. `Playback::start` now catches a failed thread start,
stops the timer and answers `error: play: cannot start a thread to play on`; the worker
case checks that under Emscripten instead. In the product nothing changes on the web,
where the default device is already none. Checked by CI only: no emsdk here.
