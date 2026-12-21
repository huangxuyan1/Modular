# 23: The Device tab: an instrument's controls in its track's chain

**What to build:** a place in the window for what a track's sound is made of. The bottom
pane gains a **Device** tab that draws the selected track's chain from left to right, and
today that chain is its soundfont and then its fader.

**Musician.** I click a track and see its soundfont as a device, with its volume, pan,
expression and pedal on it. I right-click one and give it a lane. Later a plugin sits in
the same chain.

**Blocked by:** none (ticket 20 has merged).

**Status:** done

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "the sound font we can own like a track bus kind
of stuff where sound font is just a node instead. That would become much more handy when
we ... start to adding like VST3 instruments and effects"; "you could hide all the like
adjustable parameters there. And when you right click it, you can choose to add a line of
it". The answer below was put to them as a question, and they answered "agree".

**Agreed with the user**

- [x] The instrument's seven controls are in the Device tab, each shown and moved there. A
      right-click on one opens the control's menu, which adds its lane.
- [x] The chain runs left to right. Plugin instruments and effects join the same chain when
      plugin hosting comes. *Today's chain only, the soundfont and the mixer strip; how the
      plugins join it is under "How plugins join" below.*

**Facts.** In the graph the soundfont is already a node, inside its track's instrument,
feeding the track's strip, so only the window changes. The controls, their values and
their built-in controller depths are in the view data.

**This changes the plugin plan** (draft PR 119, `.scratch/plugin-hosting/grilling.md`): its
N26 lists a track's effects in the mixer strip and opens an instrument's window from the
track's header, and its round 3, question 14, gives a plugin with no window of its own a
generic one of sliders. The chain is now in the Device tab. The plugin spec settles what
the mixer strip still shows.

**For this ticket to decide and report** (window policy)

- How a control is drawn there, how a lane or a modulator on it shows, and where the depth
  of its built-in controller modulation is.
- What the tab shows with no track selected, and for a soundfont track made before its
  instrument had controls.

**Proof**

- [x] Plain C++ and window tests of each gesture, each one command line; the claim's
      replay test moves a control there.
- [x] `docs/daw-gui.md` follows.

**Decided here** (window policy, reported to the user; nobody could be asked, the user
being away)

1. **The word.** The tab keeps the user's label, **Device**; the glossary's word for what it
   shows is **chain** (`CONTEXT.md`, *Chain* (GUI app)), with *device*, *device chain* and
   *rack* to avoid, since Modular's device is the sound card. *Chain* already names a
   control's select and sum in the code, so the entry says to write *a track's chain* where
   both could be meant. The tab sits between **Piano roll** and **Mixer**: beside the
   piano roll, which also follows the selection, and before the mixer, whose strip it
   ends with.
2. **Which track.** The track selected by its header or one of its clips. A press on a lane
   or on empty space leaves nothing selected, and the tab keeps the track it showed; else
   drawing a control's lane in the arrangement would empty the tab that holds the control.
   The track's name stands above the chain, so it is clear whose chain it is. With no track
   selected yet, or once the track shown is removed, the tab reads *Select a track in the
   arrangement to see its chain.*, as the piano roll asks for a clip.
3. **Links.** The instrument, then the mixer strip, each a box with its title and an arrow
   between, as the plugin survey's Ableton and Bitwig draw a track's devices left to right
   (`.scratch/plugin-hosting/daw-survey.md`, section N, on draft PR 119): **Soundfont** with its file and preset in fainter text (from the view data's
   instrument text), **Instrument** for one the DAW does not recognize, **No instrument**
   for a track without one, then **Mixer strip**. A soundfont's box has a **Sound...**
   button, the track menu's own form, so a sound changes where it is seen.
4. **A control.** A lying slider reading `volume 100`, labelled by its name after
   `instrument.` with hyphens as spaces; the pedal, a flag, is a **sustain** button lit
   blue while on, as **M** is a button. The sliders share PR 122's rules with every other
   slider in the window: a press moves nothing until dragged 6 pixels, a double click
   types a number (`NumberField`), a drag is one gesture; the drawing is one function the
   modulators' rows share (`drawSlider()`). A drag moves in the lane's steps, but no
   finer than whole numbers for a span a hundred or more wide: whole numbers for 0 to
   127, and tens for a pitch bend, whose lane takes tens.
5. **The built-in controller's depth** stands beside its control, a slider reading
   `cc7 depth 127` (`pitch-bend depth 8192`), with the depth's own menu on its right
   button. It has no row in the timeline (ticket 20), so this is where it is seen and moved
   without typing. Taken off with `mod remove`, the control has no depth beside it; one by
   the same controller added again takes its place, as the timeline's rows already count
   it (`builtInModulator()`, now shared by both).
6. **A lane on a control.** The slider shows the lane's value at the playhead, as a fader
   does, and its top left corner carries a small mark in the lanes' colour, grey while a
   hand overrides the lane, so an automated control can be told even where its lane is
   flat. A modulator on it shows
   as the band of its range across the slider, as on a fader; the controller modulation it
   was built with is left out of the band (`addedRange()`), since it covers the control's
   whole range on every soundfont. The **sustain** button has no band, as **M** has none;
   a modulator on the pedal shows in its row in the timeline.
