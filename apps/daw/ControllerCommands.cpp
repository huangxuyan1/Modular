#include "ControllerCommands.h"

#include <algorithm>
#include <bitset>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "Controllers.h"
#include "Project.h"

namespace modular::daw {
namespace {

using Words = std::vector<std::string>;

[[noreturn]] void refuseUsage(const char* usage) {
  throw std::invalid_argument(std::string("usage: ") + usage);
}

Controller parseController(const std::string& word) {
  if (const auto controller = controllerNamed(word)) return *controller;
  throw std::invalid_argument(
      "controller: a controller is cc0 to cc127, pitch-bend or pressure: " + word);
}

// A whole number, with a minus if wanted, within the controller's values:
// "value: must be from 0 to 127: 128".
int parseValue(const std::string& text, Controller controller) {
  const bool negative = text.size() > 1 && text[0] == '-';
  const auto digits = wholeNumber<int>(negative ? text.substr(1) : text);
  const int value = digits ? (negative ? -*digits : *digits) : 0;
  if (!digits || value < leastValue(controller) || value > mostValue(controller))
    throw std::invalid_argument("value: must be from " +
                                std::to_string(leastValue(controller)) + " to " +
                                std::to_string(mostValue(controller)) + ": " + text);
  return value;
}

// A typed timeline position, read through `bars`, as a beat of the clip's
// content, which must begin there or earlier, as `note add` reads it.
double contentBeat(const ClipView& clip, const std::string& typed, const Bars& bars) {
  const double at = parsePosition(typed, bars);
  const double origin = clip.start - clip.offset;
  if (at < origin)
    throw std::invalid_argument("controller: a message must be from " +
                                formatPosition(origin, bars) +
                                ", where the clip's content begins: " + typed);
  return at - origin;
}

// How many messages of the controller the clip's view data holds.
std::size_t countOf(const ClipView& clip, const std::string& controller) {
  return static_cast<std::size_t>(std::count_if(
      clip.controllers.begin(), clip.controllers.end(),
      [&](const ControllerView& each) { return each.controller == controller; }));
}

// Message numbers as `controllers` prints them: "3", "1,4" or "2-5", and any
// mix of them, "1,3-5". Each must name one of the controller's `count`
// messages in the clip. In the order given, each once.
std::vector<std::size_t> parseNumbers(const std::string& text, std::size_t count,
                                      const std::string& clip,
                                      const std::string& controller) {
  const auto malformed = [&]() -> std::invalid_argument {
    return std::invalid_argument(
        "controller: messages are numbers such as 3, 1,4 or 2-5: " + text);
  };
  std::vector<std::size_t> numbers;
  std::vector<bool> named(count + 1);
  std::size_t from = 0;
  while (from <= text.size()) {
    const auto comma = std::min(text.find(',', from), text.size());
    const auto part = text.substr(from, comma - from);
    const auto dash = part.find('-');
    const auto first = wholeNumber<std::size_t>(part.substr(0, dash));
    const auto last = dash == std::string::npos
                          ? first
                          : wholeNumber<std::size_t>(part.substr(dash + 1));
    if (!first || !last || *last < *first) throw malformed();
    for (const auto number : {*first, *last})
      if (number < 1 || number > count)
        throw std::invalid_argument("controller: " + clip + " has no " + controller +
                                    " message " + std::to_string(number));
    for (auto number = *first; number <= *last; ++number) {
      if (named[number])
        throw std::invalid_argument("controller: message " + std::to_string(number) +
                                    " is named twice");
      named[number] = true;
      numbers.push_back(number);
    }
    from = comma + 1;
  }
  return numbers;
}

// "cc64 message 3" or "2 cc64 messages".
std::string messagesText(std::size_t count, const std::string& controller,
                         std::size_t number) {
  return count == 1 ? controller + " message " + std::to_string(number)
                    : std::to_string(count) + ' ' + controller + " messages";
}

// "   2. bar 5:3, value 0, channel 1, not heard". `atStart` is a message
// before the window that is in force at the clip's start.
std::string messageLine(const ClipView& clip, const ControllerView& message,
                        bool atStart, const Bars& bars) {
  const double at = clip.start - clip.offset + message.beat;
  // What the clip node sends: a message inside its window, on its end too.
  const bool heard =
      message.beat >= clip.offset && message.beat <= clip.offset + clip.length;
  const char* mark = heard ? "" : atStart ? ", heard at the clip's start" : ", not heard";
  return "   " + std::to_string(message.number) + ". " +
         (at < 0 ? std::string("before bar 1:1") : "bar " + formatPosition(at, bars)) +
         ", value " + std::to_string(message.value) + ", channel " +
         std::to_string(message.channel) + mark + '\n';
}

// Of one controller's messages, those before the window that are the last on
// their channel there: the values in force at the clip's start, which the
// clip node sends there (the chase).
std::vector<bool> inForceAtStart(const ClipView& clip, std::size_t from,
                                 std::size_t end) {
  const auto& all = clip.controllers;
  std::vector<bool> found(end - from);
  std::bitset<17> channels; // 1 to 16
  for (auto each = end; each-- > from;) {
    if (all[each].beat >= clip.offset || channels[all[each].channel]) continue;
    channels.set(all[each].channel);
    found[each - from] = true;
  }
  return found;
}

} // namespace

std::string controllersView(const ClipView& clip, const Bars& bars,
                            const std::string& controller) {
  const auto only = controller.empty() ? std::string()
                                       : controllerName(parseController(controller));
  std::string text;
  const auto& all = clip.controllers;
  for (std::size_t from = 0; from < all.size();) {
    const auto& name = all[from].controller;
    auto end = from;
    while (end < all.size() && all[end].controller == name) ++end;
    if (only.empty() || name == only) {
      const auto count = end - from;
      text += name + ": " + std::to_string(count) +
              (count == 1 ? " message\n" : " messages\n");
      const auto atStart = inForceAtStart(clip, from, end);
      for (auto each = from; each < end; ++each)
        text += messageLine(clip, all[each], atStart[each - from], bars);
    }
    from = end;
  }
  if (!text.empty()) return text;
  return only.empty() ? "no controller messages\n" : only + ": no messages\n";
}

void checkControllerWords(const Words& words) {
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "add") {
    if (words.size() < 7 || (words.size() - 5) % 2 != 0) refuseUsage(kControllerAddUsage);
  } else if (sub == "move") {
    if (words.size() < 7 || words.size() > 8) refuseUsage(kControllerMoveUsage);
  } else if (sub == "remove") {
    if (words.size() != 6) refuseUsage(kControllerRemoveUsage);
  } else {
    refuseUsage(kControllerUsage);
  }
}

