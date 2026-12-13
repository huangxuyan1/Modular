#include "Controllers.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

#include "Notes.h"
#include "Project.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::MidiMsg;
using Entry = ClipNode::Entry;

// The pitch bend's centre: a value is its 14 bits less this.
constexpr int kBendCentre = 8192;

// Where a controller is counted among them all: cc0 to cc127 by their numbers,
// then the pitch bend, then the channel pressure.
constexpr std::size_t kPitchBendPlace = 128;
constexpr std::size_t kPressurePlace = 129;
constexpr std::size_t kPlaces = 130;

// The controller the message sets, if any.
std::optional<Controller> controllerOf(const MidiMsg& message) {
  switch (message.status & 0xf0) {
  case 0xb0: return Controller{Controller::Kind::Change, message.data1};
  case 0xe0: return Controller{Controller::Kind::PitchBend};
  case 0xd0: return Controller{Controller::Kind::Pressure};
  default: return std::nullopt;
  }
}

std::size_t place(Controller controller) {
  switch (controller.kind) {
  case Controller::Kind::Change: return static_cast<std::size_t>(controller.number);
  case Controller::Kind::PitchBend: return kPitchBendPlace;
  case Controller::Kind::Pressure: return kPressurePlace;
  }
  return 0;
}

Controller controllerAt(std::size_t place) {
  if (place == kPitchBendPlace) return {Controller::Kind::PitchBend};
  if (place == kPressurePlace) return {Controller::Kind::Pressure};
  return {Controller::Kind::Change, static_cast<int>(place)};
}

ControllerMessage messageOf(const Entry& entry) {
  const MidiMsg& message = entry.message;
  int value = message.data2;
  if ((message.status & 0xf0) == 0xe0)
    value = (message.data2 << 7 | message.data1) - kBendCentre;
  else if ((message.status & 0xf0) == 0xd0)
    value = message.data1;
  return {entry.beat, value, static_cast<std::uint8_t>((message.status & 15) + 1)};
}

MidiMsg midiOf(Controller controller, const ControllerMessage& message) {
  const auto channel = static_cast<std::uint8_t>(message.channel - 1);
  switch (controller.kind) {
  case Controller::Kind::PitchBend: {
    const int bits = message.value + kBendCentre;
    return {static_cast<std::uint8_t>(0xe0 | channel),
            static_cast<std::uint8_t>(bits & 0x7f), static_cast<std::uint8_t>(bits >> 7)};
  }
  case Controller::Kind::Pressure:
    return {static_cast<std::uint8_t>(0xd0 | channel),
            static_cast<std::uint8_t>(message.value), 0};
  case Controller::Kind::Change: break;
  }
  return {static_cast<std::uint8_t>(0xb0 | channel),
          static_cast<std::uint8_t>(controller.number),
          static_cast<std::uint8_t>(message.value)};
}

// The content's indices of the controller's messages, in number order.
std::vector<std::size_t> indicesOf(const ClipNode& clip, Controller controller) {
  std::vector<std::size_t> indices;
  const auto& entries = clip.entries();
  for (std::size_t i = 0; i < entries.size(); ++i)
    if (controllerOf(entries[i].message) == controller) indices.push_back(i);
  return indices;
}

// The content's indices of the messages the numbers name, each checked.
std::vector<std::size_t> named(const std::vector<std::size_t>& indices,
                               std::span<const std::size_t> numbers) {
  if (numbers.empty()) throw std::invalid_argument("controller: no message named");
  std::vector<std::size_t> picked;
  std::vector<bool> seen(indices.size());
  for (const auto number : numbers) {
    if (number < 1 || number > indices.size())
      throw std::invalid_argument("controller: no message " + std::to_string(number));
    if (seen[number - 1])
      throw std::invalid_argument("controller: message " + std::to_string(number) +
                                  " is named twice");
    seen[number - 1] = true;
    picked.push_back(indices[number - 1]);
  }
  return picked;
}

void checkValue(Controller controller, int value) {
  if (value < leastValue(controller) || value > mostValue(controller))
    throw std::invalid_argument("controller: a value must be from " +
                                std::to_string(leastValue(controller)) + " to " +
                                std::to_string(mostValue(controller)));
}

// A message that can be written: in the content, its value the controller's.
void checkWritable(Controller controller, const ControllerMessage& message) {
  if (!std::isfinite(message.beat) || message.beat < 0)
    throw std::invalid_argument("controller: a message must be where the clip's content "
                                "begins or later");
  checkValue(controller, message.value);
  if (message.channel < 1 || message.channel > 16)
    throw std::invalid_argument("controller: a channel must be from 1 to 16");
}

// After every message on its beat.
void insertAfter(std::vector<Entry>& entries, const Entry& entry) {
  const auto at = std::upper_bound(
      entries.begin(), entries.end(), entry.beat,
      [](double beat, const Entry& each) { return beat < each.beat; });
  entries.insert(at, entry);
}