7. **A soundfont set before instruments had controls** has a note in its box saying it does
   not hear its clips' pedal or controllers, and that its **Sound...** sets it again with
   them, which `track sound` does (docs/daw.md).
8. **The mixer strip** is drawn by the mixer's own code (`MixerView::drawControls()`): **M**,
   **S**, volume and pan, lying as in a header, with the same lines, typing and menus.
   **S** is no control, but it is part of the strip. "What to build" calls this link the
   track's fader; the glossary's word for it is *mixer strip*, a fader being one control
   of it, so the tab titles it **Mixer strip**.
9. **Layout.** A link's rows run down a column as far as the pane is tall and on into the
   next, so a short pane makes the link wider rather than cut; the chain scrolls sideways,
   as the mixer's strips do.
10. **Gesture keys.** The tab's drags are keyed `chain-<track>-<n>`, a kind of their own
    (`SliderDrag` now takes the kind), so a drag here never merges with a modulator's
    `mod-<track>-<n>` of the same count.
11. **PR 122 merged in early.** Its branch (green, waiting to merge) was merged into this
    one with a plain merge commit, since the tab's sliders build on its `NumberField`;
    `origin/main` is merged once 122 is on it.

**How plugins join** (for the plugin spec; nothing of it is built)

- `chainOf()` is the one place a chain is read. A plugin instrument becomes the first link
  in the soundfont's place, and each effect a link of a new kind between it and the strip,
  in order, from whatever per-track list the plugin spec gives the view data. The song's
  chain, from the song's strip, is a `chainOf()` for the song; the tab's track becomes a
  track or the song.
- A plugin's link (round 6, question 22): its name as the title; its on/off switch and the
  button for its own window in the title row, where **Sound...** stands now; the params
  the project uses and the last one touched as its rows, each a control like an
  instrument's, so the same slider, menu, lane mark and band; and a button for the generic
  window of every param. A link with no built-in depths lays out without that column.
- Adding from the plugin list, a drag to reorder and a menu to remove act on the links and
  the arrows between them, each the plugin spec's one command line.
- The mixer strip's list of effect names (round 6, question 21): a click asks the window to
  select the Device tab (the toolkit's set-selected flag, as the console tab is selected on
  the first frame) and scroll the chain to that link.

**Review** (`/code-review` on the Standards and Spec axes, pinned to this branch's own
diff, `0397944...HEAD`: PR 122's head, merged in, is not on `main` yet and had its own
review)

Fixed from it:

- Words the glossary avoids in the tests: the fixture `Rack`, a lambda `device` and a
  variable `knob` became `ChainTab`, `chainRow` and `onChain`.
- About 30 lines of the tab's slider repeated the modulators' slider. Both now call one
  `drawSlider()` (`ModulatorsView.h`), which also doubles a `%` in a slider's text, since
  that text is the toolkit's format. `placeChain()` places every row through one
  function.
- `docs/daw-gui.md`: the `NumberField` layers row, the Verification section for both test
  files, and the **sustain** button having no band.
- Untested: a depth's drag, the grey mark of an overridden lane and the pedal's mark. Now
  tested.
- Choices 1 and 4 above gave a wrong reason; reworded. Also: the tests' section stood under
  the claim's banner, an include was out of order, the tests repeated a lane colour the
  file names, `"mod"` had no name, and a comment and a parameter name were off.

Found while testing: a test helper kept a reference into the tab's layout, which is laid
out again every frame. The pan's place it then read was stale, and the test failed now and
then. The helper copies the places now.

Declined:

- Each view keeps its own small `text()` and `trackOf()`. That is the window's existing
  pattern, and sharing them would touch views outside this ticket.
- "What to build" says the chain ends with the track's fader. That is the agreed text, so
  it stays; choice 8 says why the link is titled **Mixer strip**.
- **M**, **S** and **Sound...** go past "the soundfont and the fader" (choices 3 and 8).
  They are kept: the strip is one glossary thing, and **Sound...** is how an older
  soundfont gets its controls.
- The instrument's kind is read from the view data's description text, since the view
  data has no field for it. Adding one is a change to the DAW, not to this window
  ticket.

**Checks** (2026-12-18, Windows, Debug)

- `scripts/build_windows.ps1`, the full suite with the desktop tests: 39 of 39 pass.
  `daw_gui_core_tests` is 190 cases, its chain tests included. `daw_gui_window_tests`
  holds eight Device-tab cases, the grown replay test and the pane test with the Device
  tab.
- `python scripts/check_docs.py`, `python scripts/check_line_length.py`,
  `python scripts/check_public_content.py` and `git diff --check`: clean.
- Not checked: nobody has seen the tab in the running window. The window tests run its
  drawing code on the toolkit's null backend. How it looks and feels waits for the user's
  tries, with the rest of the automation claim.
