#include "ClipEdits.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ClipView;
using modular::daw::ViewData;
using modular::daw::idText;

// Grid lines are whole multiples of the grid, so a small tolerance keeps a
// limit that lies on one from being pushed to the next.
constexpr double kOnGrid = 1e-9;

// The first grid line at or after `beat`, the first after it and the last
// before it.
double gridAtOrAfter(double beat, double grid) {
  return std::ceil(beat / grid - kOnGrid) * grid;
}
double gridAfter(double beat, double grid) {
  return std::floor(beat / grid + kOnGrid) * grid + grid;
}
double gridBefore(double beat, double grid) { return gridAtOrAfter(beat, grid) - grid; }

const char* edgeWord(Edge edge) { return edge == Edge::Start ? "start" : "end"; }

} // namespace

std::string clipNewLine(NodeId track, double beat) {
  return "clip new " + idText(track) + ' ' + positionText(beat);
}

std::string clipTrimLine(NodeId track, NodeId clip, Edge edge, double beat) {
  return "clip trim " + idText(track) + ' ' + idText(clip) + ' ' + edgeWord(edge) + ' ' +
         positionText(beat);
}

std::string clipSplitLine(NodeId track, NodeId clip, double beat) {
  return "clip split " + idText(track) + ' ' + idText(clip) + ' ' + positionText(beat);
}

std::string clipCopyLine(NodeId track, NodeId clip, double beat, NodeId to) {
  std::string line =
      "clip copy " + idText(track) + ' ' + idText(clip) + ' ' + positionText(beat);
  if (to != track) line += ' ' + idText(to);
  return line;
}

const ClipView* findClip(const ViewData& data, NodeId track, NodeId clip) {
  for (const auto& each : data.tracks) {
    if (each.id != track) continue;
    for (const ClipView& candidate : each.clips)
      if (candidate.id == clip) return &candidate;
  }
  return nullptr;
}

std::optional<std::string> newClipLine(const ArrangementView& view, const ViewData& data,
                                       float x, float y) {
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Lane) return std::nullopt;
  const double beat = snapDown(hit.beat, gridOf(view.timeline));
  return clipNewLine(data.tracks[hit.track].id, beat);
}

std::optional<std::string> splitLine(NodeId track, const ClipView& clip, double beat) {
  if (beat <= clip.start || beat >= clip.start + clip.length) return std::nullopt;
  return clipSplitLine(track, clip.id, beat);
}

std::string duplicateLine(NodeId track, const ClipView& clip) {
  return clipCopyLine(track, clip.id, clip.start + clip.length, track);
}

std::optional<EdgeHit> edgeAt(const ArrangementView& view, const ViewData& data, float x,
                              float y) {
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Clip) return std::nullopt;
  const Area box = clipArea(view, hit.track, data.tracks[hit.track].clips[hit.clip]);
  const float near = std::min(kEdgePixels, box.width / 3);
  if (x - box.x < near) return EdgeHit{hit.track, hit.clip, Edge::Start};
  if (box.x + box.width - x <= near) return EdgeHit{hit.track, hit.clip, Edge::End};
  return std::nullopt;
}

bool ClipEdit::press(const ArrangementView& view, const ViewData& data, float x, float y,
                     bool copy) {
  *this = ClipEdit{};
  const Hit hit = hitTest(view, data, x, y);
  if (hit.kind != Hit::Kind::Clip) return false;
  if (copy) {
    kind_ = Kind::Copy;
  } else if (const auto edge = edgeAt(view, data, x, y)) {
    kind_ = Kind::Trim;
    edge_ = edge->edge;
  } else {
    return false;
  }
  track_ = to_ = data.tracks[hit.track].id;
  for (const auto& track : data.tracks) tracks_.push_back(track.id);
  from_ = preview_ = data.tracks[hit.track].clips[hit.clip];
  pressX_ = x;
  pressY_ = y;
  grabBeat_ = view.timeline.beat(x);
  return true;
}

void ClipEdit::move(const ArrangementView& view, float x, float y) {
  if (!pressed()) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  const double grid = gridOf(view.timeline);
  const double moved = view.timeline.beat(x) - grabBeat_;
  const double end = from_.start + from_.length;
  preview_ = from_;
  if (kind_ == Kind::Copy) {
    preview_.start = snapNearest(from_.start + moved, grid);
    const auto last = static_cast<long long>(tracks_.size()) - 1;
    const long long row = std::clamp<long long>(rowAt(view, y), 0, last);
    to_ = tracks_[static_cast<std::size_t>(row)];
  } else if (edge_ == Edge::Start) {
    // From where the content begins, and before the end; where no grid line
    // lies between, the edge stays.
    const double first = gridAtOrAfter(from_.start - from_.offset, grid);
    const double last = gridBefore(end, grid);
    if (first > last) return;
    const double start = std::clamp(snapNearest(from_.start + moved, grid), first, last);
    // An edge off the grid never snaps against the pointer's way.
    if ((start - from_.start) * moved < 0) return;
    preview_.start = start;
    preview_.length = end - start;
    preview_.offset = from_.offset + (start - from_.start);
  } else {
    const double at =
        std::max(snapNearest(end + moved, grid), gridAfter(from_.start, grid));
    if ((at - end) * moved < 0) return;
    preview_.length = at - from_.start;
  }
}

std::optional<std::string> ClipEdit::release() {
  if (!pressed()) return std::nullopt;
  std::optional<std::string> line;
  if (kind_ == Kind::Copy && dragging_ &&
      (preview_.start != from_.start || to_ != track_)) {
    line = clipCopyLine(track_, from_.id, preview_.start, to_);
  } else if (kind_ == Kind::Trim && dragging_ && edge_ == Edge::Start &&
             preview_.start != from_.start) {
    line = clipTrimLine(track_, from_.id, edge_, preview_.start);
  } else if (kind_ == Kind::Trim && dragging_ && edge_ == Edge::End &&
             preview_.length != from_.length) {
    line = clipTrimLine(track_, from_.id, edge_, preview_.start + preview_.length);
  }
  if (line) pending_ = true;
  else *this = ClipEdit{};
  return line;
}

void ClipEdit::cancel() {
  if (!pending_) *this = ClipEdit{};
}

void ClipEdit::settle() {
  if (pending_) *this = ClipEdit{};
}

} // namespace daw_gui
