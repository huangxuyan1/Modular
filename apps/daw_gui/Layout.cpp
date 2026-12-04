#include "Layout.h"

#include <algorithm>

namespace daw_gui {

namespace {

// The share of the window below the bars that the bottom pane takes.
constexpr float kBottomShare = 1.0f / 3.0f;

// A bar's height: a line of text with some room above and below it.
float barHeight(float line) { return line * 1.6f; }

} // namespace

Layout layoutFrame(float width, float height, float line) {
  height = std::max(height, 0.0f);
  // The bars keep their height while they fit; the status line gives way first
  // to the transport bar, and the middle and bottom pane share what is left.
  const float transport = std::min(barHeight(line), height);
  const float status = std::min(barHeight(line), height - transport);
  const float rest = height - transport - status;
  const float bottom = rest * kBottomShare;
  const float middle = rest - bottom;

  Layout layout;
  layout.transport = {0, 0, width, transport};
  layout.middle = {0, transport, width, middle};
  layout.bottom = {0, transport + middle, width, bottom};
  layout.status = {0, transport + middle + bottom, width, status};
  return layout;
}

} // namespace daw_gui
