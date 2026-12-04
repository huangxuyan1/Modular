#include "Window.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include "Layout.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"

namespace daw_gui {

namespace {

using modular::daw::ClipView;
using modular::daw::ProblemView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// Each area of the frame is a toolkit window with no title, border or handle
// of its own, placed where the layout puts it.
constexpr ImGuiWindowFlags kAreaFlags = ImGuiWindowFlags_NoDecoration |
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
    ImGuiWindowFlags_NoBringToFrontOnFocus;

// The unsaved-changes question's title.
constexpr char kQuestion[] = "Unsaved changes";

// Colours: a failed command's reply, a clip, a selected clip and the playhead.
constexpr ImVec4 kErrorColour{1.0f, 0.45f, 0.4f, 1.0f};
constexpr ImU32 kClipColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedClipColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kClipEdgeColour = IM_COL32(20, 30, 45, 255);
constexpr ImU32 kPlayheadColour = IM_COL32(240, 90, 80, 255);

// Bar numbers on the ruler stand at least this many lines of text apart.
constexpr float kBarLabelLines = 2.5f;
// Beats get their own faint lines from this many pixels per beat.
constexpr float kBeatLinePixels = 16.0f;
// The wheel scrolls this many lines of text a notch, and zooms by this factor.
constexpr float kWheelLines = 3.0f;
constexpr float kWheelZoom = 1.25f;

template <class Contents>
void area(const char* name, const Area& where, Contents contents,
          ImGuiWindowFlags flags = 0) {
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(
      ImVec2(viewport->WorkPos.x + where.x, viewport->WorkPos.y + where.y));
  ImGui::SetNextWindowSize(ImVec2(where.width, where.height));
  if (ImGui::Begin(name, nullptr, kAreaFlags | flags)) contents();
  ImGui::End();
}

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text drawn inside a rectangle and cut at its edges, in the given colour. It
// goes to the toolkit's text log like any other text.
void label(const Area& box, const std::string& text, ImU32 colour, float lineOffset = 0) {
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const ImVec2 min{box.x + padding.x, box.y + padding.y + lineOffset};
  const ImVec2 max = bottomRight(box);
  if (max.x <= min.x || max.y <= min.y) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(min, max, text.data(), text.data() + text.size(), nullptr);
  ImGui::PopStyleColor();
}

// "#7 supernode Bass": a node the DAW does not recognize, as its row shows it.
std::string otherText(const modular::daw::OtherView& other) {
  std::string text = "other " + modular::daw::idText(other.id);
  if (!other.kind.empty()) text += ' ' + other.kind;
  if (!other.name.empty()) text += ' ' + other.name;
  return text;
}

std::string counted(std::size_t count, const char* one, const char* many) {
  return std::to_string(count) + ' ' + (count == 1 ? one : many);
}

void drawRuler(ImDrawList* draw, const ArrangementView& view) {
  const ArrangementFrame& frame = view.frame;
  const Timeline& timeline = view.timeline;
  draw->AddRectFilled(topLeft(frame.ruler), bottomRight(frame.ruler),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  // Every bar a line; a number on every bar, or every second or fourth one
  // when they would crowd.
  const double barWidth = kBeatsPerBar * timeline.pixelsPerBeat;
  int every = 1;
  while (barWidth * every < ImGui::GetFontSize() * kBarLabelLines) every *= 2;
  const double right = frame.lanes.x + frame.lanes.width;
  const ImU32 line = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_Separator, 0.35f);
  const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
  const auto first = static_cast<long long>(std::floor(timeline.scroll / kBeatsPerBar));
  for (long long bar = first;; ++bar) {
    const float x = timeline.x(static_cast<double>(bar) * kBeatsPerBar);
    if (x >= right) break;
    if (timeline.pixelsPerBeat >= kBeatLinePixels) {
      for (int beat = 1; beat < static_cast<int>(kBeatsPerBar); ++beat) {
        const float at = x + static_cast<float>(beat) * timeline.pixelsPerBeat;
        if (at >= frame.lanes.x && at < right)
          draw->AddLine({at, frame.lanes.y}, {at, frame.lanes.y + frame.lanes.height},
                        faint);
      }
    }
    if (x < frame.lanes.x || bar % every != 0) continue;
    draw->AddLine({x, frame.ruler.y}, {x, frame.lanes.y + frame.lanes.height}, line);
    label({x, frame.ruler.y, static_cast<float>(barWidth * every), frame.ruler.height},
          std::to_string(bar + 1), text);
  }
}

void drawTrack(ImDrawList* draw, const ArrangementView& view, std::size_t row,
               const TrackView& track, modular::NodeId selected) {
  const ArrangementFrame& frame = view.frame;
  const Area strip = rowArea(view, row);
  const Area header{frame.headers.x, strip.y, frame.headers.width, strip.height};
  draw->AddRectFilled(topLeft(header), bottomRight(header),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  draw->AddLine({header.x, header.y + header.height},
                {strip.x + strip.width, header.y + header.height},
                ImGui::GetColorU32(ImGuiCol_Separator));
  label(header, track.name, ImGui::GetColorU32(ImGuiCol_Text));
  label(header, track.instrument, ImGui::GetColorU32(ImGuiCol_TextDisabled),
        ImGui::GetTextLineHeightWithSpacing());

  // Clips inside the lanes only, later ones on top.
  draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
  const float inset = ImGui::GetStyle().FramePadding.y / 2;
  for (const ClipView& clip : track.clips) {
    Area box = clipArea(view, row, clip);
    box.y += inset;
    box.height -= 2 * inset;
    draw->AddRectFilled(topLeft(box), bottomRight(box),
                        clip.id == selected ? kSelectedClipColour : kClipColour);
    draw->AddRect(topLeft(box), bottomRight(box), kClipEdgeColour);
    const float left = std::max(box.x, frame.lanes.x);
    label({left, box.y, box.x + box.width - left, box.height}, clip.name,
          ImGui::GetColorU32(ImGuiCol_Text));
  }
  draw->PopClipRect();
}

} // namespace

Window::Window(Console& console, FileChoosers choosers)
    : console_(console), files_(console, std::move(choosers)) {}

void Window::draw() {
  console_.update();
  files_.update();
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const Layout layout = layoutFrame(viewport->WorkSize.x, viewport->WorkSize.y,
                                    ImGui::GetFrameHeight());
  keys();
  area("##transport", layout.transport, [this] { drawTransport(); });
  area("##arrangement", layout.middle, [this] { drawArrangement(); },
       ImGuiWindowFlags_NoScrollWithMouse);
  area("##bottom", layout.bottom, [this] { drawBottomPane(); });
  area("##status", layout.status, [this] { drawStatus(); });
  drawQuestion();
  firstFrame_ = false;
}

void Window::close() { files_.request(FileAction::Close); }

bool Window::live() const {
  return console_.busy() || console_.view().transport.playing;
}

std::string Window::title() const {
  return windowTitle(console_.file(), console_.unsaved());
}

void Window::send(const std::string& line) {
  if (!console_.busy()) console_.send(line);
}

void Window::playOrStop() { send(console_.view().transport.playing ? "stop" : "play"); }

void Window::keys() {
  if (files_.asking()) return;
  // Ctrl+N, Ctrl+O and Ctrl+S work wherever the keyboard is, as no text field
  // takes them.
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, ImGuiInputFlags_RouteGlobal))
    files_.request(FileAction::New);
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, ImGuiInputFlags_RouteGlobal))
    files_.request(FileAction::Open);
  if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, ImGuiInputFlags_RouteGlobal))
    files_.request(FileAction::Save);
  // Space plays and stops unless it is being typed: in the tempo, or in a
  // console line already begun. An empty prompt does not take it.
  const bool typing = ImGui::GetIO().WantTextInput && !(promptActive_ && prompt_.empty());
  if (!typing && ImGui::IsKeyPressed(ImGuiKey_Space, false)) playOrStop();
}

