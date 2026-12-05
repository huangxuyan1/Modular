# 18: The loop in the window

**What to build:** looping by mouse. See the [spec](../spec.md): Gestures and "The loop and the transport".

**Musician.** I drag across the ruler to set a loop range and it switches on. The loop
button in the transport bar switches it. The range is drawn on the ruler, and the
playhead jumps back with the sound.

**Blocked by:** 10 (Arrangement gestures at parity), 14 (Transport supernode and loop
                commands).

**Status:** done

**Changed by ticket 22.** On the user's first try by hand, a drag across the ruler
switched the loop on when they meant to move the playhead. Ticket 22 removed that
gesture: a ruler drag moves the playhead, the loop's range is set by a start and an
end handle, and only **Loop** switches it.

**Behaviour**

- [x] A drag across the ruler previews a range and sends the loop commands on release,
      snapped to the grid. A click still seeks.
- [x] The loop button shows and switches the on state.
- [x] The range is drawn on the ruler from the view data, dimmed when off.
- [x] The playhead shows the heard position, so it jumps back at the wrap.

**Proof**

- [x] Gesture tests in plain C++: a ruler drag yields the range command with snapped ends;
      a click without a drag yields a seek.
- [x] Window tests with the test engine: set a range by drag and check the view data; play
      with a stepped device across a wrap and check the position shown.
- [x] The `daw_gui` doc follows.

**Built**

**2026-12-05 — implementation.** Branch `gui-18-loop-in-the-window`, from `origin/main` at
`73662fc`.

- *What.* `apps/daw_gui/LoopRegion.{h,cpp}` (plain C++, `modular_daw_gui_core`): the
  `loop` lines, the band's place on the ruler (`loopArea`) and `RulerDrag`, a press on
  the ruler that is a click (`seek` to the beat's start, as before) or a drag (both
  ends snapped to the nearest grid line, one `loop <start> <end> on` on release,
  nothing when they snap together, Escape cancels). `Window` holds one `RulerDrag`,
  draws the band from the view data (amber on, dim grey off, blue for a drag's
  preview) and a **Loop** check box in the transport bar that sends `loop on` or
  `loop off`. The playhead already read the beat heard (ticket 14's view data); the
  window adds nothing for it.
- *Behaviour change.* A ruler click now seeks when the button is let go, not when it
  is pressed, so a press can become a drag.
- *Choices.* The loop button is a check box, so its state is drawn as text the
  window tests read (`[x] Loop`). A drag back to where it began sends nothing, as a
  clip drag does. Both are window policy.
- *Not the test engine.* The window tests use the null backend and the input queue,
  as tickets 08 and 10 do; the Dear ImGui Test Engine is still not approved.
- *While playing.* A ruler drag or the button while playing sends its line all the
  same; until PR 76 (ticket 09) lands, the session answers `error: stop before
  editing`, shown in the console and status line. Once it lands, the sentence in
  `docs/daw-gui.md` ("The loop by drag") that says so needs updating.
- *Red/green.* The core tests were run first against stubs (32 failed assertions),
  the window tests against a window without the gesture (14 failed); both green after.
- *Checks.* `scripts/build_windows.ps1` Debug and Release, all tests;
  `check_docs.py`, `check_line_length.py origin/main HEAD`,
  `check_public_content.py origin/main HEAD`, `git diff --check`.
- *Evidence by item.* Drag and click: "a drag across the ruler sends one loop range
  with snapped ends on release", "a ruler click seeks; a drag snapped to one line or
  Escape sends nothing" (`daw_gui_core_tests`, `tests/test_daw_gui_loop.cpp`), and
  "a ruler drag sets the loop's range, and the loop button switches it"
  (`daw_gui_window_tests`). Button: the same window test (`[ ] Loop`, `[x] Loop`,
  `loop off`, `loop on`). Range on the ruler: "the loop's range lies on the ruler from
  its start to its end" and the window test's band check. Playhead at the wrap: "the
  playhead shows the beat heard, so it jumps back at the loop's wrap" (stepped
  device, 150 then 200 blocks). Doc: `docs/daw-gui.md`.
- *Not verified.* Nobody has clicked the real window or looked at the band's colours.

**2026-12-05 — review.** Over `git diff origin/main...HEAD`, Standards and Spec, done by
the implementing session itself in turn rather than by parallel review agents.

- *Standards.* The window names no DAW type beyond the build check's list (the band
  is drawn from `TransportView`, not `LoopView`), and `daw_gui_sources` passes. Shared
  files are touched minimally: `Window.{h,cpp}` gain one member, the check box, the
  band and the press's routing; `CMakeLists.txt` two source names; the window tests
  two cases at the end. Fixed: the doc did not say when **Loop** is greyed. Noted:
  Space and Delete are held during a ruler press as during any drag.
- *Spec.* Each behaviour and proof item has a test, except that the window tests run
  on the null backend, not the test engine (not approved, as for tickets 08 and 10).
  The ticket's "loop commands" are sent as one line, `loop <start> <end> on`, the
  form `docs/daw.md` added for this drag, so one gesture is one line and one undo
  step.

**2026-12-05 — main merged.** `origin/main` with PR 76 (ticket 09, edits while playing)
merged in, no rebase; it merged cleanly. A ruler drag and **Loop** now work while
playing: the wrap test goes on to drag a shorter range and switch the loop off while
the song plays, and checks the playhead goes round the new range, then past it. The
"The loop by drag" bullet in `docs/daw-gui.md` says so instead of the refusal.
