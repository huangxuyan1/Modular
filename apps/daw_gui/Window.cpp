#include "Window.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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

// The titles of the unsaved-changes question and of the track forms.
constexpr char kQuestion[] = "Unsaved changes";
constexpr char kAddTrack[] = "Add track";
constexpr char kTrackSound[] = "Track sound";

// Colours: a failed command's reply, a clip, a selected clip or header, a
// clip's notes in miniature, a header marked with a problem, where a dragged
// header would land, and the playhead.
constexpr ImVec4 kErrorColour{1.0f, 0.45f, 0.4f, 1.0f};
constexpr ImU32 kClipColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedClipColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kClipEdgeColour = IM_COL32(20, 30, 45, 255);
constexpr ImU32 kMiniatureColour = IM_COL32(205, 220, 240, 150);
constexpr ImU32 kSelectedHeaderColour = IM_COL32(52, 70, 98, 255);
constexpr ImU32 kProblemColour = IM_COL32(245, 175, 70, 255);
constexpr ImU32 kLandingColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kPlayheadColour = IM_COL32(240, 90, 80, 255);
// The loop's range on the ruler, on and off, and a range being dragged.
constexpr ImU32 kLoopColour = IM_COL32(230, 160, 60, 120);
constexpr ImU32 kLoopOffColour = IM_COL32(150, 150, 150, 45);
constexpr ImU32 kLoopDragColour = IM_COL32(110, 160, 225, 150);

// Bar numbers on the ruler stand at least this many lines of text apart.
constexpr float kBarLabelLines = 2.5f;
// A name edited in place is at least this many lines of text wide.
constexpr float kRenameLines = 8.0f;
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

std::optional<std::string> choose(
    const std::function<std::optional<std::string>()>& chooser) {
  if (!chooser) return std::nullopt;
  return chooser();
}

// A name typed in the window: a quote cannot be written in a command's word.
int noQuotes(ImGuiInputTextCallbackData* data) { return data->EventChar == '"' ? 1 : 0; }

bool blank(const std::string& text) {
  return text.find_first_not_of(" \t") == std::string::npos;
}

// The row of the track, and the clip of it, the selection names, if both are
// in the view; a selection of a track alone has no clip.
struct Found {
  std::size_t row = 0;
  const TrackView* track = nullptr;
  const ClipView* clip = nullptr;
};
std::optional<Found> locate(const ViewData& view, modular::NodeId track,
                          modular::NodeId clip) {
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const TrackView& candidate = view.tracks[row];
    if (candidate.id != track) continue;
    if (clip == modular::kNoNode) return Found{row, &candidate, nullptr};
    for (const ClipView& each : candidate.clips)
      if (each.id == clip) return Found{row, &candidate, &each};
  }
  return std::nullopt;
}

// How a track's row is drawn besides its view data.
struct TrackLook {
  bool selected = false;                     // its header is selected
  modular::NodeId selectedClip = modular::kNoNode;
  std::vector<const ProblemView*> problems;  // those concerning it
  const Drag* drag = nullptr;                // a clip of it may be dragged
  const ClipEdit* edit = nullptr;            // or trimmed, or copied to it
};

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

// The loop's range across the ruler, a band between two edges, and how a drag
// across the ruler would set it.
void drawLoop(ImDrawList* draw, const ArrangementView& view,
              const modular::daw::TransportView& transport, const RulerDrag& drag) {
  const auto band = [&](double start, double end, ImU32 colour) {
    const Area box = loopArea(view, start, end);
    draw->AddRectFilled(topLeft(box), bottomRight(box), colour);
    draw->AddLine({box.x, box.y}, {box.x, box.y + box.height}, colour, 2.0f);
    draw->AddLine({box.x + box.width, box.y}, bottomRight(box), colour, 2.0f);
  };
  if (const auto& loop = transport.loop)
    band(loop->start, loop->end, loop->on ? kLoopColour : kLoopOffColour);
  if (drag.dragging() && drag.start() < drag.end())
    band(drag.start(), drag.end(), kLoopDragColour);
}

