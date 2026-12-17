#include "MixerView.h"

#include <algorithm>
#include <string>

#include "ModulatorEdits.h"
#include "ModulatorsView.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::daw::ControlView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// A lit mute button, a lit solo button, a meter's level and a meter at full
// scale.
constexpr ImU32 kMuteColour = IM_COL32(215, 150, 40, 255);
constexpr ImU32 kSoloColour = IM_COL32(70, 170, 95, 255);
constexpr ImU32 kMeterColour = IM_COL32(80, 190, 105, 255);
constexpr ImU32 kFullScaleColour = IM_COL32(235, 75, 65, 255);
// A track that is not heard has its faders drawn this faint.
constexpr float kSilencedAlpha = 0.45f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text cut at the box's edges; it goes to the toolkit's text log like any other.
void text(const Area& box, const std::string& words, ImU32 colour) {
  if (box.width <= 0 || box.height <= 0) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(topLeft(box), bottomRight(box), words.data(),
                           words.data() + words.size(), nullptr, ImVec2(0.0f, 0.5f));
  ImGui::PopStyleColor();
}

// A meter filled from its foot as far as the level reaches; its top turns red
// at full scale.
void meter(const Area& box, std::optional<double> level) {
  if (box.width <= 0 || box.height <= 0) return;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddRectFilled(topLeft(box), bottomRight(box),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  const float fill = meterFill(level);
  if (fill > 0) {
    const float top = box.y + box.height * (1.0f - fill);
    draw->AddRectFilled({box.x, top}, bottomRight(box),
                        fill >= 1.0f ? kFullScaleColour : kMeterColour);
  }
}

// Whether a control lies wholly inside the area, so it is drawn.
bool within(const Area& box, const Area& area) {
  return box.y >= area.y && box.y + box.height <= area.y + area.height &&
         box.width > 0;
}

} // namespace

void MixerView::askMenu(modular::NodeId track, const char* control) {
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && !console_.busy())
    menu_ = LaneKey{track, control};
}

void MixerView::pump() {
  if (console_.busy()) return;
  if (const auto line = drag_.take()) console_.send(*line);
}

void MixerView::button(const char* label, bool on, unsigned colour, const Area& at,
                       const std::string& line) {
  ImGui::SetCursorScreenPos(topLeft(at));
  if (on) {
    ImGui::PushStyleColor(ImGuiCol_Button, colour);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour);
  }
  // A click sends nothing while a line runs, as the window's other buttons.
  if (ImGui::Button(label, ImVec2(at.width, at.height)) && !console_.busy())
    console_.send(line);
  if (on) ImGui::PopStyleColor(2);
}

void MixerView::fader(const TrackView& track, Fader which, const Area& at,
                      const Area& field, bool standing) {
  const bool volume = which == Fader::Volume;
  const char* id = volume ? "##volume" : "##pan";
  const ImGuiID item = ImGui::GetID(id);
  if (numbers_.openOn(item)) {
    if (standing) {
      // The field lies across the fader's head, over the meter beside it, so a
      // longer number shows whole.
      ImDrawList* draw = ImGui::GetWindowDrawList();
      draw->AddRectFilled(topLeft(at), bottomRight(at),
                          ImGui::GetColorU32(ImGuiCol_FrameBg));
      draw->AddRectFilled(topLeft(field), bottomRight(field),
                          ImGui::GetColorU32(ImGuiCol_WindowBg));
    }
    numbers_.draw(field);
    return;
  }
  // Where its control shows: dragged, the value it sends; typed, the value sent
  // until it is read back; else the lane's at the playhead while its lane plays, or
  // the hand-set one.
  const ControlView* control = controlNamed(track, volume ? "volume" : "pan");
  const std::string command = faderCommand(track.id, which);
  double shown = volume ? track.volume : track.pan;
  if (drag_.shows(track.id, which)) shown = drag_.value();
  else if (const auto* sent = numbers_.sent(command)) shown = sent->value;
  else if (control) shown = shownValue(*control, playhead_).value_or(shown);
  float value = static_cast<float>(volume ? std::max(shown, kFaderFloorDecibels) : shown);
  const float low = volume ? static_cast<float>(kFaderFloorDecibels) : -1.0f;
  const float high = volume ? static_cast<float>(kFaderTopDecibels) : 1.0f;
  const std::string words = volume ? (standing ? decibelsText(shown) : volumeText(shown))
                                   : panText(shown);
  const bool dragging = drag_.holds(track.id, which) && pointerDragged();
  ImGui::SetCursorScreenPos(topLeft(at));
  if (standing) {
    ImGui::VSliderFloat(id, ImVec2(at.width, at.height), &value, low, high, words.c_str(),
                        sliderFlags(dragging));
  } else {
    ImGui::SetNextItemWidth(at.width);
    ImGui::SliderFloat(id, &value, low, high, words.c_str(), sliderFlags(dragging));
  }
  // A double click opens the fader for typing. A drag starts only when its lines
  // could be sent, as the arrangement's do.
  if (ImGui::IsItemActivated()) {
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
      numbers_.open(item, openedText(which, shown),
                    {command, [which](const std::string& typed) {
                       return typedWord(which, typed);
                     }});
    else if (!console_.busy())
      drag_.press(track.id, which, shown);
  }
  if (ImGui::IsItemActive() && dragging) drag_.move(value);
  if (ImGui::IsItemDeactivated() && drag_.holds(track.id, which)) drag_.release();
  askMenu(track.id, volume ? "volume" : "pan");
  // The range its modulators move it through, around where it shows.
  if (control)
    if (const auto range = modulationRange(track, *control, playhead_))
      drawRangeBand(*range, low, high, standing);
  pump();
}

