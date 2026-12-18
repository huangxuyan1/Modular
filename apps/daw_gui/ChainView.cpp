#include "ChainView.h"

#include <algorithm>
#include <string>

#include "ModulatorsView.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::daw::ControlView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// The arrow between two links, a flag's button lit, and the mark of a control's
// lane in the corner of its slider: in the lanes' colour while the lane plays, grey
// while a hand overrides it. A link's ground is the frames' colour, this faint, and
// its corners are rounded so far.
constexpr ImU32 kArrowColour = IM_COL32(150, 160, 175, 200);
constexpr ImU32 kFlagColour = IM_COL32(70, 140, 200, 255);
constexpr ImU32 kLaneMarkColour = IM_COL32(235, 115, 90, 255);
constexpr ImU32 kOverriddenMarkColour = IM_COL32(150, 150, 150, 200);
constexpr float kGroundAlpha = 0.5f;
constexpr float kRounding = 4.0f;
// The lane's mark is this share of a control's height on its two sides.
constexpr float kMarkShare = 0.4f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text from `x` in a box, in the middle of its height and cut at its right edge;
// it goes to the toolkit's text log. Returns where the text ends.
float text(const Area& box, float x, const std::string& words, ImU32 colour) {
  const ImVec2 min{x, box.y};
  const ImVec2 max = bottomRight(box);
  if (max.x <= min.x || box.height <= 0) return x;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(min, max, words.data(), words.data() + words.size(), nullptr,
                           ImVec2(0.0f, 0.5f));
  ImGui::PopStyleColor();
  return x + ImGui::CalcTextSize(words.c_str()).x;
}

// Text wrapped across a box and cut at its foot.
void wrapped(const Area& box, const std::string& words, ImU32 colour) {
  if (box.width <= 0 || box.height <= 0) return;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->PushClipRect(topLeft(box), bottomRight(box), true);
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextWrapped(topLeft(box), words.data(), words.data() + words.size(),
                           box.width);
  ImGui::PopStyleColor();
  draw->PopClipRect();
}

// The mark of the control's lane, if it has one, in the top left corner of the
// item just drawn.
void laneMark(const ControlView& control) {
  if (!control.lane) return;
  const ImVec2 min = ImGui::GetItemRectMin();
  const float side = (ImGui::GetItemRectMax().y - min.y) * kMarkShare;
  ImGui::GetWindowDrawList()->AddTriangleFilled(
      min, {min.x + side, min.y}, {min.x, min.y + side},
      control.lane->overridden ? kOverriddenMarkColour : kLaneMarkColour);
}

// The arrow the sound goes along, in the middle of the space between two links.
void arrow(const Area& at) {
  const float x = at.x + at.width / 2;
  const float y = at.y + at.height / 2;
  const float half = at.width / 4;
  ImGui::GetWindowDrawList()->AddTriangleFilled({x - half, y - half}, {x + half, y},
                                                {x - half, y + half}, kArrowColour);
}

const TrackView* trackOf(const ViewData& view, modular::NodeId id) {
  for (const TrackView& track : view.tracks)
    if (track.id == id) return &track;
  return nullptr;
}

} // namespace

void ChainView::askMenu(modular::NodeId track, const std::string& control) {
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !console_.busy())
    menu_ = LaneKey{track, control};
}

void ChainView::pump() {
  if (console_.busy()) return;
  if (const auto line = drag_.take()) console_.send(*line);
}

void ChainView::slider(const char* id, const std::string& what, const TrackView& track,
                       const ControlView& control, const SliderScale& scale,
                       const Area& at) {
  const auto value = shownValue(control, playhead_);
  if (!value) {
    // A control the DAW cannot read is shown, and cannot be moved.
    text(at, at.x, what + " none", ImGui::GetColorU32(ImGuiCol_TextDisabled));
    return;
  }
  const SliderTarget target{SliderTarget::Kind::Control, track.id, control.name};
  if (!drawSlider(console_, numbers_, drag_, id, what, target, scale, *value,
                  control.units, at))
    return;
  laneMark(control);
  // The range the modulators a hand added move it through, around where it shows.
  if (const auto range = addedRange(track, control, playhead_))
    drawRangeBand(*range, scale.low, scale.high, false);
  askMenu(track.id, control.name);
  pump();
}

