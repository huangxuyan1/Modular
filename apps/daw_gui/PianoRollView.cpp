#include "PianoRollView.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"

namespace daw_gui {

namespace {

using modular::daw::ClipView;
using modular::daw::NoteView;
using modular::daw::TrackView;
using modular::daw::ViewData;

// Colours: a note, a selected one, a note's edge, one the clip's window does
// not play, a black key's row and key, a white key, a key held, the shade over
// time the window does not play and over time before the content begins, a
// selection box and the playhead.
constexpr ImU32 kNoteColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedNoteColour = IM_COL32(235, 160, 70, 255);
constexpr ImU32 kNoteEdgeColour = IM_COL32(20, 30, 45, 255);
constexpr ImU32 kUnheardNoteColour = IM_COL32(64, 104, 160, 110);
constexpr ImU32 kBlackRowColour = IM_COL32(0, 0, 0, 45);
constexpr ImU32 kBlackKeyColour = IM_COL32(30, 30, 34, 255);
constexpr ImU32 kWhiteKeyColour = IM_COL32(220, 220, 222, 255);
constexpr ImU32 kHeldKeyColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kKeyNameColour = IM_COL32(40, 40, 46, 255);
constexpr ImU32 kOutsideColour = IM_COL32(0, 0, 0, 70);
constexpr ImU32 kBeforeContentColour = IM_COL32(0, 0, 0, 130);
constexpr ImU32 kBoxColour = IM_COL32(235, 160, 70, 255);
constexpr ImU32 kPlayheadColour = IM_COL32(240, 90, 80, 255);
// A note the right button has taken, drawn as an outline until the release.
constexpr ImU32 kErasedNoteColour = IM_COL32(240, 90, 80, 255);

// The wheel scrolls this many lines of text a notch, and zooms by this factor.
constexpr float kWheelLines = 3.0f;
constexpr float kWheelZoom = 1.25f;
// Lines of a grid finer than a beat are drawn while they stand this far apart.
constexpr float kSnapLinePixels = 8.0f;
// Bar numbers on the ruler stand at least this many lines of text apart.
constexpr float kBarLabelLines = 2.5f;
// A key's name stands this many pixels in from the keyboard's right edge.
constexpr float kKeyNameInset = 3.0f;

ImVec2 topLeft(const Area& area) { return {area.x, area.y}; }
ImVec2 bottomRight(const Area& area) {
  return {area.x + area.width, area.y + area.height};
}

// Text cut at the box's edges; it goes to the toolkit's text log like any other.
void text(const Area& box, const std::string& words, ImU32 colour) {
  if (box.width <= 0 || box.height <= 0) return;
  ImGui::PushStyleColor(ImGuiCol_Text, colour);
  ImGui::RenderTextClipped(topLeft(box), bottomRight(box), words.data(),
                           words.data() + words.size(), nullptr, ImVec2(0.05f, 0.5f));
  ImGui::PopStyleColor();
}

std::string counted(std::size_t count, const char* one, const char* many) {
  return std::to_string(count) + ' ' + (count == 1 ? one : many);
}

const ClipView* findClip(const ViewData& view, modular::NodeId track,
                         modular::NodeId clip, const TrackView** owner) {
  for (const TrackView& each : view.tracks) {
    if (each.id != track) continue;
    for (const ClipView& candidate : each.clips)
      if (candidate.id == clip) {
        *owner = &each;
        return &candidate;
      }
  }
  return nullptr;
}

} // namespace

bool PianoRollView::send(const std::string& line) {
  if (console_.busy()) return false;
  console_.send(line);
  return true;
}

bool PianoRollView::removeSelected() {
  const TrackView* track = nullptr;
  const ClipView* clip = findClip(console_.view(), track_, clip_, &track);
  if (!clip) return false;
  if (lane_.removeSelected(track->id, *clip)) return true;
  const auto numbers = selection_.numbers(*clip);
  if (numbers.empty()) return false;
  // While a line runs, Delete is taken and the selection kept, as no line can
  // be sent.
  if (console_.busy()) return true;
  send(noteRemoveLine(track->id, clip->id, numbers));
  selection_.clear();
  return true;
}

void PianoRollView::draw(modular::NodeId trackId, modular::NodeId clipId,
                         std::optional<double> playhead) {
  const ViewData& view = console_.view();
  const TrackView* track = nullptr;
  const ClipView* clip = findClip(view, trackId, clipId, &track);
  // Another clip, or none: a drag held or pending, and a velocity sent, were
  // the last clip's, and end.
  if (!clip) {
    // Nothing to show: no clip selected, or it is gone.
    track_ = clip_ = modular::kNoNode;
    selection_.clear();
    drag_ = NoteDrag{};
    erase_ = NoteErase{};
    velocitySent_.reset();
    lane_.show(ClipView{});
    ImGui::TextDisabled("Select a clip in the arrangement to see its notes.");
    return;
  }
  if (clip->id != clip_ || track->id != track_) {
    track_ = track->id;
    clip_ = clip->id;
    selection_.clear();
    drag_ = NoteDrag{};
    erase_ = NoteErase{};
    velocitySent_.reset();
    show_ = true;
    lane_.show(*clip);
  }
  // Between lines, the selection holds only notes the clip has.
  if (!console_.busy()) selection_.keepOnly(*clip);

  drawTopBar(*track, *clip);
  if (ImGui::BeginChild("##roll", ImVec2(0, 0), 0,
                        ImGuiWindowFlags_NoScrollbar |
                            ImGuiWindowFlags_NoScrollWithMouse)) {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size = ImGui::GetContentRegionAvail();
    lane_.place(roll_, {origin.x, origin.y, size.x, size.y}, ImGui::GetFrameHeight());
    if (show_) {
      showClip(roll_, *clip);
      show_ = false;
    }
    pointer(*track, *clip);
    drawGrid(*clip);
    drawNotes(*clip, playhead);
    drawKeyboard();
    // A press in the lane takes the selection from the notes.
    if (lane_.draw(roll_, *track, *clip, playhead, snap_)) selection_.clear();
  }
  ImGui::EndChild();
}

void PianoRollView::drawTopBar(const TrackView& track, const ClipView& clip) {
  const bool idle = !console_.busy();
  ImGui::AlignTextToFramePadding();
  ImGui::Text("%s on %s", clip.name.c_str(), track.name.c_str());

  ImGui::SameLine();
  ImGui::TextUnformatted("Snap");
  ImGui::SameLine();
  const auto& choices = snapChoices();
  const char* current = "Off";
  for (const SnapChoice& choice : choices)
    if (choice.beats == snap_) current = choice.name;
  ImGui::SetNextItemWidth(ImGui::CalcTextSize("Beat").x * 2.5f);
  if (ImGui::BeginCombo("##snap", current)) {
    for (const SnapChoice& choice : choices)
      if (ImGui::Selectable(choice.name, choice.beats == snap_)) snap_ = choice.beats;
    ImGui::EndCombo();
  }
  snapField_ = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y,
                ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y};

