#include "ControllerLaneView.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::daw::ClipView;
using modular::daw::TrackView;

// Colours, as the piano roll's notes have them: an item heard, one selected,
// one the clip does not send, an item's edge, a value's line, the shade over
// time the window does not play and over time before the content begins, an
// item the right button has taken and the playhead.
constexpr ImU32 kItemColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedColour = IM_COL32(235, 160, 70, 255);
constexpr ImU32 kUnheardColour = IM_COL32(64, 104, 160, 110);
constexpr ImU32 kEdgeColour = IM_COL32(20, 30, 45, 255);
constexpr ImU32 kLineColour = IM_COL32(120, 160, 215, 255);
constexpr ImU32 kOutsideColour = IM_COL32(0, 0, 0, 70);
constexpr ImU32 kBeforeContentColour = IM_COL32(0, 0, 0, 130);
constexpr ImU32 kErasedColour = IM_COL32(240, 90, 80, 255);
constexpr ImU32 kPlayheadColour = IM_COL32(240, 90, 80, 255);

// The wheel scrolls this many lines of text a notch, and zooms by this factor,
// as over the piano roll.
constexpr float kWheelLines = 3.0f;
constexpr float kWheelZoom = 1.25f;
// Beat lines are drawn while they stand this far apart.
constexpr float kStripBeatPixels = 8.0f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text cut at the box's edges; it goes to the toolkit's text log like any other.
void text(const Area& box, const std::string& words, ImU32 colour, float alignY) {
  if (box.width <= 0 || box.height <= 0) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(topLeft(box), bottomRight(box), words.data(),
                           words.data() + words.size(), nullptr,
                           ImVec2(0.9f, alignY));
  ImGui::PopStyleColor();
}

// An item as the strip shows it now: where the view data has it, or where a
// drag would leave it.
struct Shown {
  ControllerItem item;
  bool selected = false;
};

} // namespace

bool ControllerLaneView::send(const std::string& line) {
  if (console_.busy()) return false;
  console_.send(line);
  return true;
}

void ControllerLaneView::show(const ClipView& clip) {
  selection_.clear();
  drag_ = ControllerDrag{};
  erase_ = ControllerErase{};
  lane_.controller = controllerToShow(clip, lane_.controller);
  if (!foldedByHand_ && !clip.controllers.empty()) lane_.folded = false;
}

void ControllerLaneView::choose(const std::string& controller) {
  // A controller chosen is one to see: the lane opens.
  lane_.folded = false;
  foldedByHand_ = false;
  if (controller == lane_.controller) return;
  lane_.controller = controller;
  selection_.clear();
  drag_ = ControllerDrag{};
  erase_ = ControllerErase{};
}

bool ControllerLaneView::removeSelected(modular::NodeId track, const ClipView& clip) {
  const auto numbers =
      selection_.numbers(clip, controllerItems(clip, lane_.controller));
  if (numbers.empty()) return false;
  // While a line runs, Delete is taken and the selection kept, as no line can
  // be sent.
  if (console_.busy()) return true;
  send(controllerRemoveLine(track, clip.id, lane_.controller, numbers));
  selection_.clear();
  return true;
}

bool ControllerLaneView::draw(RollView& roll, const TrackView& track,
                              const ClipView& clip, std::optional<double> playhead,
                              const Grid& grid) {
  // Between lines, the selection holds only items the clip has.
  if (!console_.busy())
    selection_.keepOnly(clip, controllerItems(clip, lane_.controller));
  drawBar(clip);
  if (lane_.frame.strip.height <= 0) return false;
  const bool began = pointer(roll, track, clip, grid);
  drawStrip(roll, clip, playhead, grid.bars());
  drawScale();
  return began;
}

void ControllerLaneView::drawBar(const ClipView& clip) {
  const Area& bar = lane_.frame.bar;
  if (bar.height <= 0) return;
  ImGui::SetCursorScreenPos(topLeft(bar));
  // The arrow opens the lane above it and folds it away, as the bottom pane's
  // does; folded, the piano roll keeps its height.
  if (ImGui::ArrowButton("##foldlane", lane_.folded ? ImGuiDir_Up : ImGuiDir_Down)) {
    lane_.folded = !lane_.folded;
    foldedByHand_ = lane_.folded;
    // What is folded away is not selected, so Delete cannot take it unseen.
    if (lane_.folded) selection_.clear();
  }
  ImGui::SetItemTooltip(lane_.folded ? "Show the controller lane"
                                     : "Fold the controller lane away");
  fold_ = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y,
           ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y};
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Controller");
  ImGui::SameLine();
  const auto choices = controllerChoices(clip);
  const ImGuiStyle& style = ImGui::GetStyle();
  ImGui::SetNextItemWidth(ImGui::CalcTextSize("cc11 expression").x +
                          ImGui::GetFrameHeight() + style.FramePadding.x * 2);
  std::size_t count = 0;
  for (const ControllerChoice& choice : choices)
    if (choice.controller == lane_.controller) count = choice.count;
  if (ImGui::BeginCombo("##controller", controllerLabel(lane_.controller).c_str())) {
    // Each controller, with how many messages the clip holds of it.
    for (const ControllerChoice& choice : choices) {
      const std::string label =
          choice.count == 0 ? choice.label
                            : choice.label + " (" + std::to_string(choice.count) + ')';
      if (ImGui::Selectable(label.c_str(), choice.controller == lane_.controller))
        choose(choice.controller);
    }
    ImGui::EndCombo();
  }
  chooser_ = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y,
              ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y};
  ImGui::SameLine();
  const std::string held = count == 0   ? std::string("no messages")
                           : count == 1 ? std::string("1 message")
                                        : std::to_string(count) + " messages";
  ImGui::TextDisabled("%s", held.c_str());
}

