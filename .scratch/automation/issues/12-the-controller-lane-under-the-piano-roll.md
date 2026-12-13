# 12: The controller lane under the piano roll

**What to build:** a clip's controllers edited beside its notes. See the
[spec](../spec.md): "The window", its gestures, and "Controllers in clips".

**Musician.** Under the piano roll I pick the sustain pedal from a list and see its
presses as blocks: I drag out a new press, move one, or delete one. I pick pitch bend and
draw a bend as points.

**Blocked by:** 04 (A clip's controllers by command).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A lane under the piano roll shows one of the clip's controllers at a time, chosen
      from a list. What the list offers beyond the controllers the clip holds is this
      ticket's to decide and record.
- [ ] The pedal (`cc64`) is drawn as on and off blocks, and the other controllers as
      values over time, from the view data.
- [ ] Each point added, dragged and let go, or deleted sends one command: `controller
      add`, `controller move` or `controller remove`. A pedal block drawn by a drag is one
      `controller add` of its press and its release.
- [ ] Every gesture ends in one command line, and undo takes back one gesture at a time.
      The user wants other ways to present controllers in the end; this lane is the one
      for now.
- [ ] The build check's list of allowed view-data records grows by the controller records
      and by nothing else.

**Proof**

- [ ] Plain C++ gesture tests: a pedal block's drag sends one `controller add` with its
      press and release; a point dragged sends one `controller move` on release; a
      deletion sends one `controller remove`.
- [ ] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards.
- [ ] The build check and the purity check pass.
- [ ] `docs/daw-gui.md` follows.

**Shared files.** The piano roll, where 11 changes its ruler beside this ticket. The
window's wiring of its views and the build check's record list, with 10 and 11.
