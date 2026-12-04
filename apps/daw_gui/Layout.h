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
// pane (piano roll, mixer and console behind tabs) and the status line.
struct Layout {
  Area transport;
  Area middle;
  Area bottom;
  Area status;
};

// Lays the frame out in a window of the given size. `line` is the height of a
// line of text; the transport bar and the status line fit one, the bottom pane
// takes a third of what is left and the middle the rest. A window too small for
// the bars leaves the middle and the bottom pane empty, then shortens the status
// line, then the transport bar; no area is ever below zero.
Layout layoutFrame(float width, float height, float line);

} // namespace daw_gui
