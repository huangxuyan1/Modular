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

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/Playback.{h,cpp}`, `apps/daw/Audition.{h,cpp}`, `apps/daw/Project.{h,cpp}`
(the live-notes source in the track template and for older projects),
`apps/daw/Session.cpp` (audition and status only), `apps/daw/ViewData.{h,cpp}` (the
playhead heard), a live event source node in `nodes/` (new, media-neutral),
`tests/test_daw_playback.cpp` (new or the nearest existing test file), `docs/daw.md`
("Play", "The sound device"), `docs/node-io.md`.

- [ ] While the device is open the project's Engine runs: Stop halts the timeline and the
      clips, and instruments and effects keep processing. `new`, `open` and `bounce` still
      stop it first. With "always on" off, behaviour while stopped is the ticket's to
      choose and document, keeping today's promise that the device closes.
- [ ] Each track gains a live-notes source merged with its clips: a media-neutral event
      source the session writes between blocks, with no saved content. `track add` builds
      it; an older project gains it on open, as older projects gained strips.
- [ ] `audition <track> <key> [velocity]` sends its note, and its release, through that
      source into the track's own instrument, for any instrument; the private soundfont
      render goes. A key held while a command runs sounds as long as the command allows.
- [ ] Edits while stopped are taken between two blocks, as while playing (ADR-0011).
- [ ] The playhead in `status` and the view data is the timeline's position less the main
      output's path latency (02), in beats at the tempo heard.

**Proof**

- [ ] A test song whose last note's release rings past Stop, heard sample for sample as
      a bounce of the same notes with a stop.
- [ ] `audition` on a soundfont track sounds the track's own preset through its strip
      (volume, pan and mute heard).
- [ ] With a test node delaying one track, the playhead reported lags by its latency.
- [ ] `docs/daw.md` follows.
