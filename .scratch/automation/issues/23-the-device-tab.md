# 23: The Device tab: an instrument's controls in its track's chain

**What to build:** a place in the window for what a track's sound is made of. The bottom
pane gains a **Device** tab that draws the selected track's chain from left to right, and
today that chain is its soundfont and then its fader.

**Musician.** I click a track and see its soundfont as a device, with its volume, pan,
expression and pedal on it. I right-click one and give it a lane. Later a plugin sits in
the same chain.

**Blocked by:** none (ticket 20 has merged).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Asked for by the user** on 2026-12-16: "the sound font we can own like a track bus kind
of stuff where sound font is just a node instead. That would become much more handy when
we ... start to adding like VST3 instruments and effects"; "you could hide all the like
adjustable parameters there. And when you right click it, you can choose to add a line of
it". The answer below was put to them as a question, and they answered "agree".

**Agreed with the user**

- [ ] The instrument's seven controls are in the Device tab, each shown and moved there. A
      right-click on one opens the control's menu, which adds its lane.
- [ ] The chain runs left to right. Plugin instruments and effects join the same chain when
      plugin hosting comes.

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

- [ ] Plain C++ and window tests of each gesture, each one command line; the claim's
      replay test moves a control there.
- [ ] `docs/daw-gui.md` follows.