  // Zoom by button as by the wheel, around the grid's middle; Fit shows the
  // clip whole again.
  ImGui::SameLine();
  ImGui::TextUnformatted("Time");
  const auto zoomButton = [](const char* label, const char* tip) {
    ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
    const bool pressed = ImGui::Button(label);
    ImGui::SetItemTooltip("%s", tip);
    return pressed;
  };
  if (zoomButton("-##time", "Zoom time out (Ctrl+wheel)"))
    zoomRollTime(roll_, 1 / kZoomButtonFactor);
  if (zoomButton("+##time", "Zoom time in (Ctrl+wheel)"))
    zoomRollTime(roll_, kZoomButtonFactor);
  ImGui::SameLine();
  ImGui::TextUnformatted("Keys");
  if (zoomButton("-##keys", "Zoom the keys out (Alt+wheel)"))
    zoomRollKeys(roll_, 1 / kZoomButtonFactor);
  if (zoomButton("+##keys", "Zoom the keys in (Alt+wheel)"))
    zoomRollKeys(roll_, kZoomButtonFactor);
  ImGui::SameLine();
  if (ImGui::Button("Fit")) show_ = true;
  ImGui::SetItemTooltip("Show the whole clip");

  // The selected notes' velocity, the first's when they differ; a velocity
  // typed is sent for all of them when Enter or a click elsewhere ends it.
  ImGui::SameLine();
  ImGui::TextUnformatted("Velocity");
  ImGui::SameLine();
  // While a move is pending, the selection already names the notes where they
  // go: the notes the move takes stand for them.
  const auto numbers = drag_.pending() && drag_.kind() == NoteDrag::Kind::Move
                           ? drag_.numbers()
                           : selection_.numbers(clip);
  if (!typingVelocity_)
    velocity_ = velocitySent_.value_or(
        numbers.empty() ? 0 : clip.notes[numbers.front() - 1].velocity);
  ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000").x +
                          ImGui::GetStyle().FramePadding.x * 2);
  ImGui::BeginDisabled(!idle || numbers.empty());
  ImGui::InputInt("##velocity", &velocity_, 0, 0);
  typingVelocity_ = ImGui::IsItemActive();
  velocityField_ = {ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y,
                    ImGui::GetItemRectSize().x, ImGui::GetItemRectSize().y};
  if (ImGui::IsItemDeactivatedAfterEdit() && !numbers.empty()) {
    const int velocity = std::clamp(velocity_, 1, 127);
    if (send(noteVelocityLine(track.id, clip.id, numbers, velocity)))
      velocitySent_ = velocity;
  }
  ImGui::EndDisabled();

  // The clip's other messages: its controllers are drawn in the lane below,
  // and any others are kept as they are and not shown.
  ImGui::SameLine();
  const std::size_t hidden = clip.others - std::min(clip.others, clip.controllers.size());
  ImGui::TextDisabled(
      "%s%s", counted(clip.others, "other message", "other messages").c_str(),
      hidden == 0 ? "" : (", " + std::to_string(hidden) + " not editable here").c_str());
}

