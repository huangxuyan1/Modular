# 05: Clips come from MIDI files and are saved

**What to build:** a clip made from a MIDI file, and the timer and the clip saved in a
graph file. See the [spec](../spec.md): "MIDI import" and "The clip node".

**Node user.** A MIDI file becomes a clip whose notes sit at the file's beat positions.
The file's own tempo is ignored: the clip plays at the timer's tempo. The notes live in
the clip, so the file can be moved or deleted afterwards.

**User.** A graph holding a timer and clips saves and reopens with the tempo, every clip's
start and length and every note exactly as they were.

**Blocked by:** 04 (A timer and a clip play a timeline).

**Status:** done

- [x] The MIDI file reader hands out each message's position in beats, its tick divided by
      the file's division, and the file's end in beats.
- [x] The seconds it already produces are unchanged, for a file with tempo changes too.
      The MIDI file node, what it saves and the web render are unchanged.
- [x] A clip built from a file has the file's messages at those beats and the file's
      end-of-track as its length. Simultaneous messages keep their order.
- [x] Two clips from one file at different tempos play the same notes at speeds in that
      ratio.
- [x] Files with SMPTE timing are refused, as today.
- [x] The timer's codec saves its tempo and not its position. The clip's codec saves its
      start, its length and its notes. Beats that need all 17 digits round trip exactly.
- [x] A reopened timer and clip render the same events as the originals at several block
      sizes. Saving during Run gives the same bytes as saving idle.
- [x] Malformed counts, numbers, messages, unordered beats and trailing content each fail
      Open with an explicit error, and the caller's graph stays as it was.
- [x] Each codec matches its exact type and sits behind its own accessor, so the Windows
      editor, which passes only the primitives' codecs, refuses such a graph.
- [x] The persistence and node I/O docs describe the two representations and the beat
      import.
- [x] The full suite passes on Windows.

## Comments

**2026-12-04 — implemented.** Branch `claude/skeleton-05-midi-clips-saved-726ec2`, cut
from `origin/main` at `f587426`, with `origin/main` merged in at `7429936` (ticket 06)
and at `cc57b3f` (ticket 02, file format version 3).

- *Where it lives.* `MidiFile::beats()`, `durationBeats()` and `hasBeats()` in
  `MidiFile.h`/`MidiFile.cpp`; `ClipNode(graph, start, file)` in `TimelineNodes.h`;
  `timelineCodecs()` (`modular.timer/1`, `modular.clip/1`) at the end of
  `PrimitivePersistence.h`/`.cpp`; three cases in `tests/test_midi_file.cpp`; a new
  `tests/test_timeline_persistence.cpp` and its `timeline_persistence_tests` target; new
  sections "A clip from a MIDI file" in `docs/node-io.md` and "Timeline representation"
  in `docs/graph-persistence.md`, and the two "Not here" lines of ticket 04's section
  turned into pointers to them. The kernel, the workspace, `MidiFileNode`,
  `MidiBlockNode` and the web render are unchanged.
- *Red.* Both test files were written first: `midi_file_tests` failed to compile on the
  missing accessors, and `timeline_persistence_tests` failed to link on the missing
  `timelineCodecs()`.
- *Green.* Both pass. The full Debug and Release suites passed 14 of 14 before the
  merges and again after the merge of `cc57b3f`, so the codecs and tests hold under
  `MODULAR_GRAPH 3` unchanged.
- *Evidence by item.* Beats and end in beats, seconds unchanged with tempo changes: "a
  MIDI file gives each message's beat and its end in beats beside seconds". A clip from a
  file, order kept, SMPTE refused: "a clip of a MIDI file holds its messages at their
  beats and its end". Tempo ratio, file tempo ignored: "clips of one file at two tempos
  play the same notes at speeds in ratio" (block sizes 17, 128, 509). Codecs, 17 digits,
  no position: the first two cases of `test_timeline_persistence.cpp`. Same events at
  block sizes 17, 64, 509 with a tempo change on frame 30011; Save during Run: the next
  two. Malformed content: the timer, clip and port cases. Exact type and own accessor:
  "the primitive codecs alone refuse a graph holding a timer or a clip" and "the
  timeline codecs save only an exact timer or clip with its own ports".
- *Policy decided here* (codec and node policy, delegated by the spec):
  - the timer's SETTINGS is its tempo and CONTENT is empty; the clip's SETTINGS is
    empty and CONTENT is `start length count`, then `beat status data1 data2` per entry,
    as `midi-file/1` keeps its duration in CONTENT;
  - Open builds each node through its constructor, so it refuses exactly what the
    constructor refuses from any caller;
  - beats sit beside `entries()` as a parallel `beats()`, so `MidiFile::Entry`,
    `fromEntries` and the MIDI file node's codec stay as they were; a file rebuilt by
    `fromEntries` has no ticks, so `hasBeats()` is false and a clip refuses it;
  - the codecs sit in `PrimitivePersistence` beside the others, behind their own
    accessor, and the tests in their own file.
- *Mechanical checks.* `check_line_length.py`, `check_public_content.py`,
  `check_docs.py` and `git diff --check` pass.

**2026-12-04 — review.** `/mattpocock-skills:code-review` over
`git diff origin/main...HEAD` at `2e37eb3`, on its two axes, by two read-only subagents.

- *Spec:* no missing requirement and no defect; each item has code and a test that would
  fail without it. Noted as scope: `hasBeats()` and its refusal, judged worth keeping;
  and the "Not here" lines edited outside the new sections, which this ticket made stale.
- *Standards:* no hard violation and no correctness bug. Judgement calls, left as they
  are: beats as a parallel vector beside `entries()` (kept so the entry type and the MIDI
  file codec do not change); the clip codec repeats the MIDI file codec's shape of
  numbers, a count and messages; the test probe `MidiArrivals` is copied from
  `test_authoring.cpp`, as each test file keeps its own probes today; `ClipNode` now
  knows `MidiFile` through its import constructor, which the ticket's "a way to build a
  clip from a file" asks for; the malformed-content loops check the error type and not
  the message, as the existing malformed-MIDI tests do.
