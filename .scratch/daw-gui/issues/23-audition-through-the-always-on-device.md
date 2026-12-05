# 23: Audition through the always-on device

**What to build:** a key clicked on the piano roll's keyboard is heard at once. The
auditioned key is added to what the sound device already plays, stopped or playing,
instead of opening a device of its own for every key. See the [spec](../spec.md): "Notes
and clips". A finding from the user's first session with the window, after ticket 21.

**Musician.** I click a key on the piano roll and hear it straight away, whether the
song is playing or not.

**Blocked by:** 21 (The sound device stays on).

**Status:** ready-for-agent

**Behaviour**

- [ ] `audition <track> <key> [velocity]` sounds through the device Play uses, mixed into
      its next block: silence while stopped, the song's blocks while playing. No second
      device is opened while the device is always on.
- [ ] A new key cuts the one still sounding, as before.
- [ ] The device set off (`device always-on off`): an audition opens it, as Play does,
      and it closes once the key has played out and nothing plays.
- [ ] Audition stays out of the journal and out of the song: no undo step, nothing
      unsaved, bounce byte-identical, and what Play makes of the song unchanged; the
      key's samples are added at the device only.
- [ ] The key is rendered on the session's thread, which alone reads the project; the
      command takes the play loop's lock only to hand the samples over, never across a
      device write.
- [ ] The track's soundfont is not parsed or copied again for each key, and choosing a
      preset no longer scans every key and velocity.

**Proof**

- [ ] Session tests with a test device: stopped, the key is heard as its one-note
      bounce; playing, what the device hears is the song's blocks with the key added,
      sample for sample; the device is opened once across Play, Stop and auditions;
      off, an audition opens the device and closes it after the key; on a real play
      thread, `audition` answers while the device's write is held.
- [ ] The soundfont tests pass with the faster preset selection.
- [ ] Before and after, with the user's 236 MB soundfont: the time from the command to
      the key's first sample at the device.
- [ ] `docs/daw.md`, `docs/daw-gui.md` and `docs/node-io.md` follow.