void PianoRollView::pointer(const TrackView& track, const ClipView& clip) {
  const ImGuiIO& io = ImGui::GetIO();
  const float x = io.MousePos.x;
  const float y = io.MousePos.y;
  const RollFrame& frame = roll_.frame;

  // The keyboard: a press sounds the key under the pointer, once, and only
  // when its line can be sent.
  ImGui::SetCursorScreenPos(topLeft(frame.keyboard));
  ImGui::InvisibleButton("##keyboard", ImVec2(std::max(frame.keyboard.width, 1.0f),
                                               std::max(frame.keyboard.height, 1.0f)));
  if (ImGui::IsItemActivated() && !console_.busy()) {
    const RollHit hit = hitRoll(roll_, clip, x, y);
    if (hit.kind == RollHit::Kind::Keyboard) {
      heldKey_ = hit.key;
      send(auditionLine(track.id, hit.key));
    }
  }
  if (!ImGui::IsItemActive()) heldKey_ = -1;
  bool hovered = ImGui::IsItemHovered();

  // The grid: with the left button drawing, moving and resizing notes, and
  // the box; with the right, removing the notes it passes over.
  ImGui::SetCursorScreenPos(topLeft(frame.grid));
  ImGui::InvisibleButton("##grid",
                         ImVec2(std::max(frame.grid.width, 1.0f),
                                std::max(frame.grid.height, 1.0f)),
                         ImGuiButtonFlags_MouseButtonLeft |
                             ImGuiButtonFlags_MouseButtonRight);
  // A drag starts only when its line could be sent.
  if (ImGui::IsItemActivated() && !console_.busy()) {
    lane_.clearSelection();
    if (GImGui->ActiveIdMouseButton == ImGuiMouseButton_Right)
      erase_.press(roll_, track.id, clip, x, y);
    else
      drag_.press(roll_, track.id, clip, selection_, x, y, io.KeyCtrl, snap_);
  }
  if (ImGui::IsItemActive() && dragging()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      drag_.cancel();
      erase_.cancel();
    } else {
      drag_.move(roll_, x, y);
      erase_.move(roll_, x, y);
    }
  }
  // Let go, a drag keeps its preview while its line is pending; one not sent,
  // as while another line runs, ends at once.
  if (ImGui::IsItemDeactivated()) {
    if (const auto line = drag_.release(selection_); line && !send(*line)) drag_.settle();
    if (const auto line = erase_.release(); line && !send(*line)) erase_.settle();
  }
  hovered = hovered || ImGui::IsItemHovered();

  // The roll keeps every turn of the wheel over it, a drag held or not, from
  // the toolkit, which would hand it on to the pane around the roll (sideways
  // with Shift) and scroll the pane wherever it holds more than it shows. The
  // claim, made while the pointer is over the roll, holds from the next frame.
  if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
    const ImGuiID owner = ImGui::GetID("##wheel");
    ImGui::SetKeyOwner(ImGuiKey_MouseWheelX, owner);
    ImGui::SetKeyOwner(ImGuiKey_MouseWheelY, owner);
  }
  // The wheel scrolls the keys; with Shift, or sideways, it scrolls time; with
  // Ctrl it zooms time and with Alt the keys, around the pointer.
  if (!hovered) return;
  const float step = ImGui::GetTextLineHeight() * kWheelLines;
  if (io.MouseWheel != 0 && io.KeyCtrl)
    zoomAt(roll_.timeline, x, std::pow(kWheelZoom, io.MouseWheel));
  else if (io.MouseWheel != 0 && io.KeyAlt)
    zoomKeysAt(roll_, y, std::pow(kWheelZoom, io.MouseWheel));
  else if (io.MouseWheel != 0 && io.KeyShift)
    scrollBy(roll_.timeline, -io.MouseWheel * step);
  else if (io.MouseWheel != 0)
    scrollKeys(roll_, -io.MouseWheel * step);
  if (io.MouseWheelH != 0) scrollBy(roll_.timeline, -io.MouseWheelH * step);
}

