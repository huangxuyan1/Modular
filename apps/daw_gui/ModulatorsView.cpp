#include "ModulatorsView.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "LfoCurve.h"
#include "Numbers.h"
#include "TempoEdits.h"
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
// An LFO's curve over its control's row, and the band a wave too fast for the
// columns sweeps in each.
constexpr ImU32 kCurveColour = IM_COL32(110, 200, 240, 255);
constexpr ImU32 kSweepColour = IM_COL32(110, 200, 240, 90);
// The hand-set value a curve swings around where no lane's line plays: the lanes'
// colour.
constexpr ImU32 kBaseColour = IM_COL32(235, 115, 90, 255);
// The tempo an LFO's unit is switched at where the song has none.
constexpr double kDefaultTempo = 120.0;
// An LFO's units as its list names them.
constexpr const char* kBeatsLabel = "Beats";
constexpr const char* kTimeLabel = "Time";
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

// The line a length typed into an LFO's length goes out with: in time, a plain
// number, or one with "ms" after it as the length reads, is milliseconds; anything
// else as typed.
std::string typedLength(bool milliseconds, const std::string& text) {
  if (!milliseconds) return text;
  const std::string number = withoutUnit(text, "ms");
  return numberIn(number) ? number + "ms" : text;
}

// A control's curve over its row, a column a pixel wide each: a line through the
// columns' edges, through the top or the foot a wave turns at inside a column, and
// where a wave is too fast for that, the band it sweeps in the column. Under it,
// where no lane's line plays, the control's hand-set value, which the curve swings
// around.
void drawCurve(ImDrawList* draw, const ViewData& timing, const TrackView& track,
               const ControlView& control, const LaneScale& scale, const Area& row,
               const Timeline& timeline) {
  const bool lanePlays =
      control.lane && !control.lane->overridden && !control.lane->points.empty();
  if (!lanePlays && control.value) {
    const float y = valueY(scale, row, *control.value);
    draw->AddLine({row.x, y}, {row.x + row.width, y}, kBaseColour, 1.5f);
  }
  const float left = std::floor(row.x);
  const float right = row.x + row.width;
  if (!(right > left)) return;
  const auto count = static_cast<std::size_t>(std::ceil(right - left));
  const CurveColumns columns{timeline.beat(left), 1.0 / timeline.pixelsPerBeat, count};
  const auto curve = lfoCurve(timing, track, control, columns);
  if (curve.empty()) return;
  const auto spot = [&](std::size_t i) {
    return ImVec2(left + static_cast<float>(i), valueY(scale, row, curve[i].value));
  };
  std::vector<ImVec2> line;
  const auto flush = [&] {
    if (line.size() > 1)
      draw->AddPolyline(line.data(), static_cast<int>(line.size()), kCurveColour, 1.5f);
    line.clear();
  };
  for (std::size_t i = 0; i + 1 < curve.size(); ++i) {
    const CurveColumn& column = curve[i];
    if (!column.fast) {
      if (line.empty()) line.push_back(spot(i));
      // A top or a foot between the column's edges, in its middle.
      const double next = curve[i + 1].value;
      const double turn =
          column.reach.high > std::max(column.value, next) ? column.reach.high
          : column.reach.low < std::min(column.value, next) ? column.reach.low
                                                            : column.value;
      if (turn != column.value)
        line.push_back({left + static_cast<float>(i) + 0.5f, valueY(scale, row, turn)});
      line.push_back(spot(i + 1));
      continue;
    }
    // The line so far ends at this column's left edge.
    flush();
    const float x = left + static_cast<float>(i);
    const float top = valueY(scale, row, column.reach.high);
    const float foot = std::max(valueY(scale, row, column.reach.low), top + 1);
    draw->AddRectFilled({x, top}, {x + 1, foot}, kSweepColour);
  }
  flush();
}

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
                const Area& at, const std::optional<std::string>& word,
                std::function<std::string(const std::string&)> typedWord) {
  const ImGuiID item = ImGui::GetID(id);
  if (numbers.openOn(item)) {
    numbers.draw(at);
    return false;
  }
  const std::string head = sliderLine(target, "");
  // Dragged, the value it sends, in the slider's steps; typed, the word sent until
  // it is read back, but for "-inf", a volume's alone; else the one the project
  // holds, as it stands. `exact` is that value's own word, which typing opens with.
  double showing = value;
  std::string exact = word.value_or(projectWord(value));
  if (drag.shows(target)) {
    showing = drag.value();
    exact = sentWord(scale, showing);
  } else if (const auto* sent = numbers.sent(head)) {
    if (const auto number = wordValue(target, sent->word);
        number && std::isfinite(*number)) {
      showing = *number;
      exact = sent->word;
    }
  }
  // A value with a text of its own reads as that; any other as precisely as a drag
  // sends.
  const std::string reads = word ? exact : sliderReading(scale, showing);
  float position = static_cast<float>(std::clamp(showing, scale.low, scale.high));
  const std::string words = formatOf(sliderText(what, reads, units));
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
      // It opens with the value itself, and takes a number typed with the unit it
      // reads in.
      if (!typedWord)
        typedWord = [units](const std::string& typed) {
          return withoutUnit(typed, units);
        };
      numbers.open(item, exact, {head, std::move(typedWord)});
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
                            double value, const std::optional<std::string>& word,
                            const std::string& units, const Area& at, const Shown& row,
                            std::optional<double> playhead,
                            std::function<std::string(const std::string&)> typedWord) {
  const bool drawn = drawSlider(console_, numbers_, drag_, id, what, target, scale, value,
                                units, at, word, std::move(typedWord));
  // A field opened in its place: what is typed there is drawn in the curves too.
  if (numbers_.openOn(ImGui::GetID(id))) typedInto_ = target;
  if (!drawn) return;
  const bool rightClicked = ImGui::IsItemClicked(ImGuiMouseButton_Right);
  if (target.kind != SliderTarget::Kind::Control) {
    // A modulator's setting is no control: its right button opens the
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

LfoLength ModulatorsView::lengthShown(const Shown& row) const {
  const ModulatorKey key{row.track->id, row.control->name, row.modulator->number};
  if (lengthSent_ && lengthSent_->modulator == key)
    if (const auto length = lengthNamed(lengthSent_->word)) return *length;
  // A length typed, in either unit, until it is read back.
  const SliderTarget typed{SliderTarget::Kind::Length, key.track, key.control,
                           key.number};
  if (const auto* sent = numbers_.sent(sliderLine(typed, "")))
    if (const auto length = lengthNamed(sent->word)) return *length;
  return lengthOf(*row.modulator);
}

std::string ModulatorsView::lengthWordShown(const Shown& row) const {
  const ModulatorKey key{row.track->id, row.control->name, row.modulator->number};
  if (lengthSent_ && lengthSent_->modulator == key) return lengthSent_->word;
  return row.modulator->lengthWord;
}

void ModulatorsView::unit(const Area& at, const Shown& row,
                          std::optional<double> playhead) {
  const ModulatorKey modulator{row.track->id, row.control->name, row.modulator->number};
  const LfoLength length = lengthShown(row);
  ImGui::SetCursorScreenPos(topLeft(at));
  ImGui::SetNextItemWidth(at.width);
  if (ImGui::BeginCombo("##unit", length.milliseconds ? kTimeLabel : kBeatsLabel)) {
    for (const bool milliseconds : {false, true}) {
      const bool chosen = milliseconds == length.milliseconds;
      // A choice sends nothing while a line runs, as the window's buttons.
      if (ImGui::Selectable(milliseconds ? kTimeLabel : kBeatsLabel, chosen) && !chosen &&
          !console_.busy()) {
        const double tempo =
            shownTempo(console_.view(), playhead).value_or(kDefaultTempo);
        const std::string word = lengthWord(otherUnit(length, tempo));
        console_.send(modLengthLine(modulator, word));
        lengthSent_ = LengthSent{modulator, word};
      }
    }
    ImGui::EndCombo();
  } else if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    askMenu(row);
  }
  ImGui::SetItemTooltip("Beats: the length follows the beat. Time: it keeps its own "
                        "time, in milliseconds.");
}

TrackView ModulatorsView::previewed(const TrackView& track,
                                   const PointDrag& laneDrag) const {
  // Its controls alone, which are all a curve reads: not its clips and notes.
  TrackView shown;
  shown.id = track.id;
  shown.controls = track.controls;
  // A lane's points dragged, as the drag previews them.
  if (laneDrag.shows() && laneDrag.lane().track == track.id)
    for (ControlView& control : shown.controls)
      if (control.name == laneDrag.lane().control && control.lane)
        control.lane = laneDrag.preview();
  // A slider dragged: the value it sends; typed into: the word sent.
  if (drag_.shows(drag_.target()))
    applyWord(shown, drag_.target(), sentWord(drag_.scale(), drag_.value()));
  if (typedInto_)
    if (const auto* sent = numbers_.sent(sliderLine(*typedInto_, "")))
      applyWord(shown, *typedInto_, sent->word);
  // A wave or a unit chosen.
  if (waveSent_)
    if (ModulatorView* lfo = modulatorOf(shown, waveSent_->modulator))
      lfo->wave = waveSent_->wave;
  if (lengthSent_) {
    const ModulatorKey& key = lengthSent_->modulator;
    applyWord(shown, {SliderTarget::Kind::Length, key.track, key.control, key.number},
              lengthSent_->word);
  }
  return shown;
}

void ModulatorsView::drawCurves(ImDrawList* draw, const ArrangementView& arrangement,
                                const PointDrag& laneDrag) {
  const ViewData& view = console_.view();
  const ArrangementFrame& frame = arrangement.frame;
  // The tempo lane dragged moves an LFO in time with it.
  ViewData tempoDragged;
  const ViewData* timing = &view;
  if (laneDrag.shows() && laneDrag.lane() == tempoLaneKey()) {
    tempoDragged.tempo = view.tempo;
    tempoDragged.transport.tempoLane = laneDrag.preview();
    timing = &tempoDragged;
  }
  draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
  const std::size_t rows = std::min(view.tracks.size(), arrangement.laneRows.size());
  for (std::size_t row = 0; row < rows; ++row) {
    const TrackView& track = view.tracks[row];
    std::optional<TrackView> shown;
    for (std::size_t lane = 0; lane < arrangement.laneRows[row].size(); ++lane) {
      const std::size_t index = arrangement.laneRows[row][lane];
      if (index >= track.controls.size() || !hasLfo(track.controls[index])) continue;
      const Area strip = laneRowArea(arrangement, row, lane);
      if (strip.y + strip.height < frame.lanes.y ||
          strip.y > frame.lanes.y + frame.lanes.height)
        continue;
      if (!shown) shown = previewed(track, laneDrag);
      // On the scale its lane's line is drawn on.
      drawCurve(draw, *timing, *shown, shown->controls[index],
                laneScale(track.controls[index]), strip, arrangement.timeline);
    }
  }
  draw->PopClipRect();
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
          slider("##depth", "depth", target, scale, *value, std::nullopt,
                 depth->units, at.depth, *found, playhead);
        }
      }
      const auto setting = [&](SliderTarget::Kind kind) {
        return SliderTarget{kind, track.id, control.name, modulator.number};
      };
      if (modulator.kind == "lfo") {
        if (const ControlView* rate = controlNamed(track, modulator.rate)) {
          if (const auto value = shownValue(*rate, playhead))
            slider("##rate", "rate", {SliderTarget::Kind::Control, track.id, rate->name},
                   rateScale(*rate), *value, std::nullopt, rate->units, at.rate,
                   *found, playhead);
        }
        wave(at.wave, *found);
        unit(at.unit, *found, playhead);
        // Its length, in the unit it shows, read as `mod length` writes it.
        const LfoLength length = lengthShown(*found);
        slider("##length", "length", setting(SliderTarget::Kind::Length),
               lengthScale(length.milliseconds), length.amount, lengthWordShown(*found),
               "", at.length, *found, playhead, [milliseconds = length.milliseconds](
                   const std::string& text) { return typedLength(milliseconds, text); });
        slider("##phase", "phase", setting(SliderTarget::Kind::Phase), phaseScale(),
               modulator.phase, std::nullopt, "degrees", at.phase,
               *found, playhead);
      } else if (modulator.kind == "follower") {
        slider("##attack", "attack", setting(SliderTarget::Kind::Attack), timeScale(),
               modulator.attack, std::nullopt, "ms", at.attack, *found,
               playhead);
        slider("##release", "release", setting(SliderTarget::Kind::Release), timeScale(),
               modulator.release, std::nullopt, "ms", at.release,
               *found, playhead);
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
