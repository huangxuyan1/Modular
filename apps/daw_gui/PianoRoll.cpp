#include "PianoRoll.h"

#include <algorithm>
#include <cmath>

#include "Gestures.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ClipView;
using modular::daw::NoteView;
using modular::daw::idText;

// The parts' sizes, in lines of text: the keyboard's width and the ruler's
// height. The keyboard takes at most a third of the piano roll.
constexpr float kKeyboardLines = 4.0f;
constexpr float kRulerLines = 1.3f;
constexpr int kKeyCount = kHighestKey + 1;
constexpr int kMiddleC = 60;
// Two notes of one key and channel whose starts are closer than this are the
// same note: a position is typed to a thousandth.
constexpr double kSameStart = 0.0005;

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

double thousandth(double beat) { return std::round(beat * 1000.0) / 1000.0; }

// How far the keys scroll at most: key 0's row ends at the grid's foot.
double mostKeyScroll(const RollView& view) {
  return std::max(0.0, kKeyCount - static_cast<double>(view.frame.grid.height) /
                                       view.keys.pixelsPerKey);
}

// "+" or "-" and the beats, to a thousandth.
std::string changeWord(double change) {
  return (change < 0 ? "-" : "+") + numberText(std::abs(change));
}

std::string noteWords(const char* command, NodeId track, NodeId clip,
                      const std::vector<std::size_t>& numbers) {
  return std::string("note ") + command + ' ' + idText(track) + ' ' + idText(clip) + ' ' +
         noteNumbersText(numbers);
}

// Whether the segment from (x0, y0) to (x1, y1) meets the box, its edges
// included: what is left of the segment once each edge has cut it is not empty.
// A segment of no length is a point.
bool crosses(const Area& box, float x0, float y0, float x1, float y1) {
  double from = 0, to = 1;
  // The segment's points at t, from 0 to 1, with toward * t <= room.
  const auto cut = [&](double toward, double room) {
    if (toward == 0) return room >= 0;
    const double t = room / toward;
    if (toward < 0) from = std::max(from, t);
    else to = std::min(to, t);
    return from <= to;
  };
  const double dx = x1 - x0;
  const double dy = y1 - y0;
  return cut(-dx, x0 - box.x) && cut(dx, box.x + box.width - x0) &&
         cut(-dy, y0 - box.y) && cut(dy, box.y + box.height - y0);
}

} // namespace

float KeyAxis::y(int key) const {
  return top + static_cast<float>((kHighestKey - key - scroll) * pixelsPerKey);
}

int KeyAxis::key(float y) const {
  return kHighestKey -
         static_cast<int>(std::floor((y - top) / pixelsPerKey + scroll));
}

void placeRoll(RollView& view, const Area& area, float line) {
  const float width = std::max(area.width, 0.0f);
  const float height = std::max(area.height, 0.0f);
  const float keyboard = std::min(line * kKeyboardLines, width / 3);
  const float ruler = std::min(line * kRulerLines, height);
  RollFrame& frame = view.frame;
  frame.ruler = {area.x + keyboard, area.y, width - keyboard, ruler};
  frame.keyboard = {area.x, area.y + ruler, keyboard, height - ruler};
  frame.grid = {area.x + keyboard, area.y + ruler, width - keyboard, height - ruler};
  view.timeline.left = frame.grid.x;
  view.keys.top = frame.grid.y;
  view.keys.scroll = std::clamp(view.keys.scroll, 0.0, mostKeyScroll(view));
}

void scrollKeys(RollView& view, float pixels) {
  view.keys.scroll = std::clamp(view.keys.scroll + pixels / view.keys.pixelsPerKey, 0.0,
                                mostKeyScroll(view));
}

void zoomKeysAt(RollView& view, float y, float factor) {
  KeyAxis& keys = view.keys;
  const double under = (y - keys.top) / keys.pixelsPerKey + keys.scroll;
  keys.pixelsPerKey =
      std::clamp(keys.pixelsPerKey * factor, kFewestPixelsPerKey, kMostPixelsPerKey);
  keys.scroll = std::clamp(under - (y - keys.top) / keys.pixelsPerKey, 0.0,
                           mostKeyScroll(view));
}

