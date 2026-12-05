#pragma once

// The frame of the window as plain geometry, in pixels from the top left, with
// no toolkit type: the drawing code places each area where this puts it.
namespace daw_gui {

struct Area {
  float x = 0;
  float y = 0;
  float width = 0;
  float height = 0;
};

// Top to bottom: the transport bar, the middle (the arrangement), the bottom
// pane (piano roll, mixer and console behind tabs) and the status line. The
// splitter is a thin strip along the bottom pane's top, inside it, that the
// user drags to make the pane taller or shorter.
struct Layout {
  Area transport;
  Area middle;
  Area splitter;
  Area bottom;
  Area status;
};

// The bottom pane as the user sized it: its height in pixels, below zero for a
// third of the space between the bars, and whether it is folded to its row of
// tabs. Window layout, where the user is looking: it never reaches the project.
struct BottomPane {
  float height = -1;
  bool folded = false;
};

// Lays the frame out in a window of the given size. `line` is the height of a
// line of text; the transport bar and the status line fit one, the bottom pane
// takes the height `pane` asks for, a third of what is left to begin with,
// leaving the pane and the middle each at least four lines, and the middle the
// rest. Folded, the pane is the splitter and a row of tabs. A window too small
// for the bars leaves the middle and the bottom pane empty, then shortens the
// status line, then the transport bar; no area is ever below zero.
Layout layoutFrame(float width, float height, float line, const BottomPane& pane = {});

// The splitter dragged so the bottom pane's top is at y: the pane opens, folded
// or not, and asks for the height from y to the status line. layoutFrame keeps
// it within its limits.
void dragSplitter(BottomPane& pane, const Layout& layout, float y);

} // namespace daw_gui