// A clip with its notes in miniature (miniatureNotes) and its name over them.
void drawClip(ImDrawList* draw, const ArrangementView& view, Area box,
              const ClipView& clip, ImU32 colour) {
  const float inset = ImGui::GetStyle().FramePadding.y / 2;
  box.y += inset;
  box.height -= 2 * inset;
  draw->AddRectFilled(topLeft(box), bottomRight(box), colour);
  Area notes = box;
  notes.y += inset * 2;
  notes.height -= inset * 4;
  for (const Area& note : miniatureNotes(view.timeline, notes, clip))
    draw->AddRectFilled(topLeft(note), {note.x + std::max(note.width, 1.0f),
                                        note.y + std::max(note.height, 1.0f)},
                        kMiniatureColour);
  draw->AddRect(topLeft(box), bottomRight(box), kClipEdgeColour);
  const float left = std::max(box.x, view.frame.lanes.x);
  label({left, box.y, box.x + box.width - left, box.height}, clip.name,
        ImGui::GetColorU32(ImGuiCol_Text));
}

void drawTrack(ImDrawList* draw, const ArrangementView& view, std::size_t row,
               const TrackView& track, const TrackLook& look) {
  const ArrangementFrame& frame = view.frame;
  const Area strip = rowArea(view, row);
  const Area header{frame.headers.x, strip.y, frame.headers.width, strip.height};
  draw->AddRectFilled(topLeft(header), bottomRight(header),
                      look.selected ? kSelectedHeaderColour
                                    : ImGui::GetColorU32(ImGuiCol_FrameBg));
  draw->AddLine({header.x, header.y + header.height},
                {strip.x + strip.width, header.y + header.height},
                ImGui::GetColorU32(ImGuiCol_Separator));
  const float second = ImGui::GetTextLineHeightWithSpacing();
  if (look.problems.empty()) {
    label(header, track.name, ImGui::GetColorU32(ImGuiCol_Text));
    label(header, track.instrument, ImGui::GetColorU32(ImGuiCol_TextDisabled), second);
  } else {
    // Marked, with the first problem in place of the instrument: a missing
    // soundfont's warning names the file.
    label(header, "! " + track.name, kProblemColour);
    std::string text = look.problems.front()->text;
    if (look.problems.size() > 1)
      text += " (+" + std::to_string(look.problems.size() - 1) + " more)";
    label(header, text, kProblemColour, second);
  }

  // Clips inside the lanes only, later ones on top; a clip being dragged or
  // trimmed is drawn as an outline where it is and whole as it would be, and
  // a copy being dragged whole where it would land.
  draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
  const ClipView* dragged = nullptr;
  const bool trimming = look.edit && look.edit->dragging() &&
                        look.edit->kind() == ClipEdit::Kind::Trim &&
                        look.edit->track() == track.id;
  for (const ClipView& clip : track.clips) {
    const Area box = clipArea(view, row, clip);
    if ((look.drag && look.drag->dragging() && look.drag->kind() == Drag::Kind::Clip &&
         look.drag->track() == track.id && look.drag->clip() == clip.id) ||
        (trimming && look.edit->clip() == clip.id)) {
      dragged = &clip;
      draw->AddRect(topLeft(box), bottomRight(box), kSelectedClipColour);
      continue;
    }
    drawClip(draw, view, box, clip,
             clip.id == look.selectedClip ? kSelectedClipColour : kClipColour);
  }
  if (dragged) {
    ClipView moved = trimming ? look.edit->preview() : *dragged;
    if (!trimming) moved.start = look.drag->start();
    drawClip(draw, view, clipArea(view, row, moved), moved, kSelectedClipColour);
  }
  if (look.edit && look.edit->dragging() && look.edit->kind() == ClipEdit::Kind::Copy &&
      look.edit->to() == track.id) {
    const ClipView& copy = look.edit->preview();
    drawClip(draw, view, clipArea(view, row, copy), copy, kSelectedClipColour);
  }
  draw->PopClipRect();
}

} // namespace