bool ControllerLaneView::pointer(RollView& roll, const TrackView& track,
                                 const ClipView& clip, const Grid& grid) {
  const ImGuiIO& io = ImGui::GetIO();
  const float x = io.MousePos.x;
  const float y = io.MousePos.y;
  const Area& strip = lane_.frame.strip;
  ImGui::SetCursorScreenPos(topLeft(strip));
  ImGui::InvisibleButton("##lane",
                         ImVec2(std::max(strip.width, 1.0f),
                                std::max(strip.height, 1.0f)),
                         ImGuiButtonFlags_MouseButtonLeft |
                             ImGuiButtonFlags_MouseButtonRight);
  bool began = false;
  // A drag starts only when its line could be sent.
  if (ImGui::IsItemActivated() && !console_.busy()) {
    began = true;
    if (GImGui->ActiveIdMouseButton == ImGuiMouseButton_Right)
      erase_.press(roll, lane_, track.id, clip, x, y);
    else
      drag_.press(roll, lane_, track.id, clip, selection_, x, y, io.KeyCtrl, grid,
                  ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left));
  }
  if (ImGui::IsItemActive() && dragging()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      drag_.cancel();
      erase_.cancel();
    } else {
      drag_.move(roll, lane_, x, y);
      erase_.move(roll, lane_, x, y);
    }
  }
  // Let go, a drag keeps its preview while its line is pending; one not sent,
  // as while another line runs, ends at once.
  if (ImGui::IsItemDeactivated()) {
    if (const auto line = drag_.release(selection_); line && !send(*line)) drag_.settle();
    if (const auto line = erase_.release(); line && !send(*line)) erase_.settle();
  }
  if (!ImGui::IsItemHovered()) return began;
  ImGui::SetItemTooltip("%s", isPedal(lane_.controller)
                                  ? "Drag to draw a press; drag a block or its edges "
                                    "to move it; right-click to remove it"
                                  : "Double-click to add a value; drag one to move "
                                    "it; right-click to remove it");
  // The wheel over the strip moves time alone: with Shift, or sideways, it
  // scrolls; with Ctrl it zooms around the pointer.
  const float step = ImGui::GetTextLineHeight() * kWheelLines;
  if (io.MouseWheel != 0 && io.KeyCtrl)
    zoomAt(roll.timeline, x, std::pow(kWheelZoom, io.MouseWheel));
  else if (io.MouseWheel != 0 && io.KeyShift)
    scrollBy(roll.timeline, -io.MouseWheel * step);
  if (io.MouseWheelH != 0) scrollBy(roll.timeline, -io.MouseWheelH * step);
  return began;
}

