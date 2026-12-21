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
#include "TempoEdits.h"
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
// The loop's range and its handles, on and off, and a handle being dragged.
constexpr ImU32 kLoopColour = IM_COL32(230, 160, 60, 120);
constexpr ImU32 kLoopOffColour = IM_COL32(150, 150, 150, 45);
constexpr ImU32 kLoopHandleColour = IM_COL32(240, 175, 70, 255);
constexpr ImU32 kLoopHandleOffColour = IM_COL32(170, 170, 170, 140);
constexpr ImU32 kLoopDragColour = IM_COL32(110, 160, 225, 200);
// A box being drawn to select clips: its outline and its fill.
constexpr ImU32 kBoxColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kBoxFillColour = IM_COL32(110, 160, 225, 40);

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

// The width of the transport bar's counter: its longest text up to bar 999 in
// the song's bars, "999.4.4" in 4/4, with every digit the font's widest, since
// the window's font need not give every digit one width.
float counterSlotWidth(const Bars& bars) {
  char widest = '0';
  for (char digit = '1'; digit <= '9'; ++digit)
    if (ImGui::CalcTextSize(&digit, &digit + 1).x >
        ImGui::CalcTextSize(&widest, &widest + 1).x)
      widest = digit;
  std::string longest = longestCounter(bars);
  std::replace_if(
      longest.begin(), longest.end(), [](char c) { return c >= '0' && c <= '9'; },
      widest);
  return ImGui::CalcTextSize(longest.c_str()).x;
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
  std::vector<modular::NodeId> selectedClips; // or a box being drawn touches
  std::vector<const ProblemView*> problems;  // those concerning it
  const Drag* drag = nullptr;                // a clip of it may be dragged
  const ClipEdit* edit = nullptr;            // or trimmed, or copied to it
  // A name sent in place for the track, or for its clip `renamedClip`, shown
  // until the project has been read after its line.
  const std::string* renamed = nullptr;
  modular::NodeId renamedClip = modular::kNoNode;
};

void drawRuler(ImDrawList* draw, const ArrangementView& view, const Bars& bars) {
  const ArrangementFrame& frame = view.frame;
  const Timeline& timeline = view.timeline;
  draw->AddRectFilled(topLeft(frame.ruler), bottomRight(frame.ruler),
                      ImGui::GetColorU32(ImGuiCol_FrameBg));
  // The signature lane under it, which its bar lines cross (WindowSignatures.cpp
  // draws its changes).
  draw->AddRectFilled(topLeft(frame.signatureLane), bottomRight(frame.signatureLane),
                      ImGui::GetColorU32(ImGuiCol_FrameBg, 0.6f));
  // On the song's bars: a faint line for each bar's own beat once it is
  // kBeatLinePixels wide; a line and a number on every bar, or every second or
  // fourth one of a signature when they would crowd.
  const float right = frame.lanes.x + frame.lanes.width;
  const double from = timeline.beat(frame.lanes.x);
  const double to = timeline.beat(right);
  const ImU32 line = ImGui::GetColorU32(ImGuiCol_Separator);
  const ImU32 faint = ImGui::GetColorU32(ImGuiCol_Separator, 0.35f);
  const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
  for (const GridLine& at :
       gridLines(bars, from, to, kBeatLinePixels / timeline.pixelsPerBeat)) {
    if (at.kind == GridLine::Kind::Bar) continue;
    const float x = timeline.x(at.beat);
    draw->AddLine({x, frame.lanes.y}, {x, frame.lanes.y + frame.lanes.height}, faint);
  }
  for (const NumberedBar& bar :
       numberedBars(bars, from, to,
                    ImGui::GetFontSize() * kBarLabelLines / timeline.pixelsPerBeat)) {
    const float x = timeline.x(bar.start);
    draw->AddLine({x, frame.ruler.y}, {x, frame.lanes.y + frame.lanes.height}, line);
    label({x, frame.ruler.y, timeline.x(bar.end) - x, frame.ruler.height},
          std::to_string(bar.bar), text);
  }
}

