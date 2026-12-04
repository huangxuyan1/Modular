#include "Views.h"

#include "Project.h"
#include "modular/Supernode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::TimerNode;

std::string counted(std::size_t count, const char* one, const char* many) {
  return std::to_string(count) + ' ' + (count == 1 ? one : many);
}

// What the track's instrument is. A soundfont instrument names its file, by
// its file name alone, and its preset; a plugin instrument its file name; any
// other instrument is generic.
std::string instrumentLine(const Workspace& project, NodeId track) {
  if (!instrumentOf(project, track)) return "no instrument";
  if (const auto plugin = pluginFileOf(project, track)) {
    const auto file = plugin->filename().u8string();
    return "plugin " + std::string(file.begin(), file.end());
  }
  const auto* font = soundFontOf(project, track);
  if (!font) return "instrument";
  const auto preset =
      "preset " + std::to_string(font->bank()) + ':' + std::to_string(font->program());
  if (!font->linked()) return "soundfont, " + preset;
  const auto file = font->linkedFile().filename().u8string();
  return "soundfont " + std::string(file.begin(), file.end()) + ", " + preset;
}

std::string trackLine(const Workspace& project, NodeId track, std::size_t number) {
  return std::to_string(number) + ". " + nameOf(project, {}, track) + ": " +
         instrumentLine(project, track);
}

double tempoOf(const Workspace& project) {
  const auto timer = timerOf(project);
  if (!timer) return 0.0;
  return static_cast<const TimerNode&>(project.graph().node(*timer)).tempo();
}

} // namespace

std::string tracksView(const Workspace& project) {
  const auto all = tracks(project);
  if (all.empty()) return "no tracks\n";
  std::string text;
  for (std::size_t i = 0; i < all.size(); ++i)
    text += trackLine(project, all[i], i + 1) + ", " +
            counted(clipsOf(project, all[i]).size(), "clip", "clips") + '\n';
  return text;
}

std::string arrangementView(const Workspace& project) {
  const double tempo = tempoOf(project);
  std::string text = tempo > 0 ? "tempo " + formatNumber(tempo) + '\n' : "no tempo\n";
  const auto all = tracks(project);
  if (all.empty()) return text + "no tracks\n";
  for (std::size_t i = 0; i < all.size(); ++i) {
    const auto track = all[i];
    text += trackLine(project, track, i + 1) + '\n';
    const auto clips = clipsOf(project, track);
    if (clips.empty()) text += "   no clips\n";
    const auto& inner =
        static_cast<const Supernode&>(project.graph().node(track)).inner();
    for (std::size_t c = 0; c < clips.size(); ++c) {
      const auto& clip = static_cast<const ClipNode&>(inner.node(clips[c]));
      const double bars = clip.length() / kBeatsPerBar;
      text += "   " + std::to_string(c + 1) + ". " + nameOf(project, {track}, clips[c]) +
              ": bar " + formatPosition(clip.start());
      if (tempo > 0)
        text += " at " + formatThousandths(clip.start() * 60.0 / tempo) + " s";
      text += ", " + formatNumber(bars) + (formatNumber(bars) == "1" ? " bar" : " bars") +
              '\n';
    }
  }
  return text;
}

} // namespace modular::daw
