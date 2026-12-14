# 14: Modulators in the window

**What to build:** modulators added and shaped with the mouse, and controls that move
with their lanes. See the [spec](../spec.md): "The window", its gestures, and
"Modulators".

**Musician.** From the pan knob's menu I add an LFO and set its depth, rate and wave in a
row under the pan. While the song plays, the knob sways with its range drawn around it,
and a fader with a lane moves with the lane.

**Blocked by:** 07 (Modulators), 09 (Controllers reach the instrument), 10 (Lanes in the
window).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Behaviour**

- [x] A control's menu (10) adds an LFO, an envelope follower or a controller, the
      controller chosen from a list, each sending `mod add`. A refusal, such as a
      follower on an instrument control, shows in the console and changes nothing.
      *`modulatorItems()` (`apps/daw_gui/ModulatorEdits.h`) follows `controlItems()` in
      every control menu (faders, M, a lane's header, the header's control list, and a
      modulator's depth and rate): **Add LFO**, **Add envelope follower**, and under
      **Add controller** the seven the soundfont hears plus every controller the track's
      clips hold (ticket 12's `controllerChoices`). `ControlItem` gained a trailing
      `menu` (its submenu). Tests: "a control's menu adds an LFO, an envelope follower or
      a controller chosen from a list", "every control a track lists takes an LFO and a
      controller from its menu, and a follower where the session allows one"; window: "a
      control's menu adds an LFO, an envelope follower or a controller chosen from a
      list, each in a row of its own under its track" (a follower refused on the
      sustain's controller depth).*
- [x] A modulator's depth, rate and wave sit in a row under its control's lane, or in a
      row of their own under the track when the control has no lane, so every modulator a
      track has is shown. *(The user, 2026-12-12, at ticketing.)*
      *`shownModulators()` fills `ArrangementView::modulatorRows`; the rows under a track
      run in the order of its controls, a control's lane before its modulators, a
      modulator's row one control tall (`ArrangementFrame::modulatorHeight`,
      `modulatorRowArea`, `Hit::Kind::Modulator`). `ModulatorsView` draws the header
      (`pan.mod1 LFO`) and the depth, an LFO's rate and wave, a follower's attack and
      release (ticket 17). A soundfont track's seven controller modulations are shown
      too, folded with its lanes by its arrow. Tests: "the modulators shown under each
      track ...", "a modulator's row lies under its control's lane, or under the track,
      and the rows after it move down"; window: "a track's lanes fold away ..." counts
      them.*
- [x] Dragging a depth or a rate sends `gesture <key> set ...` lines, one undo step for
      the drag; choosing a wave sends `mod wave`. A depth's or a rate's own lane and
      modulators open from its menu, as any control's do.
      *`SliderDrag` (keys `mod-<track>-<n>`), `depthScale`/`rateScale`/`timeScale`; a
      follower's attack and release drag as `gesture <key> mod attack|release ...`. The
      right button on a depth or a rate opens its control's menu. Tests: "a slider's drag
      is one gesture ...", "a depth's drag in a session is one step of undo"; window: "a
      modulator's depth, rate, wave, attack and release are set in its row ...".*
- [x] A modulator's menu removes it (`mod remove`). *(Filled at ticketing: the spec's
      gesture table leaves it out; user story 32 asks for it.)*
      *`##modulator menu`, opened by the right button on the row's header or empty
      part, or on a wave, attack or release: **Remove**. Window: the same test removes
      the LFO with its depth's lane and undoes it.*
- [x] Faders and knobs move with their lanes while the song plays: a control whose lane is
      on shows the lane's value at the playhead, worked out from the points in the view
      data with 06's formula, nothing read from the running graph. The modulation range is
      drawn around it from the depths. A control whose lane is overridden shows its
      hand-set value.
      *`shownValue()` (`laneValueAt` at the window's playhead) for the volume and pan
      faders, the **M** and a depth's and rate's sliders; `modulationRange()` and
      `rangeBand()` draw the band (`MixerView::showAt`). Tests: "a control shows its
      lane's value at the playhead ...", "the modulation range around a control comes
      from its modulators' depths", "a modulation range is drawn on a fader as a band
      ..."; window: "faders and the mute button move with their lanes while the song
      plays ...", with a stepped device.*
- [x] Every gesture ends in one command line, and undo takes back one gesture at a time.
      *Window: the Ctrl+Z walk above, and "modulators added and shaped by gestures,
      replayed from the console by daw_cli --script, give the same project file and
      bounce".*
- [x] The build check's list of allowed view-data records grows by the modulator records
      and by nothing else.
      *`modular::daw::ModulatorView` alone.*

**Proof**

- [x] Plain C++ tests: a lane's value at the playhead from its points, for straight,
      held and curved segments and in decibels; the modulation range from the depths; a
      depth drag's lines sharing one key; the menu's lines.
      *`tests/test_daw_gui_modulators.cpp` in `daw_gui_core_tests`, thirteen cases.*
- [x] Window tests on Dear ImGui's null backend: each gesture checked by the console's
      lines and the view data afterwards; a fader moving with its lane under a stepped
      device.
      *Four tests appended to `tests/test_daw_gui_window.cpp`.*
- [x] The build check and the purity check pass.
- [x] `docs/daw-gui.md` follows. *Its new "Modulators" section with "Controls that move
      with their lanes", the lanes' menu and override, layers, build check and
      verification.*

**Shared files.** The controls' menus and the track rows (10), the faders and the mixer
strips. Ticket 13 may run beside it under the ruler.
