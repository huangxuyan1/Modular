# 24: Stop cuts the sound at once

**What to build:** on Stop (the Stop button, Space, or `stop` at the prompt) the song's
sound ends at the press, and the playhead stays exactly where the window drew it; the
next Play starts from there. See the [spec](../spec.md): "The loop and the transport".
A finding from the user's second by-hand try, 2026-12-09: "Whenever I hit stop, the
playhead kind of jumps forward a little bit... whenever the user hits stop, it kind of
still going for a little while."

**Musician.** I press Stop and the song stops at once, and the playhead stays where I
saw it.

**Blocked by:** none (21, The sound device stays on, is done).

**Status:** done

**2026-12-21, plugin-hosting ticket 06:** Stop no longer drops the device's queue. The
project's Engine now runs while stopped, so a release or a tail rings after Stop, and it
can only ring on from the last block made: Stop halts the timeline at the beat made and
the device plays what it queued, about 100 ms on Windows, before the notes ring out. The
playhead goes on with what is heard instead of jumping. A seek while playing still drops
the queue. See that ticket's "Decided here", for the user's review.

**Behaviour**

- [x] Stop drops the song's blocks the device still queues, so the sound ends soon
      after the command. Asked: within about one block. Done: the device's thread drops
      them after the block it is writing, within one block, and `waveOutReset` then
      takes about 10 ms, so the song is gone from the device 11 to 23 ms after the
      command, about two blocks (see Evidence).
- [ ] With a fade of a few milliseconds so there is no click. Not done: on the
      Windows device a fade written after the drop is heard alone, about 30 ms after
      the cut (see Evidence, "Decided here"), so the cut is abrupt, as the end of the
      queue was before. Remains for the hub and the user: accept the cut or choose a
      way to fade before it, and listen for a click.
- [x] The timer is set to the beat heard at the command (what `Playback::heard()`
      computes, read at the press, to within one block), not the beat made.
      `stopped at bar ...` prints it, and the window draws the playhead there: no jump.
      With the loop on, the beat heard may be on the previous lap; that is honoured.
- [x] The next Play starts from that beat, so nothing the device dropped is skipped.
- [x] With the device always on, it stays open and goes on with silence. With it off
      (`device always-on off`), it closes after Stop without playing out the song.
- [x] An auditioned key still sounding at Stop is cut with the song (decided by the
      hub).
- [x] PR 79's rule holds: the play thread never reads the project. The drop is a call
      on the device; the beat heard is read on the session's thread.

**Proof**

- [x] Session tests with a test device: after `stop` the device plays no more of the
      song (stepped by hand it is given none; on a real play thread it is given the
      block it was writing at the press, and drops it with the rest); `status` after
      Stop equals the beat heard at the press; the next Play's first block starts at
      that beat; the loop case; the device-off case; a key cut with the song; on a real
      play thread, with the device's write held, the beat printed at Stop is the one
      `status` printed, and after the drop only silence.
- [x] Measured on the real device, before and after. `build/windows/Release/daw_cli.exe`
      fed `play`, `status`, `stop`, `status` on an empty project measured the playhead's
      jump; an empty project sounds nothing, so how long the song goes on was measured
      with an in-process probe at the device's queue instead (see Evidence). The probe
      was a throwaway outside the repository.
- [x] `docs/daw.md` ("The sound device", Play and Stop), `docs/daw-gui.md`,
      `docs/node-io.md` (`AudioOutputNode::drop()`) and the comments in
      `apps/daw/Playback.h` follow.

## Facts found before the work

- `Playback::stop()` in `apps/daw/Playback.cpp` set the timer to `loop->position()`,
  the beat made, and left the queued blocks to play out. The comment on `stop()` in
  `Playback.h` described that; it was ticket 21's choice, which the user's finding
  reverses.
- The device is `WindowsDevice` in `apps/daw/DefaultDevice.cpp`, over
  `nodes::AudioOutputNode` (`nodes/src/AudioOutputNode.cpp`): WinMM waveOut, 8 buffers
  of 512 frames at 48 kHz, about 85 ms. `waveOutReset` returns every queued buffer at
  once. The `SoundDevice` interface in `Playback.h` (`write`, `finish`, `queued`,
  `running`) had no call to drop what it queued.
- Measured on an empty project: `bar 2:2.739, playing` then `stopped at bar 2:2.931`;
  a second run `3:2.899` then `3:3.091`. That is 0.192 beat, about 96 ms at 120 BPM, on
  every Stop: the 8 queued blocks plus the one being made.
- `Session::view()` (`apps/daw/Session.cpp`) shows `heard()` while playing, and the
  timer's position when stopped.

## Evidence

**Measured** on the user's default output, before and after, two ways.

