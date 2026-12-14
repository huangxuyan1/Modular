#include "ModulatorCommands.h"

#include <algorithm>
#include <optional>
#include <stdexcept>

#include "Controls.h"
#include "Mixer.h"
#include "Modulators.h"
#include "Project.h"

namespace modular::daw {
namespace {

using nodes::LfoNode;

void expect(const std::vector<std::string>& words, std::size_t count, const char* usage) {
  if (words.size() != count) throw std::invalid_argument(std::string("usage: ") + usage);
}

// The track's control named so, or a refusal as `set` says it.
Control controlFor(const Workspace& project, NodeId track, const std::string& name) {
  auto control = controlNamed(project, track, name);
  if (!control)
    throw std::invalid_argument("control: " + nameOf(project, {}, track) +
                                " has no control named " + name);
  return std::move(*control);
}

// Modulator numbers as `controls` counts them: "3", "1,4" or "2-5", and any
// mix of them, "1,3-5". Each must name one of the control's `count`
// modulators, once.
std::vector<std::size_t> parseModulatorNumbers(const std::string& text, std::size_t count,
                                               const std::string& control) {
  const auto malformed = [&]() -> std::invalid_argument {
    return std::invalid_argument(
        "mod: modulators are numbers such as 2, 1,3 or 2-4: " + text);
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
        throw std::invalid_argument("mod: " + control + " has no modulator " +
                                    std::to_string(number));
    for (auto number = *first; number <= *last; ++number) {
      if (named[number])
        throw std::invalid_argument("mod: modulator " + std::to_string(number) +
                                    " is named twice");
      named[number] = true;
      numbers.push_back(number);
    }
    from = comma + 1;
  }
  return numbers;
}

std::string modAdd(Workspace& project, const std::vector<std::string>& words,
                   const TrackFinder& findTrack) {
  const bool following = words.size() > 4 && words[4] == "controller";
  expect(words, following ? 6 : 5, kModAddUsage);
  const auto track = findTrack(words[2]);
  const auto kind = modulatorKindNamed(words[4]);
  if (!kind)
    throw std::invalid_argument("mod: a modulator is lfo, follower or controller: " +
                                words[4]);
  std::optional<nodes::ControllerNode::Controller> controller;
  if (following) {
    controller = nodes::ControllerNode::controllerNamed(words[5]);
    if (!controller)
      throw std::invalid_argument(
          "mod: a controller is cc0 to cc127, pitch-bend or pressure: " + words[5]);
  }
  ensureStrips(project);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  if (controller) {
    const auto number = addControllerModulator(project, track, control, *controller);
    return "added controller " + words[5] + " as " + modulatorName(control, number) +
           " to " + name + '\n';
  }
  const auto number = addModulator(project, track, control, *kind);
  return std::string("added ") + modulatorKindName(*kind) + ' ' +
         modulatorName(control, number) + " to " + name + '\n';
}

std::string modRemove(Workspace& project, const std::vector<std::string>& words,
                      const TrackFinder& findTrack) {
  expect(words, 5, kModRemoveUsage);
  const auto track = findTrack(words[2]);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  const auto numbers = parseModulatorNumbers(
      words[4], modulatorsOf(project, control).size(), name + ' ' + control.name);
  removeModulators(project, track, control, numbers);
  const auto what = numbers.size() == 1
                        ? modulatorName(control, numbers[0])
                        : std::to_string(numbers.size()) + " modulators of " +
                              control.name;
  return "removed " + what + " from " + name + '\n';
}

std::string modWave(Workspace& project, const std::vector<std::string>& words,
                    const TrackFinder& findTrack) {
  expect(words, 6, kModWaveUsage);
  const auto track = findTrack(words[2]);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  const auto number = wholeNumber<std::size_t>(words[4]);
  if (!number)
    throw std::invalid_argument("mod: a modulator is a number such as 2: " + words[4]);
  const auto wave = LfoNode::waveNamed(words[5]);
  if (!wave)
    throw std::invalid_argument(
        "mod: a wave is sine, triangle, square, rising-saw or falling-saw: " + words[5]);
  setWave(project, track, control, *number, *wave);
  return name + ' ' + modulatorName(control, *number) + " wave " +
         LfoNode::nameOf(*wave) + '\n';
}

} // namespace

std::string modCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack) {
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "add") return modAdd(project, words, findTrack);
  if (sub == "remove") return modRemove(project, words, findTrack);
  if (sub == "wave") return modWave(project, words, findTrack);
  throw std::invalid_argument(std::string("usage: ") + kModUsage);
}

} // namespace modular::daw
