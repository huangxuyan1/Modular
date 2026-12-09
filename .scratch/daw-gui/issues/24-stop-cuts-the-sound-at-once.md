# 24: Stop cuts the sound at once

**What to build:** on Stop (the Stop button, Space, or `stop` at the prompt) the song's
sound ends at the press, and the playhead stays exactly where the window drew it; the
next Play starts from there. See the [spec](../spec.md): "The loop and the transport". A finding from
the user's second by-hand try, 2026-12-09: "Whenever I hit stop, the playhead kind of
jumps forward a little bit... whenever the user hits stop, it kind of still going for a
little while."

**Musician.** I press Stop and the song stops at once, and the playhead stays where I
saw it.

**Blocked by:** none (21, The sound device stays on, is done).

**Status:** ready-for-agent

**Behaviour**

- [ ] Stop drops the song's blocks the device still queues, so the sound ends within
      about one block of the command, with a fade of a few milliseconds so there is no
      click.
- [ ] The timer is set to the beat heard at the command (what `Playback::heard()`
      computes, read at the press, to within one block), not the beat made.
      `stopped at bar ...` prints it, and the window draws the playhead there: no jump.
      With the loop on, the beat heard may be on the previous lap; that is honoured.
- [ ] The next Play starts from that beat, so nothing the device dropped is skipped.
- [ ] With the device always on, it stays open and goes on with silence. With it off
      (`device always-on off`), it closes after Stop without playing out the song.
- [ ] An auditioned key still sounding at Stop may be cut with the song (decided by the
      hub).
- [ ] PR 79's rule holds: the play thread never reads the project.

**Proof**

- [ ] Session tests with a test device: after `stop` the device receives no more of the
      song beyond the fade; `status` after Stop equals the beat heard at the press; the
      next Play's first block starts at that beat; the loop case; the device-off case.
- [ ] Measured on the real device, before and after, with
      `build/windows/Release/daw_cli.exe` fed `play`, `status`, `stop`, `status` on an
      empty project: the playhead's jump on Stop and how long sound continues.
- [ ] `docs/daw.md` ("The sound device", Play and Stop), `docs/daw-gui.md`,
      `docs/node-io.md` (if `AudioOutputNode` gains a call) and the comments in
      `apps/daw/Playback.h` follow.

## Facts found before the work

- `Playback::stop()` in `apps/daw/Playback.cpp` sets the timer to `loop->position()`,
  the beat made, and leaves the queued blocks to play out. The comment on `stop()` in
  `Playback.h` describes that; it was ticket 21's choice, which the user's finding
  reverses.
- The device is `WindowsDevice` in `apps/daw/DefaultDevice.cpp`, over
  `nodes::AudioOutputNode` (`nodes/src/AudioOutputNode.cpp`): WinMM waveOut, 8 buffers
  of 512 frames at 48 kHz, about 85 ms. `waveOutReset` returns every queued buffer at
  once. The `SoundDevice` interface in `Playback.h` (`write`, `finish`, `queued`,
  `running`) has no call to drop what it queued.
- Measured on an empty project: `bar 2:2.739, playing` then `stopped at bar 2:2.931`;
  a second run `3:2.899` then `3:3.091`. That is 0.192 beat, about 96 ms at 120 BPM, on
  every Stop: the 8 queued blocks plus the one being made.
- `Session::view()` (`apps/daw/Session.cpp`) shows `heard()` while playing, and the
  timer's position when stopped.
