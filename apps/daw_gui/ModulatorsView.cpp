#include "ModulatorsView.h"

#include <algorithm>
#include <cmath>
#include <string>

#include "Numbers.h"
#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::daw::ControlView;
using modular::daw::ModulatorView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// The band of a control's modulation range across its slider, in the lanes'
// colour.
constexpr ImU32 kRangeColour = IM_COL32(235, 115, 90, 80);
// A modulator's header is drawn this much fainter than a track's.
constexpr float kHeaderShade = 0.4f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text from `x` in a box, in the middle of its height and cut at its right
// edge; it goes to the toolkit's text log. Returns where the text ends.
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

// Whether a box lies wholly inside the area across its height, so a control
// in it is drawn.
bool within(const Area& box, const Area& area) {
  return box.y >= area.y && box.y + box.height <= area.y + area.height && box.width > 0;
}

// How far in from its ends a slider's run starts: the toolkit's grab padding
// and half its grab.
float sliderInset() { return 2.0f + ImGui::GetStyle().GrabMinSize / 2; }

// A slider's text as the toolkit's format takes it: a per cent sign doubled, so
// text holding one is shown as it is.
std::string formatOf(const std::string& words) {
  std::string format;
  for (const char c : words) {
    format += c;
    if (c == '%') format += '%';
  }
  return format;
}

} // namespace

void drawRangeBand(const ValueRange& range, double low, double high, bool standing) {
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const Area box{min.x, min.y, max.x - min.x, max.y - min.y};
  const Area band = rangeBand(box, sliderInset(), low, high, range, standing);
  ImGui::GetWindowDrawList()->AddRectFilled(topLeft(band), bottomRight(band),
                                            kRangeColour);
}

std::optional<ModulatorsView::Shown> ModulatorsView::shown(
    const ArrangementView& arrangement, std::size_t row, std::size_t modulator) const {
  const ViewData& view = console_.view();
  if (row >= view.tracks.size() || row >= arrangement.modulatorRows.size() ||
      modulator >= arrangement.modulatorRows[row].size())
    return std::nullopt;
  const TrackView& track = view.tracks[row];
  const ModulatorRow at = arrangement.modulatorRows[row][modulator];
  if (at.control >= track.controls.size() ||
      at.modulator >= track.controls[at.control].modulators.size())
    return std::nullopt;
  const ControlView& control = track.controls[at.control];
  return Shown{&track, &control, &control.modulators[at.modulator],
               modulatorRowArea(arrangement, row, modulator)};
}

void ModulatorsView::pump() {
  if (console_.busy()) return;
  if (const auto line = drag_.take()) console_.send(*line);
}

void ModulatorsView::askMenu(const Shown& row) {
  if (console_.busy()) return;
  const ModulatorView& modulator = *row.modulator;
  menuModulator_ = {row.track->id, row.control->name, modulator.number};
  menuTitle_ = modulatorName(row.control->name, modulator.number) + ' ' +
               modulatorKindLabel(modulator);
  openMenu_ = true;
}

bool drawSlider(const Console& console, NumberField& numbers, SliderDrag& drag,
                const char* id, const std::string& what, const SliderTarget& target,
                const SliderScale& scale, double value, const std::string& units,
                const Area& at) {
  const ImGuiID item = ImGui::GetID(id);
  if (numbers.openOn(item)) {
    numbers.draw(at);
    return false;
  }
  const std::string head = sliderLine(target, "");
  // Dragged, the value it sends, in the slider's steps; typed, the number sent
  // until it is read back, but for "-inf", a volume's alone; else the one the project
  // holds, as it stands. Each reads as precisely as a drag sends.
  double showing = value;
  if (drag.shows(target)) {
    showing = drag.value();
  } else if (const auto* typed = numbers.sent(head);
             typed && std::isfinite(typed->value)) {
    showing = typed->value;
  }
  float position = static_cast<float>(std::clamp(showing, scale.low, scale.high));
  const std::string words =
      formatOf(sliderText(what, sliderReading(scale, showing), units));
  const bool dragging = drag.holds(target) && pointerDragged();
  int flags = sliderFlags(dragging);
  if (scale.logarithmic) flags |= ImGuiSliderFlags_Logarithmic;
  ImGui::SetCursorScreenPos(topLeft(at));
  ImGui::SetNextItemWidth(at.width);
  ImGui::SliderFloat(id, &position, static_cast<float>(scale.low),
                     static_cast<float>(scale.high), words.c_str(), flags);
  // A double click opens the slider for typing. A drag starts only when its
  // lines could be sent, as a fader's does.
  if (ImGui::IsItemActivated()) {
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      // It opens with the value itself, and takes it typed with the unit it reads in.
      numbers.open(item, projectWord(showing),
                   {head, [units](const std::string& typed) {
                      return withoutUnit(typed, units);
                    }});
    } else if (!console.busy()) {
      drag.press(target, scale, showing);
    }
  }
  if (ImGui::IsItemActive() && dragging) drag.move(position);
  if (ImGui::IsItemDeactivated() && drag.holds(target)) drag.release();
  return true;
}

