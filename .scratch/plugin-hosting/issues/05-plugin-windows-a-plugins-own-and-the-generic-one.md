# 05: Plugin windows: a plugin's own and the generic one

**What to build:** the window code both apps share. A plugin's own editor opens in a
floating window of its own; a plugin with none, or any on request, gets a generic window
of sliders, one per param, with a box that filters by name. Edits made there reach the
caller as events: a param's begin, value and end, and "the plugin changed something else".
See the [spec](../spec.md): "A plugin's own window, and its edits as lines".

**Musician.** Nothing in an app yet. A test opens Test Synth's own window and Test Gain's
generic one, moves a slider, and sees one begin, the values and one end.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** ready-for-agent

**Suggested model:** Opus.

**Files:** `nodes/include/modular/nodes/PluginWindow.h`, `nodes/src/PluginWindowWin32.cpp`
(new; a Windows-only library), `tests/fixtures/plugins/` (Test Synth's minimal editor),
`tests/test_plugin_window.cpp` (new, Windows only), `CMakeLists.txt` (the library and the
test target only), `docs/node-io.md` (the windows' section).

- [x] One floating window per plugin, owned by the thread that made the plugin, with the
      plugin's name in its title; resizing as the plugin asks; closing it does not touch
      the plugin.
- [x] The generic window: every automatable param as a labelled slider showing the
      plugin's text, a filter box, scrolling for 1,800 params; plain Win32 so either app can
      use it (N21).
- [x] Edits reach the caller as events: begin, value, end per param (the plugin's
      `performEdit` bracketed by its begin and end) and "changed" for anything else (the
      plugin's dirty flag), so the apps can turn them into lines.
- [x] A plugin whose editor fails to open is reported by name and offered the generic
      window.
- [x] Whether a window is open is nobody's saved state (R1 Q3).

**Proof**

- [x] Window tests on the fixtures, run on Windows: each window opens and closes; a slider
      drag gives begin, values, end; Test Synth's editor reports a changed state; the
      filter shows only matching params.

## Evidence

Implemented on `claude/plugin-05-windows`, 2026-12-21, stacked on ticket 01's branch
(PR 128), by a session the user authorized ("when it is done run to ticket and start
implement as well", relayed by the hub). The window code is
`nodes/include/modular/nodes/PluginWindow.h` and `nodes/src/PluginWindowWin32.cpp`, built
as `modular_plugin_window` inside the `MODULAR_VST3` block, so on Windows alone. Its tests
are `tests/test_plugin_window.cpp` (`plugin_window_tests`, 13 cases); the quoted names
below are its cases unless another file is named.

- **One floating window per plugin, on its thread, named, resized as the plugin asks,
  closed without touching it:** "Test Synth's own window opens with its name and size,
  and closes leaving the plugin as it was" (a top-level window with no parent, titled
  `Test Synth`, 320 x 120 as the plugin says; closed at its close box, the plugin stays
  loaded with its state byte for byte); "Test Synth's own window grows as the plugin
  asks, and a person resizes it within the plugin's limits" (the plugin's own request
  through `IPlugFrame::resizeView`, then a person's drag to 401 x 307 and to 151 x 61,
  which the plugin takes as 200 x 100); "one window per plugin, on the thread that made
  it, and none while missing" (a second window refused, then allowed once the first is
  closed; two plugins with a window each; another thread refused; a missing node
  refused).
- **The generic window:** "the generic window lists every automatable param with the
  plugin's text" (Test Gain's `-6.0 dB`, a caller's title, a value set elsewhere shown);
  "the filter shows only the params whose names hold each word typed" (on Test Gain and
  on Test Knobs' 1,800); "the generic window scrolls through 1,800 params with a handful
  of windows" (three child windows in all; the scroll bar, the wheel and the End key; a
  drag on Knob 1800). Plain Win32: the frame, a `STATIC`, an `EDIT` and one list class of
  its own that draws its rows.
- **Edits as events:** "a drag in Test Synth's own window gives one begin, its values
  and one end" and "a slider drag in the generic window gives one begin, its values and
  one end" (a repeated value sends nothing, a drag off the row goes on, past the end
  clamps to 1, a press outside every slider edits nothing); "Test Synth's own window
  reports a change that is no param" (`setDirty`); "closing a window mid-drag ends the
  edit", in both windows. In `plugin_node_tests`: "an edit an app's window makes moves
  the plugin as its own window's do" (clamped, in the controls at once, heard by the
  processor from the next block and between two blocks at frame 683, at the six block
  sizes; `setValues()` untouched; refused for a param it lacks, a non-number and a
  missing plugin).
- **A window that fails, by name, with the generic one offered:** "a window that will
  not open is reported by name, and the generic window opens in its place"
  (`Test Synth's own window would not open: it refused the window it was given`, through
  Test Synth's hook `ModularFixtureWindowFails`); "a plugin with no window of its own gets
  the generic window, and says so" (`Test Gain has no window of its own`, shown above
  the filter box).
- **Nobody's saved state:** "whether a window is open is nothing the plugin or its node
  keeps" (each kind opened, pumped and closed: state, set values, param inputs, values
  and warnings unchanged, no edit).
- **Red first.** The cases were written beside the code, so sixteen mutations stand in,
  each turning at least one case red and then reverted: a repeated drag value sent (2
  cases red); no end when a window closes mid-drag, from its close, its destruction or a
  lost capture (1); the filter taking any word (1); no notice for a plugin with no window
  (1); a second window allowed (1); the plugin's resize requests refused (1); the frame
  not fitted to the size the plugin took (1); any thread allowed (1); an own window never
  resizable (1); VST3's resize skipping `checkSizeConstraint` (1); a VST3 window failing
  to attach read as none (1); `edit()` unclamped (1), skipping the plugin's controls
  (1), never reaching the processor (2), never setting the last touched (2).