void PianoRollView::drawGrid(const ClipView& clip) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const RollFrame& frame = roll_.frame;
  const Timeline& timeline = roll_.timeline;
  const float right = frame.grid.x + frame.grid.width;
  const float bottom = frame.grid.y + frame.grid.height;

  draw->PushClipRect(topLeft(frame.grid), bottomRight(frame.grid), true);
  draw->AddRectFilled(topLeft(frame.grid), bottomRight(frame.grid),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  // A row per key, the black keys' darker, a line under each B.
  const int top = std::clamp(roll_.keys.key(frame.grid.y), 0, kHighestKey);
  const int foot = std::clamp(roll_.keys.key(bottom - 1), 0, kHighestKey);
  const ImU32 line = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_Separator, 0.35f);
  const ImU32 fainter = ImGui::GetColorU32(ImGuiCol_Separator, 0.15f);
  for (int key = foot; key <= top; ++key) {
    const float y = roll_.keys.y(key);
    if (blackKey(key))
      draw->AddRectFilled({frame.grid.x, y}, {right, y + roll_.keys.pixelsPerKey},
                          kBlackRowColour);
    if (key % 12 == 0)
      draw->AddLine({frame.grid.x, y + roll_.keys.pixelsPerKey},
                    {right, y + roll_.keys.pixelsPerKey}, faint);
  }
  // A line per bar, fainter ones per beat and per grid step while they fit.
  const double step = snap_ > 0 && snap_ < 1 ? snap_ : 1.0;
  const bool steps = step * timeline.pixelsPerBeat >= kSnapLinePixels;
  const bool beats = timeline.pixelsPerBeat >= kSnapLinePixels;
  const auto first = static_cast<long long>(std::floor(timeline.scroll / step));
  for (long long i = first;; ++i) {
    const double beat = static_cast<double>(i) * step;
    const float x = timeline.x(beat);
    if (x >= right) break;
    const bool barLine = std::fmod(beat, kBeatsPerBar) == 0;
    const bool beatLine = std::fmod(beat, 1.0) == 0;
    if (barLine) draw->AddLine({x, frame.grid.y}, {x, bottom}, line);
    else if (beatLine && beats) draw->AddLine({x, frame.grid.y}, {x, bottom}, faint);
    else if (!beatLine && steps) draw->AddLine({x, frame.grid.y}, {x, bottom}, fainter);
  }
  // Shade the time the clip's window does not play, darker before its content.
  const float windowLeft = timeline.x(clip.start);
  const float windowRight = timeline.x(clip.start + clip.length);
  const float contentLeft = timeline.x(contentOrigin(clip));
  draw->AddRectFilled({frame.grid.x, frame.grid.y}, {std::max(frame.grid.x, windowLeft),
                                                     bottom}, kOutsideColour);
  draw->AddRectFilled({frame.grid.x, frame.grid.y}, {std::max(frame.grid.x, contentLeft),
                                                     bottom}, kBeforeContentColour);
  draw->AddRectFilled({std::min(right, windowRight), frame.grid.y}, {right, bottom},
                      kOutsideColour);
  draw->PopClipRect();

  // The ruler: the song's bars, numbered from 1.
  draw->PushClipRect(topLeft(frame.ruler), bottomRight(frame.ruler), true);
  draw->AddRectFilled(topLeft(frame.ruler), bottomRight(frame.ruler),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  const double barWidth = kBeatsPerBar * timeline.pixelsPerBeat;
  int every = 1;
  while (barWidth * every < ImGui::GetFontSize() * kBarLabelLines) every *= 2;
  const auto firstBar =
      static_cast<long long>(std::floor(timeline.scroll / kBeatsPerBar));
  for (long long bar = firstBar;; ++bar) {
    const float x = timeline.x(static_cast<double>(bar) * kBeatsPerBar);
    if (x >= right) break;
    if (bar % every != 0) continue;
    draw->AddLine({x, frame.ruler.y}, {x, frame.ruler.y + frame.ruler.height}, line);
    text({x, frame.ruler.y, static_cast<float>(barWidth * every), frame.ruler.height},
         std::to_string(bar + 1), ImGui::GetColorU32(ImGuiCol_Text));
  }
  draw->PopClipRect();
}

