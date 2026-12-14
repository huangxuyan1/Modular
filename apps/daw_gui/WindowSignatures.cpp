#include <algorithm>
#include <optional>
#include <string>

#include "SignatureLane.h"
#include "Signatures.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"

// The signature lane under the ruler: each time signature change drawn at its
// bar line, a change dragged to another bar, the lane's menu and a signature
// typed at a bar. Each ends in one `signature` line, as every gesture does
// (SignatureLane.h has the lines and the geometry; Window.cpp the rest of the
// arrangement).
namespace daw_gui {

namespace {

using modular::daw::SignatureView;
using modular::daw::ViewData;

// A change's line and text, one being dragged and where it would land.
constexpr ImU32 kSignatureColour = IM_COL32(200, 200, 215, 255);
constexpr ImU32 kSignatureDragColour = IM_COL32(110, 160, 225, 255);
// The field a signature is typed in is this many lines of text wide.
constexpr float kSignatureFieldLines = 4.0f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text inside a rectangle and cut at its edges, in the given colour; it goes to
// the toolkit's text log like any other text.
void text(const Area& box, const std::string& words, ImU32 colour) {
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const ImVec2 min{box.x + padding.x, box.y + (box.height - ImGui::GetFontSize()) / 2};
  const ImVec2 max = bottomRight(box);
  if (max.x <= min.x || max.y <= min.y) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(min, max, words.data(), words.data() + words.size(), nullptr);
  ImGui::PopStyleColor();
}

// A change at the beat: its line across the lane and its signature after it.
void drawChange(ImDrawList* draw, const ArrangementView& view, double beat,
                const std::string& signature, ImU32 colour, bool whole) {
  const Area& lane = view.frame.signatureLane;
  const float x = view.timeline.x(beat);
  draw->AddLine({x, lane.y}, {x, lane.y + lane.height}, colour, whole ? 2.0f : 1.0f);
  if (whole)
    text({x, lane.y, lane.height * kMarkerReach, lane.height}, signature, colour);
}

// A signature typed: digits and the slash between them.
int signatureCharacters(ImGuiInputTextCallbackData* data) {
  const ImWchar c = data->EventChar;
  return (c >= '0' && c <= '9') || c == '/' ? 0 : 1;
}

} // namespace

void Window::drawSignatureLane(const ViewData& view) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ArrangementFrame& frame = arrangement_.frame;
  const Area& lane = frame.signatureLane;
  draw->AddRectFilled(topLeft(frame.signatureName), bottomRight(frame.signatureName),
                      ImGui::GetColorU32(ImGuiCol_FrameBg, 0.6f));
  draw->AddLine({frame.signatureName.x, lane.y + lane.height},
                {lane.x + lane.width, lane.y + lane.height},
                ImGui::GetColorU32(ImGuiCol_Separator));
  text(frame.signatureName, "Signature", ImGui::GetColorU32(ImGuiCol_TextDisabled));
  if (view.transport.signatures.empty()) return;
  const Bars bars = barsOf(view);
  const auto& changes = bars.changes();
  draw->PushClipRect(topLeft(lane), bottomRight(lane), true);
  // A change dragged is drawn as a line where it is and whole where it would
  // land; let go, while its line is pending, whole where it went.
  const bool moving =
      signatureDrag_.dragging() && signatureDrag_.change() < changes.size();
  for (std::size_t i = 0; i < changes.size(); ++i) {
    if (moving && i == signatureDrag_.change()) {
      if (!signatureDrag_.pending())
        drawChange(draw, arrangement_, changes[i].beat, {}, kSignatureColour, false);
      continue;
    }
    drawChange(draw, arrangement_, changes[i].beat, signatureText(changes[i]),
               kSignatureColour, true);
  }
  if (moving)
    drawChange(draw, arrangement_, signatureDrag_.to(),
               signatureText(changes[signatureDrag_.change()]),
               signatureDrag_.pending() ? kSignatureColour : kSignatureDragColour, true);
  draw->PopClipRect();
}

void Window::drawSignatureMenu() {
  if (!ImGui::BeginPopup("##signature menu")) return;
  const bool idle = !console_.busy();
  const LaneTarget target = signatureTarget_;
  ImGui::TextDisabled("Bar %lld", target.bar);
  ImGui::Separator();
  // Each signature sets the bar's, or changes the one there; the one in force
  // there is ticked and sends nothing, as the field sends nothing unchanged.
  for (const std::string& choice : signatureChoices()) {
    const bool current = choice == target.signature;
    if (ImGui::MenuItem(choice.c_str(), nullptr, current, idle) && !current)
      send(signatureSetLine(target.bar, choice));
  }
  if (ImGui::MenuItem("Other...", nullptr, false, idle)) startSignatureForm(target);
  ImGui::Separator();
  // The first change can be changed but not removed.
  const bool removable = target.change && *target.change > 0;
  if (ImGui::MenuItem("Remove", nullptr, false, idle && removable))
    send(signatureRemoveLine(target.bar));
  ImGui::EndPopup();
}

void Window::startSignatureForm(const LaneTarget& target) {
  signatureForm_ = SignatureForm{target.bar, target.signature, target.signature};
}

void Window::drawSignatureForm(const ViewData& view) {
  if (!signatureForm_) return;
  // In the lane, at the bar's line.
  const Area& lane = arrangement_.frame.signatureLane;
  const float x = arrangement_.timeline.x(barsOf(view).start(signatureForm_->bar));
  ImGui::SetCursorScreenPos(
      {std::clamp(x, lane.x, std::max(lane.x, lane.x + lane.width - 1)), lane.y});
  ImGui::SetNextItemWidth(ImGui::GetFontSize() * kSignatureFieldLines);
  if (signatureForm_->focus) {
    ImGui::SetKeyboardFocusHere();
    signatureForm_->focus = false;
  }
  // Escape drops the typing; it is seen before the field takes it.
  const ImGuiID id = ImGui::GetID("##signature");
  const bool cancelled =
      ImGui::GetActiveID() == id && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  const bool entered = ImGui::InputText(
      "##signature", &signatureForm_->text,
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
          ImGuiInputTextFlags_CallbackCharFilter,
      signatureCharacters);
  if (!cancelled && !entered && !ImGui::IsItemDeactivated()) return;
  const SignatureForm done = *signatureForm_;
  signatureForm_.reset();
  // Nothing typed sends nothing; a signature the session refuses is its error.
  if (cancelled || done.text == done.was || done.text.empty()) return;
  send(signatureSetLine(done.bar, done.text));
}

} // namespace daw_gui