void Window::drawTransport() {
  const ViewData& view = console_.view();
  const bool idle = !console_.busy();
  const bool playing = view.transport.playing;
  if (ImGui::Button("File")) ImGui::OpenPopup("##file");
  drawFileMenu();

  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || playing);
  if (ImGui::Button("Play")) send("play");
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || !playing);
  if (ImGui::Button("Stop")) send("stop");
  ImGui::EndDisabled();

  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  const std::string position =
      view.transport.position ? positionText(*view.transport.position) : "-";
  ImGui::Text("Bar %s", position.c_str());

  ImGui::SameLine();
  ImGui::TextUnformatted("Tempo");
  ImGui::SameLine();
  if (!typingTempo_) tempo_ = view.tempo.value_or(0.0);
  ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000.000").x +
                          ImGui::GetStyle().FramePadding.x * 2);
  ImGui::BeginDisabled(!idle || !view.tempo);
  ImGui::InputDouble("##tempo", &tempo_, 0.0, 0.0, "%g");
  typingTempo_ = ImGui::IsItemActive();
  // The tempo is sent once typed, when Enter or a click elsewhere ends it.
  if (ImGui::IsItemDeactivatedAfterEdit()) send("tempo " + numberText(tempo_));
  ImGui::EndDisabled();
}