Window::Window(Console& console, FileChoosers choosers)
    : console_(console),
      chooseSoundFont_(choosers.soundFont),
      files_(console, std::move(choosers)),
      mixer_(console),
      piano_(console) {}

void Window::draw() {
  console_.update();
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
  drawTrackForm();
  firstFrame_ = false;
}

void Window::close() { files_.request(FileAction::Close); }

void Window::drop(const std::vector<std::string>& files, float x, float y) {
  if (console_.busy()) return;
  std::vector<std::string> lines;
  for (const std::string& file : files)
    if (const auto line = dropLine(arrangement_, console_.view(), x, y, file))
      lines.push_back(*line);
  if (!lines.empty()) console_.send(lines);
}

bool Window::live() const {
  return console_.busy() || console_.view().transport.playing || mixer_.waiting();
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
  // Space plays and stops unless it is being typed (typing()). Neither key
  // acts during a drag, whose line waits for the release.
  if (!typing() && !pressed() && ImGui::IsKeyPressed(ImGuiKey_Space, false))
    playOrStop();
  // Delete removes the notes selected in the piano roll while it shows, else
  // the selected clip, or the selected track, unless a form is open or
  // anything is being typed, even in an empty prompt.
  if (!ImGui::GetIO().WantTextInput && !form_ && !pressed() &&
      ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
    const bool notesRemoved = pianoOpen_ && piano_.removeSelected();
    if (!notesRemoved) removeSelected();
  }
  editKeys();
}

void Window::removeSelected() {
  if (selection_.track == modular::kNoNode) return;
  send(removeLine(selection_.track, selection_.clip));
}

void Window::drawTransport() {
  const ViewData& view = console_.view();
  const bool idle = !console_.busy();
  const bool playing = view.transport.playing;
  if (ImGui::Button("File")) ImGui::OpenPopup("##file");
  drawFileMenu();
  ImGui::SameLine();
  drawEditMenu();

  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || playing);
  if (ImGui::Button("Play")) send("play");
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || !playing);
  if (ImGui::Button("Stop")) send("stop");
  ImGui::EndDisabled();
  ImGui::SameLine();
  drawUndoRedo();

  // The loop's switch, from the view data. A project whose transport is a bare
  // timer has no loop yet; switching it on gives it one.
  ImGui::SameLine();
  bool looping = view.transport.loop && view.transport.loop->on;
  ImGui::BeginDisabled(!idle || !view.transport.position);
  if (ImGui::Checkbox("Loop", &looping)) send(loopSwitchLine(looping));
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
  // The tracks' and others' rows, and one for the "Add track" button.
  const std::size_t rows = view.tracks.size() + view.others.size() + 1;
  // The project may have lost rows since the last frame.
  scrollRows(arrangement_, 0, rows);
  // A selected clip or track that is gone is no longer selected.
  if (!locate(view, selection_.track, selection_.clip)) selection_ = {};

  // The name being edited, the headers' mixer controls and the button come
  // before the item over the whole arrangement, so the pointer finds them
  // first; the first two are drawn in front of the rows drawn after them.
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->ChannelsSplit(2);
  draw->ChannelsSetCurrent(1);
  drawRename(view);
  mixer_.drawHeaders(arrangement_);
  draw->ChannelsSetCurrent(0);
  drawAddTrack(view);
  // One item over the whole arrangement takes the pointer.
  ImGui::SetCursorScreenPos(origin);
  ImGui::InvisibleButton("##arrangement",
                         ImVec2(std::max(size.x, 1.0f), std::max(size.y, 1.0f)));
  pointer(view, rows);
  drawMenus();

  const ArrangementFrame& frame = arrangement_.frame;
  draw->PushClipRect(topLeft(frame.ruler), bottomRight(frame.lanes), true);
  drawRuler(draw, arrangement_);
  draw->PopClipRect();
  draw->PushClipRect(topLeft(frame.ruler), bottomRight(frame.ruler), true);
  drawLoop(draw, arrangement_, view.transport, ruler_);
  draw->PopClipRect();

  const Area rowsArea{frame.headers.x, frame.headers.y,
                      frame.headers.width + frame.lanes.width, frame.lanes.height};
  draw->PushClipRect(topLeft(rowsArea), bottomRight(rowsArea), true);
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const TrackView& track = view.tracks[row];
    TrackLook look;
    look.selected = track.id == selection_.track && selection_.clip == modular::kNoNode;
    if (track.id == selection_.track) look.selectedClip = selection_.clip;
    for (const ProblemView& problem : view.problems)
      if (problem.track == track.id) look.problems.push_back(&problem);
    look.drag = &drag_;
    look.edit = &edit_;
    drawTrack(draw, arrangement_, row, track, look);
  }
  // Where a dragged header would land: a line on the far edge of the row it
  // is over, as seen from where it came.
  if (drag_.kind() == Drag::Kind::Header && drag_.dragging()) {
    if (const auto from = locate(view, drag_.track(), modular::kNoNode)) {
      const std::size_t to = drag_.place() - 1;
      const Area strip = rowArea(arrangement_, to);
      const float y = to > from->row ? strip.y + strip.height : strip.y;
      draw->AddLine({rowsArea.x, y}, {rowsArea.x + rowsArea.width, y}, kLandingColour,
                    3.0f);
    }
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
  draw->ChannelsMerge();
}