## Decided here

Window policy the ticket leaves open, for the user's review:

- **Edits travel through the node, not the window.** Both windows' edits reach
  `PluginNode::onEdit()`, the handler an app already sets for a plugin's own edits: a
  plugin may edit itself with no window open, so the app needs that handler anyway, and
  one handler keeps the two windows alike. The generic window's sliders call a new
  `PluginNode::edit()`, which the plugin takes as a knob of its own: its controls at
  once, its processor at its next block, the last touched set, `setValues()` left as it
  is, since a person's edit is no value set by a command until an app makes it one.
- **Ticket 01's files changed:** `PluginNode.{h,cpp}` gain `edit()` and `thread()`; the
  seam (`PluginFormat.h`) says a plugin's own window that would not open by throwing
  `std::runtime_error`, apart from one it has none of (null), and gains
  `PluginOwnWindow::resizable()`; `Vst3Format.cpp` implements both and offers a person's
  size through `checkSizeConstraint` before `onSize`. Ticket 01 foresaw the last
  (`Vst3Format.cpp`); none of the four is in this ticket's file list.
- **"Offered" is opened.** Asking for a plugin's own window gets the generic window in
  its place when the plugin has none or its own will not open, with a notice naming the
  plugin above the filter box and in `notice()`, so both apps show the same thing and
  the user always gets a window.
- **The library keeps one window per node**, refusing a second while one is open, so no
  app can open a plugin's view twice, which VST3 plugins rarely bear.
- **No owner window.** A plugin window is top-level and unowned: a window owned across
  threads joins the two threads' input, so a plugin window owned by `daw_gui`'s window
  would freeze it while a command runs (R2 Q7). The graph editor, whose plugins live on
  its window's thread, may set an owner through `handle()`.
- **The title** is the plugin's name, or one the caller gives: two of one plugin on a
  track are `Reverb` and `Reverb 2` (N17), and a track's name may help.
- **A person may resize a plugin's own window** when the plugin says it can be resized,
  beyond the ticket's "as the plugin asks": many plugins rely on the host's frame for
  it. The generic window is always resizable.
- **The generic list draws its rows** rather than making a trackbar, a label and a text
  per param: 1,800 params would be 5,400 windows, against Windows' default quota of
  10,000 per process, and slow to open. So it has no UI Automation of its own yet.
- **A slider** jumps to where it is pressed and follows the mouse; its value is
  continuous from 0 to 1, stepped params included, which the plugin rounds as VST3
  says. A repeated value sends nothing. A drag ends at the release, a lost capture, the
  window's close, or an edit the node refuses (a param a restart took away). No keys
  change a value, and a double click does nothing more than a click.
- **The filter** lists a param when its name holds each word typed, in Windows'
  invariant lower case, so `osc 2 lev` finds `Osc 2 Level`.
- **The refresh** is a 100 ms timer on the window's thread: it reads the params again,
  keeping the filter, and draws again when a value shown changed elsewhere.
- **Words:** `Synth has no window of its own`; `Synth's own window would not open:
  <why>`, the why being `it does not draw in a Windows window`, `it was given no window
  to open in` or `it refused the window it was given`; `plugin window: Synth has a window
  open already`; `plugin window: Synth belongs to another thread, the one that made it`;
  `plugin window: Synth (Vendor 1.2) is missing`. The filter's label is `Filter`; an
  empty list says `No params` or `No param's name holds that`.
- **Fixtures.** Test Synth's own window is a 320 x 120 child window with three areas
  (Level, Change, Grow), resizable down to 200 x 100, laid out in `TestSynth.cpp`; its
  hook `ModularFixtureWindowFails` is exported by that bundle alone, so `Fixture.h`,
  which other tickets share, is untouched. Test Knobs (`TestKnobs.cpp`) is new: 1,800
  params and a pass-through, with class id 50 so the fixture numbers other tickets take
  next do not collide.
- **The tests** are labelled `desktop` and open their windows on a private desktop, as
  the editor's tests do, so hosted CI leaves them out. On that desktop, with no text
  service, focusing a text box waits two seconds from the fifth window on (measured:
  the call was `SetFocus` on the filter box, then `ShowWindow` with activation); the
  test process turns its input method off, which makes the 13 cases take half a second
  in all instead of 33.

## Left for later tickets

- **14:** the DAW opens the windows from the Device tab through a session call, turns
  the edits into `set` gesture lines and `plugin state` lines, and pumps the worker's
  messages between commands. **12:** the graph editor opens them in Edit and Run and
  marks the file unsaved on an edit.
- A plugin restarting (`kReloadComponent`, new buses) while its own window is open: the
  window is not reopened.
- **Not built:** telling a plugin a screen's scale (VST3's
  `IPlugViewContentScaleSupport`); passing keys to a plugin's view through
  `IPlugView::onKeyDown` (its own child window gets them from Windows); UI Automation for
  the generic list.

## Not checked

- No third-party plugin's window, by rule; the user's tries with real plugins are where
  their windows, their resizing and their scale get checked.
- High-DPI and moving a window between screens of different scales: written for, not
  exercised; the tests run at 96 dpi.
- `plugin_window_tests` in CI: it is labelled `desktop`, which the hosted runner leaves
  out; `modular_plugin_window` builds there.