void zoomRollTime(RollView& view, float factor) {
  const Area& grid = view.frame.grid;
  zoomAt(view.timeline, grid.x + grid.width / 2, factor);
}

void zoomRollKeys(RollView& view, float factor) {
  const Area& grid = view.frame.grid;
  zoomKeysAt(view, grid.y + grid.height / 2, factor);
}

void showClip(RollView& view, const ClipView& clip) {
  Timeline& timeline = view.timeline;
  if (clip.length > 0)
    timeline.pixelsPerBeat =
        std::clamp(static_cast<float>(view.frame.grid.width / clip.length),
                   kFewestPixelsPerBeat, kMostPixelsPerBeat);
  timeline.scroll = std::max(0.0, clip.start);
  int low = kMiddleC, high = kMiddleC;
  if (!clip.notes.empty()) {
    const auto [lowest, highest] = std::minmax_element(
        clip.notes.begin(), clip.notes.end(),
        [](const NoteView& a, const NoteView& b) { return a.key < b.key; });
    low = lowest->key;
    high = highest->key;
  }
  const int middle = (low + high) / 2;
  view.keys.scroll = std::clamp(
      kHighestKey - middle + 0.5 - view.frame.grid.height / 2 / view.keys.pixelsPerKey,
      0.0, mostKeyScroll(view));
}

double contentOrigin(const ClipView& clip) { return clip.start - clip.offset; }

Area noteArea(const RollView& view, const ClipView& clip, const NoteView& note) {
  const double start = contentOrigin(clip) + note.start;
  const float left = view.timeline.x(start);
  return {left, view.keys.y(note.key), view.timeline.x(start + note.length) - left,
          view.keys.pixelsPerKey};
}

RollHit hitRoll(const RollView& view, const ClipView& clip, float x, float y) {
  RollHit hit;
  const RollFrame& frame = view.frame;
  const bool grid = inside(frame.grid, x, y);
  if (!grid && !inside(frame.keyboard, x, y)) return hit;
  hit.key = view.keys.key(y);
  if (hit.key < 0 || hit.key > kHighestKey) return hit;
  if (!grid) {
    hit.kind = RollHit::Kind::Keyboard;
    return hit;
  }
  hit.beat = view.timeline.beat(x);
  hit.kind = RollHit::Kind::Grid;
  for (std::size_t i = clip.notes.size(); i-- > 0;) {
    const NoteView& note = clip.notes[i];
    if (note.key != hit.key) continue;
    const Area area = noteArea(view, clip, note);
    const float right = area.x + area.width;
    if (x < area.x || x >= right) continue;
    hit.note = i;
    const bool end = right - x <= kNoteEndPixels && x >= area.x + area.width / 2;
    hit.kind = end ? RollHit::Kind::NoteEnd : RollHit::Kind::Note;
    return hit;
  }
  return hit;
}

const std::vector<SnapChoice>& snapChoices() {
  using Kind = Grid::Kind;
  static const std::vector<SnapChoice> choices{
      {"Off", {Kind::Off, 0}},         {"1/32", {Kind::Notes, 0.125}},
      {"1/16", {Kind::Notes, 0.25}},   {"1/8", {Kind::Notes, 0.5}},
      {"Beat", {Kind::Beats, 0}},      {"Bar", {Kind::Bars, 0}}};
  return choices;
}

Grid snapGrid(const Snap& snap, const Bars& bars) {
  switch (snap.kind) {
  case Grid::Kind::Notes:
    return Grid::notes(bars, snap.length);
  case Grid::Kind::Beats:
    return Grid::beats(bars);
  case Grid::Kind::Bars:
    return Grid::bars(bars);
  default:
    return Grid::off(bars);
  }
}

std::string keyName(int key) {
  static const char* const names[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                      "F#", "G",  "G#", "A",  "A#", "B"};
  const int octave = key / 12 - 1;
  return names[key % 12] + std::to_string(octave);
}

