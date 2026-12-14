# 10: Lanes in the window

**What to build:** drawing automation with the mouse. See the [spec](../spec.md): "The
window", its gestures, and "Lanes" and "Override".

**Musician.** I open a volume lane from the fader's menu, or a lane for any control from
the track header's menu, and click two points to draw a fade. I drag a point and its line
follows; I make a segment a curve and drag its tension. A lane I overrode with the fader
is drawn dimmed until I re-enable it.

**Blocked by:** 06 (Lanes and overrides).

**Status:** done

**Suggested model:** Opus.

**Behaviour**

- [x] A control's menu, on its fader or button in the track header and in the mixer, has
      **Add lane**, sending `lane add`. The track header's menu lists every control the
      view data lists, each opening the same control menu, so a control the window draws
      no widget for, such as the soundfont's sustain (09), gets a lane the same way. A
      control added to the table later needs no window code. *(The user, 2026-12-12, at
      ticketing.)*
      *`controlItems()` (`apps/daw_gui/LaneEdits.h`) builds the menu from a
      `ControlView` alone; the right button on a header's or strip's volume or pan fader
      or **M** opens it (`MixerView::takeMenu()`), and the header menu lists every
      control as a submenu of the same items (`LanesView::drawControlList`). The lane's
      vertical scale comes from the control's range, which the view data now carries
      (`ControlView::low`/`high`, printed by `view`), so no control is known by name.
      Tests: "every control the view data lists has a control menu, a modulator's
      included"; window: "a control's menu, on a fader or a button in a header or a
      strip, adds a lane under its track", "a header's menu lists every control of its
      track, ...".*
- [x] Every lane a track has is drawn under it, so a lane is shown exactly when it
      exists. Folding a track's lanes is where the user is looking, kept by the window and
      not saved.
      *`shownLanes()` and `ArrangementView::lanes`; the rows' geometry in
      `Arrangement.cpp`. Tests: "every lane a track has is shown under it, unless its
      lanes are folded", "a track's lanes take rows under it, and the rows after move
      down"; window: "a track's lanes fold away and come back, sending nothing".*
- [x] Points and segments are drawn from the view data, curves with the formula 06
      documents, since the window may not call the node. Volume lanes are drawn in
      decibels and flag lanes as on and off.
      *`lanePath()` samples `modular::daw::laneValueAt()`, the view data's reading of the
      line by 06's formula; `laneScale()`: volume from -60 dB (silence) to +6, a flag off
      and on, other controls across their range, a depth fitted. Tests: "a lane's scale:
      ...", "a lane's points, segments, curves' handles and line, as drawn".*
- [x] A click on a lane adds a point (`point add`). A point dragged and let go moves
      (`point move`), shown as a preview while dragging and sent as one line on release.
      A segment's shape chosen from a point's menu, or a curve's tension dragged and let
      go, sends `point shape`. Delete with points selected, or a right-click on a point,
      sends `point remove`.
      *`PointDrag` and `PointSelection` (`LaneEdits.h`), drawn and routed by `LanesView`.
      A point's menu opens with the right button on the segment that leaves it, since a
      right-click on the point removes it. Points snap to the arrangement's grid; Alt
      places them to a thousandth. Tests: "a click on a lane adds a point there...", "a
      point dragged and let go sends one point move...", "several points move
      together...", "a flag's points dragged...", "a curve's tension dragged...", "the
      points selected are removed by one point remove"; window: "points are added,
      moved, shaped and removed on a lane, each by one line and taken back by Ctrl+Z one
      gesture at a time".*
- [x] A lane's menu removes it (`lane remove`). *(Filled at ticketing: the spec's gesture
      table leaves it out; user story 11 asks for it.)*
      *A lane's menu is its control's menu, opened by the right button on the lane's
      header or on its empty space: **Remove lane**. Window: "a control's menu ... adds a
      lane under its track" removes one.*
- [x] An overridden lane is drawn dimmed, with a way to re-enable it (`lane enable`), and
      **Re-enable all** sends `lane enable all`.
      *Dimmed line and points, `overridden` in its header and a **Re-enable** button;
      **Re-enable lane** in its menu; **Re-enable all** at the end of the transport bar,
      greyed while no lane is overridden. Window: "a lane overridden by its fader is
      dimmed with Re-enable, and Re-enable all enables every lane".*
- [x] Every gesture ends in one command line, so the console log still replays, and undo
      takes back one gesture at a time.
      *Window: "lanes drawn by gestures, replayed from the console by daw_cli --script,
      give the same project file and bounce" (a test of its own beside the claim's, so
      the parallel window tickets do not meet in one test), and the Ctrl+Z walk above.*
- [x] The build check's list of allowed view-data records grows by the lane records and
      by nothing else.
      *`LaneView` and `LanePointView`, with `laneValueAt`, the lane's value at a beat,
      which 06 made for the window to draw lanes by; the window spells the shapes' words
      itself, as it spells `on` and `off`. `ControlView` was allowed already.*

**Proof**

- [x] Plain C++ gesture tests: given view data, window state and pointer and key events,
      a click sends one `point add`, a drag one `point move` on release with the preview
      before it, a tension drag one `point shape`, Delete one `point remove`; the
      header's menu lists every control in the view data.
      *`tests/test_daw_gui_lanes.cpp` in `daw_gui_core_tests`, each line also run in a
      real session and the preview compared with the lane it then holds.*
- [x] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a lane overridden by a fader drag, then
      re-enabled; Re-enable all.
      *Six tests appended to `tests/test_daw_gui_window.cpp`.*
- [x] The build check and the purity check pass.
- [x] `docs/daw-gui.md` follows. *Its "Lanes" section, the transport bar, layers, build
      check and verification; `docs/daw.md` gives the control record's range.*

**Shared files.** The window's wiring of its views and the build check's record list,
with 11 and 12 beside it. The track rows and the faders' menus, which 14 extends later.
Write the point drawing and its gestures so the tempo lane (13) uses them under the
ruler.