void Window::pointer(const ViewData& view, std::size_t rows) {
  const ImGuiIO& io = ImGui::GetIO();
  const float x = io.MousePos.x;
  const float y = io.MousePos.y;
  if (ImGui::IsItemActivated()) {
    const Hit hit = hitTest(arrangement_, view, x, y);
    // A click in the arrangement leaves no note selected, so Delete acts here.
    piano_.clearSelection();
    if (hit.kind == Hit::Kind::Ruler) {
      // A click seeks and a drag sets the loop, on release.
      if (!console_.busy()) ruler_.press(arrangement_, view, x, y);
    } else if (hit.kind == Hit::Kind::Clip) {
      const TrackView& track = view.tracks[hit.track];
      selection_ = {track.id, track.clips[hit.clip].id};
    } else if (hit.kind == Hit::Kind::Header) {
      selection_ = {view.tracks[hit.track].id, modular::kNoNode};
    } else {
      selection_ = {};
    }
    // A drag starts only when its line could be sent: with Ctrl a copy, on a
    // clip's edge a trim, otherwise a move.
    if (!console_.busy() && !edit_.press(arrangement_, view, x, y, io.KeyCtrl))
      drag_.press(arrangement_, view, x, y);
    // A double click on a clip or a header edits its name in place; on an
    // empty lane it makes a clip there.
    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
      if (hit.kind == Hit::Kind::Clip || hit.kind == Hit::Kind::Header) {
        drag_.cancel();
        edit_.cancel();
        startRename(view, selection_);
      } else if (const auto line = newClipLine(arrangement_, view, x, y)) {
        send(*line);
      }
    }
  }
  if (ImGui::IsItemActive() && pressed()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      drag_.cancel();
      edit_.cancel();
    } else {
      drag_.move(arrangement_, x, y);
      edit_.move(arrangement_, x, y);
    }
  }
  if (ImGui::IsItemActive() && ruler_.pressed()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ruler_.cancel();
    else ruler_.move(arrangement_, x, y);
  }
  if (ImGui::IsItemDeactivated()) {
    if (const auto line = drag_.release()) send(*line);
    if (const auto line = edit_.release()) send(*line);
    if (const auto line = ruler_.release()) send(*line);
  }

  if (!ImGui::IsItemHovered()) return;
  // Over a clip's edge, and while trimming, the pointer shows the edge moves.
  if (edit_.kind() == ClipEdit::Kind::Trim ||
      (!pressed() && edgeAt(arrangement_, view, x, y)))
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  // The right button opens a clip's or a track's menu.
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !console_.busy()) {
    const Hit hit = hitTest(arrangement_, view, x, y);
    if (hit.kind == Hit::Kind::Clip) {
      const TrackView& track = view.tracks[hit.track];
      selection_ = menuTarget_ = {track.id, track.clips[hit.clip].id};
      menuBeat_ = hit.beat;
      ImGui::OpenPopup("##clip menu");
    } else if (hit.kind == Hit::Kind::Header) {
      selection_ = menuTarget_ = {view.tracks[hit.track].id, modular::kNoNode};
      ImGui::OpenPopup("##track menu");
    }
  }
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