void Window::drawFileMenu() {
  if (!ImGui::BeginPopup("##file")) return;
  const bool idle = !console_.busy();
  if (ImGui::MenuItem("New", "Ctrl+N", false, idle)) files_.request(FileAction::New);
  if (ImGui::MenuItem("Open...", "Ctrl+O", false, idle)) files_.request(FileAction::Open);
  if (ImGui::MenuItem("Save", "Ctrl+S", false, idle)) files_.request(FileAction::Save);
  if (ImGui::MenuItem("Save As...", nullptr, false, idle))
    files_.request(FileAction::SaveAs);
  ImGui::Separator();
  if (ImGui::MenuItem("Bounce...", nullptr, false, idle))
    files_.request(FileAction::Bounce);
  ImGui::Separator();
  if (ImGui::MenuItem("Exit", nullptr, false, idle)) files_.request(FileAction::Close);
  ImGui::EndPopup();
}

void Window::drawArrangement() {
  const ViewData& view = console_.view();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImVec2 size = ImGui::GetContentRegionAvail();
  place(arrangement_, {origin.x, origin.y, size.x, size.y}, ImGui::GetFrameHeight());
  const std::size_t rows = view.tracks.size() + view.others.size();
  // The project may have lost rows since the last frame.
  scrollRows(arrangement_, 0, rows);
  // A selected clip that is gone is no longer selected.
  bool found = false;
  for (const TrackView& track : view.tracks)
    for (const ClipView& clip : track.clips)
      found = found || (track.id == selection_.track && clip.id == selection_.clip);
  if (!found) selection_ = {};

  // One item over the whole arrangement takes the pointer.
  ImGui::InvisibleButton("##arrangement",
                         ImVec2(std::max(size.x, 1.0f), std::max(size.y, 1.0f)));
  pointer(view, rows);

  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ArrangementFrame& frame = arrangement_.frame;
  draw->PushClipRect(topLeft(frame.ruler), bottomRight(frame.lanes), true);
  drawRuler(draw, arrangement_);
  draw->PopClipRect();

  const Area rowsArea{frame.headers.x, frame.headers.y,
                      frame.headers.width + frame.lanes.width, frame.lanes.height};
  draw->PushClipRect(topLeft(rowsArea), bottomRight(rowsArea), true);
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const TrackView& track = view.tracks[row];
    drawTrack(draw, arrangement_, row, track,
              track.id == selection_.track ? selection_.clip : modular::kNoNode);
  }
  for (std::size_t i = 0; i < view.others.size(); ++i) {
    const Area strip = rowArea(arrangement_, view.tracks.size() + i);
    label({frame.headers.x, strip.y, rowsArea.width, strip.height},
          otherText(view.others[i]), ImGui::GetColorU32(ImGuiCol_TextDisabled));
  }
  draw->PopClipRect();

  if (view.transport.position) {
    const float x = arrangement_.timeline.x(*view.transport.position);
    if (x >= frame.lanes.x && x < frame.lanes.x + frame.lanes.width)
      draw->AddLine({x, frame.ruler.y}, {x, frame.lanes.y + frame.lanes.height},
                    kPlayheadColour, 2.0f);
  }
}