// The loop's range in the loop strip, a band between its two handles: amber
// while the loop is on, dimmed while it is off, and blue where a handle being
// dragged would put it. Let go, the range stays where the handle put it, in
// the switch's colour, while its line is pending.
void drawLoop(ImDrawList* draw, const ArrangementView& view, const LoopRange& loop,
              const RulerPress& press) {
  // A handle moved, held or let go; and still held.
  const bool moved = press.dragging();
  const bool held = moved && !press.pending();
  const double start = moved ? press.start() : loop.start;
  const double end = moved ? press.end() : loop.end;
  const ImU32 band = held ? kLoopDragColour : loop.on ? kLoopColour : kLoopOffColour;
  const ImU32 handle = held      ? kLoopDragColour
                       : loop.on ? kLoopHandleColour
                                 : kLoopHandleOffColour;
  const Area box = loopArea(view, start, end);
  draw->AddRectFilled(topLeft(box), bottomRight(box), band);
  // Each handle a flag pointing into the range, as wide as half its grip.
  const float reach = kHandlePixels;
  const float top = box.y;
  const float foot = box.y + box.height;
  const float left = box.x;
  const float right = box.x + box.width;
  draw->AddTriangleFilled({left, top}, {left + reach, top}, {left, foot}, handle);
  draw->AddTriangleFilled({right, top}, {right - reach, top}, {right, foot}, handle);
  draw->AddLine({left, top}, {left, foot}, handle, 2.0f);
  draw->AddLine({right, top}, {right, foot}, handle, 2.0f);
}

// The playhead: a head on the ruler below the loop strip, the grip a press on
// the ruler takes, and a line down through the lanes.
void drawPlayhead(ImDrawList* draw, const ArrangementView& view, double beat) {
  const ArrangementFrame& frame = view.frame;
  const float x = view.timeline.x(beat);
  if (x < frame.lanes.x || x >= frame.lanes.x + frame.lanes.width) return;
  const float top = frame.loopStrip.y + frame.loopStrip.height;
  const float foot = frame.ruler.y + frame.ruler.height;
  const float half = (foot - top) / 2;
  draw->AddTriangleFilled({x - half, top}, {x + half, top}, {x, foot}, kPlayheadColour);
  draw->AddLine({x, top}, {x, frame.lanes.y + frame.lanes.height}, kPlayheadColour, 2.0f);
}