void Window::drawMenus() {
  const bool idle = !console_.busy();
  const ViewData& view = console_.view();
  if (ImGui::BeginPopup("##clip menu")) {
    if (ImGui::MenuItem("Rename", nullptr, false, idle)) startRename(view, menuTarget_);
    drawClipEditItems();
    if (ImGui::MenuItem("Remove", "Delete", false, idle))
      send(clipRemoveLine(menuTarget_.track, menuTarget_.clip));
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopup("##track menu")) {
    if (ImGui::MenuItem("Rename", nullptr, false, idle)) startRename(view, menuTarget_);
    if (ImGui::MenuItem("Sound...", nullptr, false, idle))
      startTrackForm(menuTarget_.track);
    if (ImGui::MenuItem("Remove", "Delete", false, idle))
      send(trackRemoveLine(menuTarget_.track));
    ImGui::EndPopup();
  }
}

void Window::startRename(const ViewData& view, Selection target) {
  const auto found = locate(view, target.track, target.clip);
  if (!found) return;
  const std::string& name = found->clip ? found->clip->name : found->track->name;
  rename_ = Rename{target, name, name};
}

void Window::drawRename(const ViewData& view) {
  if (!rename_) return;
  const auto found = locate(view, rename_->target.track, rename_->target.clip);
  if (!found) {
    rename_.reset();
    return;
  }
  // Over the clip, or over the header's name.
  const ArrangementFrame& frame = arrangement_.frame;
  Area box = found->clip ? clipArea(arrangement_, found->row, *found->clip)
                         : rowArea(arrangement_, found->row);
  if (!found->clip) {
    box.x = frame.headers.x;
    box.width = frame.headers.width;
  }
  box.x = std::max(box.x, found->clip ? frame.lanes.x : frame.headers.x);
  ImGui::SetCursorScreenPos({box.x, box.y});
  ImGui::SetNextItemWidth(std::max(box.width, ImGui::GetFontSize() * kRenameLines));
  if (rename_->focus) {
    ImGui::SetKeyboardFocusHere();
    rename_->focus = false;
  }
  // Escape drops the edit; it is seen before the field takes it.
  const ImGuiID id = ImGui::GetID("##rename");
  const bool cancelled =
      ImGui::GetActiveID() == id && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  const bool entered = ImGui::InputText(
      "##rename", &rename_->text,
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll |
          ImGuiInputTextFlags_CallbackCharFilter,
      noQuotes);
  if (!cancelled && !entered && !ImGui::IsItemDeactivated()) return;
  const Rename done = *rename_;
  rename_.reset();
  if (cancelled || done.text == done.was || blank(done.text)) return;
  send(renameLine(done.target.track, done.target.clip, done.text));
}

void Window::drawAddTrack(const ViewData& view) {
  // Below the last row, while that is in view.
  const ArrangementFrame& frame = arrangement_.frame;
  const Area strip = rowArea(arrangement_, view.tracks.size() + view.others.size());
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  const float top = strip.y + padding.y;
  const float bottom = frame.lanes.y + frame.lanes.height;
  if (top < frame.lanes.y || top + ImGui::GetFrameHeight() > bottom) return;
  ImGui::SetCursorScreenPos({frame.headers.x + padding.x, top});
  ImGui::BeginDisabled(console_.busy());
  if (ImGui::Button(kAddTrack)) startTrackForm(modular::kNoNode);
  ImGui::EndDisabled();
}

void Window::startTrackForm(modular::NodeId track) {
  const auto file = choose(chooseSoundFont_);
  if (!file) return;
  if (track == modular::kNoNode)
    form_ = TrackForm{track, nameFromFile(*file), *file, "0:0"};
  else
    form_ = TrackForm{track, "", *file, ""};
}

