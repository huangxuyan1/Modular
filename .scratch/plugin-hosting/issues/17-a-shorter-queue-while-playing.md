# 17: A shorter queue while playing, so Stop leaves no next note's release

**What to build:** while the song plays, the play loop keeps the device's queue as short
as it can without dropouts, as it already does while stopped. A note the musician never
heard start then has far less chance of being heard ending after Stop. See ticket 06's
["Decided here"](06-the-engine-runs-while-stopped.md), "The one exception the queue
makes".

**Musician.** I press Stop just before a fast run's next note. Only what I already heard
rings out. I don't hear the faint end of a note that never began.

**Why.** The Engine runs ahead of the device by what the device queues: while playing, up
to eight blocks of 512 frames, about 85 ms. A note that begins inside that window has
reached its instrument when Stop is pressed. Its start is dropped with the queue, but its
release is heard, faded in. At 120 beats per minute a sixteenth lasts 125 ms, so in a run
of sixteenths most Stops meet one. A sound with a short release hides it; a pad or a
plugin with a long release does not. While stopped, the loop stays at most three blocks
ahead (`kQuietBlocks`), about 32 ms.

**Blocked by:** 06 (The engine runs while stopped). It blocks nothing: ticket 16 can close
the claim without it.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `apps/daw/Playback.{h,cpp}` (`serve()`, the pacing),
`tests/test_daw_playback.cpp`, `docs/daw.md` ("The sound device", "Notes"). Not `nodes/src/AudioOutputNode.cpp`, which
the graph editor shares, unless the measurement shows its queue must change.

- [ ] **Measured first.** On a real Windows device, while a song plays at queues of 8, 6,
      4 and 3 blocks: how often the queue runs empty at a write (a dropout), idle and with
      every core busy, in Release, and with edits landing while it plays. The figures and
      the machine's kind are recorded here.
- [ ] The playing queue is the shortest measured length with no dropout the 8-block queue
      does not also have, held in one named constant.
- [ ] If no shorter queue is free of dropouts, nothing changes in the code: the ticket
      closes with its figures, and the exception stays as 06 documents it.
- [ ] Stop, seek, the playhead heard, Play right after Stop and a device that stops taking
      blocks behave as 06 left them.

**Proof**

- [ ] `daw_playback_tests`: with a stepped device, the play loop never queues more than the
      constant, and a note due later than that after the beat heard leaves no release at
      Stop, at every block size the other Stop tests run at.
- [ ] `docs/daw.md` gives the new queue length where it says about 100 ms today.
- [ ] By hand, the user's: a run of sixteenths on a sound with a long release, stopped
      several times, and a busy song played through without a click.

A queue of any length keeps some window, as in other DAWs, so this ticket narrows the
exception and does not remove it.
