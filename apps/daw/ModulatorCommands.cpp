#include "ModulatorCommands.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <stdexcept>
#include <system_error>

#include "Controls.h"
#include "Mixer.h"
#include "Modulators.h"
#include "Project.h"

namespace modular::daw {
namespace {

using nodes::EnvelopeFollowerNode;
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

// A plain decimal and nothing else: digits first and no exponent, so no
// "nan", "inf", "+1" or "1e3", and none too large for a double.
std::optional<double> plainDecimal(const std::string& text) {
  double value = 0;
  const auto end = text.data() + text.size();
  const auto read = std::from_chars(text.data(), end, value, std::chars_format::fixed);
  if (text.empty() || text[0] < '0' || text[0] > '9' || read.ec != std::errc{} ||
      read.ptr != end)
    return std::nullopt;
  return value;
}

// The modulator number a command names, or a refusal.
std::size_t modulatorNumber(const std::string& word) {
  const auto number = wholeNumber<std::size_t>(word);
  if (!number)
    throw std::invalid_argument("mod: a modulator is a number such as 2: " + word);
  return *number;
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
  const auto number = modulatorNumber(words[4]);
  const auto wave = LfoNode::waveNamed(words[5]);
  if (!wave)
    throw std::invalid_argument(
        "mod: a wave is sine, triangle, square, rising-saw or falling-saw: " + words[5]);
  setWave(project, track, control, number, *wave);
  return name + ' ' + modulatorName(control, number) + " wave " +
         LfoNode::nameOf(*wave) + '\n';
}

std::string modLength(Workspace& project, const std::vector<std::string>& words,
                      const TrackFinder& findTrack) {
  expect(words, 6, kModLengthUsage);
  const auto track = findTrack(words[2]);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  const auto number = modulatorNumber(words[4]);
  const auto length = lfoLengthNamed(words[5]);
  if (!length)
    throw std::invalid_argument(std::string("mod: ") + kLfoLengths + ": " + words[5]);
  setLfoLength(project, track, control, number, *length);
  return name + ' ' + modulatorName(control, number) + " length " +
         lfoLengthText(*length) + '\n';
}

std::string modPhase(Workspace& project, const std::vector<std::string>& words,
                     const TrackFinder& findTrack) {
  expect(words, 6, kModPhaseUsage);
  const auto track = findTrack(words[2]);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  const auto number = modulatorNumber(words[4]);
  const auto degrees = plainDecimal(words[5]);
  if (!degrees || !LfoNode::validPhase(*degrees))
    throw std::invalid_argument("mod: a phase is from 0 to 360 degrees: " + words[5]);
  setLfoPhase(project, track, control, number, *degrees);
  return name + ' ' + modulatorName(control, number) + " phase " +
         formatNumber(*degrees) + " degrees\n";
}

// `mod attack` and `mod release`: a follower's time in milliseconds.
std::string modTime(Workspace& project, const std::vector<std::string>& words,
                    const TrackFinder& findTrack, FollowerTime time) {
  expect(words, 6, time == FollowerTime::Attack ? kModAttackUsage : kModReleaseUsage);
  const auto track = findTrack(words[2]);
  const auto control = controlFor(project, track, words[3]);
  const auto name = nameOf(project, {}, track);
  const auto number = modulatorNumber(words[4]);
  const std::string what = followerTimeName(time);
  const auto milliseconds = plainDecimal(words[5]);
  if (!milliseconds || !EnvelopeFollowerNode::validTime(*milliseconds))
    throw std::invalid_argument("mod: " + what + " is from 0 to " +
                                formatNumber(EnvelopeFollowerNode::kLongest) +
                                " ms: " + words[5]);
  setFollowerTime(project, track, control, number, time, *milliseconds);
  return name + ' ' + modulatorName(control, number) + ' ' + what + ' ' +
         formatNumber(*milliseconds) + " ms\n";
}

} // namespace

std::string modCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack) {
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "add") return modAdd(project, words, findTrack);
  if (sub == "remove") return modRemove(project, words, findTrack);
  if (sub == "wave") return modWave(project, words, findTrack);
  if (sub == "length") return modLength(project, words, findTrack);
  if (sub == "phase") return modPhase(project, words, findTrack);
  if (sub == "attack") return modTime(project, words, findTrack, FollowerTime::Attack);
  if (sub == "release") return modTime(project, words, findTrack, FollowerTime::Release);
  throw std::invalid_argument(std::string("usage: ") + kModUsage);
}

} // namespace modular::daw