void ChainView::flag(const std::string& what, const TrackView& track,
                     const ControlView& control, const Area& at) {
  const auto value = shownValue(control, playhead_);
  if (!value) {
    text(at, at.x, what + " none", ImGui::GetColorU32(ImGuiCol_TextDisabled));
    return;
  }
  const bool on = *value >= 0.5;
  ImGui::SetCursorScreenPos(topLeft(at));
  if (on) {
    ImGui::PushStyleColor(ImGuiCol_Button, kFlagColour);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kFlagColour);
  }
  // A click sends nothing while a line runs, as the window's other buttons.
  if (ImGui::Button(what.c_str(), ImVec2(at.width, at.height)) && !console_.busy())
    console_.send(setLine(track.id, control.name, on ? "off" : "on"));
  if (on) ImGui::PopStyleColor(2);
  laneMark(control);
  askMenu(track.id, control.name);
}

void ChainView::row(const TrackView& track, const ChainControl& shown,
                    const ChainRow& at) {
  const ControlView& control = track.controls.at(shown.control);
  ImGui::PushID(control.name.c_str());
  if (control.flag) flag(shown.label, track, control, at.value);
  else slider("##value", shown.label, track, control, chainScale(control), at.value);
  if (shown.builtIn && *shown.builtIn < control.modulators.size()) {
    const ModulatorView& modulator = control.modulators[*shown.builtIn];
    if (const ControlView* depth = controlNamed(track, modulator.depth)) {
      // The span the depth shows on, from where it shows, kept while it is dragged,
      // as a modulator's row keeps it.
      const SliderTarget target{SliderTarget::Kind::Control, track.id, depth->name};
      ControlView depthShown = *depth;
      depthShown.value = shownValue(*depth, playhead_).value_or(depth->value.value_or(0));
      const SliderScale scale =
          drag_.holds(target) ? drag_.scale() : depthScale(control, depthShown);
      slider("##depth", builtInLabel(modulator), track, *depth, scale, at.depth);
    }
  }
  ImGui::PopID();
}

void ChainView::follow(modular::NodeId selected) {
  if (selected != modular::kNoNode) track_ = selected;
  if (!trackOf(console_.view(), track_)) track_ = modular::kNoNode;
}

void ChainView::draw(std::optional<double> playhead) {
  playhead_ = playhead;
  pump();
  const TrackView* track = trackOf(console_.view(), track_);
  if (!track) {
    areas_ = {};
    ImGui::TextDisabled("Select a track in the arrangement to see its chain.");
    return;
  }
  const auto chain = chainOf(*track);
  // Links past the pane's right edge scroll into view.
  if (ImGui::BeginChild("##chain", ImVec2(0, 0), 0,
                        ImGuiWindowFlags_HorizontalScrollbar)) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetContentRegionAvail().y;
    const float line = ImGui::GetFrameHeight();
    areas_ = placeChain(chain, origin.x, origin.y, height, line);
    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 faint = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const float space = ImGui::CalcTextSize(" ").x;
    ImDrawList* draw = ImGui::GetWindowDrawList();
    text(areas_.name, areas_.name.x, track->name, plain);
    ImGui::PushID(static_cast<int>(track->id));
    for (std::size_t i = 0; i < chain.size(); ++i) {
      const ChainLink& link = chain[i];
      const LinkAreas& at = areas_.links[i];
      draw->AddRectFilled(topLeft(at.box), bottomRight(at.box),
                          ImGui::GetColorU32(ImGuiCol_FrameBg, kGroundAlpha), kRounding);
      draw->AddRect(topLeft(at.box), bottomRight(at.box),
                    ImGui::GetColorU32(ImGuiCol_Separator), kRounding);
      const float end = text(at.title, at.title.x, link.title, plain);
      if (!link.detail.empty()) text(at.title, end + space, link.detail, faint);
      ImGui::PushID(static_cast<int>(i));
      if (link.soundfont) {
        ImGui::SetCursorScreenPos(topLeft(at.button));
        ImGui::BeginDisabled(console_.busy());
        if (ImGui::Button("Sound...", ImVec2(at.button.width, at.button.height)))
          sound_ = track->id;
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Choose the soundfont and preset");
      }
      if (!link.note.empty()) wrapped(at.note, link.note, faint);
      if (link.kind == ChainLink::Kind::Strip)
        mixer_.drawControls(*track, at.strip, playhead);
      for (std::size_t r = 0; r < link.controls.size() && r < at.rows.size(); ++r)
        row(*track, link.controls[r], at.rows[r]);
      ImGui::PopID();
    }
    ImGui::PopID();
    for (const Area& between : areas_.arrows) arrow(between);
    // The chain's extent, so the tab scrolls to its last link.
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(areas_.width, std::max(areas_.height, 1.0f)));
  }
  ImGui::EndChild();
}

} // namespace daw_gui
