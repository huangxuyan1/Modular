# 05: Clips come from MIDI files and are saved

**What to build:** a clip made from a MIDI file, and the timer and the clip saved in a
graph file. See the [spec](../spec.md): "MIDI import" and "The clip node".

**Node user.** A MIDI file becomes a clip whose notes sit at the file's beat positions.
The file's own tempo is ignored: the clip plays at the timer's tempo. The notes live in
the clip, so the file can be moved or deleted afterwards.

**User.** A graph holding a timer and clips saves and reopens with the tempo, every clip's
start and length and every note exactly as they were.

**Blocked by:** 04 (A timer and a clip play a timeline).

**Status:** ready-for-agent

- [ ] The MIDI file reader hands out each message's position in beats, its tick divided by
      the file's division, and the file's end in beats.
- [ ] The seconds it already produces are unchanged, for a file with tempo changes too.
      The MIDI file node, what it saves and the web render are unchanged.
- [ ] A clip built from a file has the file's messages at those beats and the file's
      end-of-track as its length. Simultaneous messages keep their order.
- [ ] Two clips from one file at different tempos play the same notes at speeds in that
      ratio.
- [ ] Files with SMPTE timing are refused, as today.
- [ ] The timer's codec saves its tempo and not its position. The clip's codec saves its
      start, its length and its notes. Beats that need all 17 digits round trip exactly.
- [ ] A reopened timer and clip render the same events as the originals at several block
      sizes. Saving during Run gives the same bytes as saving idle.
- [ ] Malformed counts, numbers, messages, unordered beats and trailing content each fail
      Open with an explicit error, and the caller's graph stays as it was.
- [ ] Each codec matches its exact type and sits behind its own accessor, so the Windows
      editor, which passes only the primitives' codecs, refuses such a graph.
- [ ] The persistence and node I/O docs describe the two representations and the beat
      import.
- [ ] The full suite passes on Windows.
