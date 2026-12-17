#include "NumberField.h"

#include <utility>

#include "Numbers.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"

namespace daw_gui {

bool pointerDragged() {
  return ImGui::IsMouseDragging(ImGuiMouseButton_Left,
                                ImGui::GetIO().MouseDoubleClickMaxDist);
}

int sliderFlags(bool dragged) {
  const int flags = ImGuiSliderFlags_NoInput | ImGuiSliderFlags_NoRoundToFormat;
  return dragged ? flags : flags | ImGuiSliderFlags_ReadOnly;
}

void NumberField::begin() {
  inView_ = false;
  if (!open_ || !open_->box || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) return;
  const ImVec2 at = ImGui::GetMousePos();
  const Area& box = *open_->box;
  if (at.x >= box.x && at.x < box.x + box.width && at.y >= box.y &&
      at.y < box.y + box.height)
    return;
  finish();
}

void NumberField::end() {
  if (!inView_) open_.reset();
}

void NumberField::open(unsigned control, const std::string& text, TypedLine line) {
  open_ = Open{control, text, std::move(line)};
  inView_ = true;
}

void NumberField::draw(const Area& at) {
  if (!open_) return;
  ImGui::SetCursorScreenPos({at.x, at.y});
  ImGui::SetNextItemWidth(at.width);
  if (!open_->box) ImGui::SetKeyboardFocusHere();
  // Escape drops the typing; it is seen before the field takes it.
  const ImGuiID id = ImGui::GetID("##typing");
  const bool cancelled =
      ImGui::GetActiveID() == id && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  // Every character is kept: one dropped, such as the comma of "0,5", would send
  // another number than the one typed.
  const bool entered = ImGui::InputText(
      "##typing", &open_->text,
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  // The value it opened with, typed again, is sent: the project may hold one that
  // only reads so, or a lane's.
  if (ImGui::IsItemEdited()) open_->edited = true;
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  open_->box = Area{min.x, min.y, max.x - min.x, max.y - min.y};
  if (ImGui::IsItemVisible()) inView_ = true;
  if (cancelled) open_.reset();
  else if (entered || ImGui::IsItemDeactivated()) finish();
}

void NumberField::finish() {
  const Open done = std::move(*open_);
  open_.reset();
  // Nothing typed sends nothing, nor does anything while a line runs, as the rest
  // of the window.
  const std::string typed = trimmed(done.text);
  if (!done.edited || typed.empty() || console_.busy()) return;
  const std::string word = done.line.word ? done.line.word(typed) : typed;
  console_.send(done.line.command + word);
  // Only a number is shown in its place: a slider's text is the toolkit's format.
  if (const auto number = numberIn(word))
    sent_ = Sent{done.line.command, word, *number};
}

} // namespace daw_gui
