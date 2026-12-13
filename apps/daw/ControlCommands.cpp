#include "ControlCommands.h"

#include <stdexcept>

#include "Controls.h"
#include "Mixer.h"
#include "Project.h"
#include "Views.h"

namespace modular::daw {
namespace {

void expect(const std::vector<std::string>& words, std::size_t count, const char* usage) {
  if (words.size() != count) throw std::invalid_argument(std::string("usage: ") + usage);
}

} // namespace

std::string listControls(const ViewData& view, const std::vector<std::string>& words,
                         const TrackFinder& findTrack) {
  expect(words, 2, kControlsUsage);
  const auto track = findTrack(words[1]);
  for (const auto& shown : view.tracks)
    if (shown.id == track) return controlsView(shown);
  throw std::invalid_argument("track: no track " + words[1]);
}

std::string setCommand(Workspace& project, const std::vector<std::string>& words,
                       const TrackFinder& findTrack) {
  expect(words, 4, kSetUsage);
  const auto track = findTrack(words[1]);
  const auto name = nameOf(project, {}, track);
  const auto* kind = controlKindNamed(words[2]);
  if (!kind)
    throw std::invalid_argument("control: " + name + " has no control named " + words[2]);
  // Read before the project changes.
  const auto value = parseControlValue(*kind, words[3]);
  ensureStrips(project);
  setControl(project, track, *kind, value);
  const ControlView now{kind->name, kind->units, kind->flag,
                        controlOf(project, track, *kind).value};
  return name + ' ' + now.name + ' ' + controlValueText(now) + '\n';
}

} // namespace modular::daw
