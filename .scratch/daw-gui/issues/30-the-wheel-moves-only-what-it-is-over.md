# 30: The wheel moves only what it is over

**What to build:** a turn of the mouse wheel over the piano roll, or over the
arrangement, moves only that view, never the pane or window around it. See the
[spec](../spec.md): "The piano roll" and "The arrangement". A finding from the user's
hand check on 2026-12-09, in Release: "When I hold Shift and scroll the mouse wheel,
besides the notes that shift in the piano roll, the entire interface kind of goes
left as well."

**Musician.** The wheel scrolls and zooms the view under the pointer, as my other DAW
does, and nothing around it moves.

**Blocked by:** none.

**Status:** in progress

**Behaviour** (decided by the hub; the user may revise)

- [ ] Over the piano roll's grid and keyboard, every turn of the wheel, plain, with
      Shift, Ctrl or Alt, and sideways (a tilted wheel or a touchpad swipe), acts on
      the piano roll alone, as it does today. No window around it scrolls.
- [ ] Over the arrangement, the same holds.
- [ ] The roll claims the wheel through Dear ImGui's key-owner routing
      (`ImGuiKey_MouseWheelX`, `ImGuiKey_MouseWheelY`) rather than turning scrolling
      off for whole panes.
- [ ] Content that scrolls with the wheel keeps doing so: the console's log and the
      mixer's strips, sideways.
- [ ] If the bottom pane's content is wider than the pane for no good reason, that is
      fixed too.

**Proof**

- [ ] Window tests on the null-backend harness: each turn, with and without Shift,
      Ctrl and Alt, and sideways, over the piano roll and over the arrangement, moves
      the view and leaves every enclosing window's scroll at 0.
- [ ] A turn over the console's log and over the mixer still scrolls them.
- [ ] `docs/daw-gui.md` follows.

## Decided here (app policy)

- **The cause, confirmed in Dear ImGui 1.93.1.** `UpdateMouseWheel` turns Shift and
  the wheel into a sideways turn (`MouseWheelRequestAxisSwap`), and
  `FindBestWheelingWindow` passes a turn from a `NoScrollWithMouse` child, as
  `##roll` is, up to the nearest parent that can scroll that way: `##bottom`. The
  pane could scroll sideways by 8 pixels, its padding, on every tab and folded: the
  splitter, an `InvisibleButton` as wide as the pane from its left edge, reached past
  the pane's content into its right padding, and its room made the pane's content
  that much wider than the pane. So Shift and the wheel, or a sideways turn, over the
  roll slid the whole pane 8 pixels left. The pane had no room to scroll up or down,
  so the plain wheel and Alt did nothing to it at the window's own size; in a pane
  whose content outgrows it, as a narrow window's piano roll bar can, every turn but
  Ctrl's would have scrolled it (Dear ImGui never scrolls on Ctrl).
- **Both are fixed.** The splitter is an item that takes the pointer but no room
  (`ItemAdd` and `ButtonBehavior`, as Dear ImGui's own splitters are), so the pane
  holds no more than it shows. And the roll claims the wheel: while the pointer is
  over the roll's window, `SetKeyOwner` gives both wheel keys to an id of the roll's,
  so Dear ImGui scrolls no window with them; the roll reads the wheel from `io` as
  before. Either alone would have hidden the user's case at the window's own size;
  only the claim holds when the pane outgrows its content.
- **The whole roll claims it.** The claim covers the roll's window, its grid, keyboard
  and ruler, not only the grid and keyboard the wheel acts on, so a turn over the
  ruler does nothing at all rather than scroll the pane. It holds while a drag is held
  on the grid (`AllowWhenBlockedByActiveItem`). It is made in one frame and holds from
  the next, as the toolkit reads a claim before it draws; the toolkit gives a turn the
  frame after the pointer's move into the roll, so the first turn is kept too.
- **The arrangement is unchanged.** Its area is a window of its own, not a child, with
  `NoScrollWithMouse` since ticket 08, and nothing encloses it: the toolkit passes no
  turn on from it and scrolls it with none. The tests prove this with rows enough to
  scroll and with its area made to hold more than it shows; no claim was added there.
- **The mixer and the log are unchanged.** `##mixer` and `##log` scroll with the wheel
  as children that can scroll; the tests show they still do.
- **Outside the views.** A turn over the pane where it is not the roll, the log or the
  mixer, such as the piano roll's bar, still scrolls the pane when its content
  outgrows it, as Dear ImGui does for any window; at the window's own size the pane no
  longer has anything to scroll to.

## Delivery record

**Built.** Branch `claude/intelligent-zhukovsky-768a8b`, from `origin/main` at
`7391190`.

- *The splitter* (`Window::drawSplitter`): `ItemAdd` and `ButtonBehavior` on the
  splitter's strip in place of `InvisibleButton`, so it adds no room to the pane.
- *The claim* (`PianoRollView::pointer`): while the roll's window is hovered, a drag
  held or not, `SetKeyOwner` on `ImGuiKey_MouseWheelX` and `ImGuiKey_MouseWheelY` for
  the roll's `##wheel` id.
- *The tests* (`tests/test_daw_gui_window.cpp`): the toolkit's `wheel` turns sideways
  too; `outgrow` makes a toolkit window hold more than it shows, by an empty item the
  test adds to it on each frame.
- *Docs.* `docs/daw-gui.md`: the bottom pane, the arrangement, the piano roll, the
  mixer, the console and the window tests' list.

## Review
