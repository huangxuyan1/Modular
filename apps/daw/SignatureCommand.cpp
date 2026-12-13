#include "SignatureCommand.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Bars.h"
#include "Project.h"
#include "Transport.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::TimerNode;
using nodes::TimeSignature;
using Signatures = std::vector<TimeSignature>;

// The step that sets the timer's time signatures, for the journal.
SettingStep setSignatures(Signatures signatures) {
  return [signatures = std::move(signatures)](Graph& graph, NodeId node) {
    static_cast<TimerNode&>(graph.node(node)).setSignatures(signatures);
  };
}

void usage(const char* text) {
  throw std::invalid_argument(std::string("usage: ") + text);
}

// "3/4": a numerator from 1 to 64 over a denominator of 1, 2, 4, 8, 16 or 32.
std::pair<std::uint32_t, std::uint32_t> parseMeter(const std::string& text) {
  const auto slash = text.find('/');
  const auto numerator = wholeNumber<std::uint32_t>(text.substr(0, slash));
  const auto denominator = slash == std::string::npos
                               ? std::nullopt
                               : wholeNumber<std::uint32_t>(text.substr(slash + 1));
  const bool power = denominator && *denominator >= 1 && *denominator <= 32 &&
                     (*denominator & (*denominator - 1)) == 0;
  if (!numerator || *numerator < 1 || *numerator > 64 || !power)
    throw std::invalid_argument("signature: a time signature is a numerator from 1 to 64 "
                                "over a denominator of 1, 2, 4, 8, 16 or 32: " +
                                text);
  return {*numerator, *denominator};
}

// The change starting at the beat, if any.
Signatures::iterator changeAt(Signatures& signatures, double beat) {
  return std::find_if(signatures.begin(), signatures.end(),
                      [beat](const auto& each) { return each.beat == beat; });
}

// The change the typed position names, which may not be the first: `what` is
// "moved" or "removed".
Signatures::iterator namedChange(Signatures& signatures, const Bars& bars,
                                 const std::string& typed, const char* what) {
  const auto found = changeAt(signatures, parsePosition(typed, bars));
  if (found == signatures.end())
    throw std::invalid_argument("signature: no change at bar " + typed);
  if (found == signatures.begin())
    throw std::invalid_argument(
        std::string("signature: the change at bar 1 can be changed but not ") + what);
  return found;
}

// Where a change may start: a bar line of `bars`, which are the signatures
// before it.
double barLine(const Bars& bars, const std::string& typed) {
  const auto beat = parsePosition(typed, bars);
  if (!bars.isBarLine(beat))
    throw std::invalid_argument("signature: a change starts a bar, not inside one: " +
                                typed);
  return beat;
}

void insertByBeat(Signatures& signatures, TimeSignature signature) {
  const auto later = [&](const auto& each) { return each.beat > signature.beat; };
  const auto at = std::find_if(signatures.begin(), signatures.end(), later);
  signatures.insert(at, signature);
}

} // namespace

void runSignature(Workspace& project, const std::vector<std::string>& words) {
  const auto place = transportOf(project);
  if (!place)
    throw std::invalid_argument("signature: the project needs exactly one transport");
  const auto& timer = timerAt(project, *place);
  const Bars bars(timer.signatures());
  auto next = timer.signatures();
  const auto sub = words.size() > 1 ? words[1] : std::string();
  if (sub == "move") {
    if (words.size() != 4) usage(kSignatureMoveUsage);
    const auto moved = namedChange(next, bars, words[2], "moved");
    auto change = *moved;
    next.erase(moved);
    // Without the change, so that it then starts the bar typed.
    const Bars without(next);
    change.beat = barLine(without, words[3]);
    if (changeAt(next, change.beat) != next.end())
      throw std::invalid_argument("signature: a change already starts bar " + words[3]);
    insertByBeat(next, change);
  } else if (sub == "remove") {
    if (words.size() != 3) usage(kSignatureRemoveUsage);
    next.erase(namedChange(next, bars, words[2], "removed"));
  } else if (words.size() != 1) {
    if (words.size() != 3) usage(kSignatureUsage);
    const auto beat = parsePosition(words[1], bars);
    const auto [numerator, denominator] = parseMeter(words[2]);
    if (!bars.isBarLine(beat))
      throw std::invalid_argument("signature: a change starts a bar, not inside one: " +
                                  words[1]);
    if (const auto found = changeAt(next, beat); found != next.end()) {
      found->numerator = numerator;
      found->denominator = denominator;
    } else {
      insertByBeat(next, {beat, numerator, denominator});
    }
  }
  // What the timer already holds is no change, so it is no step of undo.
  if (next != timer.signatures())
    project.changeSetting(place->path, place->timer, setSignatures(next),
                          setSignatures(timer.signatures()));
}

std::string signatureView(const ViewData& view) {
  if (!view.transport.position)
    throw std::invalid_argument("signature: the project needs exactly one transport");
  const auto bars = barsOf(view);
  const auto& signatures = view.transport.signatures;
  std::string text;
  for (std::size_t i = 0; i < signatures.size(); ++i) {
    const auto& signature = signatures[i];
    text += "bar " + std::to_string(signature.bar) + ": " +
            std::to_string(signature.numerator) + '/' +
            std::to_string(signature.denominator);
    if (i > 0) {
      const auto& before = bars.signatures()[i - 1];
      const double shortBar = bars.length(static_cast<std::int64_t>(signature.bar) - 1);
      if (shortBar < before.barBeats()) {
        const auto beats = formatNumber(shortBar);
        text += ", after a short bar of " + beats + (beats == "1" ? " beat" : " beats");
      }
    }
    text += '\n';
  }
  return text;
}

} // namespace modular::daw
