#include "Window.h"

#include <cfloat>

#include "Layout.h"
#include "imgui.h"
#include "imgui_stdlib.h"

namespace daw_gui {

namespace {

// Each area of the frame is a toolkit window with no title, border or handle
// of its own, placed where the layout puts it.
constexpr ImGuiWindowFlags kAreaFlags = ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

// The colour of a failed command's reply.
constexpr ImVec4 kErrorColour{1.0f, 0.45f, 0.4f, 1.0f};

template <class Contents>
void area(const char* name, const Area& where, Contents contents) {
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x + where.x, viewport->WorkPos.y + where.y));
  ImGui::SetNextWindowSize(ImVec2(where.width, where.height));
  if (ImGui::Begin(name, nullptr, kAreaFlags)) contents();
  ImGui::End();
}

} // namespace

void Window::draw() {
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const Layout layout = layoutFrame(viewport->WorkSize.x, viewport->WorkSize.y,
                                    ImGui::GetFrameHeight());
  // Only the console is filled in so far; the other areas hold their place.
  area("##transport", layout.transport, [] { ImGui::TextDisabled("Transport"); });
  area("##arrangement", layout.middle, [] { ImGui::TextDisabled("Arrangement"); });
  area("##bottom", layout.bottom, [this] { drawBottomPane(); });
  area("##status", layout.status, [] { ImGui::TextDisabled("Ready"); });
  firstFrame_ = false;
}

void Window::drawBottomPane() {
  if (!ImGui::BeginTabBar("##panes")) return;
  if (ImGui::BeginTabItem("Piano roll")) {
    ImGui::TextDisabled("Piano roll");
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Mixer")) {
    ImGui::TextDisabled("Mixer");
    ImGui::EndTabItem();
  }
  // The console is the pane the window opens on.
  const ImGuiTabItemFlags opening = firstFrame_ ? ImGuiTabItemFlags_SetSelected : 0;
  if (ImGui::BeginTabItem("Console", nullptr, opening)) {
    drawConsole();
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
}

void Window::drawConsole() {
  // The lines sent and their replies, above a one-line prompt.
  const float promptHeight =
      ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y;
  if (ImGui::BeginChild("##log", ImVec2(0, -promptHeight))) {
    for (const ConsoleEntry& entry : console_.entries()) {
      ImGui::TextUnformatted(("daw> " + entry.line).c_str());
      if (entry.reply.empty()) continue;
      if (entry.failed) ImGui::PushStyleColor(ImGuiCol_Text, kErrorColour);
      ImGui::TextUnformatted(entry.reply.data(), entry.reply.data() + entry.reply.size());
      if (entry.failed) ImGui::PopStyleColor();
    }
    // A new line scrolls the log to its end.
    if (linesShown_ != console_.entries().size()) {
      ImGui::SetScrollHereY(1.0f);
      linesShown_ = console_.entries().size();
    }
  }
  ImGui::EndChild();

  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("daw>");
  ImGui::SameLine();
  ImGui::SetNextItemWidth(-FLT_MIN);
  if (focusPrompt_) {
    ImGui::SetKeyboardFocusHere();
    focusPrompt_ = false;
  }
  if (ImGui::InputText("##prompt", &prompt_, ImGuiInputTextFlags_EnterReturnsTrue)) {
    console_.send(prompt_);
    prompt_.clear();
    // Enter lets go of the prompt; take it back for the next line.
    focusPrompt_ = true;
  }
}

} // namespace daw_gui
