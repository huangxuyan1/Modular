#include "ControllerLane.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

#include "Arrangement.h"
#include "Gestures.h"

namespace daw_gui {

namespace {

using modular::NodeId;
using modular::daw::ClipView;
using modular::daw::ControllerView;
using modular::daw::idText;

constexpr char kPitchBend[] = "pitch-bend";
constexpr char kPressure[] = "pressure";
// Two items whose first messages are closer than this are the same: a position
// is typed to a thousandth.
constexpr double kSameBeat = 0.0005;
constexpr double kNever = std::numeric_limits<double>::infinity();
// A release stops this far before the next press, the finest a position is
// typed: on the press's own beat it would be written after the press, as a
// message added goes after those on its beat, and let the pedal go there.
constexpr double kReleaseGap = 0.001;

// The seven controllers the soundfont hears, with what it makes of each.
struct HeardController {
  const char* controller;
  const char* label;
};
constexpr HeardController kHeard[] = {{"cc1", "cc1 mod wheel"},   {"cc7", "cc7 volume"},
                            {"cc10", "cc10 pan"},       {"cc11", "cc11 expression"},
                            {"cc64", "cc64 sustain"},   {kPitchBend, "pitch-bend"},
                            {kPressure, "pressure"}};

// A controller's place in the controllers' order: cc0 to cc127 by number, then
// the pitch bend and the pressure.
int orderOf(const std::string& controller) {
  if (controller == kPitchBend) return 128;
  if (controller == kPressure) return 129;
  if (controller.size() > 2 && controller.size() <= 5 && controller.rfind("cc", 0) == 0 &&
      std::all_of(controller.begin() + 2, controller.end(),
                  [](char c) { return c >= '0' && c <= '9'; }))
    return std::stoi(controller.substr(2));
  return 130;
}

bool inside(const Area& area, float x, float y) {
  return x >= area.x && x < area.x + area.width && y >= area.y &&
         y < area.y + area.height;
}

double thousandth(double beat) { return std::round(beat * 1000.0) / 1000.0; }

// The controller's messages in the clip, by number.
std::vector<const ControllerView*> messagesOf(const ClipView& clip,
                                              const std::string& controller) {
  std::vector<const ControllerView*> messages;
  for (const ControllerView& message : clip.controllers)
    if (message.controller == controller) messages.push_back(&message);
  return messages;
}

// Whether the clip sends each message: inside its window, its end included, or
// the last of its channel before the window, in force at the window's start,
// as `controllers` marks it "heard at the clip's start".
std::vector<bool> heardOf(const ClipView& clip,
                          const std::vector<const ControllerView*>& messages) {
  std::vector<bool> heard(messages.size());
  bool chased[17] = {}; // by channel, 1 to 16
  for (std::size_t i = messages.size(); i-- > 0;) {
    const ControllerView& message = *messages[i];
    if (message.beat >= clip.offset) {
      heard[i] = message.beat <= clip.offset + clip.length;
      continue;
    }
    const int channel = std::clamp(message.channel, 1, 16);
    if (chased[channel]) continue;
    chased[channel] = true;
    heard[i] = true;
  }
  return heard;
}

std::string controllerWords(const char* command, NodeId track, NodeId clip,
                            const std::string& controller) {
  return std::string("controller ") + command + ' ' + idText(track) + ' ' + idText(clip) +
         ' ' + controller;
}

// Whether the segment from (x0, y0) to (x1, y1) meets the box, its edges
// included, as the piano roll's right button finds the notes it passes over.
bool crosses(const Area& box, float x0, float y0, float x1, float y1) {
  double from = 0, to = 1;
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

// Every message the items hold, ascending.
std::vector<std::size_t> numbersOf(const std::vector<ControllerItem>& items,
                                   const std::vector<std::size_t>& which) {
  std::vector<std::size_t> numbers;
  for (const std::size_t index : which)
    numbers.insert(numbers.end(), items[index].numbers.begin(),
                   items[index].numbers.end());
  std::sort(numbers.begin(), numbers.end());
  numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
  return numbers;
}

} // namespace

bool isPedal(const std::string& controller) { return controller == kPedal; }

int leastControllerValue(const std::string& controller) {
  return controller == kPitchBend ? -8192 : 0;
}

int mostControllerValue(const std::string& controller) {
  return controller == kPitchBend ? 8191 : 127;
}

std::string controllerLabel(const std::string& controller) {
  for (const HeardController& heard : kHeard)
    if (controller == heard.controller) return heard.label;
  return controller;
}

std::vector<ControllerChoice> controllerChoices(const ClipView& clip) {
  std::map<std::pair<int, std::string>, ControllerChoice> choices;
  for (const HeardController& heard : kHeard)
    choices[{orderOf(heard.controller), heard.controller}] = {heard.controller,
                                                               heard.label, 0};
  for (const ControllerView& message : clip.controllers) {
    ControllerChoice& choice = choices[{orderOf(message.controller), message.controller}];
    if (choice.controller.empty())
      choice = {message.controller, controllerLabel(message.controller), 0};
    ++choice.count;
  }
  std::vector<ControllerChoice> list;
  for (auto& [order, choice] : choices) list.push_back(std::move(choice));
  return list;
}

std::string controllerToShow(const ClipView& clip, const std::string& current) {
  if (clip.controllers.empty()) return current;
  for (const ControllerView& message : clip.controllers)
    if (message.controller == current) return current;
  return clip.controllers.front().controller;
}

float ControllerLane::y(double value) const {
  const Area& strip = frame.strip;
  const double least = leastControllerValue(controller);
  const double most = mostControllerValue(controller);
  const float foot = strip.y + strip.height - kValueInset;
  const float span = std::max(strip.height - 2 * kValueInset, 0.0f);
  return foot - static_cast<float>((value - least) / (most - least)) * span;
}

int ControllerLane::value(float y) const {
  const Area& strip = frame.strip;
  const int least = leastControllerValue(controller);
  const int most = mostControllerValue(controller);
  const float foot = strip.y + strip.height - kValueInset;
  const float span = strip.height - 2 * kValueInset;
  if (span <= 0) return least;
  const double share = static_cast<double>(foot - y) / span;
  return std::clamp(static_cast<int>(std::lround(least + share * (most - least))), least,
                    most);
}

void placeRollAndLane(RollView& roll, ControllerLane& lane, const Area& area,
                      float line) {
  const float width = std::max(area.width, 0.0f);
  const float height = std::max(area.height, 0.0f);
  const float lines = lane.folded ? 1.0f : kControllerLaneLines;
  const float laneHeight = std::min(line * lines, height * kControllerLaneShare);
  placeRoll(roll, {area.x, area.y, width, height - laneHeight}, line);
  const float top = area.y + height - laneHeight;
  const float bar = std::min(line, laneHeight);
  ControllerLaneFrame& frame = lane.frame;
  frame.bar = {area.x, top, width, bar};
  frame.scale = {roll.frame.keyboard.x, top + bar, roll.frame.keyboard.width,
                 laneHeight - bar};
  frame.strip = {roll.frame.grid.x, top + bar, roll.frame.grid.width, laneHeight - bar};
}

std::vector<ControllerItem> controllerItems(const ClipView& clip,
                                            const std::string& controller) {
  const auto messages = messagesOf(clip, controller);
  const auto heard = heardOf(clip, messages);
  const double origin = contentOrigin(clip);
  std::vector<ControllerItem> items;
  const auto single = [&](std::size_t i, bool block) {
    const ControllerView& message = *messages[i];
    ControllerItem item;
    item.numbers = {message.number};
    item.from = item.to = origin + message.beat;
    item.value = message.value;
    item.channel = message.channel;
    item.block = item.open = block;
    item.heard = heard[i];
    return item;
  };
  if (!isPedal(controller)) {
    for (std::size_t i = 0; i < messages.size(); ++i) items.push_back(single(i, false));
    return items;
  }
  // A block pressed on each channel, by its index among the items.
  std::map<int, std::size_t> pressed;
  for (std::size_t i = 0; i < messages.size(); ++i) {
    const ControllerView& message = *messages[i];
    const auto block = pressed.find(message.channel);
    if (block == pressed.end()) {
      if (message.value >= kPedalOn) pressed[message.channel] = items.size();
      items.push_back(single(i, message.value >= kPedalOn));
      continue;
    }
    ControllerItem& item = items[block->second];
    item.numbers.push_back(message.number);
    if (message.value >= kPedalOn) {
      item.heard = item.heard || heard[i];
      continue;
    }
    // Its release: a release the clip sends before its window is the pedal let
    // go at its start, so it is no reason to draw the block as heard.
    item.to = origin + message.beat;
    item.open = false;
    pressed.erase(block);
  }
  const double windowEnd = clip.start + clip.length;
  for (const auto& [channel, index] : pressed)
    items[index].to = std::max(items[index].from, windowEnd);
  return items;
}

Area itemArea(const RollView& roll, const ControllerLane& lane,
              const ControllerItem& item) {
  const Area& strip = lane.frame.strip;
  if (item.block) {
    const float left = roll.timeline.x(item.from);
    return {left, strip.y + kValueInset,
            std::max(roll.timeline.x(item.to) - left, kLeastBlockPixels),
            std::max(strip.height - 2 * kValueInset, 0.0f)};
  }
  const float half = kPointPixels / 2;
  return {roll.timeline.x(item.from) - half, lane.y(item.value) - half, kPointPixels,
          kPointPixels};
}

ControllerHit hitControllerLane(const RollView& roll, const ControllerLane& lane,
                                const std::vector<ControllerItem>& items, float x,
                                float y) {
  ControllerHit hit;
  if (!inside(lane.frame.strip, x, y)) return hit;
  hit.kind = ControllerHit::Kind::Strip;
  hit.beat = roll.timeline.beat(x);
  hit.value = lane.value(y);
  for (std::size_t i = items.size(); i-- > 0;) {
    if (items[i].block || !inside(itemArea(roll, lane, items[i]), x, y)) continue;
    hit.kind = ControllerHit::Kind::Item;
    hit.item = i;
    return hit;
  }
  for (std::size_t i = items.size(); i-- > 0;) {
    const ControllerItem& item = items[i];
    if (!item.block) continue;
    const Area area = itemArea(roll, lane, item);
    const float right = area.x + area.width;
    if (x < area.x || x >= right) continue;
    const float middle = area.x + area.width / 2;
    // A narrow block offers its end alone, as a note does, so its left half
    // still moves it.
    const bool start = area.width >= kStartBlockPixels;
    hit.item = i;
    if (!item.open && right - x <= kNoteEndPixels && x >= middle)
      hit.kind = ControllerHit::Kind::End;
    else if (start && x - area.x <= kNoteEndPixels && x < middle)
      hit.kind = ControllerHit::Kind::Start;
    else
      hit.kind = ControllerHit::Kind::Item;
    return hit;
  }
  return hit;
}

std::string controllerAddLine(NodeId track, NodeId clip, const std::string& controller,
                              const std::vector<std::pair<double, int>>& messages,
                              const Bars& bars) {
  std::string line = controllerWords("add", track, clip, controller);
  for (const auto& [beat, value] : messages)
    line += ' ' + positionText(beat, bars) + ' ' + std::to_string(value);
  return line;
}

std::string controllerMoveLine(NodeId track, NodeId clip, const std::string& controller,
                               const std::vector<std::size_t>& numbers, double beat,
                               std::optional<int> value, const Bars& bars) {
  std::string line = controllerWords("move", track, clip, controller) + ' ' +
                     noteNumbersText(numbers) + ' ' + positionText(beat, bars);
  if (value) line += ' ' + std::to_string(*value);
  return line;
}

std::string controllerRemoveLine(NodeId track, NodeId clip, const std::string& controller,
                                 const std::vector<std::size_t>& numbers) {
  return controllerWords("remove", track, clip, controller) + ' ' +
         noteNumbersText(numbers);
}

bool ControllerSelection::same(const Mark& mark, const ClipView& clip,
                               const ControllerItem& item) const {
  return mark.channel == item.channel &&
         std::abs(mark.beat - (item.from - contentOrigin(clip))) < kSameBeat;
}

bool ControllerSelection::holds(const ClipView& clip, const ControllerItem& item) const {
  return std::any_of(marks_.begin(), marks_.end(),
                     [&](const Mark& mark) { return same(mark, clip, item); });
}

void ControllerSelection::add(const ClipView& clip, const ControllerItem& item) {
  if (!holds(clip, item))
    marks_.push_back({item.from - contentOrigin(clip), item.channel});
}

void ControllerSelection::toggle(const ClipView& clip, const ControllerItem& item) {
  if (!holds(clip, item)) {
    add(clip, item);
    return;
  }
  marks_.erase(std::remove_if(marks_.begin(), marks_.end(),
                              [&](const Mark& mark) { return same(mark, clip, item); }),
               marks_.end());
}

void ControllerSelection::only(const ClipView& clip, const ControllerItem& item) {
  marks_.clear();
  add(clip, item);
}

void ControllerSelection::onlyNew(double contentBeat, int channel) {
  marks_ = {Mark{contentBeat, channel}};
}

void ControllerSelection::shift(double beats) {
  for (Mark& mark : marks_) mark.beat += beats;
}

std::vector<std::size_t>
ControllerSelection::numbers(const ClipView& clip,
                             const std::vector<ControllerItem>& items) const {
  std::vector<std::size_t> held;
  for (std::size_t i = 0; i < items.size(); ++i)
    if (holds(clip, items[i])) held.push_back(i);
  return numbersOf(items, held);
}

void ControllerSelection::keepOnly(const ClipView& clip,
                                   const std::vector<ControllerItem>& items) {
  const auto gone = [&](const Mark& mark) {
    return std::none_of(items.begin(), items.end(), [&](const ControllerItem& item) {
      return same(mark, clip, item);
    });
  };
  marks_.erase(std::remove_if(marks_.begin(), marks_.end(), gone), marks_.end());
}

void ControllerDrag::press(const RollView& roll, const ControllerLane& lane,
                           NodeId track, const ClipView& clip,
                           ControllerSelection& selection, float x, float y,
                           bool modifier, const Grid& grid, bool twice) {
  *this = ControllerDrag{};
  auto items = controllerItems(clip, lane.controller);
  const ControllerHit hit = hitControllerLane(roll, lane, items, x, y);
  if (hit.kind == ControllerHit::Kind::Nothing) return;
  const bool onItem = hit.kind != ControllerHit::Kind::Strip;
  if (modifier) {
    if (onItem) selection.toggle(clip, items[hit.item]);
    return;
  }
  track_ = track;
  clip_ = clip;
  controller_ = lane.controller;
  origin_ = contentOrigin(clip);
  grid_ = grid;
  pressX_ = x;
  pressY_ = y;
  pressBeat_ = hit.beat;
  pressValue_ = hit.value;
  for (const ControllerView* message : messagesOf(clip, controller_))
    messages_.push_back({message->beat, message->value});
  items_ = std::move(items);
  // A pedal's items keep their order on their channel, so a block is never
  // split or merged unseen: an item may start where the one before it ends,
  // and its last message may come up to the next one's first, or a thousandth
  // short of a block's press, which a release on its beat would let go.
  const auto gapBefore = [](const ControllerItem& item) {
    return item.block ? kReleaseGap : 0.0;
  };
  const auto lastOf = [&](const ControllerItem& item) {
    return origin_ + messages_[item.numbers.back() - 1].first;
  };
  // The items of the channel either side of a beat, but one.
  const auto between = [&](double beat, int channel, std::size_t except) {
    after_ = origin_;
    before_ = kNever;
    for (std::size_t i = 0; i < items_.size(); ++i) {
      const ControllerItem& item = items_[i];
      if (i == except || item.channel != channel) continue;
      if (item.from <= beat) after_ = std::max(after_, item.to);
      else before_ = std::min(before_, item.from - gapBefore(item));
    }
  };
  if (onItem) {
    const ControllerItem& item = items_[hit.item];
    grabbed_ = hit.item;
    if (hit.kind == ControllerHit::Kind::Start || hit.kind == ControllerHit::Kind::End) {
      const bool start = hit.kind == ControllerHit::Kind::Start;
      kind_ = start ? Kind::Start : Kind::End;
      taken_ = {hit.item};
      between(item.from, item.channel, hit.item);
      beat_ = start ? item.from : item.to;
      selection.only(clip, item);
      return;
    }
    if (!selection.holds(clip, item)) selection.only(clip, item);
    kind_ = Kind::Move;
    for (std::size_t i = 0; i < items_.size(); ++i)
      if (selection.holds(clip, items_[i])) taken_.push_back(i);
    // How far the pedal's items may move and stay between the others.
    fewestBeats_ = -kNever;
    mostBeats_ = kNever;
    if (!isPedal(controller_)) return;
    for (const std::size_t index : taken_) {
      const ControllerItem& moved = items_[index];
      for (std::size_t i = 0; i < items_.size(); ++i) {
        const ControllerItem& other = items_[i];
        if (other.channel != moved.channel ||
            std::find(taken_.begin(), taken_.end(), i) != taken_.end())
          continue;
        if (other.from <= moved.from)
          fewestBeats_ = std::max(fewestBeats_, other.to - moved.from);
        else
          mostBeats_ =
              std::min(mostBeats_, other.from - gapBefore(other) - lastOf(moved));
      }
    }
    return;
  }
  // On empty strip: nothing before the clip's content begins.
  if (hit.beat < origin_) {
    *this = ControllerDrag{};
    return;
  }
  selection.clear();
  if (isPedal(controller_)) {
    kind_ = Kind::Draw;
    between(hit.beat, 1, items_.size());
    beat_ = std::max(grid_.down(hit.beat), after_);
    end_ = std::min(beat_ + grid_.step(beat_), before_);
    return;
  }
  // A value is added by a double click, as a lane's point is.
  if (!twice) {
    *this = ControllerDrag{};
    return;
  }
  kind_ = Kind::Add;
  beat_ = std::max(grid_.nearest(hit.beat), origin_);
  value_ = hit.value;
}

void ControllerDrag::move(const RollView& roll, const ControllerLane& lane, float x,
                          float y) {
  if (!pressed()) return;
  if (!dragging_ && std::hypot(x - pressX_, y - pressY_) < kDragPixels) return;
  dragging_ = true;
  const double beat = roll.timeline.beat(x);
  switch (kind_) {
  case Kind::None:
    return;
  case Kind::Add:
    beat_ = std::max(grid_.nearest(beat), origin_);
    value_ = lane.value(y);
    return;
  case Kind::Draw:
    end_ = std::min(std::max(grid_.nearest(beat), beat_ + grid_.step(beat_)), before_);
    return;
  case Kind::Start:
  case Kind::End: {
    // Never shorter than a grid step, unless the block already was.
    const ControllerItem& item = items_[grabbed_];
    const double least = std::min(grid_.step(item.from), item.to - item.from);
    const double to = grid_.nearest(beat);
    beat_ = kind_ == Kind::Start ? std::min(std::max(to, after_), item.to - least)
                                 : std::max(std::min(to, before_), item.from + least);
    return;
  }
  case Kind::Move:
    break;
  }
  const ControllerItem& grabbed = items_[grabbed_];
  const double to = grid_.nearest(grabbed.from + beat - pressBeat_);
  double earliest = kNever;
  int lowest = mostControllerValue(controller_);
  int highest = leastControllerValue(controller_);
  for (const std::size_t number : numbersOf(items_, taken_)) {
    const auto& [at, value] = messages_[number - 1];
    earliest = std::min(earliest, at);
    lowest = std::min(lowest, value);
    highest = std::max(highest, value);
  }
  beats_ = std::max(to - grabbed.from, -earliest);
  const double fewest = std::max(fewestBeats_, -earliest);
  if (fewest <= mostBeats_) beats_ = std::clamp(beats_, fewest, mostBeats_);
  beats_ = thousandth(beats_);
  // A pedal's items move in time alone; a value moves with the pointer too.
  if (!isPedal(controller_))
    values_ = std::clamp(lane.value(y) - pressValue_,
                         leastControllerValue(controller_) - lowest,
                         mostControllerValue(controller_) - highest);
}

std::optional<std::string> ControllerDrag::release(ControllerSelection& selection) {
  if (!pressed()) return std::nullopt;
  std::optional<std::string> line;
  const NodeId clip = clip_.id;
  switch (kind_) {
  case Kind::None:
    break;
  case Kind::Add:
    line = controllerAddLine(track_, clip, controller_, {{beat_, value_}}, grid_.bars());
    selection.onlyNew(beat_ - origin_, 1);
    break;
  case Kind::Draw:
    if (end_ > beat_) {
      line = controllerAddLine(track_, clip, controller_,
                               {{beat_, kPressValue}, {end_, kReleaseValue}},
                               grid_.bars());
      selection.onlyNew(beat_ - origin_, 1);
    }
    break;
  case Kind::Move:
    if (!dragging_) {
      selection.only(clip_, items_[grabbed_]);
    } else if (beats_ != 0 || values_ != 0) {
      const auto numbers = numbersOf(items_, taken_);
      const auto& [at, value] = messages_[numbers.front() - 1];
      line = controllerMoveLine(track_, clip, controller_, numbers, origin_ + at + beats_,
                                values_ != 0 ? std::optional<int>(value + values_)
                                             : std::nullopt,
                                grid_.bars());
      selection.shift(beats_);
    }
    break;
  case Kind::Start:
  case Kind::End: {
    const ControllerItem& item = items_[grabbed_];
    const bool start = kind_ == Kind::Start;
    if (dragging_ && beat_ != (start ? item.from : item.to)) {
      const std::size_t number = start ? item.numbers.front() : item.numbers.back();
      line = controllerMoveLine(track_, clip, controller_, {number}, beat_, std::nullopt,
                                grid_.bars());
      if (start) selection.onlyNew(beat_ - origin_, item.channel);
    }
    break;
  }
  }
  if (line) pending_ = true;
  else *this = ControllerDrag{};
  return line;
}

bool ControllerDrag::takes(const ControllerItem& item) const {
  if (kind_ != Kind::Move && kind_ != Kind::Start && kind_ != Kind::End) return false;
  return std::any_of(taken_.begin(), taken_.end(), [&](std::size_t index) {
    return items_[index].numbers.front() == item.numbers.front();
  });
}

void ControllerErase::press(const RollView& roll, const ControllerLane& lane,
                            NodeId track, const ClipView& clip, float x, float y) {
  *this = ControllerErase{};
  active_ = true;
  track_ = track;
  clip_ = clip.id;
  controller_ = lane.controller;
  items_ = controllerItems(clip, controller_);
  lastX_ = x;
  lastY_ = y;
  const ControllerHit hit = hitControllerLane(roll, lane, items_, x, y);
  if (hit.kind != ControllerHit::Kind::Nothing && hit.kind != ControllerHit::Kind::Strip)
    taken_.push_back(items_[hit.item].numbers.front());
}

void ControllerErase::move(const RollView& roll, const ControllerLane& lane, float x,
                           float y) {
  if (!active_) return;
  // Each item as the strip shows it, cut at the strip's edges.
  const Area& strip = lane.frame.strip;
  for (const ControllerItem& item : items_) {
    const Area area = itemArea(roll, lane, item);
    const float left = std::max(area.x, strip.x);
    const float top = std::max(area.y, strip.y);
    const float right = std::min(area.x + area.width, strip.x + strip.width);
    const float bottom = std::min(area.y + area.height, strip.y + strip.height);
    if (right < left || bottom < top) continue;
    if (!crosses({left, top, right - left, bottom - top}, lastX_, lastY_, x, y)) continue;
    if (!takes(item)) taken_.push_back(item.numbers.front());
  }
  lastX_ = x;
  lastY_ = y;
}

std::optional<std::string> ControllerErase::release() {
  if (!active_) return std::nullopt;
  std::vector<std::size_t> which;
  for (std::size_t i = 0; i < items_.size(); ++i)
    if (takes(items_[i])) which.push_back(i);
  if (which.empty()) {
    *this = ControllerErase{};
    return std::nullopt;
  }
  active_ = false;
  pending_ = true;
  return controllerRemoveLine(track_, clip_, controller_, numbersOf(items_, which));
}

bool ControllerErase::takes(const ControllerItem& item) const {
  return (active_ || pending_) &&
         std::find(taken_.begin(), taken_.end(), item.numbers.front()) != taken_.end();
}

} // namespace daw_gui
