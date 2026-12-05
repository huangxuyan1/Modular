#include "Gestures.h"

#include <algorithm>
#include <cmath>

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ClipView;
using modular::daw::ViewData;
using modular::daw::idText;

// A preset as the line takes it, or nothing for one left out.
std::string presetWords(const std::string& preset) {
  const auto first = preset.find_first_not_of(" \t");
  if (first == std::string::npos) return {};
  const auto last = preset.find_last_not_of(" \t");
  return ' ' + preset.substr(first, last - first + 1);
}

} // namespace

double gridOf(const Timeline& timeline) {
  return timeline.pixelsPerBeat >= kBeatLinePixels ? 1.0 : kBeatsPerBar;
}

double snapNearest(double beat, double grid) {
  return std::max(0.0, std::round(beat / grid) * grid);
}

double snapDown(double beat, double grid) {
  return std::max(0.0, std::floor(beat / grid) * grid);
}

std::string quotedWord(const std::string& text) {
  std::string word = "\"";
  for (const char c : text)
    if (c != '"') word += c;
  return word + '"';
}

std::string trackAddLine(const std::string& name, const std::string& soundFont,
                         const std::string& preset) {
  return "track add " + quotedWord(name) + ' ' + quotedWord(soundFont) +
         presetWords(preset);
}

std::string trackSoundLine(NodeId track, const std::string& soundFont,
                           const std::string& preset) {
  return "track sound " + idText(track) + ' ' + quotedWord(soundFont) +
         presetWords(preset);
}

std::string trackRenameLine(NodeId track, const std::string& name) {
  return "track rename " + idText(track) + ' ' + quotedWord(name);
}

std::string trackMoveLine(NodeId track, std::size_t place) {
  return "track move " + idText(track) + ' ' + std::to_string(place);
}

std::string trackRemoveLine(NodeId track) { return "track remove " + idText(track); }

std::string clipImportLine(NodeId track, const std::string& midiFile, double beat) {
  return "clip import " + idText(track) + ' ' + quotedWord(midiFile) + ' ' +
         positionText(beat);
}

std::string clipMoveLine(NodeId track, NodeId clip, double beat) {
  return "clip move " + idText(track) + ' ' + idText(clip) + ' ' + positionText(beat);
}

std::string clipRenameLine(NodeId track, NodeId clip, const std::string& name) {
  return "clip rename " + idText(track) + ' ' + idText(clip) + ' ' + quotedWord(name);
}

std::string clipRemoveLine(NodeId track, NodeId clip) {
  return "clip remove " + idText(track) + ' ' + idText(clip);
}

std::string renameLine(NodeId track, NodeId clip, const std::string& name) {
  return clip == modular::kNoNode ? trackRenameLine(track, name)
                                  : clipRenameLine(track, clip, name);
}

std::string removeLine(NodeId track, NodeId clip) {
  return clip == modular::kNoNode ? trackRemoveLine(track) : clipRemoveLine(track, clip);
}

std::string nameFromFile(const std::string& file) {
  // Either separator, whatever the platform, since the path is the user's.
  const auto slash = file.find_last_of("/\\");
  const std::string name = slash == std::string::npos ? file : file.substr(slash + 1);
  const auto dot = name.find_last_of('.');
  return dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
}

std::optional<std::string> dropLine(const ArrangementView& view, const ViewData& data,
                                    float x, float y, const std::string& file) {
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Lane && hit.kind != Hit::Kind::Clip) return std::nullopt;
  return clipImportLine(data.tracks[hit.track].id, file,
                        snapDown(hit.beat, gridOf(view.timeline)));
}

void Drag::press(const ArrangementView& view, const ViewData& data, float x, float y) {
  *this = Drag{};
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Clip && hit.kind != Hit::Kind::Header) return;
  track_ = data.tracks[hit.track].id;
  pressX_ = x;
  pressY_ = y;
  if (hit.kind == Hit::Kind::Clip) {
    const ClipView& clip = data.tracks[hit.track].clips[hit.clip];
    kind_ = Kind::Clip;
    clip_ = clip.id;
    grabBeat_ = hit.beat;
    fromStart_ = start_ = clip.start;
  } else {
    kind_ = Kind::Header;
    fromPlace_ = place_ = hit.track + 1;
    tracks_ = data.tracks.size();
  }
}

void Drag::move(const ArrangementView& view, float x, float y) {
  if (kind_ == Kind::None) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  if (kind_ == Kind::Clip) {
    start_ = snapNearest(fromStart_ + view.timeline.beat(x) - grabBeat_,
                         gridOf(view.timeline));
  } else {
    const long long row = std::clamp<long long>(rowAt(view, y), 0,
                                                static_cast<long long>(tracks_) - 1);
    place_ = static_cast<std::size_t>(row) + 1;
  }
}

std::optional<std::string> Drag::release() {
  std::optional<std::string> line;
  if (kind_ == Kind::Clip && dragging_ && start_ != fromStart_)
    line = clipMoveLine(track_, clip_, start_);
  else if (kind_ == Kind::Header && dragging_ && place_ != fromPlace_)
    line = trackMoveLine(track_, place_);
  *this = Drag{};
  return line;
}

void Drag::cancel() { *this = Drag{}; }

} // namespace daw_gui
