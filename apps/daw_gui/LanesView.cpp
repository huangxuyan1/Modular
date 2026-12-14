#include "LanesView.h"

#include <algorithm>
#include <string>
#include <vector>

#include "Gestures.h"
#include "ModulatorEdits.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ControlView;
using modular::daw::LanePointView;
using modular::daw::LaneView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using Shape = LanePointView::Shape;

// A lane's line and points, a selected or moved point, a curve's handle, all
// of an overridden lane, its row's ground, and the word that marks it
// overridden.
constexpr ImU32 kLaneColour = IM_COL32(235, 115, 90, 255);
constexpr ImU32 kSelectedPointColour = IM_COL32(255, 200, 70, 255);
constexpr ImU32 kHandleColour = IM_COL32(245, 205, 190, 255);
constexpr ImU32 kOverriddenLaneColour = IM_COL32(150, 150, 150, 120);
constexpr ImU32 kLaneGroundColour = IM_COL32(255, 255, 255, 10);
constexpr ImU32 kOverriddenColour = IM_COL32(245, 175, 70, 255);
// A point is a square this many pixels either side of its place; a handle a
// ring this wide.
constexpr float kPointHalf = 3.0f;
constexpr float kHandleRadius = 3.5f;
// A lane's header is drawn this much fainter than a track's.
constexpr float kHeaderShade = 0.55f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text inside a box, cut at its edges; it goes to the toolkit's text log.
void label(const Area& box, const std::string& text, ImU32 colour, float lineOffset = 0) {
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const ImVec2 min{box.x + padding.x, box.y + padding.y + lineOffset};
  const ImVec2 max = bottomRight(box);
  if (max.x <= min.x || max.y <= min.y) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(min, max, text.data(), text.data() + text.size(), nullptr);
  ImGui::PopStyleColor();
}

// Whether a box lies wholly inside the area across its height, so a control
// in it is drawn.
bool within(const Area& box, const Area& area) {
  return box.y >= area.y && box.y + box.height <= area.y + area.height && box.width > 0;
}

const TrackView* trackOf(const ViewData& view, NodeId track) {
  for (const TrackView& each : view.tracks)
    if (each.id == track) return &each;
  return nullptr;
}

const ControlView* controlOf(const ViewData& view, const LaneKey& key) {
  if (const TrackView* track = trackOf(view, key.track))
    for (const ControlView& control : track->controls)
      if (control.name == key.control) return &control;
  return nullptr;
}

bool hasLanes(const TrackView& track) {
  return std::any_of(track.controls.begin(), track.controls.end(),
                     [](const ControlView& control) { return control.lane.has_value(); });
}

// Whether the track has a modulator's row to fold.
bool hasModulators(const TrackView& track) {
  return std::any_of(
      track.controls.begin(), track.controls.end(),
      [](const ControlView& control) { return !control.modulators.empty(); });
}

// A shape as its menu item names it: "Straight", "Hold", "Curve".
std::string shapeLabel(Shape shape) {
  std::string label = shapeName(shape);
  if (!label.empty()) label[0] = static_cast<char>(label[0] - 'a' + 'A');
  return label;
}

} // namespace

void drawLaneLine(ImDrawList* draw, const ShownLane& lane,
                  const PointSelection& selection, const PointDrag& drag,
                  bool overridden) {
  ShownLane shown = lane;
  const bool previewed = drag.shows() && drag.lane() == lane.key;
  if (previewed) shown.lane = drag.preview();
  const ImU32 colour = overridden ? kOverriddenLaneColour : kLaneColour;
  draw->AddRectFilled(topLeft(lane.row), bottomRight(lane.row), kLaneGroundColour);
  std::vector<ImVec2> path;
  for (const Spot& spot : lanePath(shown)) path.push_back({spot.x, spot.y});
  if (path.size() > 1)
    draw->AddPolyline(path.data(), static_cast<int>(path.size()), colour, 1.5f);
  for (std::size_t i = 0; i < shown.lane.points.size(); ++i) {
    if (const auto handle = curveHandle(shown, i))
      draw->AddCircle({handle->x, handle->y}, kHandleRadius,
                      overridden ? colour : kHandleColour, 0, 1.5f);
  }
  for (const LanePointView& point : shown.lane.points) {
    const Spot spot = pointSpot(shown, point);
    const bool marked =
        previewed ? drag.marks(point) : selection.holds(lane.key, point);
    draw->AddRectFilled({spot.x - kPointHalf, spot.y - kPointHalf},
                        {spot.x + kPointHalf, spot.y + kPointHalf},
                        marked ? kSelectedPointColour : colour);
  }
}

bool LanesView::send(const std::string& line) {
  if (console_.busy()) return false;
  console_.send(line);
  return true;
}

void LanesView::place(ArrangementView& arrangement) {
  const ViewData& view = console_.view();
  arrangement.laneRows = shownLanes(view, folded_);
  arrangement.modulatorRows = shownModulators(view, folded_);
  // Points a line still to be read back would move are kept until it is.
  if (console_.busy() || drag_.pending() || selection_.empty()) return;
  selection_.keepOnly(laneOf(view, selection_.lane()));
}

