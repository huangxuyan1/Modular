# 21: The sound device stays on

**What to build:** Play starts at once and is heard from its first note. The DAW's sound
device opens when the program starts and stays open, playing silence while stopped,
as most DAWs keep theirs; a setting, always on by default, turns that off. See the
[spec](../spec.md): Transport. A finding from the user's first session with the
window.

**Musician.** I press Play and the song starts, from the note at the playhead, with the
playhead where the sound is. Typing or clicking while it plays answers at once.

**Blocked by:** none.

**Status:** ready-for-agent

**Behaviour**

- [ ] The sound device opens when the program starts (`daw_cli` and `daw_gui`), in the
      background, and stays open while stopped, playing silence. Play and Stop do not
      open or close it.
- [ ] A setting of the DAW's sound device, `device always-on on|off`, on by default.
      Off, the device opens at Play and closes after Stop has played out its queue, as
      before. `device` prints the setting and whether the device is open.
- [ ] The song starts once the device is playing what it is given, so the first note at
      the playhead is heard in full.
- [ ] While playing, the playhead and `status` give the beat heard, not the beat the
      play loop has produced ahead of the device.
- [ ] Commands typed or sent while playing wait for at most one block's processing,
      never for a device write.
- [ ] A device that fails closes. While playing, Play stops and the next reply says
      why, as before; the next Play opens it again.

**Proof**

- [ ] Session tests with a test device: Play and Stop open the device once, always on;
      always off opens it at each Play and plays it out at each Stop; a device that is
      not yet running holds the song back, which then starts at the playhead's beat;
      the beat shown while playing is the beat heard; a command answers while the
      device's write is held; a device failure closes it and the next Play reopens it.
- [ ] The Windows audio output node reports how many blocks it still has queued.
- [ ] Bounce output stays byte-identical; the play thread never reads the project.
- [ ] Before and after timings on the real device for `play`, `status` while playing
      and `stop`.
- [ ] `docs/daw.md`, `docs/daw-gui.md` and `docs/node-io.md` follow.