// A clip with its notes in miniature (miniatureNotes) and its name over them.
void drawClip(ImDrawList* draw, const ArrangementView& view, Area box,
              const ClipView& clip, ImU32 colour, const std::string& name) {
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
  label({left, box.y, box.x + box.width - left, box.height}, name,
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
  const std::string& name =
      look.renamed && look.renamedClip == modular::kNoNode ? *look.renamed : track.name;
  const auto clipName = [&](const ClipView& clip) -> const std::string& {
    return look.renamed && look.renamedClip == clip.id ? *look.renamed : clip.name;
  };
  if (look.problems.empty()) {
    label(header, name, ImGui::GetColorU32(ImGuiCol_Text));
    label(header, track.instrument, ImGui::GetColorU32(ImGuiCol_TextDisabled), second);
  } else {
    // Marked, with the first problem in place of the instrument: a missing
    // soundfont's warning names the file.
    label(header, "! " + name, kProblemColour);
    std::string text = look.problems.front()->text;
    if (look.problems.size() > 1)
      text += " (+" + std::to_string(look.problems.size() - 1) + " more)";
    label(header, text, kProblemColour, second);
  }

  // Clips inside the lanes only, later ones on top; a clip being dragged or
  // trimmed is drawn as an outline where it is and whole as it would be, and
  // a copy being dragged whole where it would land. Let go, while its line is
  // pending, each is drawn as the line will leave it: the clip whole where it
  // went, with no outline, and the copy as a clip not selected.
  draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
  const ClipView* dragged = nullptr;
  const bool trimming = look.edit && look.edit->dragging() &&
                        look.edit->kind() == ClipEdit::Kind::Trim &&
                        look.edit->track() == track.id;
  const bool moving = look.drag && look.drag->dragging() &&
                      look.drag->kind() == Drag::Kind::Clip &&
                      look.drag->track() == track.id;
  for (const ClipView& clip : track.clips) {
    const Area box = clipArea(view, row, clip);
    if ((moving && look.drag->clip() == clip.id) ||
        (trimming && look.edit->clip() == clip.id)) {
      dragged = &clip;
      const bool pending = moving ? look.drag->pending() : look.edit->pending();
      if (!pending) draw->AddRect(topLeft(box), bottomRight(box), kSelectedClipColour);
      continue;
    }
    const bool selected =
        std::find(look.selectedClips.begin(), look.selectedClips.end(), clip.id) !=
        look.selectedClips.end();
    drawClip(draw, view, box, clip, selected ? kSelectedClipColour : kClipColour,
             clipName(clip));
  }
  if (dragged) {
    ClipView moved = trimming ? look.edit->preview() : *dragged;
    if (!trimming) moved.start = look.drag->start();
    drawClip(draw, view, clipArea(view, row, moved), moved, kSelectedClipColour,
             clipName(moved));
  }
  if (look.edit && look.edit->dragging() && look.edit->kind() == ClipEdit::Kind::Copy &&
      look.edit->to() == track.id) {
    const ClipView& copy = look.edit->preview();
    drawClip(draw, view, clipArea(view, row, copy), copy,
             look.edit->pending() ? kClipColour : kSelectedClipColour, copy.name);
  }
  draw->PopClipRect();
}

} // namespace

Window::Window(Console& console, FileChoosers choosers)
    : console_(console),
      chooseSoundFont_(choosers.soundFont),
      files_(console, std::move(choosers)),
      numbers_(console),
      mixer_(console, numbers_),
      piano_(console),
      lanes_(console),
      modulators_(console, numbers_),
      chain_(console, numbers_, mixer_) {}

void Window::draw() {
  console_.update();
  // Once the console has read the project after every line sent, a drag let go
  // gives way to the view data its line produced.
  if (!console_.busy()) {
    ruler_.settle();
    signatureDrag_.settle();
    drag_.settle();
    edit_.settle();
    numbers_.settle();
    mixer_.settle();
    piano_.settle();
    lanes_.settle();
    modulators_.settle();
    chain_.settle();
    loopSent_.reset();
    tempoSent_.reset();
    nameSent_.reset();
  }
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  layout_ = layoutFrame(viewport->WorkSize.x, viewport->WorkSize.y,
                        ImGui::GetFrameHeight(), pane_);
  keys();
  area("##transport", layout_.transport, [this] { drawTransport(); });
  // After the transport bar, whose buttons are greyed while a line runs and would not
  // hear a press that ends the typing; they act on the release.
  numbers_.begin();
  area("##arrangement", layout_.middle, [this] { drawArrangement(); },
       ImGuiWindowFlags_NoScrollWithMouse);
  area("##bottom", layout_.bottom, [this] { drawBottomPane(); },
       pane_.folded ? ImGuiWindowFlags_NoScrollbar : 0);
  // Notes, or controller items, selected in the piano roll leave no lane's point
  // selected, as a press in the arrangement leaves none of them selected, so
  // Delete takes what was chosen.
  if (pianoOpen_ && piano_.anySelected()) lanes_.clearSelection();
  area("##status", layout_.status, [this] { drawStatus(); });
  drawQuestion();
  drawTrackForm();
  numbers_.end();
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
  return console_.busy() || console_.view().transport.playing || mixer_.waiting() ||
         modulators_.waiting() || chain_.waiting();
}

std::string Window::title() const {
  return windowTitle(console_.file(), console_.unsaved());
}

bool Window::send(const std::string& line) {
  if (console_.busy()) return false;
  console_.send(line);
  return true;
}

