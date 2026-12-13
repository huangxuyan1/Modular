# 10: Lanes in the window

**What to build:** drawing automation with the mouse. See the [spec](../spec.md): "The
window", its gestures, and "Lanes" and "Override".

**Musician.** I open a volume lane from the fader's menu, or a lane for any control from
the track header's menu, and click two points to draw a fade. I drag a point and its line
follows; I make a segment a curve and drag its tension. A lane I overrode with the fader
is drawn dimmed until I re-enable it.

**Blocked by:** 06 (Lanes and overrides).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [ ] A control's menu, on its fader or button in the track header and in the mixer, has
      **Add lane**, sending `lane add`. The track header's menu lists every control the
      view data lists, each opening the same control menu, so a control the window draws
      no widget for, such as the soundfont's sustain (09), gets a lane the same way. A
      control added to the table later needs no window code. *(The user, 2026-12-12, at
      ticketing.)*
- [ ] Every lane a track has is drawn under it, so a lane is shown exactly when it
      exists. Folding a track's lanes is where the user is looking, kept by the window and
      not saved.
- [ ] Points and segments are drawn from the view data, curves with the formula 06
      documents, since the window may not call the node. Volume lanes are drawn in
      decibels and flag lanes as on and off.
- [ ] A click on a lane adds a point (`point add`). A point dragged and let go moves
      (`point move`), shown as a preview while dragging and sent as one line on release.
      A segment's shape chosen from a point's menu, or a curve's tension dragged and let
      go, sends `point shape`. Delete with points selected, or a right-click on a point,
      sends `point remove`.
- [ ] A lane's menu removes it (`lane remove`). *(Filled at ticketing: the spec's gesture
      table leaves it out; user story 11 asks for it.)*
- [ ] An overridden lane is drawn dimmed, with a way to re-enable it (`lane enable`), and
      **Re-enable all** sends `lane enable all`.
- [ ] Every gesture ends in one command line, so the console log still replays, and undo
      takes back one gesture at a time.
- [ ] The build check's list of allowed view-data records grows by the lane records and
      by nothing else.

**Proof**

- [ ] Plain C++ gesture tests: given view data, window state and pointer and key events,
      a click sends one `point add`, a drag one `point move` on release with the preview
      before it, a tension drag one `point shape`, Delete one `point remove`; the
      header's menu lists every control in the view data.
- [ ] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a lane overridden by a fader drag, then
      re-enabled; Re-enable all.
- [ ] The build check and the purity check pass.
- [ ] `docs/daw-gui.md` follows.

**Shared files.** The window's wiring of its views and the build check's record list,
with 11 and 12 beside it. The track rows and the faders' menus, which 14 extends later.
Write the point drawing and its gestures so the tempo lane (13) uses them under the
ruler.