std::optional<ShownLane> LanesView::shownLane(const ArrangementView& arrangement,
                                              std::size_t row, std::size_t lane) const {
  const ViewData& view = console_.view();
  if (row >= view.tracks.size() || row >= arrangement.laneRows.size() ||
      lane >= arrangement.laneRows[row].size())
    return std::nullopt;
  const TrackView& track = view.tracks[row];
  const std::size_t index = arrangement.laneRows[row][lane];
  if (index >= track.controls.size() || !track.controls[index].lane) return std::nullopt;
  const ControlView& control = track.controls[index];
  ShownLane shown;
  shown.key = {track.id, control.name};
  shown.lane = *control.lane;
  shown.scale = laneScale(control);
  shown.row = laneRowArea(arrangement, row, lane);
  shown.timeline = arrangement.timeline;
  shown.grid = gridOf(arrangement.timeline, barsOf(view));
  return shown;
}

void LanesView::drawButtons(const ArrangementView& arrangement) {
  const ViewData& view = console_.view();
  const ArrangementFrame& frame = arrangement.frame;
  const float line = ImGui::GetFrameHeight();
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  ImGui::PushID("##lanes");
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const TrackView& track = view.tracks[row];
    if (!hasLanes(track) && !hasModulators(track)) continue;
    // At the end of the track's name, in its header.
    const Area strip = rowArea(arrangement, row);
    const Area box{frame.headers.x + frame.headers.width - line - padding.x,
                   strip.y + padding.y, line, line};
    if (!within(box, frame.headers)) continue;
    ImGui::PushID(static_cast<int>(track.id));
    ImGui::SetCursorScreenPos(topLeft(box));
    const bool folded = folded_.contains(track.id);
    // Folding is where the user is looking: it sends nothing.
    if (ImGui::ArrowButton("##fold", folded ? ImGuiDir_Right : ImGuiDir_Down)) {
      if (folded) folded_.erase(track.id);
      else folded_.insert(track.id);
    }
    ImGui::SetItemTooltip(folded ? "Show the lanes" : "Fold the lanes");
    ImGui::PopID();
  }
  // An overridden lane's Re-enable, along the foot of its header.
  for (std::size_t row = 0; row < arrangement.laneRows.size(); ++row) {
    for (std::size_t lane = 0; lane < arrangement.laneRows[row].size(); ++lane) {
      const auto shown = shownLane(arrangement, row, lane);
      if (!shown || !shown->lane.overridden) continue;
      const Area box{frame.headers.x + padding.x,
                     shown->row.y + shown->row.height - line - padding.y,
                     ImGui::CalcTextSize("Re-enable").x + 2 * padding.x, line};
      if (!within(box, frame.headers)) continue;
      ImGui::PushID(static_cast<int>(shown->key.track));
      ImGui::PushID(shown->key.control.c_str());
      ImGui::SetCursorScreenPos(topLeft(box));
      ImGui::BeginDisabled(console_.busy());
      if (ImGui::Button("Re-enable")) send(laneEnableLine(shown->key));
      ImGui::EndDisabled();
      ImGui::SetItemTooltip("Play the lane again: a hand moved its control");
      ImGui::PopID();
      ImGui::PopID();
    }
  }
  ImGui::PopID();
}

void LanesView::draw(ImDrawList* draw, const ArrangementView& arrangement) {
  const ArrangementFrame& frame = arrangement.frame;
  const ImU32 separator = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 ground = ImGui::GetColorU32(ImGuiCol_FrameBg, kHeaderShade);
  const float second = ImGui::GetTextLineHeightWithSpacing();
  for (std::size_t row = 0; row < arrangement.laneRows.size(); ++row) {
    for (std::size_t lane = 0; lane < arrangement.laneRows[row].size(); ++lane) {
      const auto shown = shownLane(arrangement, row, lane);
      if (!shown) continue;
      const Area& strip = shown->row;
      if (strip.y + strip.height < frame.lanes.y ||
          strip.y > frame.lanes.y + frame.lanes.height)
        continue;
      const bool overridden = shown->lane.overridden;
      const Area header{frame.headers.x, strip.y, frame.headers.width, strip.height};
      draw->AddRectFilled(topLeft(header), bottomRight(header), ground);
      draw->AddLine({header.x, strip.y + strip.height},
                    {strip.x + strip.width, strip.y + strip.height}, separator);
      label(header, shown->key.control,
            ImGui::GetColorU32(overridden ? ImGuiCol_TextDisabled : ImGuiCol_Text));
      if (overridden) label(header, "overridden", kOverriddenColour, second);
      draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
      drawLaneLine(draw, *shown, selection_, drag_, overridden);
      draw->PopClipRect();
    }
  }
}

void LanesView::press(const ArrangementView& arrangement, const Hit& hit, float x,
                      float y, bool modifier, bool free) {
  if (const auto shown = shownLane(arrangement, hit.track, hit.laneRow))
    press(*shown, x, y, modifier, free);
}