void ModulatorsView::slider(const char* id, const std::string& what,
                            const SliderTarget& target, const SliderScale& scale,
                            double value, const std::string& units, const Area& at,
                            const Shown& row, std::optional<double> playhead) {
  if (!drawSlider(console_, numbers_, drag_, id, what, target, scale, value, units, at))
    return;
  const bool rightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  if (target.kind != SliderTarget::Kind::Control) {
    // A follower's time is no control: its right button opens the
    // modulator's menu.
    if (rightClicked) askMenu(row);
  } else {
    // A depth or a rate is a control: its range is drawn around it, and its
    // right button opens its menu.
    const ControlView* control = controlNamed(*row.track, target.control);
    const auto range =
        control ? modulationRange(*row.track, *control, playhead) : std::nullopt;
    if (range && scale.logarithmic) {
      // On a logarithmic slider the band lies where the logarithms of its ends do.
      const auto logOf = [&](double v) { return std::log(std::max(v, scale.low)); };
      drawRangeBand({logOf(range->low), logOf(range->high)}, logOf(scale.low),
                    logOf(scale.high), false);
    } else if (range) {
      drawRangeBand(*range, scale.low, scale.high, false);
    }
    if (rightClicked && !console_.busy()) menu_ = LaneKey{target.track, target.control};
  }
  pump();
}

void ModulatorsView::wave(const Area& at, const Shown& row) {
  const ModulatorKey modulator{row.track->id, row.control->name, row.modulator->number};
  std::string current = row.modulator->wave;
  if (waveSent_ && waveSent_->modulator == modulator) current = waveSent_->wave;
  ImGui::SetCursorScreenPos(topLeft(at));
  ImGui::SetNextItemWidth(at.width);
  if (ImGui::BeginCombo("##wave", waveLabel(current).c_str())) {
    for (const WaveChoice& choice : kWaves) {
      const bool chosen = current == choice.name;
      // A choice sends nothing while a line runs, as the window's buttons.
      if (ImGui::Selectable(choice.label, chosen) && !chosen && !console_.busy()) {
        console_.send(modWaveLine(modulator, choice.name));
        waveSent_ = WaveSent{modulator, choice.name};
      }
    }
    ImGui::EndCombo();
  } else if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    askMenu(row);
  }
}

