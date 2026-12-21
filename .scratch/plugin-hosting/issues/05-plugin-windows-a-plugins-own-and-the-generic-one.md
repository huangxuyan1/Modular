# 05: Plugin windows: a plugin's own and the generic one

**What to build:** the window code both apps share. A plugin's own editor opens in a
floating window of its own; a plugin with none, or any on request, gets a generic window
of sliders, one per param, with a box that filters by name. Edits made there reach the
caller as events: a param's begin, value and end, and "the plugin changed something else".
See the [spec](../spec.md): "A plugin's own window, and its edits as lines".

**Musician.** Nothing in an app yet. A test opens Test Synth's own window and Test Gain's
generic one, moves a slider, and sees one begin, the values and one end.

**Blocked by:** 01 (The plugin node plays fixture plugins).

**Status:** done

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
are `tests/test_plugin_window.cpp` (`plugin_window_tests`, 14 cases); the quoted names
below are its cases unless another file is named.

- **A floating window per plugin, on its thread, named, resized as the plugin asks,
  closed without touching it:** "Test Synth's own window opens with its name and size,
  and closes leaving the plugin as it was" (a top-level window with no parent, titled
  `Test Synth`, 320 x 120 as the plugin says; closed at its close box, the plugin stays
  loaded with its state byte for byte); "Test Synth's own window grows as the plugin
  asks, and a person resizes it within the plugin's limits" (the plugin's own request
  through `IPlugFrame::resizeView`; the frame set to 401 x 307 and to 151 x 61, which the
  plugin takes as 200 x 100; an edge dragged past the plugin's least width held there);
  "one window of each kind per plugin, on the thread that made it, and none while
  missing" (a second of a kind refused, also when an own window would fall back to an
  open generic one; free again once closed; a plugin's own and generic windows side by
  side, an edit in one shown in the other; another thread and a missing node refused).
- **The generic window:** "the generic window lists every automatable param with the
  plugin's text" (Test Gain's `-6.0 dB`, a caller's title, a value set elsewhere shown);
  "the filter shows only the params whose names hold each word typed" (on Test Gain and
  on Test Params' 1,800); "the generic window scrolls through 1,800 params with a
  handful of windows" (three child windows in all; the scroll bar, the wheel and the End
  key; a drag on Param 1800); "the generic window draws again within a tick when a value
  it shows changes elsewhere" (its timer alone, paints held back). Plain Win32: the
  frame, a `STATIC`, an `EDIT` and one list class of its own that draws its rows.
- **Edits as events:** "a drag in Test Synth's own window gives one begin, its values
  and one end" and "a slider drag in the generic window gives one begin, its values and
  one end" (a repeated value sends nothing, a drag off the row goes on, past the end
  clamps to 1, a press outside every slider edits nothing); "Test Synth's own window
  reports a change that is no param" (`setDirty`); "closing a window mid-drag ends the
  edit", in the generic window and in Test Synth's own, which leaves its edit open when
  removed, so the window ends it. In `plugin_node_tests`: "an edit an app's window makes
  moves the plugin as its own window's do" (clamped, in the plugin at once, heard by the
  processor from the next block and between two blocks at frame 683, at the six block
  sizes; `setValues()` untouched; not under way as a plugin's own; an end for any param
  taken; refused for a begin or value of a param it lacks, a non-number and a missing
  plugin).
- **A window that fails, by name, with the generic one offered:** "a window that will
  not open is reported by name, and the generic window opens in its place"
  (`Test Synth's own window would not open: it refused the window it was given`, through
  Test Synth's hook `ModularFixtureWindowFails`); "a plugin with no window of its own gets
  the generic window, and says so" (`Test Gain has no window of its own`, shown above
  the filter box).
- **The plugin list's flag, taken on from ticket 03:** in `plugin_list_tests`, "a start
  lists every class of the fixtures with its fields" now checks the true side too: the
  scan lists Test Synth with a window of its own. Ticket 03 left that side to this
  ticket, whose Test Synth has one. `hasOwnWindow()` made to say false turns it red.