void PianoRollView::drawNotes(const ClipView& clip, std::optional<double> playhead) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const RollFrame& frame = roll_.frame;
  draw->PushClipRect(topLeft(frame.grid), bottomRight(frame.grid), true);
  const double origin = contentOrigin(clip);
  const double windowEnd = clip.start + clip.length;
  // A drag's preview shows while it is dragged, and from the release while its
  // line is pending, so a note drawn by a click shows at once too.
  const bool shown = drag_.dragging() || drag_.pending();
  const NoteDrag::Kind kind = shown ? drag_.kind() : NoteDrag::Kind::None;
  const auto box = [&](Area area, ImU32 fill, bool filled) {
    if (filled) draw->AddRectFilled(topLeft(area), bottomRight(area), fill);
    draw->AddRect(topLeft(area), bottomRight(area), filled ? kNoteEdgeColour : fill);
  };
  for (const NoteView& note : clip.notes) {
    const Area area = noteArea(roll_, clip, note);
    // Taken by the right button: an outline while held, gone once let go.
    if (erase_.takes(note)) {
      if (erase_.active()) box(area, kErasedNoteColour, false);
      continue;
    }
    const double start = origin + note.start;
    const bool heard = start >= clip.start && start < windowEnd;
    const bool selected = selection_.holds(note);
    if ((kind != NoteDrag::Kind::Move && kind != NoteDrag::Kind::Resize) ||
        !drag_.takes(note)) {
      box(area, selected ? kSelectedNoteColour : heard ? kNoteColour : kUnheardNoteColour,
          true);
      continue;
    }
    // A note being moved or resized: an outline where it is while dragged, and
    // whole where it would end up.
    if (!drag_.pending()) box(area, kSelectedNoteColour, false);
    NoteView moved = note;
    if (kind == NoteDrag::Kind::Move) {
      moved.start += drag_.beats();
      moved.key += drag_.keys();
    } else {
      moved.length = std::max(moved.length + drag_.change(), 0.0);
    }
    box(noteArea(roll_, clip, moved), kSelectedNoteColour, true);
  }
  if (kind == NoteDrag::Kind::Draw) {
    NoteView drawn;
    drawn.start = drag_.start() - origin;
    drawn.length = drag_.length();
    drawn.key = drag_.key();
    box(noteArea(roll_, clip, drawn), kSelectedNoteColour, true);
  } else if (kind == NoteDrag::Kind::Box) {
    const float left = roll_.timeline.x(drag_.boxFrom());
    const float top = roll_.keys.y(drag_.boxHigh());
    draw->AddRect({left, top},
                  {roll_.timeline.x(drag_.boxTo()),
                   roll_.keys.y(drag_.boxLow()) + roll_.keys.pixelsPerKey},
                  kBoxColour);
  }
  // The playhead, where the window shows it.
  if (playhead) {
    const float x = roll_.timeline.x(*playhead);
    draw->AddLine({x, frame.ruler.y}, {x, frame.grid.y + frame.grid.height},
                  kPlayheadColour, 2.0f);
  }
  draw->PopClipRect();
}