void ModulatorsView::drawControls(const ArrangementView& arrangement,
                                  std::optional<double> playhead) {
  pump();
  const float line = ImGui::GetFrameHeight();
  ImGui::PushID("##modulators");
  for (std::size_t row = 0; row < arrangement.modulatorRows.size(); ++row) {
    for (std::size_t index = 0; index < arrangement.modulatorRows[row].size(); ++index) {
      const auto found = shown(arrangement, row, index);
      // Only rows wholly in view.
      if (!found || !within(found->strip, arrangement.frame.lanes)) continue;
      const TrackView& track = *found->track;
      const ControlView& control = *found->control;
      const ModulatorView& modulator = *found->modulator;
      const ModulatorControls at = modulatorControls(found->strip, line);
      ImGui::PushID(static_cast<int>(track.id));
      ImGui::PushID(modulatorName(control.name, modulator.number).c_str());
      if (const ControlView* depth = controlNamed(track, modulator.depth)) {
        if (const auto value = shownValue(*depth, playhead)) {
          const SliderTarget target{SliderTarget::Kind::Control, track.id, depth->name};
          // The span the depth shows on, from where it shows, kept while it
          // is dragged.
          ControlView depthShown = *depth;
          depthShown.value = *value;
          const SliderScale scale =
              drag_.holds(target) ? drag_.scale() : depthScale(control, depthShown);
          slider("##depth", "depth", target, scale, *value, depth->units, at.depth,
                 *found, playhead);
        }
      }
      if (modulator.kind == "lfo") {
        if (const ControlView* rate = controlNamed(track, modulator.rate)) {
          if (const auto value = shownValue(*rate, playhead))
            slider("##rate", "rate", {SliderTarget::Kind::Control, track.id, rate->name},
                   rateScale(*rate), *value, rate->units, at.rate, *found, playhead);
        }
        wave(at.wave, *found);
      } else if (modulator.kind == "follower") {
        slider("##attack", "attack",
               {SliderTarget::Kind::Attack, track.id, control.name, modulator.number},
               timeScale(), modulator.attack, "ms", at.attack, *found, playhead);
        slider("##release", "release",
               {SliderTarget::Kind::Release, track.id, control.name, modulator.number},
               timeScale(), modulator.release, "ms", at.release, *found, playhead);
      }
      ImGui::PopID();
      ImGui::PopID();
    }
  }
  ImGui::PopID();
}

void ModulatorsView::draw(ImDrawList* draw, const ArrangementView& arrangement) {
  const ArrangementFrame& frame = arrangement.frame;
  const ImU32 separator = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 ground = ImGui::GetColorU32(ImGuiCol_FrameBg, kHeaderShade);
  const ImU32 plain = ImGui::GetColorU32(ImGuiCol_Text);
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_TextDisabled);
  const float padding = ImGui::GetStyle().FramePadding.x;
  const float space = ImGui::CalcTextSize(" ").x;
  for (std::size_t row = 0; row < arrangement.modulatorRows.size(); ++row) {
    for (std::size_t index = 0; index < arrangement.modulatorRows[row].size(); ++index) {
      const auto found = shown(arrangement, row, index);
      if (!found) continue;
      const Area& strip = found->strip;
      if (strip.y + strip.height < frame.lanes.y ||
          strip.y > frame.lanes.y + frame.lanes.height)
        continue;
      // Its header: the modulator's name and, fainter, its kind.
      const Area header{frame.headers.x, strip.y, frame.headers.width, strip.height};
      draw->AddRectFilled(topLeft(header), bottomRight(header), ground);
      draw->AddLine({header.x, strip.y + strip.height},
                    {strip.x + strip.width, strip.y + strip.height}, separator);
      const ModulatorView& modulator = *found->modulator;
      const float end =
          text(header, header.x + padding,
               modulatorName(found->control->name, modulator.number), plain);
      text(header, end + space, modulatorKindLabel(modulator), faint);
    }
  }
}

void ModulatorsView::rightClick(const ArrangementView& arrangement, const Hit& hit) {
  // The arrangement's own item hears a right-click on a control in the row
  // too; the menu that control asked for this frame comes first.
  if (menu_ || openMenu_) return;
  if (const auto found = shown(arrangement, hit.track, hit.modulatorRow)) askMenu(*found);
}

void ModulatorsView::drawMenus() {
  if (openMenu_) {
    ImGui::OpenPopup("##modulator menu");
    openMenu_ = false;
  }
  if (!ImGui::BeginPopup("##modulator menu")) return;
  // The modulator, if the view still has it.
  bool found = false;
  for (const TrackView& track : console_.view().tracks)
    if (track.id == menuModulator_.track)
      if (const ControlView* control = controlNamed(track, menuModulator_.control))
        found = menuModulator_.number >= 1 &&
                menuModulator_.number <= control->modulators.size();
  if (found) {
    ImGui::TextDisabled("%s", menuTitle_.c_str());
    ImGui::Separator();
    if (ImGui::MenuItem("Remove", nullptr, false, !console_.busy()))
      console_.send(modRemoveLine(menuModulator_));
  } else {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

} // namespace daw_gui