std::vector<KeyLabel> octaveLabels(const RollView& view, float textHeight) {
  std::vector<KeyLabel> labels;
  const Area& keyboard = view.frame.keyboard;
  const float rowHeight = view.keys.pixelsPerKey;
  for (int key = kHighestKey - kHighestKey % 12; key >= 0; key -= 12) {
    const float top = view.keys.y(key);
    if (top + rowHeight <= keyboard.y || top >= keyboard.y + keyboard.height) continue;
    const float height = std::max(rowHeight, textHeight);
    const Area box{keyboard.x, top + rowHeight - height, keyboard.width, height};
    labels.push_back({key, keyName(key), box});
  }
  return labels;
}

bool blackKey(int key) {
  const int step = key % 12;
  return step == 1 || step == 3 || step == 6 || step == 8 || step == 10;
}

std::string noteNumbersText(std::vector<std::size_t> numbers) {
  std::sort(numbers.begin(), numbers.end());
  numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
  std::string text;
  for (std::size_t i = 0; i < numbers.size();) {
    std::size_t last = i;
    while (last + 1 < numbers.size() && numbers[last + 1] == numbers[last] + 1) ++last;
    if (!text.empty()) text += ',';
    text += std::to_string(numbers[i]);
    if (last > i) text += '-' + std::to_string(numbers[last]);
    i = last + 1;
  }
  return text;
}

std::string noteAddLine(NodeId track, NodeId clip, double beat, double length, int key,
                        const Bars& bars) {
  return "note add " + idText(track) + ' ' + idText(clip) + ' ' +
         positionText(beat, bars) + ' ' + numberText(length) + ' ' + std::to_string(key);
}

std::string noteMoveLine(NodeId track, NodeId clip,
                         const std::vector<std::size_t>& numbers, double beat, int key,
                         const Bars& bars) {
  return noteWords("move", track, clip, numbers) + ' ' + positionText(beat, bars) + ' ' +
         std::to_string(key);
}

std::string noteResizeLine(NodeId track, NodeId clip,
                           const std::vector<std::size_t>& numbers, double length) {
  return noteWords("resize", track, clip, numbers) + ' ' + numberText(length);
}

std::string noteResizeByLine(NodeId track, NodeId clip,
                             const std::vector<std::size_t>& numbers, double change) {
  return noteWords("resize", track, clip, numbers) + ' ' + changeWord(change);
}

std::string noteVelocityLine(NodeId track, NodeId clip,
                             const std::vector<std::size_t>& numbers, int velocity) {
  return noteWords("velocity", track, clip, numbers) + ' ' + std::to_string(velocity);
}

std::string noteRemoveLine(NodeId track, NodeId clip,
                           const std::vector<std::size_t>& numbers) {
  return noteWords("remove", track, clip, numbers);
}

std::string auditionLine(NodeId track, int key) {
  return "audition " + idText(track) + ' ' + std::to_string(key);
}

bool NoteSelection::same(const Mark& mark, const NoteView& note) const {
  return mark.key == note.key && mark.channel == note.channel &&
         std::abs(mark.start - note.start) < kSameStart;
}

bool NoteSelection::holds(const NoteView& note) const {
  return std::any_of(marks_.begin(), marks_.end(),
                     [&](const Mark& mark) { return same(mark, note); });
}

void NoteSelection::add(const NoteView& note) {
  if (!holds(note)) marks_.push_back({note.start, note.key, note.channel});
}

void NoteSelection::toggle(const NoteView& note) {
  if (!holds(note)) {
    add(note);
    return;
  }
  marks_.erase(std::remove_if(marks_.begin(), marks_.end(),
                              [&](const Mark& mark) { return same(mark, note); }),
               marks_.end());
}

void NoteSelection::only(const NoteView& note) {
  marks_.clear();
  add(note);
}

void NoteSelection::onlyNew(double start, int key, int channel) {
  marks_ = {Mark{start, key, channel}};
}

void NoteSelection::shift(double beats, int keys) {
  for (Mark& mark : marks_) {
    mark.start += beats;
    mark.key += keys;
  }
}

std::vector<std::size_t> NoteSelection::numbers(const ClipView& clip) const {
  std::vector<std::size_t> numbers;
  for (const NoteView& note : clip.notes)
    if (holds(note)) numbers.push_back(note.number);
  std::sort(numbers.begin(), numbers.end());
  return numbers;
}

