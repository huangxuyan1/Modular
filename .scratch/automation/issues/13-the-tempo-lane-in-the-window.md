# 13: The tempo lane in the window

**What to build:** a tempo curve drawn with the mouse. See the [spec](../spec.md): "The
window", its gestures, and "Tempo and time signature".

**Musician.** Under the ruler I click tempo points and drag a slowing into the last bars.
When I type a tempo, the lane is dimmed until I re-enable it.

**Blocked by:** 08 (The tempo lane), 10 (Lanes in the window), 11 (Time signatures in the
window).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A tempo lane under the ruler, beside the time-signature lane (11), shown exactly
      when the tempo lane exists. Where the window offers to add it is this ticket's to
      choose; the line sent is `lane add tempo`, and the lane's menu removes it
      (`lane remove tempo`).
- [ ] Its points use 10's drawing and gestures: `point add`, `point move`, `point shape`
      and `point remove` on `tempo`.
- [ ] Typing a tempo while the lane is on sends `tempo`, which overrides it. The lane is
      then drawn dimmed with a way to re-enable it (`lane enable tempo`), and
      **Re-enable all** includes it.
- [ ] Every gesture ends in one command line, and undo takes back one gesture at a time.
- [ ] The build check's list of allowed view-data records grows by the tempo lane's
      records and by nothing else.

**Proof**

- [ ] Plain C++ gesture tests: the lines each tempo gesture sends.
- [ ] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a typed tempo overriding the lane and its
      re-enable.
- [ ] The build check and the purity check pass.
- [ ] `docs/daw-gui.md` follows.

**Shared files.** The ruler (11) and the point drawing (10). Ticket 14 may run beside it
in the track rows and the controls.
