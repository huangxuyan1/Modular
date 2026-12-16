#include "ModulatorsView.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <string>
#include <system_error>

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_stdlib.h"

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
// The toolkit's own typing into a slider is off, since it would round the number
// (typing()), and a slider keeps the value it is dragged to as it is, since its
// text is not a number format.
constexpr ImGuiSliderFlags kSliderFlags =
    ImGuiSliderFlags_NoInput | ImGuiSliderFlags_NoRoundToFormat;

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

// The text without the spaces around it.
std::string trimmed(const std::string& text) {
  const std::size_t first = text.find_first_not_of(' ');
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// The number a word is, when the whole word is one.
std::optional<double> numberIn(const std::string& word) {
  double value = 0;
  const char* end = word.data() + word.size();
  const auto result = std::from_chars(word.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value))
    return std::nullopt;
  return value;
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

void ModulatorsView::slider(const char* id, const std::string& what,
                            const SliderTarget& target, const SliderScale& scale,
                            double value, const std::string& units, const Area& at,
                            const Shown& row, std::optional<double> playhead) {
  if (typing_ && typing_->target == target) {
    typingInView_ = true;
    typing(at);
    return;
  }
  // Dragged, the value it sends, in the slider's steps; typed, the number sent
  // until it is read back; else the one the project holds, as it stands.
  double showing = value;
  std::string word;
  if (drag_.shows(target)) {
    showing = drag_.value();
    word = sliderWord(scale, showing);
  } else if (typedSent_ && typedSent_->target == target) {
    showing = typedSent_->value;
    word = typedSent_->word;
  } else {
    word = projectWord(value);
  }
  float position = static_cast<float>(std::clamp(showing, scale.low, scale.high));
  const std::string words = sliderText(what, word, units);
  ImGuiSliderFlags flags = kSliderFlags;
  if (scale.logarithmic) flags |= ImGuiSliderFlags_Logarithmic;
  // A press moves nothing until the pointer has been dragged, further than the
  // toolkit lets a double click's two clicks lie apart, so neither click of one
  // changes the value.
  const float still = ImGui::GetIO().MouseDoubleClickMaxDist;
  const bool dragging =
      drag_.holds(target) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, still);
  if (!dragging) flags |= ImGuiSliderFlags_ReadOnly;
  ImGui::SetCursorScreenPos(topLeft(at));
  ImGui::SetNextItemWidth(at.width);
  ImGui::SliderFloat(id, &position, static_cast<float>(scale.low),
                     static_cast<float>(scale.high), words.c_str(), flags);
  // A double click opens the slider for typing. A drag starts only when its
  // lines could be sent, as a fader's does.
  if (ImGui::IsItemActivated()) {
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      typing_ = Typing{target, word};
      typingInView_ = true;
    } else if (!console_.busy()) {
      drag_.press(target, scale, showing);
    }
  }
  if (ImGui::IsItemActive() && dragging) drag_.move(position);
  if (ImGui::IsItemDeactivated() && drag_.holds(target)) drag_.release();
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

void ModulatorsView::typing(const Area& at) {
  ImGui::SetCursorScreenPos(topLeft(at));
  ImGui::SetNextItemWidth(at.width);
  if (typing_->focus) {
    ImGui::SetKeyboardFocusHere();
    typing_->focus = false;
  }
  // Escape drops the typing; it is seen before the field takes it.
  const ImGuiID id = ImGui::GetID("##typing");
  const bool cancelled =
      ImGui::GetActiveID() == id && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  // Every character is kept: one dropped, such as the comma of "0,5", would send
  // another number than the one typed.
  const bool entered = ImGui::InputText(
      "##typing", &typing_->text,
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  // The number the slider read, typed again, is sent: the project may hold one that
  // only reads so, or a lane's.
  if (ImGui::IsItemEdited()) typing_->edited = true;
  if (!cancelled && !entered && !ImGui::IsItemDeactivated()) return;
  const Typing done = *typing_;
  typing_.reset();
  // Nothing typed sends nothing, nor does a number while a line runs, as the rest
  // of the window; what the session refuses is its error.
  const std::string word = trimmed(done.text);
  if (cancelled || !done.edited || word.empty() || console_.busy()) return;
  console_.send(sliderLine(done.target, word));
  // Only a number is shown in its place: a slider's text is the toolkit's format.
  if (const auto number = numberIn(word))
    typedSent_ = TypedSent{done.target, word, *number};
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
  typingInView_ = false;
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
  // A slider out of view, folded away or gone takes what was being typed in it
  // along.
  if (!typingInView_) typing_.reset();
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