void NoteSelection::keepOnly(const ClipView& clip) {
  const auto gone = [&](const Mark& mark) {
    return std::none_of(clip.notes.begin(), clip.notes.end(),
                        [&](const NoteView& note) { return same(mark, note); });
  };
  marks_.erase(std::remove_if(marks_.begin(), marks_.end(), gone), marks_.end());
}

void NoteDrag::press(const RollView& view, NodeId track, const ClipView& clip,
                     NoteSelection& selection, float x, float y, bool modifier,
                     const Grid& grid) {
  *this = NoteDrag{};
  const RollHit hit = hitRoll(view, clip, x, y);
  const bool onNote =
      hit.kind == RollHit::Kind::Note || hit.kind == RollHit::Kind::NoteEnd;
  if (!onNote && hit.kind != RollHit::Kind::Grid) return;
  if (onNote && modifier) {
    selection.toggle(clip.notes[hit.note]);
    return;
  }
  track_ = track;
  clip_ = clip;
  grid_ = grid;
  pressX_ = x;
  pressY_ = y;
  pressBeat_ = beat_ = hit.beat;
  pressKey_ = pointerKey_ = hit.key;
  if (onNote) {
    const NoteView& note = clip.notes[hit.note];
    if (!selection.holds(note)) selection.only(note);
    kind_ = hit.kind == RollHit::Kind::Note ? Kind::Move : Kind::Resize;
    grabbed_ = hit.note;
    numbers_ = selection.numbers(clip);
    return;
  }
  if (modifier) {
    kind_ = Kind::Box;
    return;
  }
  // Drawing: not before the clip's content begins, where no note can start.
  const double origin = contentOrigin(clip);
  if (hit.beat < origin) {
    *this = NoteDrag{};
    return;
  }
  selection.clear();
  kind_ = Kind::Draw;
  start_ = std::max(grid.down(hit.beat), origin);
  length_ = grid.step(start_);
  key_ = hit.key;
}

void NoteDrag::move(const RollView& view, float x, float y) {
  if (!pressed()) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  beat_ = view.timeline.beat(x);
  pointerKey_ = std::clamp(view.keys.key(y), 0, kHighestKey);
  const double origin = contentOrigin(clip_);
  if (kind_ == Kind::Draw) {
    length_ = std::max(grid_.nearest(beat_) - start_, grid_.step(start_));
    return;
  }
  if (kind_ == Kind::Box) return;
  const NoteView& grabbed = clip_.notes[grabbed_];
  const double grabbedStart = origin + grabbed.start;
  double earliest = grabbed.start, shortestSelected = grabbed.length;
  int lowest = grabbed.key, highest = grabbed.key;
  for (const std::size_t number : numbers_) {
    const NoteView& note = clip_.notes[number - 1];
    earliest = std::min(earliest, note.start);
    shortestSelected = std::min(shortestSelected, note.length);
    lowest = std::min(lowest, note.key);
    highest = std::max(highest, note.key);
  }
  if (kind_ == Kind::Move) {
    const double to = grid_.nearest(grabbedStart + beat_ - pressBeat_);
    beats_ = thousandth(std::max(to - grabbedStart, -earliest));
    keys_ = std::clamp(pointerKey_ - grabbed.key, -lowest, kHighestKey - highest);
    return;
  }
  // Resize: the pressed note's end to the grid line nearest the pointer, and
  // the others by the same change, none shorter than a grid step, the step
  // where the pressed note starts, unless it already was.
  const double shortest = grid_.step(grabbedStart);
  const double length = std::max(grid_.nearest(beat_) - grabbedStart, shortest);
  double change = length - grabbed.length;
  if (numbers_.size() > 1)
    change = std::max(change, std::min(0.0, shortest - shortestSelected));
  change_ = thousandth(change);
}