std::string runController(Workspace& project, const ClipTarget& target,
                          const Words& words) {
  const auto controller = parseController(words[4]);
  const auto name = controllerName(controller);
  const auto& sub = words[1];
  const auto bars = barsOf(project);
  if (sub == "add") {
    // Every position and value is read before the clip changes.
    std::vector<ControllerMessage> messages;
    for (std::size_t i = 5; i < words.size(); i += 2)
      messages.push_back(
          {contentBeat(target.view, words[i], bars), parseValue(words[i + 1], controller),
           1});
    addControllerMessages(project, target.track, target.clip, controller, messages);
    if (messages.size() == 1)
      return "added a " + name + " message to " + target.name + " at " +
             formatPosition(parsePosition(words[5], bars), bars) + '\n';
    return "added " + std::to_string(messages.size()) + ' ' + name + " messages to " +
           target.name + '\n';
  }
  const auto numbers =
      parseNumbers(words[5], countOf(target.view, name), target.name, name);
  const auto named = messagesText(numbers.size(), name, numbers[0]);
  if (sub == "move") {
    const auto beat = contentBeat(target.view, words[6], bars);
    std::optional<int> value;
    if (words.size() == 8) value = parseValue(words[7], controller);
    moveControllerMessages(project, target.track, target.clip, controller, numbers, beat,
                           value);
    return "moved " + named + " of " + target.name + " to " +
           formatPosition(parsePosition(words[6], bars), bars) +
           (value ? ", value " + std::to_string(*value) : std::string()) + '\n';
  }
  removeControllerMessages(project, target.track, target.clip, controller, numbers);
  return "removed " + named + " from " + target.name + '\n';
}

} // namespace modular::daw
