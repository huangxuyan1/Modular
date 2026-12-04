#include "LoopCommand.h"

#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Project.h"
#include "Transport.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::LoopNode;

// The step that sets the loop node's range and switch, for the journal.
SettingStep setLoop(double start, double end, bool on) {
  return [start, end, on](Graph& graph, NodeId node) {
    auto& loop = static_cast<LoopNode&>(graph.node(node));
    loop.setRange(start, end);
    loop.setOn(on);
  };
}

std::optional<bool> switchWord(const std::string& word) {
  if (word == "on") return true;
  if (word == "off") return false;
  return std::nullopt;
}

} // namespace

std::string loopView(const ViewData& view) {
  if (!view.transport.position)
    throw std::invalid_argument("loop: the project needs exactly one transport");
  const auto& loop = view.transport.loop;
  if (!loop) return "no loop\n";
  return "loop bar " + formatPosition(loop->start) + " to bar " +
         formatPosition(loop->end) + (loop->on ? ", on\n" : ", off\n");
}

void runLoop(Workspace& project, const std::vector<std::string>& words, bool playing) {
  const auto refuse = [] {
    throw std::invalid_argument(std::string("usage: ") + kLoopUsage);
  };
  // The words after "loop": nothing, a switch, a range, or a range and a switch.
  std::optional<bool> on;
  std::optional<std::pair<double, double>> range;
  if (words.size() == 2 || words.size() == 4) {
    on = switchWord(words.back());
    if (!on) refuse();
  }
  if (words.size() >= 3) {
    if (words.size() > 4 || switchWord(words[1])) refuse();
    const double start = parsePosition(words[1]);
    const double end = parsePosition(words[2]);
    if (!(end - start >= LoopNode::kShortestRange))
      throw std::invalid_argument("loop: the end must be at least 1/16 beat after the "
                                  "start: " + words[1] + " to " + words[2]);
    range = {start, end};
  }

  if (!on && !range) return;
  // The range and the switch are plain settings, set between blocks; the play
  // loop runs beside the prompt, so nothing is set while it plays.
  if (playing) throw std::invalid_argument("stop before editing");
  const auto place = upgradeTransport(project);
  const auto& loop = *loopAt(project, place);
  const double start = range ? range->first : loop.start();
  const double end = range ? range->second : loop.end();
  const bool next = on.value_or(loop.on());
  // What the loop already holds is no change, so it is no step of undo.
  if (start != loop.start() || end != loop.end() || next != loop.on())
    project.changeSetting(place.path, place.loop, setLoop(start, end, next),
                          setLoop(loop.start(), loop.end(), loop.on()));
}

} // namespace modular::daw