- **Nobody's saved state:** "whether a window is open is nothing the plugin or its node
  keeps" (each kind opened, pumped and closed: state, set values, param inputs, values
  and warnings unchanged, no edit).
- **Red first.** The cases were written beside the code, so fifteen mutations stand in,
  each turning at least one case red and then reverted: a repeated drag value sent (2
  cases red); no end when a window closes mid-drag, with all three of its ends removed,
  at its close, its destruction and a lost capture (1); the filter taking any word (1);
  no notice for a plugin with no window (1); a second window allowed (1); the plugin's
  resize requests refused (1); the frame not fitted to the size the plugin took (1); any
  thread allowed (1); an own window never resizable (1); VST3's resize skipping
  `checkSizeConstraint` (1); a VST3 window failing to attach read as none (1); `edit()`
  unclamped (1), skipping the plugin's side of its params (1), never reaching the
  processor (2), never setting the last touched (2). Five more, for the review's fixes,
  turned red the same way: the refresh never drawing again (1), an edge drag not held
  to the plugin's size (1), an edit a plugin left open still open when its window goes
  (1), one window per plugin whatever its kind (5), and an end refused for a param the
  plugin lacks (1, in `plugin_node_tests`).

## Decided here

Window policy the ticket leaves open, for the user's review:

- **Edits travel through the node, not the window.** Both windows' edits reach
  `PluginNode::onEdit()`, the handler an app already sets for a plugin's own edits: a
  plugin may edit itself with no window open, so the app needs that handler anyway, and
  one handler keeps the two windows alike. The generic window's sliders call a new
  `PluginNode::edit()`, which the plugin takes as an edit in its own window: in the
  plugin at once and its processor at its next block, the last touched set,
  `setValues()` left as it is, since a person's edit is no value set by a command until
  an app makes it one.
