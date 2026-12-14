#include <optional>
#include <string>

#include "ClipEdits.h"
#include "Gestures.h"
#include "Window.h"
#include "imgui.h"

// The window's clip edits and undo: the Edit menu, the Undo and Redo buttons,
// their keys and the clip menu's split and copy. Each sends its one line, as
// every gesture does (Window.cpp has the rest of the drawing code, and
// Delete's keys).
namespace daw_gui {

namespace {

using modular::daw::ClipView;
using modular::daw::ViewData;

// The split of the clip at the playhead, when the playhead is inside it.
std::optional<std::string> playheadSplit(const ViewData& view, modular::NodeId track,
                                         modular::NodeId clip) {
  const ClipView* found = findClip(view, track, clip);
  if (!found || !view.transport.position) return std::nullopt;
  return splitLine(track, *found, *view.transport.position, barsOf(view));
}

} // namespace

bool Window::typing() const {
  // In the tempo, a name, a form or a console line already begun. An empty
  // prompt, which has the keyboard until a click elsewhere, does not count.
  return ImGui::GetIO().WantTextInput && !(promptActive_ && prompt_.empty());
}

bool Window::pressed() const {
  if (lanes_.pressed()) return true;
  return drag_.pressed() || edit_.pressed() || ruler_.pressed() || box_.pressed() ||
         piano_.dragging() || signatureDrag_.pressed();
}

void Window::editKeys() {
  // Like Space: not while typing, so a field keeps its own Ctrl+Z, nor during
  // a drag or with a form open. As the buttons, they send nothing when there
  // is nothing to undo or redo.
  if (typing() || pressed() || form_) return;
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z) && console_.canUndo())
    send("undo");
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y) && console_.canRedo())
    send("redo");
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_E))
    splitAtPlayhead(selection_.current());
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D))
    duplicate(selection_.current());
}

void Window::splitAtPlayhead(Selection target) {
  const auto line = playheadSplit(console_.view(), target.track, target.clip);
  if (line) send(*line);
}

void Window::duplicate(Selection target) {
  if (const ClipView* found = findClip(console_.view(), target.track, target.clip))
    send(duplicateLine(target.track, *found, barsOf(console_.view())));
}

void Window::drawEditMenu() {
  if (ImGui::Button("Edit")) ImGui::OpenPopup("##edit");
  if (!ImGui::BeginPopup("##edit")) return;
  const ViewData& view = console_.view();
  const bool idle = !console_.busy();
  if (ImGui::MenuItem("Undo", "Ctrl+Z", false, idle && console_.canUndo())) send("undo");
  if (ImGui::MenuItem("Redo", "Ctrl+Y", false, idle && console_.canRedo())) send("redo");
  ImGui::Separator();
  const Selection& current = selection_.current();
  const bool split = playheadSplit(view, current.track, current.clip).has_value();
  if (ImGui::MenuItem("Split at playhead", "Ctrl+E", false, idle && split))
    splitAtPlayhead(current);
  const bool clip = findClip(view, current.track, current.clip) != nullptr;
  if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, idle && clip)) duplicate(current);
  // As the key: the selected notes while the piano roll shows, else the clips
  // or the track; greyed while nothing is selected.
  if (ImGui::MenuItem("Delete", "Delete", false, idle && canDelete())) deleteSelected();
  ImGui::EndPopup();
}

void Window::drawUndoRedo() {
  const bool idle = !console_.busy();
  ImGui::BeginDisabled(!idle || !console_.canUndo());
  if (ImGui::Button("Undo")) send("undo");
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || !console_.canRedo());
  if (ImGui::Button("Redo")) send("redo");
  ImGui::EndDisabled();
}

void Window::drawClipEditItems() {
  const ViewData& view = console_.view();
  const bool idle = !console_.busy();
  const Selection target = menuTarget_;
  const ClipView* clip = findClip(view, target.track, target.clip);
  const auto atPlayhead = playheadSplit(view, target.track, target.clip);
  if (ImGui::MenuItem("Split at playhead", "Ctrl+E", false, idle && atPlayhead))
    send(*atPlayhead);
  // At the grid line nearest where the menu was opened.
  const Bars bars = barsOf(view);
  const Grid grid = gridOf(arrangement_.timeline, bars);
  const auto here =
      clip ? splitLine(target.track, *clip, grid.nearest(menuBeat_), bars) : std::nullopt;
  if (ImGui::MenuItem("Split here", nullptr, false, idle && here)) send(*here);
  if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, idle && clip))
    send(duplicateLine(target.track, *clip, bars));
}

} // namespace daw_gui