void MixerView::controls(const ViewData& view, const TrackView& track,
                         const MixerControls& at, bool standing) {
  ImGui::PushID(static_cast<int>(track.id));
  // The mute shows its lane's value at the playhead while its lane plays.
  const ControlView* mute = controlNamed(track, "mute");
  const auto muteShown = mute ? shownValue(*mute, playhead_) : std::nullopt;
  const bool muted = muteShown ? *muteShown >= 0.5 : track.mute;
  button("M", muted, kMuteColour, at.mute, muteLine(track.id, !muted));
  askMenu(track.id, "mute");
  button("S", track.solo, kSoloColour, at.solo, soloLine(track.id, !track.solo));
  // A track silenced by its mute or by another's solo has faint faders.
  const bool faint = !heard(view, track);
  if (faint) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, kSilencedAlpha);
  // A standing fader is too narrow to type in: its field is as wide as its strip,
  // as the pan fader is.
  const Area field = standing ? Area{at.volume.x, at.volume.y, at.pan.width, at.pan.height}
                              : at.volume;
  fader(track, Fader::Volume, at.volume, field, standing);
  fader(track, Fader::Pan, at.pan, at.pan, false);
  if (faint) ImGui::PopStyleVar();
  ImGui::PopID();
}

void MixerView::drawHeaders(const ArrangementView& arrangement,
                            std::optional<double> playhead) {
  playhead_ = playhead;
  pump();
  const ViewData& view = console_.view();
  const float line = ImGui::GetFrameHeight();
  ImGui::PushID("##header mixer");
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const MixerControls at = headerControls(arrangement, row, line);
    // Only rows whose controls are wholly in view.
    if (!within(at.volume, arrangement.frame.headers)) continue;
    controls(view, view.tracks[row], at, false);
  }
  ImGui::PopID();
}

void MixerView::drawPane(std::optional<double> playhead) {
  playhead_ = playhead;
  pump();
  const ViewData& view = console_.view();
  const float line = ImGui::GetFrameHeight();
  // Strips past the pane's right edge scroll into view.
  if (ImGui::BeginChild("##mixer", ImVec2(0, 0), 0,
                        ImGuiWindowFlags_HorizontalScrollbar)) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float height = ImGui::GetContentRegionAvail().y;
    const std::size_t strips = view.tracks.size() + 1;
    pane_ = {origin.x, origin.y, stripStride(line) * static_cast<float>(strips), height};
    const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 faint = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    for (std::size_t i = 0; i < view.tracks.size(); ++i) {
      const TrackView& track = view.tracks[i];
      const StripAreas strip = stripAt(origin.x, origin.y, height, i, line);
      text(strip.name, track.name, heard(view, track) ? plain : faint);
      const auto level = trackLevel(view, track.id);
      // Before the controls, whose field, while a volume is typed, lies over it.
      meter(strip.meter, level);
      controls(view, track, strip.controls, true);
      text(strip.readout, levelText(level), faint);
    }
    // The song's meter, beside the strips.
    const StripAreas song = stripAt(origin.x, origin.y, height, view.tracks.size(), line);
    text(song.name, "Song", plain);
    meter(song.meter, view.transport.level);
    text(song.readout, levelText(view.transport.level), faint);
    // The strips' extent, so the pane scrolls to the last.
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(pane_.width, std::max(height, 1.0f)));
  }
  ImGui::EndChild();
}

} // namespace daw_gui