- **Every begin gets its end.** A window closed mid-drag ends its edit; a plugin's own
  window that goes ends each edit the plugin began and left open
  (`PluginNode::editsUnderWay()`, the plugin's own begins without an end), since ticket
  14 sends a `plugin state` line only once no param edit is under way. An end is never
  refused, so a gesture whose param a restart took away still ends.
- **Files outside the list.** Ticket 01's `PluginNode.{h,cpp}` gain `edit()`,
  `editsUnderWay()` and `thread()`; its seam (`PluginFormat.h`) says a plugin's own
  window that would not open by throwing `std::runtime_error`, apart from one it has none
  of (null), and gains `PluginOwnWindow::resizable()`; `Vst3Format.cpp`, which ticket 01
  foresaw, implements both and offers a person's size through `checkSizeConstraint`
  before `onSize`. `tests/test_plugin_node.cpp` tests `edit()`, and ticket 03's
  `tests/test_plugin_list.cpp` Test Synth's own-window flag; `CONTEXT.md`'s "Plugin
  window" names the generic window; `docs/windows.md` lists the test. The hub authorized
  the `Vst3Format.cpp` change; the rest follow from it and are recorded here for the
  user's review, as the review asked.
- **"Offered" is opened.** Asking for a plugin's own window gets the generic window in
  its place when the plugin has none or its own will not open, with a notice naming the
  plugin above the filter box and in `notice()`, so both apps show the same thing and
  the user always gets a window.
- **A view that draws in no Windows window is no window here.** Ticket 03 (PR 132) gave
  `Vst3Format.cpp` `ownView()`, the plugin's view when it draws in a Windows window,
  and built `hasOwnWindow()` on it. After merging `main`, `openOwnWindow()` builds on the
  same helper, so the plugin list and the window agree: such a plugin gets `Synth has no
  window of its own`. Before the merge it was a window that would not open, with the
  reason `it does not draw in a Windows window`.
- **One window of each kind per plugin**, refused beyond that: a plugin's own and its
  generic window may stand side by side, as the Device tab offers a button for each
  (ticket 14), while no app can open a plugin's view twice, which VST3 plugins rarely
  bear.
- **No owner window.** A plugin window is top-level and unowned: a window owned across
  threads joins the two threads' input, so a plugin window owned by `daw_gui`'s window
  would freeze it while a command runs (R2 Q7). The graph editor, whose plugins live on
  its window's thread, may set an owner through `handle()`.
- **The title** is the plugin's name, or one the caller gives: two of one plugin on a
  track are `Reverb` and `Reverb 2` (N17), and a track's name may help.
- **A person may resize a plugin's own window** when the plugin says it can be resized,
  beyond the ticket's "as the plugin asks", since many plugins rely on the host's frame
  for it: as the edge moves the plugin takes each size or the nearest it allows, and the
  edge holds to that (`WM_SIZING`). The generic window is always resizable.
- **The generic list draws its rows** rather than making a trackbar, a label and a text
  per param: 1,800 params would be 5,400 windows, against Windows' default quota of
  10,000 per process, and slow to open. So it has no UI Automation of its own yet.
- **A slider** jumps to where it is pressed and follows the mouse; its value is
  continuous from 0 to 1, stepped params included, which the plugin rounds as VST3
  says. A repeated value sends nothing. A drag ends at the release, a lost capture, the
  window's close, or a throw while it runs. The list scrolls by its bar, the wheel and
  the arrow, page, Home and End keys once clicked; no key changes a value, and Tab does
  not move between the filter box and the list, since the apps' message loops have no
  dialog navigation.
- **The filter** lists a param when its name holds each word typed, in Windows'
  invariant lower case, so `osc 2 lev` finds `Osc 2 Level`.
- **The refresh** is a 100 ms timer on the window's thread: it reads the params again,
  keeping the filter, and draws again when a value shown changed elsewhere.
- **Screens of another scale.** The generic window takes the size Windows suggests and
  its font at the new scale; a plugin's own keeps the plugin's size.
- **What tests read.** `rows()` and `sliderArea()`, and the control ids `kFilterBox`
  and `kParamList`, are public so that a test, this ticket's or ticket 14's, reads the
  generic window and drives it as a person does without its pixels.
- **Words:** `Synth has no window of its own`; `Synth's own window would not open:
  <why>`, the why being `it was given no window to open in`, `it refused the window it
  was given` or `it failed as it opened`;
  `plugin window: Synth has its own window open already` (or `its generic window`);
  `plugin window: Gain has no window of its own, and its generic window is open
  already`; `plugin window: Synth belongs to another thread, the one that made it`;
  `plugin window: Synth (Vendor 1.2) is missing`. The filter's label is `Filter`; an
  empty list says `No params` or `No param's name holds that`.
- **Fixtures.** Test Synth's own window is a 320 x 120 child window with three areas
  (Level, Change, Grow), resizable down to 200 x 100, laid out in `TestSynth.cpp`; it
  leaves an edit open when removed mid-drag, as a careless plugin may; its hook
  `ModularFixtureWindowFails` is exported by that bundle alone, so `Fixture.h`, which
  other tickets share, is untouched. Test Params (`TestParams.cpp`) is new: 1,800 params
  and a pass-through, with class id 50 so the fixture numbers other tickets take next do
  not collide.
- **The tests** are labelled `desktop` and open their windows on a private desktop, as
  the editor's tests do, so hosted CI leaves them out. On that desktop, with no text
  service, focusing a text box waits two seconds from the fifth window on (measured: the
  call was `SetFocus` on the filter box, before that `ShowWindow` with activation); the
  test process turns its input method off, which makes the cases take about a second in
  all instead of 33.

## Review

**2026-12-21, `/code-review`** over `git diff origin/claude/plugin-01-node...HEAD` at
`9b22f6c`, Standards and Spec in parallel sub-agents, each reading only. Pinned to the
stack's base rather than `origin/main`, which PR 128 has not reached: its diff would
have been ticket 01's again, reviewed in its own PR.

*Spec.* Fixed:
- **An open edit.** Closing a plugin's own window mid-drag relied on the plugin to end
  its edit. The node now keeps the edits a plugin began and left open, and the window
  ends them; Test Synth now leaves its edit open, so the case tests the host.
- **An end refused.** An end for a param a restart took away threw, so the caller had a
  begin with no end. An end is never refused now, and a throw mid-drag ends the drag.
- **One window per node** kept a plugin's own and generic windows from standing side by
  side, which ticket 14's two buttons need. It is one of each kind now.
- **The refresh was untested.** A case runs the timer alone and reads what is left to
  draw.
- **Counts.** Fifteen mutations, not sixteen; the mid-drag one removes all three ends.
- **Recorded:** the public test surface, the files outside the list, the keys and the
  scale handling.

Declined: a thread check in `PluginNode::edit()`, since no node call checks its thread
but `prepare()` and the window's constructor does; and redrawing on a param's new title,
which `readParams()` already does by name.

*Standards.* Fixed:
- **A throw unwinding through Windows.** The window procedures caught only
  `std::exception`; they catch everything now. Opening a plugin's own window took only
  `std::runtime_error`; any other throw now reads `it failed as it opened`.
- **A paint that threw** leaked its DC and bitmap and left its region dirty; a
  `BufferedPaint` releases them however the paint ends.
- **Re-entrancy.** An edit's handler that closes the window no longer leaves a begin
  without an end or invalidates every window. The header says a handler must not close
  or destroy its window. The generic window's state outlives its controls, so nothing
  dangles.
- **Resizing.** The plugin's request answers whether the frame took the size. A
  person's drag is held to the plugin's size in `WM_SIZING`, not fought in `WM_SIZE`.
- **Glossary.** No "controller" in VST3's sense, and no "knob" for a param: Test Knobs
  is Test Params.
- **Smells fixed:**
  - `Impl` held both windows' state behind three stand-ins for which one was open. The
    generic window is now its own class.
  - One `checkedValue()` serves `setParam()` and `edit()`.
  - `close()` only destroys, and `destroyed()` tears down.
  - One `rowOf()`, one `frameAround()` and one `fit()`.
  - Renames: `paramsRead_`, `dragValue_`, `claimed`, `headerHeight`, `message`.
  - The dead `WS_TABSTOP` and `WM_GETDLGCODE` are gone.

Declined:
- **Stopping for the user on file scope.** The hub authorized `Vst3Format.cpp` and said
  the user cannot answer while away; the other files follow from it and are recorded
  above.
- **The tests' copies of `PrivateDesktop` and `hook()`.** Moving them into
  `tests/PluginFixtures.h`, which tickets 04 and 10 share, risks their merges for a few
  lines.
- **`rows()` and `sliderArea()` as feature envy.** They are the pimpl's forwarding.

## Left for later tickets

- **14:** the DAW opens the windows from the Device tab through a session call, turns
  the edits into `set` gesture lines and `plugin state` lines, and pumps the worker's
  messages between commands. **12:** the graph editor opens them in Edit and Run and
  marks the file unsaved on an edit.
- A plugin restarting (`kReloadComponent`, new buses) while its own window is open: the
  window is not reopened.
- **Not built:** telling a plugin a screen's scale (VST3's
  `IPlugViewContentScaleSupport`); passing keys to a plugin's view through
  `IPlugView::onKeyDown` (its own child window gets them from Windows); Tab between the
  generic window's controls; UI Automation for the generic list.

## Not checked

- No third-party plugin's window, by rule; the user's tries with real plugins are where
  their windows, their resizing and their scale get checked.
- High-DPI and moving a window between screens of different scales: written for, not
  exercised; the tests run at 96 dpi.
- A real edge drag: the case sends `WM_SIZING` as Windows does mid-drag, not a mouse on
  the frame's edge.
- A drag whose param a restart takes away: no fixture changes its params on a restart,
  so only the never-refused end is tested.
- `plugin_window_tests` in CI: it is labelled `desktop`, which the hosted runner leaves
  out; `modular_plugin_window` builds there.