void Window::pointer(const ViewData& view, std::size_t rows) {
  const ImGuiIO& io = ImGui::GetIO();
  if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
    const Hit hit = hitTest(arrangement_, view, io.MousePos.x, io.MousePos.y);
    if (hit.kind == Hit::Kind::Ruler) {
      send(seekLine(hit.beat));
    } else if (hit.kind == Hit::Kind::Clip) {
      const TrackView& track = view.tracks[hit.track];
      selection_ = {track.id, track.clips[hit.clip].id};
    } else {
      selection_ = {};
    }
  }
  if (!ImGui::IsItemHovered()) return;
  // The wheel scrolls the tracks; with Shift, or sideways, it scrolls time;
  // with Ctrl it zooms time around the pointer.
  const float step = ImGui::GetTextLineHeight() * kWheelLines;
  if (io.MouseWheel != 0 && io.KeyCtrl)
    zoomAt(arrangement_.timeline, io.MousePos.x, std::pow(kWheelZoom, io.MouseWheel));
  else if (io.MouseWheel != 0 && io.KeyShift)
    scrollBy(arrangement_.timeline, -io.MouseWheel * step);
  else if (io.MouseWheel != 0)
    scrollRows(arrangement_, -io.MouseWheel * step, rows);
  if (io.MouseWheelH != 0) scrollBy(arrangement_.timeline, -io.MouseWheelH * step);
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
  // A line does not start with a space: Space in an empty prompt plays and
  // stops (keys()), and the space it typed goes.
  const auto noLeadingSpace = [](ImGuiInputTextCallbackData* data) -> int {
    int spaces = 0;
    while (spaces < data->BufTextLen && data->Buf[spaces] == ' ') ++spaces;
    if (spaces > 0) data->DeleteChars(0, spaces);
    return 0;
  };
  if (ImGui::InputText("##prompt", &prompt_,
                       ImGuiInputTextFlags_EnterReturnsTrue |
                           ImGuiInputTextFlags_CallbackEdit,
                       noLeadingSpace)) {
    console_.send(prompt_);
    prompt_.clear();
    // Enter lets go of the prompt; take it back for the next line.
    focusPrompt_ = true;
  }
  promptActive_ = ImGui::IsItemActive();
}

void Window::drawStatus() {
  if (console_.busy()) {
    ImGui::TextUnformatted("Working...");
    return;
  }
  std::size_t violations = 0, warnings = 0;
  for (const ProblemView& problem : console_.view().problems)
    ++(problem.kind == ProblemView::Kind::Violation ? violations : warnings);
  if (violations + warnings == 0) {
    ImGui::TextDisabled("Ready");
    return;
  }
  ImGui::TextUnformatted((counted(violations, "violation", "violations") + ", " +
                          counted(warnings, "warning", "warnings"))
                             .c_str());
}

void Window::drawQuestion() {
  if (files_.asking() && !ImGui::IsPopupOpen(kQuestion)) ImGui::OpenPopup(kQuestion);
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (!ImGui::BeginPopupModal(kQuestion, nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize |
                                  ImGuiWindowFlags_NoSavedSettings))
    return;
  ImGui::TextUnformatted("The project has unsaved changes.");
  if (ImGui::Button("Save")) files_.answer(Answer::Save);
  ImGui::SameLine();
  if (ImGui::Button("Discard")) files_.answer(Answer::Discard);
  ImGui::SameLine();
  if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    files_.answer(Answer::Cancel);
  if (!files_.asking()) ImGui::CloseCurrentPopup();
  ImGui::EndPopup();
}

} // namespace daw_gui
