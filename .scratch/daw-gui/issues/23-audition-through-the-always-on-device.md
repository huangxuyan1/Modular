# 23: Audition through the always-on device

**What to build:** a key clicked on the piano roll's keyboard is heard at once. The
auditioned key is added to what the sound device already plays, stopped or playing,
instead of opening a device of its own for every key. See the [spec](../spec.md): "Notes
and clips". A finding from the user's first session with the window, after ticket 21.

**Musician.** I click a key on the piano roll and hear it straight away, whether the
song is playing or not.

**Blocked by:** 21 (The sound device stays on).

**Status:** done

**Behaviour**

- [x] `audition <track> <key> [velocity]` sounds through the device Play uses, mixed into
      its next block: silence while stopped, the song's blocks while playing. No second
      device is opened while the device is always on.
- [x] A new key cuts the one still sounding, as before.
- [x] The device set off (`device always-on off`): an audition opens it, as Play does,
      and it closes once the key has played out and nothing plays.
- [x] Audition stays out of the journal and out of the song: no undo step, nothing
      unsaved, bounce byte-identical, and what Play makes of the song unchanged; the
      key's samples are added at the device only.
- [x] The key is rendered on the session's thread, which alone reads the project; the
      command takes the play loop's lock only to hand the samples over, never across a
      device write.
- [x] The track's soundfont is not parsed or copied again for each key, and choosing a
      preset no longer scans every key and velocity.

**Proof**

- [x] Session tests with a test device: stopped, the key is heard as its one-note
      bounce; playing, what the device hears is the song's blocks with the key added,
      sample for sample; the device is opened once across Play, Stop and auditions;
      off, an audition opens the device and closes it after the key; on a real play
      thread, `audition` answers while the device's write is held.
- [x] The soundfont tests pass with the faster preset selection.
- [x] Before and after, with the user's 236 MB soundfont: the time from the command to
      the key's first sample at the device.
- [x] `docs/daw.md`, `docs/daw-gui.md` and `docs/node-io.md` follow.

## Evidence

**Measured** with an in-process probe around the session on the user's default output
and a 236 MB soundfont (the same size as the user's), from `audition` to the first
block holding the key handed to the device:

| | before | after |
|---|---|---|
| rendering the key | about 60 ms: the font parsed again (23 ms), its bytes copied (23 ms), a preset chosen twice (19 ms) | about 7.5 ms |
| command to first sound at the device, stopped | 61 to 69 ms, to a device just opened | 9 to 18 ms, 2 blocks queued ahead |
| command to first sound at the device, playing | 64 ms, to a second device | 7 to 15 ms, behind Play's 8 queued blocks |
| device opens | one per key: about 50 ms quiet, 2.5 s to open and 2.7 s to start when the audio stack is slow | none |

So a key is heard about 30 to 40 ms after the command while stopped, and about 100 ms
while playing, where Play's own queue sets it. Before, a key went to a device just
opened, which a slow audio stack took seconds to start.

**Built.** `Playback::sound` takes the key's samples under the play loop's lock and the
device's thread adds them to its next blocks, the song's or silence, once the device
runs; a new sound replaces the last. Stopped, the device's thread makes silence only
as the device needs it, at most three blocks ahead, which also shortens the silence
before Play's first block. `Audition` (the class with its own device) is gone;
`renderKey` stays. In `nodes/`, copies of a `SoundFont` share its bytes, and
`SoundFontNode` chooses a preset by counting the zones at their low key and low
velocity corners, where the most of them meet, instead of at every key and velocity.

**Decided here:**
- With the device set off, an audition opens it, as Play does, and it closes once the
  key has played out and nothing plays.
- Stepped by hand and stopped, an audition plays out at once, its last block filled
  with silence, so the tests hear it without a thread.
- The key does not pass through the track's mixer strip, as before: whether a muted
  or soloed-out track should sound its key is the user's call (asked in the PR).

**Not heard by anyone:** the key through the speakers, stopped or playing; measured
only at the device's queue.
