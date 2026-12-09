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

**Status:** done

**Behaviour** (decided by the hub; the user may revise)

- [x] Over the piano roll's grid and keyboard, every turn of the wheel, plain, with
      Shift, Ctrl or Alt, and sideways (a tilted wheel or a touchpad swipe), acts on
      the piano roll alone, as it does today. No window around it scrolls.
- [x] Over the arrangement, the same holds.
- [x] The roll claims the wheel through Dear ImGui's key-owner routing
      (`ImGuiKey_MouseWheelX`, `ImGuiKey_MouseWheelY`) rather than turning scrolling
      off for whole panes.
- [x] Content that scrolls with the wheel keeps doing so: the console's log and the
      mixer's strips, sideways.
- [x] If the bottom pane's content is wider than the pane for no good reason, that is
      fixed too. It was the splitter (below).

**Proof**

- [x] Window tests on the null-backend harness: each turn, with and without Shift,
      Ctrl and Alt, and sideways, over the piano roll and over the arrangement, moves
      the view and leaves every enclosing window's scroll at 0.
- [x] A turn over the console's log and over the mixer still scrolls them.
- [x] `docs/daw-gui.md` follows.

## Decided here (app policy)

- **The cause, confirmed in Dear ImGui 1.93.1.** `UpdateMouseWheel` turns Shift and
  the wheel into a sideways turn (`MouseWheelRequestAxisSwap`), and
  `FindBestWheelingWindow` passes a turn from a `NoScrollWithMouse` child, as
  `##roll` is, up to the nearest parent that can scroll that way: `##bottom`. The
  pane could scroll sideways by its padding, 8 pixels at a scale of 1 (`main.cpp`
  scales the style with the display), on every tab and folded. The splitter, an
  `InvisibleButton` as wide as the pane from its left edge, reached past the pane's
  content into its right padding, and the room it took made the pane's content that
  much wider than the pane. So Shift and the wheel, or a sideways turn, over the roll
  slid the whole pane left by its padding. The pane had no room to scroll up or down,
  so the plain wheel and Alt did nothing to it at the window's own size; in a pane
  whose content outgrows it, as a narrow window's piano roll bar can, every turn but
  Ctrl's would have scrolled it (Dear ImGui never scrolls on Ctrl).
- **Both are fixed.** The splitter is an item that takes the pointer but is not laid
  out (`ItemAdd` with `ImGuiItemFlags_NoNav` and `ButtonBehavior`, as Dear ImGui's
  own splitters are), so the pane holds no more than it shows. And the roll claims
  the wheel: while the pointer is over the roll's window, `SetKeyOwner` gives both
  wheel keys to an id of the roll's, `##wheel`, which is not the window's own, so Dear
  ImGui scrolls no window with them; the roll reads the wheel from `io` as before.
  Either alone would have hidden the user's case at the window's own size; only the
  claim holds when the pane outgrows its content.
- **The whole roll claims it.** The claim covers the roll's window, its grid, keyboard
  and ruler, not only the grid and keyboard the wheel acts on, so a turn over the
  ruler does nothing at all rather than scroll the pane. It holds while a drag is held
  on the grid (`AllowWhenBlockedByActiveItem`). It is made in one frame and holds from
  the next, as the toolkit reads a claim before it draws; the toolkit gives a turn the
  frame after the pointer's move into the roll (its input queue trickles), so the
  first turn is kept too.
- **The arrangement is unchanged.** Its area is a window of its own, not a child, with
  `NoScrollWithMouse` since ticket 08, and nothing encloses it: the toolkit passes no
  turn on from it and scrolls it with none. The tests prove this with rows enough to
  scroll and with its area made to hold more than it shows; no claim was added there.
- **The mixer and the log are unchanged.** `##mixer` and `##log` scroll with the wheel
  as children that can scroll; the tests show they still do.
- **Outside the views, left as it was.** A turn over the pane where it is not the
  roll, the log or the mixer, such as the piano roll's bar, still scrolls the pane
  when the window is too narrow for one of its rows, as Dear ImGui does for any
  window. At the window's own size the pane has nothing to scroll to. Whether it
  should never scroll is a question for the hub (below).

## Delivery record

**Built.** Branch `claude/intelligent-zhukovsky-768a8b`, from `origin/main` at
`7391190`.

- *The splitter* (`Window::drawSplitter`): `ItemAdd` and `ButtonBehavior` on the
  splitter's strip in place of `InvisibleButton`, so it adds no room to the pane.
- *The claim* (`PianoRollView::pointer`): while the roll's window is hovered, a drag
  held or not, `SetKeyOwner` on `ImGuiKey_MouseWheelX` and `ImGuiKey_MouseWheelY` for
  the roll's `##wheel` id.
