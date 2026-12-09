#include "Selection.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ClipView;
using modular::daw::TrackView;
using modular::daw::ViewData;
using modular::daw::idText;

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

bool inView(const ViewData& view, const Pick& pick) {
  for (const TrackView& track : view.tracks) {
    if (track.id != pick.track) continue;
    if (pick.clip == modular::kNoNode) return true;
    return std::any_of(track.clips.begin(), track.clips.end(),
                       [&](const ClipView& clip) { return clip.id == pick.clip; });
  }
  return false;
}

// Where the rows' own pixels begin: the first row's top as the arrangement now
// scrolls them.
float rowsTop(const ArrangementView& view) {
  return view.frame.lanes.y - view.rowScroll;
}

} // namespace

std::string clipsRemoveLine(const std::vector<Pick>& clips) {
  std::string line = "clip remove";
  for (const Pick& clip : clips)
    line += ' ' + idText(clip.track) + ' ' + idText(clip.clip);
  return line;
}

bool ArrangementSelection::holds(const Pick& clip) const {
  return std::find(clips_.begin(), clips_.end(), clip) != clips_.end();
}

void ArrangementSelection::clear() {
  current_ = {};
  clips_.clear();
}

void ArrangementSelection::trackAlone(NodeId track) {
  current_ = {track, modular::kNoNode};
  clips_.clear();
}

void ArrangementSelection::only(const Pick& clip) {
  current_ = clip;
  clips_ = {clip};
}

void ArrangementSelection::toggle(const Pick& clip) {
  if (holds(clip)) {
    clips_.erase(std::find(clips_.begin(), clips_.end(), clip));
    current_ = clips_.empty() ? Pick{} : clips_.back();
    return;
  }
  clips_.push_back(clip);
  current_ = clip;
}

void ArrangementSelection::box(const std::vector<Pick>& clips, bool add) {
  if (!add) clear();
  for (const Pick& clip : clips)
    if (!holds(clip)) toggle(clip);
}

void ArrangementSelection::rightClick(const Pick& clip) {
  if (!holds(clip)) only(clip);
}

void ArrangementSelection::keepOnly(const ViewData& view) {
  std::erase_if(clips_, [&](const Pick& clip) { return !inView(view, clip); });
  if (inView(view, current_)) return;
  current_ = clips_.empty() ? Pick{} : clips_.back();
}

std::optional<std::string> ArrangementSelection::removeLine() const {
  if (!clips_.empty()) return clipsRemoveLine(clips_);
  if (current_.track != modular::kNoNode) return trackRemoveLine(current_.track);
  return std::nullopt;
}

std::vector<Pick> clipsIn(const ArrangementView& view, const ViewData& data,
                          const Area& box) {
  const Area& lanes = view.frame.lanes;
  const float left = std::max(box.x, lanes.x);
  const float top = std::max(box.y, lanes.y);
  const float right = std::min(box.x + box.width, lanes.x + lanes.width);
  const float bottom = std::min(box.y + box.height, lanes.y + lanes.height);
  std::vector<Pick> touched;
  if (right < left || bottom < top) return touched;
  for (std::size_t row = 0; row < data.tracks.size(); ++row) {
    const TrackView& track = data.tracks[row];
    for (const ClipView& clip : track.clips) {
      const Area area = clipArea(view, row, clip);
      if (left < area.x + area.width && right >= area.x && top < area.y + area.height &&
          bottom >= area.y)
        touched.push_back({track.id, clip.id});
    }
  }
  return touched;
}

bool ClipBox::press(const ArrangementView& view, const ViewData& data, float x, float y,
                    bool add) {
  *this = ClipBox{};
  if (!inside(view.frame.lanes, x, y)) return false;
  if (hitTest(view, data, x, y).kind == Hit::Kind::Clip) return false;
  pressed_ = true;
  add_ = add;
  pressX_ = x;
  pressY_ = y;
  fromBeat_ = toBeat_ = view.timeline.beat(x);
  fromDown_ = toDown_ = y - rowsTop(view);
  return true;
}

void ClipBox::move(const ArrangementView& view, const ViewData& data, float x, float y) {
  if (!pressed_) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  toBeat_ = view.timeline.beat(x);
  toDown_ = y - rowsTop(view);
  touched_ = clipsIn(view, data, area(view));
}

void ClipBox::release(ArrangementSelection& selection) {
  if (dragging_) selection.box(touched_, add_);
  *this = ClipBox{};
}

Area ClipBox::area(const ArrangementView& view) const {
  const float from = view.timeline.x(fromBeat_);
  const float to = view.timeline.x(toBeat_);
  const float top = rowsTop(view);
  return {std::min(from, to), top + std::min(fromDown_, toDown_), std::abs(to - from),
          std::abs(toDown_ - fromDown_)};
}

} // namespace daw_gui
