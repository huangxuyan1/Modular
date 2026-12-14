#include <algorithm>
#include <string>

#include "LanesView.h"
#include "TempoEdits.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_internal.h"

// The tempo lane under the signature lane, while the song has one: its name
// and the span of tempos its height shows, beside it; its line and points,
// drawn and dragged as any lane's (LanesView.h), dimmed while a typed tempo
// overrides it, when its name says so and its Re-enable plays it again. Each
// gesture on it ends in one line on `tempo` (TempoEdits.h has the lane's
// geometry; Window.cpp the pointer and the tempo's menu).
namespace daw_gui {

namespace {

using modular::daw::ViewData;

// The word that marks the lane overridden, as a lane's header has it.
constexpr ImU32 kOverriddenColour = IM_COL32(245, 175, 70, 255);

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text in a box, `lineOffset` below its top, from its left or, with `right`,
// against its right edge; cut at its edges. It goes to the toolkit's text log
// like any other text.
void label(const Area& box, const std::string& text, ImU32 colour, float lineOffset,
           bool right = false) {
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const ImVec2 max = bottomRight(box);
  ImVec2 min{box.x + padding.x, box.y + padding.y + lineOffset};
  if (right)
    min.x = std::max(min.x, max.x - padding.x - ImGui::CalcTextSize(text.c_str()).x);
  if (max.x <= min.x || max.y <= min.y) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(min, max, text.data(), text.data() + text.size(), nullptr);
  ImGui::PopStyleColor();
}

} // namespace

void Window::drawTempoButton(const ViewData& view) {
  const auto& lane = view.transport.tempoLane;
  const Area& name = arrangement_.frame.tempoName;
  if (!lane || !lane->overridden) return;
  // Along the foot of the lane's name, as a lane's header has it.
  const float line = ImGui::GetFrameHeight();
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const Area box{name.x + padding.x, name.y + name.height - line - padding.y,
                 ImGui::CalcTextSize("Re-enable").x + 2 * padding.x, line};
  if (box.y < name.y || box.x + box.width > name.x + name.width) return;
  ImGui::PushID("##tempo lane");
  ImGui::SetCursorScreenPos(topLeft(box));
  ImGui::BeginDisabled(console_.busy());
  if (ImGui::Button("Re-enable")) send(laneEnableLine(tempoLaneKey()));
  ImGui::EndDisabled();
  ImGui::SetItemTooltip("Play the tempo lane again: a typed tempo overrides it");
  ImGui::PopID();
}

void Window::drawTempoLane(const ViewData& view) {
  const auto shown = shownTempoLane(arrangement_, view);
  if (!shown) return;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const Area& name = arrangement_.frame.tempoName;
  const Area& lane = arrangement_.frame.tempoLane;
  const bool overridden = shown->lane.overridden;
  draw->AddRectFilled(topLeft(name), bottomRight(name),
                      ImGui::GetColorU32(ImGuiCol_FrameBg, 0.6f));
  const float foot = lane.y + lane.height;
  draw->AddLine({name.x, foot}, {lane.x + lane.width, foot},
                ImGui::GetColorU32(ImGuiCol_Separator));
  label(name, "Tempo",
        ImGui::GetColorU32(overridden ? ImGuiCol_TextDisabled : ImGuiCol_Text), 0);
  if (overridden)
    label(name, "overridden", kOverriddenColour, ImGui::GetTextLineHeightWithSpacing());
  // The tempos at its top and at its foot, in beats per minute.
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_TextDisabled);
  const float lastLine =
      name.height - ImGui::GetFontSize() - 2 * ImGui::GetStyle().FramePadding.y;
  label(name, numberText(shown->scale.top) + " bpm", faint, 0, true);
  label(name, numberText(shown->scale.bottom) + " bpm", faint, lastLine, true);
  draw->PushClipRect(topLeft(lane), bottomRight(lane), true);
  drawLaneLine(draw, *shown, lanes_.selection(), lanes_.drag(), overridden);
  draw->PopClipRect();
}

} // namespace daw_gui