void ControllerLaneView::drawStrip(const RollView& roll, const ClipView& clip,
                                   std::optional<double> playhead, const Bars& bars) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const Area& strip = lane_.frame.strip;
  if (strip.width <= 0 || strip.height <= 0) return;
  const Timeline& timeline = roll.timeline;
  const float right = strip.x + strip.width;
  const float bottom = strip.y + strip.height;
  draw->PushClipRect(topLeft(strip), bottomRight(strip), true);
  draw->AddRectFilled(topLeft(strip), bottomRight(strip),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  // A line per bar and a fainter one per beat of the bar's own while they fit,
  // as on the grid, on the song's bars.
  const ImU32 line = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_Separator, 0.35f);
  for (const GridLine& at : gridLines(bars, timeline.scroll, timeline.beat(right),
                                      kStripBeatPixels / timeline.pixelsPerBeat)) {
    const float x = timeline.x(at.beat);
    draw->AddLine({x, strip.y}, {x, bottom},
                  at.kind == GridLine::Kind::Bar ? line : faint);
  }
  // A value's middle: the pitch bend's centre, or half way.
  if (!isPedal(lane_.controller)) {
    const float middle =
        lane_.y((leastControllerValue(lane_.controller) +
                 mostControllerValue(lane_.controller) + 1) / 2.0);
    draw->AddLine({strip.x, middle}, {right, middle}, faint);
  }
  // Shade the time the clip's window does not play, darker before its content.
  const float windowLeft = timeline.x(clip.start);
  const float windowRight = timeline.x(clip.start + clip.length);
  const float contentLeft = timeline.x(contentOrigin(clip));
  draw->AddRectFilled({strip.x, strip.y}, {std::max(strip.x, windowLeft), bottom},
                      kOutsideColour);
  draw->AddRectFilled({strip.x, strip.y}, {std::max(strip.x, contentLeft), bottom},
                      kBeforeContentColour);
  draw->AddRectFilled({std::min(right, windowRight), strip.y}, {right, bottom},
                      kOutsideColour);

  // What the strip shows: the items, those a drag takes where it would leave
  // them, and an item drawn or added; those the right button has taken are
  // outlined while it is held and gone once it is let go.
  const auto items = controllerItems(clip, lane_.controller);
  const bool previewing = drag_.dragging() || drag_.pending();
  const ControllerDrag::Kind kind =
      previewing ? drag_.kind() : ControllerDrag::Kind::None;
  const auto box = [&](const Area& area, ImU32 colour, bool filled) {
    if (filled) draw->AddRectFilled(topLeft(area), bottomRight(area), colour);
    draw->AddRect(topLeft(area), bottomRight(area), filled ? kEdgeColour : colour);
  };
  std::vector<Shown> shown;
  for (const ControllerItem& item : items) {
    if (erase_.takes(item)) {
      if (erase_.active()) box(itemArea(roll, lane_, item), kErasedColour, false);
      continue;
    }
    Shown each{item, selection_.holds(clip, item)};
    if (kind != ControllerDrag::Kind::None && drag_.takes(item)) {
      // An outline where it is while it is dragged.
      if (!drag_.pending()) box(itemArea(roll, lane_, item), kSelectedColour, false);
      ControllerItem& moved = each.item;
      if (kind == ControllerDrag::Kind::Move) {
        moved.from += drag_.beats();
        moved.to += drag_.beats();
        if (!moved.block) moved.value += drag_.values();
      } else if (kind == ControllerDrag::Kind::Start) {
        moved.from = drag_.beat();
      } else {
        moved.to = drag_.beat();
      }
      each.selected = true;
    }
    shown.push_back(each);
  }
  if (kind == ControllerDrag::Kind::Add || kind == ControllerDrag::Kind::Draw) {
    ControllerItem added;
    added.from = drag_.beat();
    added.to = kind == ControllerDrag::Kind::Draw ? drag_.end() : drag_.beat();
    added.value = kind == ControllerDrag::Kind::Draw ? kPressValue : drag_.value();
    added.block = kind == ControllerDrag::Kind::Draw;
    added.heard = true;
    shown.push_back({added, true});
  }
  const auto colourOf = [](const Shown& each) {
    return each.selected     ? kSelectedColour
           : each.item.heard ? kItemColour
                             : kUnheardColour;
  };
  // Values: each held until the next on its channel, the last to the strip's
  // end, then a point on each.
  if (!isPedal(lane_.controller)) {
    std::map<int, std::vector<const ControllerItem*>> channels;
    for (const Shown& each : shown) channels[each.item.channel].push_back(&each.item);
    for (auto& [channel, points] : channels) {
      std::stable_sort(points.begin(), points.end(),
                       [](const ControllerItem* a, const ControllerItem* b) {
                         return a->from < b->from;
                       });
      for (std::size_t i = 0; i < points.size(); ++i) {
        const float from = timeline.x(points[i]->from);
        const float to = i + 1 < points.size() ? timeline.x(points[i + 1]->from) : right;
        const float at = lane_.y(points[i]->value);
        draw->AddLine({from, at}, {to, at}, kLineColour, 2.0f);
        if (i + 1 < points.size())
          draw->AddLine({to, at}, {to, lane_.y(points[i + 1]->value)}, kLineColour);
      }
    }
  }
  for (const Shown& each : shown)
    box(itemArea(roll, lane_, each.item), colourOf(each), true);
  // A value carried by a drag shows what it is.
  if (kind == ControllerDrag::Kind::Add ||
      (kind == ControllerDrag::Kind::Move && !isPedal(lane_.controller))) {
    for (const Shown& each : shown) {
      if (!each.selected || each.item.block) continue;
      const Area at = itemArea(roll, lane_, each.item);
      const std::string value = std::to_string(each.item.value);
      draw->AddText({at.x + at.width + 2, at.y - ImGui::GetFontSize() / 2},
                    ImGui::GetColorU32(ImGuiCol_Text), value.c_str());
    }
  }
  if (playhead) {
    const float x = timeline.x(*playhead);
    draw->AddLine({x, strip.y}, {x, bottom}, kPlayheadColour, 2.0f);
  }
  draw->PopClipRect();
}

void ControllerLaneView::drawScale() {
  const Area& scale = lane_.frame.scale;
  if (scale.width <= 0 || scale.height <= 0) return;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(topLeft(scale), bottomRight(scale),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  // The values at the strip's top and foot: on and off for the pedal.
  const bool pedal = isPedal(lane_.controller);
  const std::string most =
      pedal ? "on" : std::to_string(mostControllerValue(lane_.controller));
  const std::string least =
      pedal ? "off" : std::to_string(leastControllerValue(lane_.controller));
  const ImU32 colour = ImGui::GetColorU32(ImGuiCol_TextDisabled);
  text(scale, most, colour, 0.0f);
  text(scale, least, colour, 1.0f);
}

} // namespace daw_gui