std::optional<std::string> NoteDrag::release(NoteSelection& selection) {
  if (!pressed()) return std::nullopt;
  std::optional<std::string> line;
  const double origin = contentOrigin(clip_);
  switch (kind_) {
  case Kind::None:
    break;
  case Kind::Draw:
    line = noteAddLine(track_, clip_.id, start_, length_, key_, grid_.barLines());
    selection.onlyNew(start_ - origin, key_, 1);
    break;
  case Kind::Move:
    if (!dragging_) {
      selection.only(clip_.notes[grabbed_]);
    } else if (beats_ != 0 || keys_ != 0) {
      const NoteView& first = clip_.notes[numbers_.front() - 1];
      line = noteMoveLine(track_, clip_.id, numbers_, origin + first.start + beats_,
                          first.key + keys_, grid_.barLines());
      selection.shift(beats_, keys_);
    }
    break;
  case Kind::Resize:
    if (dragging_ && change_ != 0) {
      line = numbers_.size() == 1
                 ? noteResizeLine(track_, clip_.id, numbers_,
                                  clip_.notes[grabbed_].length + change_)
                 : noteResizeByLine(track_, clip_.id, numbers_, change_);
    }
    break;
  case Kind::Box:
    if (dragging_) {
      for (const NoteView& note : clip_.notes) {
        const double start = origin + note.start;
        if (note.key >= boxLow() && note.key <= boxHigh() && start < boxTo() &&
            start + note.length > boxFrom())
          selection.add(note);
      }
    }
    break;
  }
  if (line) pending_ = true;
  else *this = NoteDrag{};
  return line;
}

bool NoteDrag::takes(const NoteView& note) const {
  return (kind_ == Kind::Move || kind_ == Kind::Resize) &&
         std::find(numbers_.begin(), numbers_.end(), note.number) != numbers_.end();
}

void NoteErase::press(const RollView& view, NodeId track, const ClipView& clip, float x,
                      float y) {
  *this = NoteErase{};
  active_ = true;
  track_ = track;
  clip_ = clip;
  lastX_ = x;
  lastY_ = y;
  const RollHit hit = hitRoll(view, clip, x, y);
  if (hit.kind == RollHit::Kind::Note || hit.kind == RollHit::Kind::NoteEnd)
    take(clip.notes[hit.note]);
}

void NoteErase::move(const RollView& view, float x, float y) {
  if (!active_) return;
  // Each note as the grid shows it, cut at the grid's edges.
  const Area& grid = view.frame.grid;
  for (const NoteView& note : clip_.notes) {
    const Area area = noteArea(view, clip_, note);
    const float left = std::max(area.x, grid.x);
    const float top = std::max(area.y, grid.y);
    const float right = std::min(area.x + area.width, grid.x + grid.width);
    const float bottom = std::min(area.y + area.height, grid.y + grid.height);
    if (right < left || bottom < top) continue;
    if (crosses({left, top, right - left, bottom - top}, lastX_, lastY_, x, y))
      take(note);
  }
  lastX_ = x;
  lastY_ = y;
}

std::optional<std::string> NoteErase::release() {
  if (!active_) return std::nullopt;
  if (numbers_.empty()) {
    *this = NoteErase{};
    return std::nullopt;
  }
  active_ = false;
  pending_ = true;
  return noteRemoveLine(track_, clip_.id, numbers_);
}

bool NoteErase::takes(const NoteView& note) const {
  return (active_ || pending_) &&
         std::find(numbers_.begin(), numbers_.end(), note.number) != numbers_.end();
}

void NoteErase::take(const NoteView& note) {
  const auto at = std::lower_bound(numbers_.begin(), numbers_.end(), note.number);
  if (at == numbers_.end() || *at != note.number) numbers_.insert(at, note.number);
}

std::vector<Area> miniatureNotes(const Timeline& timeline, const Area& box,
                                 const ClipView& clip) {
  struct Span {
    double from, to;
    int key;
  };
  std::vector<Span> spans;
  const double origin = contentOrigin(clip);
  const double end = clip.start + clip.length;
  int low = kHighestKey, high = 0;
  for (const NoteView& note : clip.notes) {
    const double start = origin + note.start;
    // Only what the window plays: a note starting before it is not sounded.
    if (start < clip.start || start >= end) continue;
    spans.push_back({start, std::min(start + note.length, end), note.key});
    low = std::min(low, note.key);
    high = std::max(high, note.key);
  }
  std::vector<Area> notes;
  if (spans.empty()) return notes;
  const float row = box.height / static_cast<float>(high - low + 1);
  for (const Span& span : spans) {
    const float left = timeline.x(span.from);
    notes.push_back({left, box.y + static_cast<float>(high - span.key) * row,
                     timeline.x(span.to) - left, row});
  }
  return notes;
}

} // namespace daw_gui
