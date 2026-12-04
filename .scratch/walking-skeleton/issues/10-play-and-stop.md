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

**Status:** ready-for-agent

**Behaviour**

- [ ] `play`, `stop`, `seek <position>` and `status` work as described. `status` prints the
      position as bar and beat, the tempo, and playing or stopped.
- [ ] While playing, `stop`, `seek`, `tempo`, `status`, `tracks`, `arrangement` and
      `problems` work. A command that changes the graph's shape, and `bounce`, `new` and
      `open`, answer `error: stop before editing`. That refusal is one check in one place.
- [ ] `play` without exactly one timer and one main output does not start and says why.
- [ ] Bounce leaves the playhead where it was.

**How sound reaches the device**

- [ ] Play runs the project's Engine on a worker thread and passes each block from the
      main output into a private app graph that holds the existing Windows audio output
      node. The project graph gains no device node, and the private graph is never saved.
- [ ] A device failure stops playback and prints the node's failure message.
- [ ] On systems without the Windows audio node, `play` reports that there is no sound
      device.

**Proof without a sound card**

- [ ] Session tests step the engine themselves: play for a while, stop, play again, and
      the samples match a bounce of the same passages.
- [ ] A seek while playing releases held notes and continues from the new beat; a tempo
      change while playing matches the node-level result from ticket 04.
- [ ] The position after Stop is where the next Play starts.
- [ ] No test needs speakers. The check of real sound is ticket 12.

**Docs**

- [ ] The DAW app's doc describes Play, the private device graph and the ban on editing
      while playing, with roadmap ticket 10 named as what lifts it.
- [ ] The full suite passes on Windows.
