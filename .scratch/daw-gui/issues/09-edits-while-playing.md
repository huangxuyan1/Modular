# 09: Edits while playing in `daw_cli`

**What to build:** editing a song without stopping it. See the [spec](../spec.md): "Editing while playing".

**Musician.** While it plays I move a clip, remove a clip, add a track and undo. Each is
heard within about a tenth of a second. The tracks I did not touch play on with no
click, no restart and no cut note. A track I add during playback does not make the sound
stutter while its soundfont loads.

**Blocked by:** 03 (A recompile carries running nodes over), 07 (DAW commands on the
                journal, `undo` and `redo`).

**Status:** ready-for-agent

**Behaviour**

- [ ] Commands that change the project run while playing. `error: stop before editing`
      remains only for `new`, `open` and `bounce`.
- [ ] The play loop and the session share one lock: the loop holds it for a block, a
      command takes it between two blocks. After a structural edit the next Engine is
      built under the carry-over contract.
- [ ] A value change (tempo, a clip's start) sets its node between blocks and does not
      rebuild the Engine.
- [ ] Reading and parsing files and building a new track apart from the project happen
      before the lock is taken.
- [ ] After a structural edit while playing, the transport sends its current place again
      as an anchor that does not jump the timeline. A clip added by the edit starts from
      there and sounds no note that began earlier.
- [ ] A clip whose start changed while it runs finds its place from the last anchor at its
      next block, releases any held note the edit moved away, and sends nothing twice.
- [ ] `undo` and `redo` work while playing.

**Proof**

- [ ] Session tests by stepping the loop: a clip removed mid-song is silent from the next
      block; an untouched track's samples are identical to an uninterrupted run through an
      edit elsewhere; a track added mid-song sounds from the current place.
- [ ] A clip moved while it holds a note releases it and plays on; no note is sent twice.
- [ ] Undo of a removal mid-song brings the track back sounding.
- [ ] The lock is exercised with the real worker thread: commands issued while it plays,
      repeated, with no deadlock and no failure message.
- [ ] `docs/daw.md` replaces the stop-before-editing section with what applies while
      playing.