void LanesView::press(const ShownLane& lane, float x, float y, bool modifier, bool free) {
  if (console_.busy()) return;
  drag_.press(lane, selection_, x, y, modifier, free);
}

void LanesView::move(float x, float y, bool free) { drag_.move(x, y, free); }

void LanesView::release() {
  // Let go, a drag keeps its preview while its line is pending; one not sent,
  // as while another line runs, ends at once.
  if (const auto line = drag_.release(selection_); line && !send(*line)) drag_.settle();
}

void LanesView::rightClick(const ArrangementView& arrangement, const Hit& hit, float x,
                           float y) {
  const auto shown = shownLane(arrangement, hit.track, hit.laneRow);
  if (!shown) return;
  if (hit.kind == Hit::Kind::AutomationHeader) openControlMenu(shown->key);
  else rightClick(*shown, x, y);
}

void LanesView::rightClick(const ShownLane& lane, float x, float y) {
  if (console_.busy()) return;
  const auto& points = lane.lane.points;
  if (const auto point = pointAt(lane, x, y)) {
    send(pointRemoveLine(lane.key, {points[*point].number}));
    return;
  }
  if (const auto segment = segmentAt(lane.lane, lane.timeline.beat(x))) {
    // The point's menu shapes the selected points when it is one of them.
    const LanePointView& point = points[*segment];
    if (!selection_.holds(lane.key, point)) selection_.only(lane.key, point);
    pointMenu_ = {lane.key, point, selection_.numbers(lane.lane), lane.scale.flag};
    ImGui::OpenPopup("##point menu");
    return;
  }
  openControlMenu(lane.key);
}

void LanesView::openControlMenu(const LaneKey& control) {
  menuControl_ = control;
  ImGui::OpenPopup("##control menu");
}

void LanesView::menuItems(const LaneKey& key) {
  const ControlView* control = controlOf(console_.view(), key);
  if (!control) return;
  const bool idle = !console_.busy();
  for (const ControlItem& item : controlItems(key.track, *control))
    if (ImGui::MenuItem(item.label.c_str(), nullptr, false, item.enabled && idle))
      send(item.line);
  // Then its modulators: an LFO, a follower, or a controller from a submenu.
  ImGui::Separator();
  const auto items = modulatorItems(*trackOf(console_.view(), key.track), *control);
  for (std::size_t i = 0; i < items.size();) {
    if (items[i].menu.empty()) {
      const ControlItem& item = items[i];
      if (ImGui::MenuItem(item.label.c_str(), nullptr, false, item.enabled && idle))
        send(item.line);
      ++i;
      continue;
    }
    // The items that sit in one submenu, together.
    std::size_t end = i;
    bool any = false;
    for (; end < items.size() && items[end].menu == items[i].menu; ++end)
      any = any || items[end].enabled;
    if (ImGui::BeginMenu(items[i].menu.c_str(), any && idle)) {
      for (std::size_t j = i; j < end; ++j) {
        const ControlItem& item = items[j];
        if (ImGui::MenuItem(item.label.c_str(), nullptr, false, item.enabled && idle))
          send(item.line);
      }
      ImGui::EndMenu();
    }
    i = end;
  }
}

void LanesView::drawMenus() {
  const bool idle = !console_.busy();
  if (ImGui::BeginPopup("##control menu")) {
    if (controlOf(console_.view(), menuControl_)) {
      ImGui::TextDisabled("%s", menuControl_.control.c_str());
      ImGui::Separator();
      menuItems(menuControl_);
    } else {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopup("##point menu")) {
    const auto& numbers = pointMenu_.numbers;
    if (numbers.size() == 1)
      ImGui::TextDisabled("Point %zu", numbers.front());
    else
      ImGui::TextDisabled("%zu points", numbers.size());
    ImGui::Separator();
    for (const Shape shape : {Shape::Straight, Shape::Hold, Shape::Curve}) {
      const bool current = pointMenu_.point.shape == shape;
      // A flag's lane holds every segment.
      const bool allowed = !pointMenu_.flag || shape == Shape::Hold;
      if (ImGui::MenuItem(shapeLabel(shape).c_str(), nullptr, current, allowed && idle) &&
          !(current && numbers.size() == 1))
        send(pointShapeLine(pointMenu_.lane, numbers, shape));
    }
    ImGui::EndPopup();
  }
}

void LanesView::drawControlList(NodeId track) {
  const TrackView* found = trackOf(console_.view(), track);
  if (!found) return;
  for (const ControlView& control : found->controls) {
    if (!ImGui::BeginMenu(control.name.c_str())) continue;
    menuItems({track, control.name});
    ImGui::EndMenu();
  }
}

bool LanesView::removeSelected() {
  if (selection_.empty()) return false;
  const LaneView* lane = laneOf(console_.view(), selection_.lane());
  const auto numbers = lane ? selection_.numbers(*lane) : std::vector<std::size_t>{};
  if (numbers.empty()) {
    selection_.clear();
    return false;
  }
  if (!send(pointRemoveLine(selection_.lane(), numbers))) return false;
  selection_.clear();
  return true;
}

} // namespace daw_gui