`daw_cli.exe` (Release) on an empty project, fed `play`, then after two seconds
`status`, `stop`, `status`, four runs each:

| | `status` while playing | `stopped at` | jump |
|---|---|---|---|
| before | 1:4.925, 2:1.032, 2:1.117, 2:1.224 | 2:1.117, 2:1.224, 2:1.309, 2:1.416 | 0.192 beat (96 ms) every time |
| after | 1:4.947, 2:1.053, 2:1.139, 2:1.224 | the same four | none |

An in-process probe around the session, with the real Windows device wrapped so that
only zeros reach it (nothing was heard), a track holding one note for 200 beats, and
six Stops each, timing from the `stop` command to the moment the device was done with
the song's last block, played or dropped:

| | before | after |
|---|---|---|
| playhead jump | 0.192 beat in five of six, 0.213 in one | none in all six |
| song still leaving the device after the command | 92 to 104 ms | 11 to 23 ms |
| `stop` answers in | 0.16 to 0.33 ms | 0.16 to 0.25 ms |

After, the drop begins 1 to 12 ms after the command, when the device takes the block
it was writing, and `waveOutReset` takes about 10.2 ms each time, 8 blocks dropped.
The device's own output latency comes on top of both columns alike and is not measured.

**Built.** `SoundDevice` gains `drop()`: drop the blocks written and not played, at
once; a device that plays a block as it takes it has none. `Playback::stop()`
reads `heard()` under the play loop's lock at the call, falling back to the beat made
when nothing is queued or the loop failed, sets the timer to it, cuts a key still
sounding and asks the device's thread for a cut: at its next turn the thread calls
`drop()` outside the lock and goes on with silence. Stepped by hand, Stop drops at once.
`close()` (and so `quit`) carries out a cut not yet made before it closes the device.
`WindowsDevice::drop()` calls the new `AudioOutputNode::drop()`, which calls
`waveOutReset` on the processing thread, keeps the device open and returns how many
blocks it dropped, so the device's count of what it played stays right.

**Decided here:**
- **No fade.** A first version faded the first 5 ms of what was dropped into the next
  block. Measured, `waveOutReset` takes about 10 ms, and the device then plays nothing
  for about 30 ms: written straight after the reset with the queue filled at once, the
  first block was done 39.8 ms after it, the next ones every 10 ms. So that fade would
  be heard alone, a short blip about 30 ms after the cut, which is worse than the cut.
  The cut is abrupt, as the end of the queue was before. A fade before the cut needs
  either a shorter queue while playing or a volume ramp on the device, both outside
  this ticket; asked in the PR.
- A loop that failed made no beats after the failure, so its Stop keeps the beat made,
  as before.
- `quit` while playing drops the song's queue as Stop does, rather than playing it out.

**Not heard by anyone:** the cut through the speakers, and whether it clicks. Measured
only at the device's queue.

## Review

`/mattpocock-skills:code-review` over `git diff origin/main...HEAD` at `adfa42b`, on
two axes run apart.

**Standards: no hard violations.** Naming, indent, the kernel untouched, the device
call in `nodes/`, process paths storing errors rather than throwing, the vocabulary of
`CONTEXT.md`, and the locking rules of `Playback.h` all hold. Fixed from its
judgement calls:
- `cut_`'s comment now says it also changes once the thread has ended, as `close()`
  does.
- The test device's `finished` comment counted Stops; it counts closes.
- `stop()`'s header comment now says when the beat made stands: nothing queued, or a
  failed loop.
- A failed `waveOutReset` read as "write failed (WinMM n)"; it now says "dropping the
  queued audio failed".
- `SoundDevice::drop()` returned a count no caller read (Speculative Generality); it
  returns nothing. `AudioOutputNode::drop()` keeps its count, which `WindowsDevice`
  uses.
- Stepped by hand, `stop()` called `playOut()` with nothing left to play; it closes a
  device that is off directly, as `setAlwaysOn()` does.
Left as they are: the real-thread test's `QueueDevice` repeats `GateDevice`'s held
write and that test's setup (Duplicated Code, in tests, where each test reads alone),
and `Block::Cut` names a turn rather than a block, as `Block::None` already does.

**Spec: nothing wrong in the code;** the beat heard, the next Play, the loop's lap, the
device off and on, the key and PR 79's rule each check out, with tests. It asked for
honest bookkeeping, now done: the fade, not delivered, is an open box rather than a
struck one; the timing says what was asked (one block) and what was measured (about
two); the measurement says `daw_cli` measured the jump and the probe the sound; the
Proof says the real thread's device is given the block it was writing and drops it.
`quit` dropping the queue and a failed loop keeping the beat made are recorded above
as decided here.
