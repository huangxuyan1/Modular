# 04: A timer and a clip play a timeline

**What to build:** the transport and the clip as two primitive nodes, proved in a bare
graph with no DAW around them. See the [spec](../spec.md): "Units", "The timer node", "The
transport message" and "The clip node".

**Node user.** A timer node holds a timeline position in beats and a tempo. Told to play,
it sends one message down its wire; a clip node wired to it emits its notes on exactly the
right frames. Told to stop, the clip releases what it holds, and the timer remembers where
it stopped. The position can be moved while stopped or playing, and the tempo can be
changed while playing without cutting a held note.

A beat is one quarter note. Nothing is sent between messages, and nothing is added up
block by block.

**Blocked by:** None (can start immediately).

**Status:** ready-for-agent

**Timer node**

- [ ] It has no inputs and one event output of a new transport event subtype.
- [ ] Play, stop, set-position and set-tempo can be called beside `process()` and take
      effect at the start of the next block.
- [ ] Its output is an anchor, "at this frame the timeline is at beat B and moves at tempo
      T", in three kinds: play from, tempo, stop. The message fits the event payload.
- [ ] Set-position while playing sends a play-from anchor. Set-tempo while playing sends a
      tempo anchor from the current beat.
- [ ] After Stop its position is the beat that was reached, and the next Play starts there.
      The position survives a rebuilt Engine.
- [ ] A tempo that is not finite and positive is refused when set.

**Clip node**

- [ ] It has one transport input and one MIDI output, and keeps its start, its length and
      its notes in beats.
- [ ] Each note's frame is F + round((b − B) × frames per beat) from the last anchor. The
      output is the same at several block sizes, with odd and prime offsets.
- [ ] At a tempo anchor, later notes land at the new speed, held notes stay held, and no
      note is sent twice or lost.
- [ ] At a play-from anchor or a stop it releases every held note, two of one key
      included.
- [ ] Starting inside the clip, a note that began before the start beat is not sounded and
      its note-off is not sent.
- [ ] Two clips on one timer, merged by the event merge node, play in the right order.

**Boundaries**

- [ ] The kernel is unchanged and its purity check passes. Neither node lives with the
      medium-neutral basic nodes.
- [ ] The existing MIDI block node and MIDI file node are unchanged.
- [ ] The node I/O doc describes both nodes and the message.
- [ ] The full suite passes on Windows.
