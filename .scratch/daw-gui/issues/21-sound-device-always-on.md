# 21: The sound device stays on

**What to build:** Play starts at once and is heard from its first note. The DAW's sound
device opens when the program starts and stays open, playing silence while stopped,
as most DAWs keep theirs; a setting, always on by default, turns that off. See the
[spec](../spec.md): Transport. A finding from the user's first session with the
window.

**Musician.** I press Play and the song starts, from the note at the playhead, with the
playhead where the sound is. Typing or clicking while it plays answers at once.

**Blocked by:** none.

**Status:** done

**Behaviour**

- [x] The sound device opens when the program starts (`daw_cli` and `daw_gui`), in the
      background, and stays open while stopped, playing silence. Play and Stop do not
      open or close it.
- [x] A setting of the DAW's sound device, `device always-on on|off`, on by default.
      Off, the device opens at Play and closes after Stop has played out its queue, as
      before. `device` prints the setting and whether the device is open.
- [x] The song starts once the device is playing what it is given, so the first note at
      the playhead is heard in full.
- [x] While playing, the playhead and `status` give the beat heard, not the beat the
      play loop has produced ahead of the device.
- [x] Commands typed or sent while playing wait for at most one block's processing,
      never for a device write.
- [x] A device that fails closes. While playing, Play stops and the next reply says
      why, as before; the next Play opens it again.

**Proof**

- [x] Session tests with a test device: Play and Stop open the device once, always on;
      always off opens it at each Play and plays it out at each Stop; a device that is
      not yet running holds the song back, which then starts at the playhead's beat;
      the beat shown while playing is the beat heard; a command answers while the
      device's write is held; a device failure closes it and the next Play reopens it.
- [x] The Windows audio output node reports how many blocks it still has queued.
- [x] Bounce output stays byte-identical; the play thread never reads the project.
- [x] Before and after timings on the real device for `play`, `status` while playing
      and `stop`.
- [x] `docs/daw.md`, `docs/daw-gui.md` and `docs/node-io.md` follow.

## Evidence

**Cause.** Measured with a timing harness around the `daw_cli` prompt and a standalone
WinMM and WASAPI probe on the user's default output. The Windows audio stack is at
times slow to change a stream's state, at low CPU load: opening a stream takes about
2.5 s, starting it 2.7 s (inside WinMM's third `waveOutWrite`, or WASAPI's `Start`) and
closing it 4.8 s, the hub's 2.6 s, 2.7 s and 5 s. At other times it opens in 50 ms.
Once started, the stream keeps real time either way. WASAPI is no faster at any of
these, so WinMM is not the problem and is kept. The play loop paid all three at every
Play and Stop, held its lock across the write that waited for the start, so commands
waited too, and sent the song to a device that was not yet playing it, with the
playhead counting blocks still queued ahead of the sound.

**Built.** `Playback` (`apps/daw/`) gives the device a thread of its own that plays
silence while stopped, paced so silence never runs more than four blocks ahead of the
clock. The play loop's lock is held while a block is made and let go before the write.
`SoundDevice` gains `queued()` and `running()`; the Windows device reads `queued()` from
`nodes::AudioOutputNode::queued()`, the one change in `nodes/`. The session's view gives
the beat heard while playing. `device [always-on on|off]` reads and sets the setting.
`daw_cli`'s prompt and `daw_gui` open the device as they start. Nothing in `kernel/` or
`workspace/` changed; bounce is untouched.

**Decided here** (app policy):
- The setting belongs to the DAW's sound device, which the project graph does not hold:
  it is the session's, not saved, on at each start, and passed by `undo`.
- The device opens as the prompt and the window start, in the background; a script
  opens it only when it plays. A Play that finds it closed or opening waits for it.
- Off: Play opens it and Stop closes it after its queue plays out, as before.
- A device that fails closes and says why in `device`; the next Play, or turning the
  setting on, opens it again. A new Windows default output is followed at the next open.
- Stop does not wait for the device: the queued song blocks play out and silence
  follows. `quit` plays out the queue and closes the device.

**Timings** (`daw_cli` prompt, empty project, the user's default output, with the audio
stack in its slow state; Play pressed 8 s after the program started):

| | before (`main`) | after |
|---|---|---|
| `play` answers | 2.56 s | under 1 ms |
| `status` while playing | up to 3.3 s | under 1 ms |
| `stop` answers | 5.9 s | under 1 ms |
| playhead over 4 s of Play | 1:1 to 1:1.11 | 1:1 to 2:4.81, real time |

On a quiet machine before: `play` 52 ms, `stop` 90 ms. Pressed while the device is still
opening, as within a few seconds of the program's start, Play waits for the open and
the song for the start: that cost is now paid once, not at every Play.
