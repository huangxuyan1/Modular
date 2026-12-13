# 11: Time signatures in the window

**What to build:** a waltz set with the mouse, and bars in the window that follow the
time signatures. See the [spec](../spec.md): "The window" and its gestures, and "Tempo
and time signature".

**Musician.** Under the ruler I set 3/4 at bar 9, drag it to bar 13, or remove it. The
ruler, the counter and the piano roll's ruler count bars as the signatures say, and
nothing on the timeline moves.

**Blocked by:** 03 (Time signatures).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A time-signature lane under the ruler draws the changes from the view data. Setting
      one at a bar sends `signature`; dragging one to another bar and letting go sends
      `signature move`; removing one sends `signature remove`. A drag lands only on the
      bar lines the command takes.
- [ ] The ruler, the counter and the piano roll's ruler draw bars through the list. The
      window's own bar arithmetic reads the list from the view data, since the build
      check keeps the DAW's formatting out of reach.
- [ ] Clips, notes, the loop range and the playhead stay where they are on the timeline
      when a signature changes.
- [ ] Every gesture ends in one command line, and undo takes back one gesture at a time.
- [ ] The build check's list of allowed view-data records grows by the signature records
      and by nothing else.

**Proof**

- [ ] Plain C++ tests: bars and the counter's reading through changes to 3/4, 6/8 and 7/8
      at given positions; the lines a set, a drag and a removal send.
- [ ] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; the ruler and the counter after a change.
- [ ] The build check and the purity check pass.
- [ ] `docs/daw-gui.md` follows.

**Shared files.** The ruler, which 13 adds the tempo lane under. The piano roll, where 12
adds its controller lane beside this ticket's ruler change. The window's wiring of its
views and the build check's record list, with 10 and 12.