void Window::drawTrackForm() {
  if (!form_) return;
  const bool adding = form_->track == modular::kNoNode;
  const char* title = adding ? kAddTrack : kTrackSound;
  if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (!ImGui::BeginPopupModal(title, nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize |
                                  ImGuiWindowFlags_NoSavedSettings))
    return;
  // Escape in a field only leaves the field; otherwise it cancels the form.
  const bool editing = ImGui::IsAnyItemActive();
  ImGui::AlignTextToFramePadding();
  ImGui::Text("Soundfont: %s", form_->file.c_str());
  ImGui::SameLine();
  if (ImGui::Button("Choose...")) {
    if (const auto file = choose(chooseSoundFont_)) form_->file = *file;
  }
  if (adding)
    ImGui::InputText("Name", &form_->name, ImGuiInputTextFlags_CallbackCharFilter,
                     noQuotes);
  ImGui::InputTextWithHint("Preset", adding ? "0:0" : "the track's own", &form_->preset);
  ImGui::TextDisabled("A preset is program or bank:program.");

  bool done = false;
  ImGui::BeginDisabled(console_.busy() || (adding && blank(form_->name)));
  if (ImGui::Button("OK")) {
    send(adding ? trackAddLine(form_->name, form_->file, form_->preset)
                : trackSoundLine(form_->track, form_->file, form_->preset));
    done = true;
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  const bool escape = !editing && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
  if (ImGui::Button("Cancel") || escape) done = true;
  if (done) {
    form_.reset();
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

void Window::drawBottomPane() {
  pianoOpen_ = false;
  if (!ImGui::BeginTabBar("##panes")) return;
  if (ImGui::BeginTabItem("Piano roll")) {
    pianoOpen_ = true;
    piano_.draw(selection_.track, selection_.clip);
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("Mixer")) {
    mixer_.drawPane();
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
  // The prompt fills the row but for Copy lines at its end.
  const char* copy = "Copy lines";
  const float copyWidth =
      ImGui::CalcTextSize(copy).x + 2 * ImGui::GetStyle().FramePadding.x;
  ImGui::SetNextItemWidth(-(copyWidth + ImGui::GetStyle().ItemSpacing.x));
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

  // The lines sent, as a script for daw_cli --script, onto the clipboard.
  ImGui::SameLine();
  const auto& entries = console_.entries();
  const bool none = std::none_of(entries.begin(), entries.end(),
                                 [](const ConsoleEntry& entry) { return !entry.failed; });
  ImGui::BeginDisabled(none);
  if (ImGui::Button(copy)) {
    ImGui::SetClipboardText(console_.script().c_str());
    focusPrompt_ = true;
  }
  ImGui::EndDisabled();
}

void Window::drawStatus() {
  if (console_.busy()) {
    ImGui::TextUnformatted("Working...");
    return;
  }
  // The last line's `error:`, if the session refused it.
  const auto& entries = console_.entries();
  if (!entries.empty() && entries.back().failed) {
    const std::string& reply = entries.back().reply;
    const std::string error = reply.substr(0, reply.find('\n'));
    ImGui::TextColored(kErrorColour, "%s", error.c_str());
    ImGui::SameLine();
  }
  const auto& problems = console_.view().problems;
  std::size_t violations = 0, warnings = 0;
  for (const ProblemView& problem : problems)
    ++(problem.kind == ProblemView::Kind::Violation ? violations : warnings);
  if (violations + warnings == 0) {
    ImGui::TextDisabled("Ready");
    return;
  }
  // The count opens the list.
  const std::string count = counted(violations, "violation", "violations") + ", " +
                            counted(warnings, "warning", "warnings");
  if (ImGui::Selectable((count + "###problems").c_str(), false, 0,
                        ImVec2(ImGui::CalcTextSize(count.c_str()).x, 0)))
    ImGui::OpenPopup("##problems");
  if (ImGui::BeginPopup("##problems")) {
    for (const ProblemView& problem : problems) {
      const std::string line =
          std::string(modular::daw::kindWord(problem.kind)) + ": " + problem.text;
      ImGui::TextUnformatted(line.c_str());
    }
    ImGui::EndPopup();
  }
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