void PianoRollView::drawKeyboard() {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const Area& keyboard = roll_.frame.keyboard;
  draw->PushClipRect(topLeft(keyboard), bottomRight(keyboard), true);
  // The white keys run on behind the black ones, so a C's name, which may
  // stand over the black key above it, is on white.
  draw->AddRectFilled(topLeft(keyboard), bottomRight(keyboard), kWhiteKeyColour);
  const int top = std::clamp(roll_.keys.key(keyboard.y), 0, kHighestKey);
  const int foot =
      std::clamp(roll_.keys.key(keyboard.y + keyboard.height - 1), 0, kHighestKey);
  for (int key = foot; key <= top; ++key) {
    const Area row{keyboard.x, roll_.keys.y(key), keyboard.width,
                   roll_.keys.pixelsPerKey};
    const bool black = blackKey(key);
    const ImU32 colour = key == heldKey_ ? kHeldKeyColour
                         : black         ? kBlackKeyColour
                                         : kWhiteKeyColour;
    // A black key reaches two thirds across, as on a piano.
    const float width = black ? row.width * 2 / 3 : row.width;
    draw->AddRectFilled({row.x, row.y}, {row.x + width, row.y + row.height}, colour);
    draw->AddLine({row.x, row.y + row.height}, {row.x + row.width, row.y + row.height},
                  kBlackKeyColour);
  }
  // Each octave's C is named, right-aligned where the white keys show, at
  // every zoom (octaveLabels).
  ImGui::PushStyleColor(ImGuiCol_Text, kKeyNameColour);
  for (const KeyLabel& label : octaveLabels(roll_, ImGui::GetFontSize())) {
    const Area& box = label.box;
    ImGui::RenderTextClipped(topLeft(box), {box.x + box.width - kKeyNameInset,
                                            box.y + box.height},
                             label.text.data(), label.text.data() + label.text.size(),
                             nullptr, ImVec2(1.0f, 0.5f));
  }
  ImGui::PopStyleColor();
  draw->PopClipRect();
}

} // namespace daw_gui