// The entries but those at `dropped`, in their order.
std::vector<Entry> without(const std::vector<Entry>& entries,
                           const std::vector<std::size_t>& dropped) {
  std::vector<bool> drop(entries.size());
  for (const auto index : dropped) drop[index] = true;
  std::vector<Entry> kept;
  for (std::size_t i = 0; i < entries.size(); ++i)
    if (!drop[i]) kept.push_back(entries[i]);
  return kept;
}

} // namespace

std::optional<Controller> controllerNamed(const std::string& word) {
  if (word == "pitch-bend") return Controller{Controller::Kind::PitchBend};
  if (word == "pressure") return Controller{Controller::Kind::Pressure};
  if (word.size() < 3 || word.compare(0, 2, "cc") != 0) return std::nullopt;
  const auto digits = word.substr(2);
  // As printed: no leading zero but in cc0.
  if (digits.size() > 1 && digits[0] == '0') return std::nullopt;
  const auto number = wholeNumber<int>(digits);
  if (!number || *number > 127) return std::nullopt;
  return Controller{Controller::Kind::Change, *number};
}

std::string controllerName(Controller controller) {
  switch (controller.kind) {
  case Controller::Kind::PitchBend: return "pitch-bend";
  case Controller::Kind::Pressure: return "pressure";
  case Controller::Kind::Change: break;
  }
  return "cc" + std::to_string(controller.number);
}

int leastValue(Controller controller) {
  return controller.kind == Controller::Kind::PitchBend ? -kBendCentre : 0;
}

int mostValue(Controller controller) {
  return controller.kind == Controller::Kind::PitchBend ? kBendCentre - 1 : 127;
}

std::vector<ControllerMessage> readControllerMessages(const ClipNode& clip,
                                                      Controller controller) {
  std::vector<ControllerMessage> messages;
  for (const auto index : indicesOf(clip, controller))
    messages.push_back(messageOf(clip.entries()[index]));
  return messages;
}

std::vector<std::pair<Controller, std::vector<ControllerMessage>>>
readControllers(const ClipNode& clip) {
  std::array<std::vector<ControllerMessage>, kPlaces> byPlace;
  for (const auto& entry : clip.entries())
    if (const auto controller = controllerOf(entry.message))
      byPlace[place(*controller)].push_back(messageOf(entry));
  std::vector<std::pair<Controller, std::vector<ControllerMessage>>> read;
  for (std::size_t i = 0; i < byPlace.size(); ++i)
    if (!byPlace[i].empty()) read.emplace_back(controllerAt(i), std::move(byPlace[i]));
  return read;
}

void addControllerMessages(Workspace& project, NodeId track, NodeId clip,
                           Controller controller,
                           std::span<const ControllerMessage> messages) {
  for (const auto& message : messages) checkWritable(controller, message);
  auto entries = clipNodeOf(project, track, clip).entries();
  for (const auto& message : messages)
    insertAfter(entries, {message.beat, midiOf(controller, message)});
  writeClipContent(project, track, clip, std::move(entries));
}

void moveControllerMessages(Workspace& project, NodeId track, NodeId clip,
                            Controller controller, std::span<const std::size_t> numbers,
                            double beat, std::optional<int> value) {
  const auto& node = clipNodeOf(project, track, clip);
  const auto indices = indicesOf(node, controller);
  // In the content's order, whatever the order typed, so messages that share a
  // beat keep their order there.
  auto picked = named(indices, numbers);
  std::sort(picked.begin(), picked.end());
  if (value) checkValue(controller, *value);
  // The first by number, which is the earliest, leads; the others keep their
  // distance from it.
  const auto lead = messageOf(node.entries()[picked.front()]);
  std::vector<ControllerMessage> moved;
  bool changes = false;
  for (const auto index : picked) {
    const auto old = messageOf(node.entries()[index]);
    auto each = old;
    each.beat = beat + (old.beat - lead.beat);
    if (value) each.value = *value + (old.value - lead.value);
    checkWritable(controller, each);
    changes = changes || each.beat != old.beat || each.value != old.value;
    moved.push_back(each);
  }
  if (!changes) return;
  auto entries = without(node.entries(), picked);
  for (const auto& each : moved)
    insertAfter(entries, {each.beat, midiOf(controller, each)});
  writeClipContent(project, track, clip, std::move(entries));
}

void removeControllerMessages(Workspace& project, NodeId track, NodeId clip,
                              Controller controller,
                              std::span<const std::size_t> numbers) {
  const auto& node = clipNodeOf(project, track, clip);
  const auto dropped = named(indicesOf(node, controller), numbers);
  writeClipContent(project, track, clip, without(node.entries(), dropped));
}

} // namespace modular::daw