std::optional<double> Window::playhead() const {
  if (ruler_.kind() == RulerPress::Kind::Playhead) return ruler_.playhead();
  return console_.view().transport.position;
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
  // Delete, or Backspace as Ableton has it, removes the notes selected in the
  // piano roll while it shows, else the selected clips, or the selected track,
  // unless a form is open or anything is being typed, even in an empty prompt.
  if (!ImGui::GetIO().WantTextInput && !form_ && !pressed() &&
      (ImGui::IsKeyPressed(ImGuiKey_Delete, false) ||
       ImGui::IsKeyPressed(ImGuiKey_Backspace, false)))
    deleteSelected();
  editKeys();
}

bool Window::canDelete() const {
  if (lanes_.canDelete()) return true;
  return (pianoOpen_ && piano_.anySelected()) || !selection_.empty();
}

void Window::deleteSelected() {
  if (pianoOpen_ && piano_.removeSelected()) return;
  if (lanes_.removeSelected()) return;
  if (const auto line = selection_.removeLine()) send(*line);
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
  bool looping = loopSent_.value_or(view.transport.loop && view.transport.loop->on);
  ImGui::BeginDisabled(!idle || !view.transport.position);
  if (ImGui::Checkbox("Loop", &looping) && send(loopSwitchLine(looping)))
    loopSent_ = looping;
  ImGui::EndDisabled();

  // The counter, bar.beat.sixteenth, keeps a slot of one width, so the Tempo
  // field after it stays put whatever it reads up to bar 999. It reads where
  // the playhead shows, the ruler's while it is dragged there.
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  const auto shown = playhead();
  const Bars bars = barsOf(view);
  const std::string counter = shown ? counterText(*shown, bars) : "-";
  const float slotStart = ImGui::GetCursorPosX();
  ImGui::TextUnformatted(counter.c_str());
  ImGui::SetItemTooltip("Bar . Beat . Sixteenth");
  const float slot =
      std::max(counterSlotWidth(bars), ImGui::CalcTextSize(counter.c_str()).x);

  ImGui::SameLine(slotStart + slot, ImGui::GetStyle().ItemSpacing.x);
  ImGui::TextUnformatted("Tempo");
  ImGui::SameLine();
  if (!typingTempo_)
    tempo_ = tempoSent_.value_or(shownTempo(view, playhead()).value_or(0.0));
  ImGui::SetNextItemWidth(ImGui::CalcTextSize("0000.000").x +
                          ImGui::GetStyle().FramePadding.x * 2);
  ImGui::BeginDisabled(!idle || !view.tempo);
  ImGui::InputDouble("##tempo", &tempo_, 0.0, 0.0, "%g");
  typingTempo_ = ImGui::IsItemActive();
  // The right button opens the tempo's menu, which adds and removes its lane.
  if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) tempoMenuAsked_ = true;
  if (view.tempo) ImGui::SetItemTooltip("Right-click for the tempo lane");
  // The tempo is sent once typed, when Enter or a click elsewhere ends it.
  if (ImGui::IsItemDeactivatedAfterEdit() && send("tempo " + numberText(tempo_)))
    tempoSent_ = tempo_;
  ImGui::EndDisabled();

  // Every lane a hand overrides plays again.
  ImGui::SameLine();
  ImGui::BeginDisabled(!idle || !anyOverridden(view));
  if (ImGui::Button("Re-enable all")) send(kLaneEnableAllLine);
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
  place(arrangement_, {origin.x, origin.y, size.x, size.y}, ImGui::GetFrameHeight(),
        view.transport.tempoLane.has_value());
  // Every lane a track has, in a row under it, unless its lanes are folded.
  lanes_.place(arrangement_);
  // The tracks' and others' rows, and one for the "Add track" button.
  const std::size_t rows = view.tracks.size() + view.others.size() + 1;
  // The project may have lost rows since the last frame.
  scrollRows(arrangement_, 0, rows);
  // A selected clip or track that is gone is no longer selected.
  selection_.keepOnly(view);

  // The name being edited, the headers' mixer controls and the button come
  // before the item over the whole arrangement, so the pointer finds them
  // first; the first two are drawn in front of the rows drawn after them.
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->ChannelsSplit(2);
  draw->ChannelsSetCurrent(1);
  drawRename(view);
  drawSignatureForm(view);
  mixer_.drawHeaders(arrangement_, playhead());
  modulators_.drawControls(arrangement_, playhead());
  lanes_.drawButtons(arrangement_);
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
  drawRuler(draw, arrangement_, barsOf(view));
  draw->PopClipRect();
  drawSignatureLane(view);
  // The tempo lane under it, while the song has one.
  lanes_.drawTempo(draw, arrangement_);
  draw->PushClipRect(topLeft(frame.loopStrip), bottomRight(frame.loopStrip), true);
  if (auto loop = shownLoop(view)) {
    if (loopSent_) loop->on = *loopSent_;
    drawLoop(draw, arrangement_, *loop, ruler_);
  }
  draw->PopClipRect();

  const Area rowsArea{frame.headers.x, frame.headers.y,
                      frame.headers.width + frame.lanes.width, frame.lanes.height};
  draw->PushClipRect(topLeft(rowsArea), bottomRight(rowsArea), true);
  for (std::size_t row = 0; row < view.tracks.size(); ++row) {
    const TrackView& track = view.tracks[row];
    TrackLook look;
    const Pick& current = selection_.current();
    look.selected = track.id == current.track && current.clip == modular::kNoNode;
    for (const Pick& clip : selection_.clips())
      if (clip.track == track.id) look.selectedClips.push_back(clip.clip);
    if (box_.dragging())
      for (const Pick& clip : box_.touched())
        if (clip.track == track.id) look.selectedClips.push_back(clip.clip);
    for (const ProblemView& problem : view.problems)
      if (problem.track == track.id) look.problems.push_back(&problem);
    look.drag = &drag_;
    look.edit = &edit_;
    if (nameSent_ && nameSent_->target.track == track.id) {
      look.renamed = &nameSent_->name;
      look.renamedClip = nameSent_->target.clip;
    }
    drawTrack(draw, arrangement_, row, track, look);
  }
  lanes_.draw(draw, arrangement_);
  // Over a control's row, the curve its LFOs make of it.
  modulators_.drawCurves(draw, arrangement_, lanes_.drag());
  modulators_.draw(draw, arrangement_);
  // Where a dragged header would land: a line on the far edge of the row it
  // is over, as seen from where it came.
  if (drag_.kind() == Drag::Kind::Header && drag_.dragging()) {
    if (const auto from = locate(view, drag_.track(), modular::kNoNode)) {
      const std::size_t to = drag_.place() - 1;
      const Area strip = rowArea(arrangement_, to);
      // Below a row, its lanes' rows count with it.
      const float y = to > from->row ? rowArea(arrangement_, to + 1).y : strip.y;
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
  // A box being drawn, inside the lanes.
  if (box_.dragging()) {
    const Area box = box_.area(arrangement_);
    draw->PushClipRect(topLeft(frame.lanes), bottomRight(frame.lanes), true);
    draw->AddRectFilled(topLeft(box), bottomRight(box), kBoxFillColour);
    draw->AddRect(topLeft(box), bottomRight(box), kBoxColour);
    draw->PopClipRect();
  }

  // While the ruler holds the playhead, or its seek is pending, it is drawn
  // where the press puts it.
  if (const auto at = playhead()) drawPlayhead(draw, arrangement_, *at);
  draw->ChannelsMerge();
}

void Window::pointer(const ViewData& view, std::size_t rows) {
  const ImGuiIO& io = ImGui::GetIO();
  const float x = io.MousePos.x;
  const float y = io.MousePos.y;
  if (ImGui::IsItemActivated()) {
    const Hit hit = hitTest(arrangement_, view, x, y);
    const bool twice = ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    // A click in the arrangement leaves no note selected, so Delete acts here.
    piano_.clearSelection();
    ctrlClip_.reset();
    // A press on a lane's row takes a point there; anywhere else, Delete
    // leaves the lanes' points alone.
    // The tempo lane is a lane too.
    const bool automation =
        hit.kind == Hit::Kind::Automation || hit.kind == Hit::Kind::AutomationHeader ||
        hit.kind == Hit::Kind::TempoLane || hit.kind == Hit::Kind::TempoHeader;
    if (!automation) lanes_.clearSelection();
    // What was pressed: a clip, a header, or else empty space.
    Pick pressedOn;
    if (hit.kind == Hit::Kind::Clip || hit.kind == Hit::Kind::Header) {
      const TrackView& track = view.tracks[hit.track];
      pressedOn.track = track.id;
      if (hit.kind == Hit::Kind::Clip) pressedOn.clip = track.clips[hit.clip].id;
    }
    if (hit.kind == Hit::Kind::Ruler) {
      // The playhead, or a loop handle in the loop strip; its line on release.
      if (!console_.busy()) ruler_.press(arrangement_, view, x, y);
    } else if (hit.kind == Hit::Kind::SignatureLane) {
      // A time signature change, moved along the lane; its line on release.
      if (!console_.busy()) signatureDrag_.press(arrangement_, view, x, y);
    } else if (hit.kind == Hit::Kind::Clip) {
      // With Ctrl, the clip joins the selection or leaves it on release.
      if (io.KeyCtrl) ctrlClip_ = pressedOn;
      else selection_.only(pressedOn);
    } else if (hit.kind == Hit::Kind::Header) {
      selection_.trackAlone(pressedOn.track);
    } else if (automation) {
      selection_.clear();
      if (hit.kind == Hit::Kind::Automation || hit.kind == Hit::Kind::TempoLane)
        lanes_.press(arrangement_, hit, x, y, io.KeyCtrl, io.KeyAlt, twice);
    } else if (hit.kind == Hit::Kind::Modulator) {
      // A modulator's row away from its controls selects nothing.
      selection_.clear();
    } else {
      // A press on empty space leaves nothing selected unless Ctrl is held;
      // in the lanes it starts a box, whose clips are selected on release.
      if (!io.KeyCtrl) selection_.clear();
      box_.press(arrangement_, view, x, y, io.KeyCtrl);
    }
    // A drag starts only when its line could be sent: with Ctrl a copy, on a
    // clip's edge a trim, otherwise a move.
    if (!console_.busy() && !edit_.press(arrangement_, view, x, y, io.KeyCtrl))
      drag_.press(arrangement_, view, x, y);
    // A double click on a clip or a header edits its name in place; on an
    // empty lane it makes a clip there; on the signature lane it opens the
    // signature at the bar there for typing. On a control's lane or the tempo's
    // it adds a point, above.
    if (twice) {
      if (hit.kind == Hit::Kind::Clip || hit.kind == Hit::Kind::Header) {
        drag_.cancel();
        edit_.cancel();
        ctrlClip_.reset();
        startRename(view, pressedOn);
      } else if (hit.kind == Hit::Kind::SignatureLane) {
        signatureDrag_.cancel();
        if (const auto target = laneTarget(arrangement_, view, x, y))
          startSignatureForm(*target);
      } else if (const auto line = newClipLine(arrangement_, view, x, y)) {
        box_.cancel();
        send(*line);
      }
    }
  }
  if (ImGui::IsItemActive() && pressed()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      drag_.cancel();
      edit_.cancel();
      box_.cancel();
      ctrlClip_.reset();
      lanes_.cancel();
    } else {
      drag_.move(arrangement_, x, y);
      edit_.move(arrangement_, x, y);
      box_.move(arrangement_, view, x, y);
      lanes_.move(x, y, io.KeyAlt);
    }
  }
  if (ImGui::IsItemActive() && ruler_.pressed()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) ruler_.cancel();
    else ruler_.move(arrangement_, x, y);
  }
  if (ImGui::IsItemActive() && signatureDrag_.pressed()) {
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) signatureDrag_.cancel();
    else signatureDrag_.move(arrangement_, x, y);
  }
  if (ImGui::IsItemDeactivated()) {
    if (ctrlClip_) {
      // A copy dragged selects its source alone, as a press without Ctrl does.
      if (edit_.dragging()) selection_.only(*ctrlClip_);
      else selection_.toggle(*ctrlClip_);
      ctrlClip_.reset();
    }
    // Let go, a drag keeps its preview while its line is pending; one not
    // sent, as while another line runs, ends at once.
    if (const auto line = drag_.release(); line && !send(*line)) drag_.settle();
    if (const auto line = edit_.release(); line && !send(*line)) edit_.settle();
    if (const auto line = ruler_.release(); line && !send(*line)) ruler_.settle();
    if (const auto line = signatureDrag_.release(); line && !send(*line))
      signatureDrag_.settle();
    box_.release(selection_);
    lanes_.release();
  }

  if (!ImGui::IsItemHovered()) return;
  // Over a clip's edge, a loop handle or a time signature change that moves,
  // and while trimming or dragging one, the pointer shows the edge moves.
  const auto marker = markerAt(arrangement_, barsOf(view), x, y);
  const bool edge = edgeAt(arrangement_, view, x, y) ||
                    handleAt(arrangement_, view, x, y) || (marker && *marker > 0);
  if ((edit_.pressed() && edit_.kind() == ClipEdit::Kind::Trim) || ruler_.holdsHandle() ||
      signatureDrag_.pressed() || (!pressed() && edge))
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
  // The right button opens a clip's or a track's menu.
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !console_.busy()) {
    const Hit hit = hitTest(arrangement_, view, x, y);
    if (hit.kind == Hit::Kind::Clip) {
      const TrackView& track = view.tracks[hit.track];
      menuTarget_ = {track.id, track.clips[hit.clip].id};
      selection_.rightClick(menuTarget_);
      menuClips_ = selection_.clips();
      menuBeat_ = hit.beat;
      ImGui::OpenPopup("##clip menu");
    } else if (hit.kind == Hit::Kind::Header) {
      menuTarget_ = {view.tracks[hit.track].id, modular::kNoNode};
      selection_.trackAlone(menuTarget_.track);
      ImGui::OpenPopup("##track menu");
    } else if (hit.kind == Hit::Kind::Automation ||
               hit.kind == Hit::Kind::AutomationHeader ||
               hit.kind == Hit::Kind::TempoLane || hit.kind == Hit::Kind::TempoHeader) {
      lanes_.rightClick(arrangement_, hit, x, y);
    } else if (hit.kind == Hit::Kind::Modulator) {
      modulators_.rightClick(arrangement_, hit);
    } else if (const auto target = laneTarget(arrangement_, view, x, y)) {
      signatureTarget_ = *target;
      ImGui::OpenPopup("##signature menu");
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
  // A control's menu, asked for on a fader or a button.
  if (const auto control = mixer_.takeMenu()) lanes_.openControlMenu(*control);
  // A depth's or a rate's, asked for on its slider in a modulator's row.
  if (const auto control = modulators_.takeMenu()) lanes_.openControlMenu(*control);
  // An instrument's control's, asked for on its slider or button in the Device tab.
  if (const auto control = chain_.takeMenu()) lanes_.openControlMenu(*control);
  // The tempo's, asked for on the Tempo field.
  if (std::exchange(tempoMenuAsked_, false)) lanes_.openControlMenu(tempoLaneKey());
  lanes_.drawMenus();
  modulators_.drawMenus();
  if (ImGui::BeginPopup("##clip menu")) {
    if (ImGui::MenuItem("Rename", nullptr, false, idle)) startRename(view, menuTarget_);
    drawClipEditItems();
    if (ImGui::MenuItem("Remove", "Delete", false, idle))
      send(clipsRemoveLine(menuClips_));
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopup("##track menu")) {
    if (ImGui::MenuItem("Rename", nullptr, false, idle)) startRename(view, menuTarget_);
    if (ImGui::MenuItem("Sound...", nullptr, false, idle))
      startTrackForm(menuTarget_.track);
    if (ImGui::MenuItem("Remove", "Delete", false, idle))
      send(trackRemoveLine(menuTarget_.track));
    // Every control of the track, each with its control's menu.
    ImGui::Separator();
    lanes_.drawControlList(menuTarget_.track);
    ImGui::EndPopup();
  }
  drawSignatureMenu();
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
  if (send(renameLine(done.target.track, done.target.clip, done.text)))
    nameSent_ = NameSent{done.target, done.text};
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
  // The Device tab follows the track selected, shown or not.
  chain_.follow(selection_.current().track);
  drawSplitter();
  // The fold button, then the tabs; a tab clicked opens a folded pane.
  if (ImGui::ArrowButton("##fold", pane_.folded ? ImGuiDir_Up : ImGuiDir_Down))
    pane_.folded = !pane_.folded;
  ImGui::SetItemTooltip(pane_.folded ? "Show the pane" : "Fold the pane away");
  ImGui::SameLine();
  if (!ImGui::BeginTabBar("##panes")) return;
  const bool open = !pane_.folded;
  const auto tab = [this](const char* name, ImGuiTabItemFlags flags = 0) {
    const bool selected = ImGui::BeginTabItem(name, nullptr, flags);
    if (pane_.folded && ImGui::IsItemClicked()) pane_.folded = false;
    return selected;
  };
  if (tab("Piano roll")) {
    pianoOpen_ = open;
    if (open)
      piano_.draw(selection_.current().track, selection_.current().clip, playhead());
    ImGui::EndTabItem();
  }
  // The chain of the track selected, or shown last; its Sound... asks for the
  // track's sound, as the track's menu does.
  if (tab("Device")) {
    if (open) chain_.draw(playhead());
    ImGui::EndTabItem();
  }
  if (const auto track = chain_.takeSound()) startTrackForm(*track);
  if (tab("Mixer")) {
    if (open) mixer_.drawPane(playhead());
    ImGui::EndTabItem();
  }
  // The console is the pane the window opens on.
  if (tab("Console", firstFrame_ ? ImGuiTabItemFlags_SetSelected : 0)) {
    if (open) drawConsole();
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
}

void Window::drawSplitter() {
  // Along the pane's top edge, in its padding: dragged, the pane's top follows
  // the pointer where it took hold. The strip is as wide as the pane, so it
  // reaches past the pane's content into its padding; it takes the pointer but
  // is not laid out, or the pane would hold more than it shows and the wheel
  // would scroll it sideways.
  const ImVec2 work = ImGui::GetMainViewport()->WorkPos;
  const Area& strip = layout_.splitter;
  const ImVec2 cursor = ImGui::GetCursorScreenPos();
  const ImVec2 min{work.x + strip.x, work.y + strip.y};
  const ImVec2 max{min.x + strip.width, min.y + strip.height};
  const ImRect grip(min, max);
  const ImGuiID id = ImGui::GetID("##splitter");
  if (ImGui::ItemAdd(grip, id, nullptr, ImGuiItemFlags_NoNav))
    ImGui::ButtonBehavior(grip, id, nullptr, nullptr);
  const float y = ImGui::GetIO().MousePos.y - work.y;
  if (ImGui::IsItemActivated()) splitterGrab_ = y - strip.y;
  if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left))
    dragSplitter(pane_, layout_, y - splitterGrab_);
  const bool held = ImGui::IsItemActive() || ImGui::IsItemHovered();
  if (held) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
  const float middle = (min.y + max.y) / 2;
  ImGui::GetWindowDrawList()->AddLine(
      {min.x, middle}, {max.x, middle},
      ImGui::GetColorU32(held ? ImGuiCol_SeparatorActive : ImGuiCol_Separator),
      held ? 3.0f : 1.0f);
  ImGui::SetCursorScreenPos({cursor.x, std::max(cursor.y, max.y)});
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
