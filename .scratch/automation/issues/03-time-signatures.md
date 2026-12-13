# 03: Time signatures

**What to build:** songs in 3/4, 6/8 or 7/8 from the command line, with bars that follow
them everywhere. See the [spec](../spec.md): "Tempo and time signature", "Commands" and
"View data and text views".

**Musician.** `signature 9 3/4` makes bar 9 the start of a waltz, and `signature` lists
every change. The bars in every view, and every position I type, follow the signatures,
and nothing on the timeline moves when I change one.

**Blocked by:** 01 (Controls), for the older-project fixture, which must be in before
this ticket changes the timer's codec.

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] The timer holds the time signatures as a list. Each change starts a bar, at a beat,
      with a numerator from 1 to 64 and a denominator of 1, 2, 4, 8, 16 or 32. The first
      is at bar 1 and can be changed but not removed. A new project, and one saved before
      this work, is in 4/4.
- [ ] A bar is numerator × 4 / denominator beats, since a beat stays a quarter note: a bar
      of 6/8 is 3 beats, of 7/8 3.5.
- [ ] `signature` lists the changes; `signature <position> <numerator>/<denominator>`
      sets one from a bar; `signature move <position> <position>` moves a change to
      another bar; `signature remove <position>` removes one. A change is set or moved
      only to a bar line of the signatures before it. Each command is one batch, refuses
      what it cannot do and changes nothing then, and is no step of undo when it changes
      nothing.
- [ ] A change keeps its beat when an earlier one changes, and still starts a bar there,
      so the bar before it may come out short. No clip, note, loop range or saved position
      moves.
- [ ] Typed positions read their bars through the list, and every view that prints a
      position prints it through the list, with its layout otherwise unchanged. ADR-0006's
      one function that assumes four beats to a bar reads the list, and so does every
      place that counts bars, such as a new clip's length in bars. How a beat inside a
      short or odd bar is typed and printed is this ticket's to decide and document.
- [ ] The view data carries the list on the transport, and `view` prints it as new
      records.
- [ ] Nothing heard depends on a signature: the bounce is unchanged by one, and so is the
      saved graph apart from the timer's list.
- [ ] A signature is a value change: set between two blocks while playing, never
      recompiling.
- [ ] The timer's codec gains a version holding the list. `modular.timer/1` still opens,
      in 4/4, and malformed content is refused.
- [ ] `help` lists the commands.

**Proof**

- [ ] Session tests: each command, each refusal changing nothing, undo and redo; typed
      positions and printed bars through changes to 3/4, 6/8 and 7/8; a change keeping its
      beat when an earlier one changes; no clip, note or loop range moving; the bounce and
      the saved graph, but for the list, unchanged; save and reopen; a change while
      playing building no Engine.
- [ ] The older-project fixture (01) opens in 4/4 and bounces the bytes it did.
- [ ] Node tests: the timer codec's round trip, every malformed-content refusal and `/1`
      opening.
- [ ] The fresh-process comparison of `view` covers the time signatures.
- [ ] `docs/daw.md`, `docs/graph-persistence.md` and ADR-0006's consequences on bars
      follow.

**Shared files.** The position parser and printer change here, while 04 and 06 add new
callers of them: whichever merges second converts the other's calls. The timeline nodes'
header, where 04 changes the clip and 08 the loop node. The session's dispatch and
`help`, the view data and the text views.
