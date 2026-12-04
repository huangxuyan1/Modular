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

**Status:** done

**Timer node**

- [x] It has no inputs and one event output of a new transport event subtype.
- [x] Play, stop, set-position and set-tempo can be called beside `process()` and take
      effect at the start of the next block.
- [x] Its output is an anchor, "at this frame the timeline is at beat B and moves at tempo
      T", in three kinds: play from, tempo, stop. The message fits the event payload.
- [x] Set-position while playing sends a play-from anchor. Set-tempo while playing sends a
      tempo anchor from the current beat.
- [x] After Stop its position is the beat that was reached, and the next Play starts there.
      The position survives a rebuilt Engine.
- [x] A tempo that is not finite and positive is refused when set.

**Clip node**

- [x] It has one transport input and one MIDI output, and keeps its start, its length and
      its notes in beats.
- [x] Each note's frame is F + round((b − B) × frames per beat) from the last anchor. The
      output is the same at several block sizes, with odd and prime offsets.
- [x] At a tempo anchor, later notes land at the new speed, held notes stay held, and no
      note is sent twice or lost.
- [x] At a play-from anchor or a stop it releases every held note, two of one key
      included.
- [x] Starting inside the clip, a note that began before the start beat is not sounded and
      its note-off is not sent.
- [x] Two clips on one timer, merged by the event merge node, play in the right order.

**Boundaries**

- [x] The kernel is unchanged and its purity check passes. Neither node lives with the
      medium-neutral basic nodes.
- [x] The existing MIDI block node and MIDI file node are unchanged.
- [x] The node I/O doc describes both nodes and the message.
- [x] The full suite passes on Windows.

## Comments

**2026-12-04 — implemented.** Branch `claude/skeleton-04-timer-and-clip-9f7d20`, cut from
`origin/main` at `d518526`. Checkpoint `33681fd` holds the nodes, the tests and the doc;
`7143296` applies the review findings below; a later checkpoint only wraps one line of
it to 90 columns, and `node_tests` was built and run again on that.

- *Where it lives.* `TimerNode` and `ClipNode` in the new header-only
  `nodes/include/modular/nodes/TimelineNodes.h`; `subtype::Transport` and the
  `TransportAnchor` payload (24 bytes) in `Payloads.h`; fourteen cases appended to
  `tests/test_nodes.cpp`; the "TimerNode and ClipNode" section of `docs/node-io.md`. No
  kernel, workspace, app or build file changed, and `MidiNodes.h`, `MidiFileNode.h` and
  `BasicNodes.h` are untouched.
- *Red.* The tests were written first against a header that did not exist; `node_tests`
  failed to compile on the missing include. A compile failure is the only red these
  header-only nodes allow without a throwaway stub.
- *Green.* With the header in place `node_tests` passed.
- *Falsification.* With `round` replaced by `floor` in the clip's frame formula, three
  cases failed on 20 assertions: the formula case, the tempo-anchor case and the
  timer-with-clip case. The header was restored.
- *Evidence by item.* Ports and payload size: "a timer has one transport output and a clip
  turns transport into MIDI". Calls beside `process()`, the three kinds, set-position and
  set-tempo while playing, position after Stop: "a timer sends one anchor per change, at
  the start of the next block" and "changes made together before a block become one
  anchor". Rebuilt Engine: "a timer's position survives a rebuilt Engine". Refusals: "a
  timer refuses a tempo that is not finite and positive", "a clip refuses content it
  cannot play". The formula at block sizes 1, 7, 64, 331 and 4096 with frames such as 101
  and 977: "a clip's notes land on the frames the anchor gives, at any block size".
  Tempo, release, starting inside a note, two clips merged: the cases so named. The whole
  path with a real timer: "a timer and a clip play, change tempo, seek and stop at any
  block size".
- *Not tested.* No test calls the timer from a second thread while `process()` runs; the
  claim rests on its state being atomics, as `ManualTriggerNode`'s does.
- *Policy decided here* (node policy, delegated by the spec's rule for it):
  - the timer's calls set what is wanted and a block sends at most one anchor, so calls
    made before one block coalesce: Play then Stop sends nothing, Stop then Play keeps
    playing, a seek with a tempo change is one play-from anchor;
  - a wanted Play outlasts an Engine, as the position does: a new Engine's first block
    sends play-from from the kept position if Play is still wanted;
  - `setPosition` refuses a beat that is not finite or is below zero;
  - a clip refuses a start, length or entry beat that is not finite or is below zero,
    entries out of beat order, and a message that is not a valid channel message;
  - a clip ignores an anchor it cannot follow, since `process()` may not throw;
  - `ClipNode::setStart()` exists, edit-only, for the later `clip move`.
- *Mechanical checks.* `check_line_length.py`, `check_public_content.py`,
  `check_docs.py` and `git diff --check` pass over `origin/main...HEAD`.

**2026-12-04 — review.** `/mattpocock-skills:code-review` over
`git diff origin/main...HEAD` at `33681fd`, with a clean tree, on its two axes.

- *Standards.* No breach of the code rules: kernel untouched, `process()` cannot throw
  and allocates only through `EventBuffer::push`, offsets stay inside the block, no
  unsigned underflow. Fixed in `7143296`:
  - `position()` could read the beat from before a seek for part of one block; the
    position is now stored before the waiting seek is cleared;
  - "speed" for tempo, which `CONTEXT.md` avoids, in a comment, the header and the doc;
  - clip errors said "note" where an entry is any channel message;
  - `ClipNode::send` and its `last` parameter renamed `emit` and `latest`;
  - `setStart()` now says it is a graph edit with no Engine alive.
  Declined as judgement calls: a shared anchor type for the two classes' three anchor
  fields (each class keeps what it reads, and the formula's two directions stay beside
  their one caller); the repeated "finite, zero or later" checks, which differ in their
  message; NaN as the no-seek value, which keeps the seek one lock-free atomic. Noted,
  not changed: a clip's `prepare()` clears its held counts without sending note-offs, as
  `MidiBlockNode` does; the doc now says so.
- *Spec.* Every checklist item met and each traced path correct: the formula, the tempo
  anchor's choice by beat, play from inside a clip, release of two notes of one key, the
  position after Stop and across Engines, set-tempo while playing. Fixed in `7143296`:
  - no test varied the clip's length: "nothing heard depends on a clip's length";
  - the doc's "Stop then Play keeps playing" had no test; it has one;
  - the doc said a skipped note's note-off is never sent. With two overlapping notes of
    one key, only the second sounded, the first note-off releases it, which follows from
    the spec's count per channel and key; the doc now says so.
  Reported as beyond the spec's words, and kept: the policy listed above. The one to
  look at is a wanted Play outlasting an Engine.

**2026-12-04 — suites.** On `7143296`, `scripts/build_windows.ps1` passes in Debug and in
Release, desktop editor tests included, 12 of 12 each; `node_tests` has 39 cases. Before
the review fixes, at `33681fd`, Debug had also passed 12 of 12.
