# 14: Transport supernode and loop commands

**What to build:** looping a range from the command line. See the [spec](../spec.md): "The loop and the
transport".

**Musician.** `loop 5 9` sets the range, `loop on` and `loop off` switch it, `loop`
prints it. Playing with the loop on goes round bars 5 to 8 until I stop, and `stop`
leaves the playhead where I heard it. A bounce ignores the loop.

**Blocked by:** 06 (The loop node), 07 (DAW commands on the journal, `undo` and `redo`).

**Status:** ready-for-agent

**Behaviour**

- [ ] A new project's transport is a supernode declaring a transport role, holding the
      timer and the loop node, with one transport output that feeds every track.
- [ ] The DAW's third rule accepts exactly one transport, either such a supernode with one
      timer and one loop node or a bare timer, and exactly one main output. Its violation
      texts follow.
- [ ] The `loop` command in its three forms. The range and the on flag are saved with the
      project.
- [ ] The position in `status`, the views and the view data is the heard one. Stop sets
      the timer to it, so the next Play continues from what was heard. Seek works inside
      and outside the range.
- [ ] Bounce ignores the loop and leaves it as it was.
- [ ] A project saved before this work opens, plays and bounces as before. The first
      `loop` command on it replaces its bare timer with a transport supernode at the same
      tempo and position, rewiring every track, in one batch that `undo` takes back.
- [ ] Every place the DAW looks for the timer finds it in either shape.

**Proof**

- [ ] Session tests by stepping the loop: several wraps match a bounce of the same
      passages laid end to end, sample for sample; stop inside the loop and play again
      continues from there.
- [ ] A project saved by the walking skeleton opens and bounces the same bytes, upgrades
      at its first `loop`, and bounces the same bytes after it.
- [ ] The rules tests cover the widened third rule in both shapes and each way of breaking
      it.
- [ ] The fresh-process comparison covers the loop range.
- [ ] `docs/daw.md` follows.
