#include "Views.h"

#include <cmath>
#include <stdexcept>

#include "Project.h"

namespace modular::daw {
namespace {

std::string counted(std::size_t count, const char* one, const char* many) {
  return std::to_string(count) + ' ' + (count == 1 ? one : many);
}

std::string trackLine(const TrackView& track) {
  return std::to_string(track.number) + ". " + idText(track.id) + ' ' + track.name +
         ": " + track.instrument;
}

// "other: node 7, a supernode named Bass".
std::string otherLines(const ViewData& view) {
  std::string text;
  for (const auto& other : view.others) {
    const auto kind = other.kind.empty() ? std::string() : "a " + other.kind;
    text += "other: node " + std::to_string(other.id) + (kind.empty() ? "" : ", " + kind);
    if (!other.name.empty()) text += (kind.empty() ? ", named " : " named ") + other.name;
    text += '\n';
  }
  return text;
}

} // namespace

std::string tracksView(const ViewData& view) {
  std::string text = view.tracks.empty() ? "no tracks\n" : "";
  for (const auto& track : view.tracks)
    text += trackLine(track) + ", " + counted(track.clips.size(), "clip", "clips") + '\n';
  return text + otherLines(view);
}

std::string arrangementView(const ViewData& view) {
  const auto bars = barsOf(view);
  const double tempo = view.tempo.value_or(0.0);
  std::string text = tempo > 0 ? "tempo " + formatNumber(tempo) + '\n' : "no tempo\n";
  if (view.tracks.empty()) text += "no tracks\n";
  // Every clip's start in seconds, worked out at once.
  std::vector<double> starts;
  for (const auto& track : view.tracks)
    for (const auto& clip : track.clips) starts.push_back(clip.start);
  const auto seconds = secondsAt(view, starts);
  std::size_t next = 0;
  for (const auto& track : view.tracks) {
    text += trackLine(track) + '\n';
    if (track.clips.empty()) text += "   no clips\n";
    for (const auto& clip : track.clips) {
      const auto length = formatNumber(bars.barsIn(clip.start, clip.length));
      text += "   " + std::to_string(clip.number) + ". " + idText(clip.id) + ' ' +
              clip.name + ": bar " + formatPosition(clip.start, bars);
      if (tempo > 0) text += " at " + formatThousandths(seconds[next]) + " s";
      ++next;
      text += ", " + length + (length == "1" ? " bar" : " bars");
      // Where in its content the window begins, when not at the start.
      if (clip.offset != 0)
        text += ", content from " + formatPosition(clip.offset, bars);
      text += '\n';
    }
  }
  return text + otherLines(view);
}

std::string notesView(const ClipView& clip, const Bars& bars) {
  std::string text = clip.notes.empty() ? "no notes\n" : "";
  const double origin = clip.start - clip.offset; // where the content begins
  for (const auto& note : clip.notes) {
    const double at = origin + note.start;
    text += std::to_string(note.number) + ". " +
            (at < 0 ? std::string("before bar 1:1") : "bar " + formatPosition(at, bars)) +
            ", " + formatNumber(note.length) +
            (formatNumber(note.length) == "1" ? " beat" : " beats") + ", key " +
            std::to_string(note.key) + ", velocity " + std::to_string(note.velocity) +
            ", channel " + std::to_string(note.channel);
    // What the clip node sends: a note-on inside the window, not at its end.
    if (!(note.start >= clip.offset && note.start < clip.offset + clip.length))
      text += ", not heard";
    text += '\n';
  }
  return text + (clip.others == 0
                     ? std::string("no other messages\n")
                     : counted(clip.others, "other message", "other messages") + '\n');
}

std::string volumeText(double decibels) {
  return (std::isfinite(decibels) ? formatNumber(decibels) : std::string("-inf")) + " dB";
}

std::string mixerView(const ViewData& view) {
  if (view.tracks.empty()) return "no tracks\n";
  std::string text;
  for (const auto& track : view.tracks)
    text += std::to_string(track.number) + ". " + idText(track.id) + ' ' + track.name +
            ": volume " + volumeText(track.volume) + ", pan " + formatNumber(track.pan) +
            ", mute " + (track.mute ? "on" : "off") + ", solo " +
            (track.solo ? "on" : "off") + '\n';
  return text;
}

std::string controlValueText(const ControlView& control) {
  if (!control.value) return "unknown";
  if (control.flag) return *control.value >= 0.5 ? "on" : "off";
  if (control.units == "dB") return volumeText(*control.value);
  const auto number = formatNumber(*control.value);
  return control.units.empty() ? number : number + ' ' + control.units;
}

namespace {

// How `controls` says an LFO's length: "1/2. beat", "2 beats", "350 ms", as
// lfoLengthText (Modulators.h) does.
std::string lengthText(const ModulatorView& lfo) {
  if (lfo.lengthUnit == "ms") return formatNumber(lfo.length) + " ms";
  return lfo.lengthWord + (lfo.length > 1.0 ? " beats" : " beat");
}

// "modulators none", or each modulator by number with its kind and settings:
// "modulators mod1 lfo sine length 1 beat phase 0 degrees, mod2 follower attack
// 10 ms release 150 ms, mod3 controller cc1".
std::string modulatorsText(const ControlView& control) {
  if (control.modulators.empty()) return "modulators none";
  std::string text = "modulators ";
  for (const auto& modulator : control.modulators) {
    if (modulator.number > 1) text += ", ";
    text += "mod" + std::to_string(modulator.number) + ' ' + modulator.kind;
    if (modulator.kind == "follower")
      text += " attack " + formatNumber(modulator.attack) + " ms release " +
              formatNumber(modulator.release) + " ms";
    else if (modulator.kind == "controller")
      text += ' ' + modulator.controller;
    else
      text += ' ' + modulator.wave + " length " + lengthText(modulator) + " phase " +
              formatNumber(modulator.phase) + " degrees";
  }
  return text;
}

} // namespace

std::string controlsView(const TrackView& track) {
  std::string text;
  for (const auto& control : track.controls) {
    text += control.name + ": " + controlValueText(control);
    text += control.value
                ? ", " + laneText(control) + ", " + modulatorsText(control) + '\n'
                : "\n";
  }
  return text;
}

std::string laneText(const ControlView& control) {
  if (!control.lane) return "lane none";
  return std::string("lane ") + (control.lane->overridden ? "overridden" : "on") +
         " with " + counted(control.lane->points.size(), "point", "points");
}

std::string pointsView(const ControlView& control, const Bars& bars) {
  std::string text;
  if (!control.lane) return text;
  for (const auto& point : control.lane->points) {
    const ControlView at{control.name, control.units, control.flag, point.value};
    text += std::to_string(point.number) + ". bar " + formatPosition(point.beat, bars) +
            ", " + controlValueText(at) + ", " + shapeWord(point.shape);
    if (point.shape == LanePointView::Shape::Curve)
      text += ' ' + formatNumber(point.tension);
    text += '\n';
  }
  return text;
}

std::string statusView(const ViewData& view) {
  if (!view.tempo || !view.transport.position)
    throw std::invalid_argument("status: the project needs exactly one transport");
  return "bar " + formatPosition(*view.transport.position, barsOf(view)) + ", tempo " +
         formatNumber(*view.tempo) +
         (view.transport.playing ? ", playing\n" : ", stopped\n");
}

std::string problemLines(const ViewData& view) {
  std::string text;
  for (const auto& problem : view.problems)
    text += std::string(kindWord(problem.kind)) + ": " + problem.text + '\n';
  return text;
}

std::string problemsView(const ViewData& view) {
  const auto text = problemLines(view);
  return text.empty() ? "no problems\n" : text;
}

} // namespace modular::daw
