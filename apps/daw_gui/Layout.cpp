#include "Layout.h"

#include <algorithm>

namespace daw_gui {

namespace {

// The share of the window below the bars that the bottom pane takes to begin
// with; the fewest lines the pane and the middle keep while there is room; and
// the splitter's height, in lines.
constexpr float kBottomShare = 1.0f / 3.0f;
constexpr float kFewestLines = 4.0f;
constexpr float kSplitterLines = 0.4f;

// A bar's height: a line of text with some room above and below it.
float barHeight(float line) { return line * 1.6f; }

} // namespace

Layout layoutFrame(float width, float height, float line, const BottomPane& pane) {
  height = std::max(height, 0.0f);
  // The bars keep their height while they fit; the status line gives way first
  // to the transport bar, and the middle and bottom pane share what is left.
  const float transport = std::min(barHeight(line), height);
  const float status = std::min(barHeight(line), height - transport);
  const float rest = height - transport - status;
  const float splitter = line * kSplitterLines;
  float bottom = 0;
  if (pane.folded) {
    bottom = splitter + barHeight(line);
  } else {
    const float least = std::min(line * kFewestLines, rest);
    const float most = std::max(least, rest - line * kFewestLines);
    bottom = std::clamp(pane.height < 0 ? rest * kBottomShare : pane.height, least, most);
  }
  bottom = std::min(bottom, rest);
  const float middle = rest - bottom;

  Layout layout;
  layout.transport = {0, 0, width, transport};
  layout.middle = {0, transport, width, middle};
  layout.bottom = {0, transport + middle, width, bottom};
  layout.splitter = {0, layout.bottom.y, width, std::min(splitter, bottom)};
  layout.status = {0, transport + middle + bottom, width, status};
  return layout;
}

void dragSplitter(BottomPane& pane, const Layout& layout, float y) {
  pane.folded = false;
  pane.height = layout.status.y - y;
}

} // namespace daw_gui
