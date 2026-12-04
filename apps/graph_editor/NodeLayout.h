#pragma once

#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"

namespace modular {

// Where the editor draws a node, in canvas coordinates. It is the editor's own
// annotation on the node (ADR-0005): the workspace keeps the text and saves it
// in the project file's app part without reading it.
struct NodePosition {
  double x = 0;
  double y = 0;
  friend bool operator==(const NodePosition&, const NodePosition&) = default;
};

// A node nobody placed, or whose entry is not two finite numbers, is drawn at
// the origin: another program may have written anything under this key.
inline NodePosition nodePosition(const Workspace& workspace, NodeId node) {
  const auto text = workspace.annotation(node, kGraphEditorPositionKey);
  if (!text) return {};
  const auto space = text->find(' ');
  if (space == std::string::npos) return {};
  NodePosition position;
  const char* const begin = text->data();
  const char* const middle = begin + space;
  const char* const end = begin + text->size();
  const auto x = std::from_chars(begin, middle, position.x);
  const auto y = std::from_chars(middle + 1, end, position.y);
  if (x.ec != std::errc{} || x.ptr != middle || y.ec != std::errc{} || y.ptr != end ||
      !std::isfinite(position.x) || !std::isfinite(position.y))
    return {};
  return position;
}

// Writes x then y in the classic locale with the digits that recover each
// double, the text Open gives a version 1 or 2 file's position.
inline void setNodePosition(Workspace& workspace, NodeId node, NodePosition position) {
  if (!std::isfinite(position.x) || !std::isfinite(position.y))
    throw std::invalid_argument("position: coordinates must be finite");
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10)
       << position.x << ' ' << position.y;
  workspace.setAnnotation(node, kGraphEditorPositionKey, text.str());
}

} // namespace modular