- *The tests* (`tests/test_daw_gui_window.cpp`): the toolkit's `wheel` turns sideways
  too, and `swipe` turns sideways alone; `outgrow` makes a toolkit window hold more
  than it shows, by an empty item the test adds to it on each frame. Four new cases:
  every turn (down, up and sideways, with Shift, Ctrl, Alt or none) over the roll's
  grid and keyboard, at the window's own size and in an outgrown pane, over the ruler
  and with a drag held; every turn over the arrangement's lanes, outgrown or not; the
  bottom pane fitting itself on each tab and folded; the log and the mixer still
  scrolling.
- *Docs.* `docs/daw-gui.md`: the bottom pane, the arrangement, the piano roll, the
  mixer, the console and the window tests' list.

**Red and green.** The tests were written before the code. On `main`'s code the roll
case failed 12 assertions: at the window's own size, Shift and the wheel down and a
sideways turn over the grid and the keyboard each scrolled `##bottom` 8 pixels
sideways; in the outgrown pane, the plain wheel and Alt scrolled it 65 down, and
Shift and a sideways turn 26 across. The fitting case failed 4: the pane held 8
pixels more than it showed across, on the piano roll, the mixer, the console and
folded. The arrangement case and the log and mixer case passed on `main`'s code, as
no change was needed there; they guard it. With the splitter fixed and the claim
made, all pass. Each fix was checked alone: with the claim taken out again, the
outgrown pane scrolled on 8 turns over the grid and the keyboard; with the claim made
by `IsWindowHovered()` without `AllowWhenBlockedByActiveItem`, the held drag let 4
turns scroll the pane. The review's changes (each turn checking the value it moves,
sideways turns with each key held) passed on the fixed code.

**Checks.** `scripts/build_windows.ps1` Debug and Release, all tests, 27 of 27 each,
after the review fixes; `check_docs.py`, `git diff --check`, `check_public_content.py`
and `check_line_length.py origin/main HEAD`. **Nobody has turned the wheel in the real
window**: the null backend's input queue is the Win32 backend's, but a real wheel's
and a touchpad's events, and a scaled display, are for the user's hand check.

## Review

**2026-12-09, `/code-review`** over `git diff origin/main...HEAD`, Standards and Spec in
parallel sub-agents.

*Standards.* No breach of a documented standard: the toolkit calls stay in `Window`
and `PianoRollView` (the Layers table), nothing new is sent (ADR-0009), and names
follow `docs/project-foundations.md`. Fixed: the splitter's `ItemAdd` now passes
`ImGuiItemFlags_NoNav`, as `InvisibleButton` and Dear ImGui's splitters do, and
`ButtonBehavior` runs only when `ItemAdd` admits the item; the splitter has one
rectangle, not two; its comment is plainer; the claim's id is `owner`, not `roll`
beside the member `roll_`; the tests' "did it scroll" is one helper (`scrolled`) and
the log's and the mixer's windows are found by one (`paneChildAt`); a sideways turn
alone is `swipe`, not `wheel(..., 0, ImGuiKey_None, -1)`; `unseen` is compared to an
empty string alike everywhere. Declined: folding `clickTab` together with the older
fixtures' tab clicks (`openPianoRoll`, `openMixer`, `openTab` and inline ones), since
ticket 29 edits the same test file in parallel and a later tidy can do it;
`unseen` returns text rather than a yes or no, so that a failure names how much more
the window holds; `Toolkit::wheel` keeps its separate arguments, which older tests
use, rather than take a `Turn`.

*Spec.* The cause, the claim's timing and the splitter's 8 pixels were confirmed
against Dear ImGui's source, and the new tests fail on the old code. Fixed: each turn
now checks the value it should move (keys, time, or either zoom), not that something
moved; sideways turns are given with each key held too; the docs' "holds no more
than it shows" now names its condition, a window wide enough for the pane's rows;
the 8 pixels are the padding at a scale of 1. Noted: the claim covers the ruler,
beyond the brief's grid and keyboard, recorded above; the arrangement's tests guard
behaviour that needed no change; a turn over the pane beside the views, in a window
too narrow for the roll's bar, still slides the pane, which has no scroll bar to show
it: the question below.

**Open for the hub.** Should a turn over the rest of the bottom pane, such as the
piano roll's bar or the tab row, never scroll the pane either? It matters only when
the window is too narrow for one of the pane's rows; then Shift and the wheel there
slides the whole pane sideways with no scroll bar to show it. `NoScrollWithMouse` on
`##bottom` would stop it, and the log and the mixer would still scroll; it was left
out because the brief preferred not to turn scrolling off for whole panes, and with it
the claim would no longer show in any test.
