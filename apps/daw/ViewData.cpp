#include "ViewData.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <span>
#include <typeinfo>
#include <utility>

#include "Bars.h"
#include "Bounce.h"
#include "Controls.h"
#include "Controllers.h"
#include "Lanes.h"
#include "Modulators.h"
#include "Notes.h"
#include "Mixer.h"
#include "Project.h"
#include "Rules.h"
#include "TempoLane.h"
#include "Transport.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::MainOutputNode;
using nodes::MixNode;
using nodes::TimerNode;

// What the track's instrument is. A soundfont instrument names its file, by
// its file name alone, and its preset; any other instrument is generic.
std::string instrumentOfTrack(const Workspace& project, NodeId track) {
  if (!instrumentOf(project, track)) return "no instrument";
  const auto* font = soundFontOf(project, track);
  if (!font) return "instrument";
  const auto preset =
      "preset " + std::to_string(font->bank()) + ':' + std::to_string(font->program());
  if (!font->linked()) return "soundfont, " + preset;
  const auto file = font->linkedFile().filename().u8string();
  return "soundfont " + std::string(file.begin(), file.end()) + ", " + preset;
}

// Whether a top-level node is one the views know: a track, a transport, a
// main output, a mix node feeding a main output, or the solo node. A
// transport is a bare timer or a supernode declaring the role with the
// transport's shape. Rule 3 reports more than one transport or main output;
// the views still know them.
bool known(const Workspace& project, NodeId id, const std::vector<NodeId>& shown,
           std::optional<NodeId> solo) {
  const auto& graph = project.graph();
  const auto& node = graph.node(id);
  if (solo == id) return true;
  if (typeid(node) == typeid(TimerNode) || typeid(node) == typeid(MainOutputNode))
    return true;
  if (const auto* supernode = dynamic_cast<const Supernode*>(&node);
      supernode && project.annotation(id, kRoleKey) == kTransportRole &&
      transportProblems(*supernode).empty())
    return true;
  if (typeid(node) == typeid(MixNode)) {
    for (const auto& wire : graph.connectionsOf(id))
      if (wire.srcNode == id &&
          typeid(graph.node(wire.dstNode)) == typeid(MainOutputNode))
        return true;
    return false;
  }
  return std::find(shown.begin(), shown.end(), id) != shown.end();
}

// --- the serialized form -----------------------------------------------------

std::string number(double value) {
  char text[32];
  const auto result = std::to_chars(text, text + sizeof text, value);
  return std::string(text, result.ptr);
}

std::string number(std::optional<double> value) {
  return value ? number(*value) : "none";
}

const char* onOff(bool set) { return set ? "on" : "off"; }

std::string quoted(const std::string& text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    if (c == '\n') out += "\\n";
    else out += c;
  }
  return out + '"';
}

// --- lanes (Lanes.h) ----------------------------------------------------------

LanePointView::Shape shapeOf(nodes::LineShape shape) {
  switch (shape) {
  case nodes::LineShape::Straight: return LanePointView::Shape::Straight;
  case nodes::LineShape::Hold: return LanePointView::Shape::Hold;
  case nodes::LineShape::Curve: return LanePointView::Shape::Curve;
  }
  return LanePointView::Shape::Straight;
}

nodes::LineShape lineShapeOf(LanePointView::Shape shape) {
  switch (shape) {
  case LanePointView::Shape::Straight: return nodes::LineShape::Straight;
  case LanePointView::Shape::Hold: return nodes::LineShape::Hold;
  case LanePointView::Shape::Curve: return nodes::LineShape::Curve;
  }
  return nodes::LineShape::Straight;
}

std::optional<LaneView> laneViewOf(const Workspace& project, const Control& control) {
  const auto lane = laneOf(project, control);
  if (!lane) return std::nullopt;
  LaneView shown{lane->overridden, lane->floor, {}};
  for (std::size_t i = 0; i < lane->points.size(); ++i) {
    const auto& point = lane->points[i];
    shown.points.push_back(
        {i + 1, point.beat, point.value, shapeOf(point.shape), point.tension});
  }
  return shown;
}

// The control's lane and its points as records, or nothing.
std::string laneRecords(const ControlView& control) {
  if (!control.lane) return {};
  const auto& lane = *control.lane;
  std::string text = std::string("    lane state ") +
                     (lane.overridden ? "overridden" : "on") + " floor " +
                     number(lane.floor) + '\n';
  for (const auto& point : lane.points)
    text += "      point number " + std::to_string(point.number) + " beat " +
            number(point.beat) + " value " +
            (control.flag ? onOff(point.value >= 0.5) : number(point.value)) + " shape " +
            shapeWord(point.shape) + " tension " + number(point.tension) + '\n';
  return text;
}

// The tempo lane (TempoLane.h) as the view data shows it, or nothing.
std::optional<LaneView> tempoLaneView(const Workspace& project) {
  const auto lane = tempoLaneOf(project);
  if (!lane) return std::nullopt;
  LaneView shown{lane->overridden, tempoKind().low, {}};
  for (std::size_t i = 0; i < lane->points.size(); ++i) {
    const auto& point = lane->points[i];
    shown.points.push_back(
        {i + 1, point.beat, point.value, shapeOf(point.shape), point.tension});
  }
  return shown;
}

// The tempo lane and its points as records, or nothing.
std::string tempoLaneRecords(const TransportView& transport) {
  if (!transport.tempoLane) return {};
  const auto& lane = *transport.tempoLane;
  std::string text = std::string("tempo-lane state ") +
                     (lane.overridden ? "overridden" : "on") + '\n';
  for (const auto& point : lane.points)
    text += "  point number " + std::to_string(point.number) + " beat " +
            number(point.beat) + " value " + number(point.value) + " shape " +
            shapeWord(point.shape) + " tension " + number(point.tension) + '\n';
  return text;
}

// --- modulators --------------------------------------------------------------

std::vector<ModulatorView> modulatorViews(const Workspace& project,
                                          const Control& control) {
  std::vector<ModulatorView> views;
  for (const auto& modulator : modulatorsOf(project, control)) {
    ModulatorView shown;
    shown.number = modulator.number;
    shown.kind = modulatorKindName(modulator.kind);
    const auto name = modulatorName(control, modulator.number);
    shown.depth = name + ".depth";
    if (modulator.kind == ModulatorKind::Lfo) {
      shown.wave = nodes::LfoNode::nameOf(modulator.wave);
      shown.rate = name + ".rate";
      shown.lengthUnit = nodes::LfoNode::nameOf(modulator.length.unit);
      shown.length = modulator.length.amount;
      shown.lengthWord = lfoLengthWord(modulator.length);
      shown.phase = modulator.phase;
    } else if (modulator.kind == ModulatorKind::Controller) {
      shown.controller = nodes::ControllerNode::nameOf(modulator.controller);
    } else {
      shown.attack = modulator.attack;
      shown.release = modulator.release;
    }
    views.push_back(std::move(shown));
  }
  return views;
}

std::string modulatorRecords(const ControlView& control) {
  std::string text;
  for (const auto& modulator : control.modulators) {
    text += "    modulator number " + std::to_string(modulator.number) + " kind " +
            modulator.kind;
    const bool lfo = modulator.kind == "lfo";
    if (lfo)
      text += " wave " + modulator.wave;
    else if (modulator.kind == "controller")
      text += " controller " + modulator.controller;
    else
      text += " attack " + number(modulator.attack) + " release " +
              number(modulator.release);
    text += " depth " + quoted(modulator.depth);
    if (lfo)
      text += " rate " + quoted(modulator.rate) + " length " +
              quoted(modulator.lengthWord) + " unit " + modulator.lengthUnit +
              " amount " + number(modulator.length) + " phase " +
              number(modulator.phase);
    text += '\n';
  }
  return text;
}

} // namespace

const char* shapeWord(LanePointView::Shape shape) {
  return shapeWord(lineShapeOf(shape));
}

double laneValueAt(const LaneView& lane, double beat) {
  const auto& points = lane.points;
  if (points.empty()) return 0.0;
  // Only the point in force at the beat and the one after it count, so the line
  // reads those two, or the one there is, with nothing copied: a window asks
  // this at every pixel of a lane.
  const auto after = std::upper_bound(
      points.begin(), points.end(), beat,
      [](double at, const LanePointView& point) { return at < point.beat; });
  const auto first = after == points.begin() ? after : after - 1;
  const auto last = after == points.end() ? after : after + 1;
  std::array<nodes::LinePoint, 2> around;
  std::size_t count = 0;
  for (auto point = first; point != last; ++point)
    around[count++] = {point->beat, point->value, lineShapeOf(point->shape),
                       point->tension};
  return nodes::lineValueAt(std::span(around.data(), count), beat, lane.floor);
}

double lfoSignalAt(const ModulatorView& lfo, double place) {
  const auto wave = nodes::LfoNode::waveNamed(lfo.wave);
  if (lfo.kind != "lfo" || !wave) return 0.0;
  return nodes::LfoNode::signalAt(*wave, place, lfo.phase);
}

std::string idText(NodeId node) { return '#' + std::to_string(node); }

double secondsAt(const ViewData& view, double beat) {
  return secondsAt(view, std::vector<double>{beat}).front();
}

std::vector<double> secondsAt(const ViewData& view, const std::vector<double>& beats) {
  const double tempo = view.tempo.value_or(0.0);
  const auto& lane = view.transport.tempoLane;
  std::vector<double> seconds(beats.size(), 0.0);
  if (!lane || lane->overridden) {
    for (std::size_t i = 0; tempo > 0 && i < beats.size(); ++i)
      seconds[i] = beats[i] * 60.0 / tempo;
    return seconds;
  }
  std::vector<nodes::LinePoint> points;
  for (const auto& point : lane->points)
    points.push_back({point.beat, point.value, lineShapeOf(point.shape), point.tension});
  // Walked once, in beat order.
  std::vector<std::size_t> order(beats.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  std::sort(order.begin(), order.end(),
            [&](std::size_t a, std::size_t b) { return beats[a] < beats[b]; });
  std::vector<double> sorted;
  for (const auto i : order) sorted.push_back(beats[i]);
  const auto frames = nodes::framesToBeats(points, tempo, sorted, kBounceRate);
  for (std::size_t i = 0; i < order.size(); ++i)
    seconds[order[i]] = frames[i] / kBounceRate;
  return seconds;
}

const char* kindWord(ProblemView::Kind kind) {
  return kind == ProblemView::Kind::Violation ? "violation" : "warning";
}

ViewData readView(const Workspace& project, bool playing,
                  const std::filesystem::path& projectFile) {
  ViewData view;
  const auto& graph = project.graph();
  if (const auto transport = transportOf(project)) {
    view.tempo = timerAt(project, *transport).tempo();
    view.transport.position = heardPosition(project, *transport, playing);
    if (const auto* loop = loopAt(project, *transport))
      view.transport.loop = LoopView{loop->start(), loop->end(), loop->on()};
    const Bars bars(timerAt(project, *transport).signatures());
    for (std::size_t i = 0; i < bars.signatures().size(); ++i) {
      const auto& signature = bars.signatures()[i];
      view.transport.signatures.push_back({static_cast<std::size_t>(bars.firstBar(i)),
                                           signature.beat,
                                           static_cast<int>(signature.numerator),
                                           static_cast<int>(signature.denominator)});
    }
    view.transport.tempoLane = tempoLaneView(project);
  }
  view.transport.playing = playing;

  const auto all = tracks(project);
  for (std::size_t i = 0; i < all.size(); ++i) {
    const auto track = all[i];
    TrackView shown{track, i + 1, nameOf(project, {}, track),
                    instrumentOfTrack(project, track), {}};
    const auto strip = stripValuesOf(project, track);
    shown.volume = strip.volume;
    shown.pan = strip.pan;
    shown.mute = strip.mute;
    shown.solo = strip.solo;
    for (const auto& control : controlsOf(project, track)) {
      shown.controls.push_back({control.name, control.kind->units, control.kind->flag,
                                control.value});
      shown.controls.back().lane = laneViewOf(project, control);
      shown.controls.back().modulators = modulatorViews(project, control);
      shown.controls.back().low = control.kind->low;
      shown.controls.back().high = control.kind->high;
    }
    const auto& inner = static_cast<const Supernode&>(graph.node(track)).inner();
    const auto clips = clipsOf(project, track);
    for (std::size_t c = 0; c < clips.size(); ++c) {
      const auto& clip = static_cast<const ClipNode&>(inner.node(clips[c]));
      ClipView shownClip{clips[c], c + 1, nameOf(project, {track}, clips[c]),
                         clip.start(), clip.length(), clip.offset()};
      const auto read = readNotes(clip);
      for (std::size_t n = 0; n < read.notes.size(); ++n) {
        const auto& note = read.notes[n];
        shownClip.notes.push_back(
            {n + 1, note.start, note.length, note.key, note.velocity, note.channel});
      }
      shownClip.others = read.others;
      for (const auto& [controller, messages] : readControllers(clip))
        for (std::size_t m = 0; m < messages.size(); ++m)
          shownClip.controllers.push_back({m + 1, controllerName(controller),
                                           messages[m].beat, messages[m].value,
                                           messages[m].channel});
      shown.clips.push_back(std::move(shownClip));
    }
    view.tracks.push_back(std::move(shown));
  }

  // A generic entry for each top-level node the views do not know, such as a
  // supernode declaring Track without the track's shape or a clip outside any
  // track, so nothing in the project goes unseen.
  const auto solo = soloNodeOf(project);
  for (const auto node : graph.nodeIds()) {
    if (known(project, node, all, solo)) continue;
    const auto& held = graph.node(node);
    std::string kind;
    if (dynamic_cast<const Supernode*>(&held)) kind = "supernode";
    else if (typeid(held) == typeid(ClipNode)) kind = "clip";
    view.others.push_back({node, kind, nameOf(project, {}, node)});
  }

  view.problems = problemsOf(project, projectFile);
  return view;
}

std::string serializeView(const ViewData& view) {
  std::string text = "tempo " + number(view.tempo) + '\n';
  text += std::string("transport ") + (view.transport.playing ? "playing" : "stopped") +
          " position " + number(view.transport.position);
  if (const auto& loop = view.transport.loop)
    text += std::string(" loop ") + (loop->on ? "on" : "off") + " start " +
            number(loop->start) + " end " + number(loop->end);
  else
    text += " loop none";
  if (view.transport.level) text += " level " + number(*view.transport.level);
  text += '\n';
  for (const auto& signature : view.transport.signatures)
    text += "signature bar " + std::to_string(signature.bar) + " beat " +
            number(signature.beat) + " numerator " + std::to_string(signature.numerator) +
            " denominator " + std::to_string(signature.denominator) + '\n';
  text += tempoLaneRecords(view.transport);
  for (const auto& meter : view.transport.levels)
    text += "meter track " + idText(meter.track) + " level " + number(meter.level) + '\n';
  for (const auto& track : view.tracks) {
    text += "track " + idText(track.id) + " number " + std::to_string(track.number) +
            " name " + quoted(track.name) + " instrument " + quoted(track.instrument) +
            " volume " + number(track.volume) + " pan " + number(track.pan) + " mute " +
            onOff(track.mute) + " solo " + onOff(track.solo) + '\n';
    for (const auto& control : track.controls) {
      text += "  control name " + quoted(control.name) + " units " +
              quoted(control.units) + " value ";
      if (control.flag && control.value) text += onOff(*control.value >= 0.5);
      else text += number(control.value);
      if (control.flag)
        text += std::string(" low ") + onOff(control.low >= 0.5) + " high " +
                onOff(control.high >= 0.5);
      else
        text += " low " + number(control.low) + " high " + number(control.high);
      text += '\n';
      text += laneRecords(control);
      text += modulatorRecords(control);
    }
    for (const auto& clip : track.clips) {
      text += "  clip " + idText(clip.id) + " number " + std::to_string(clip.number) +
              " name " + quoted(clip.name) + " start " + number(clip.start) +
              " length " + number(clip.length) + " offset " + number(clip.offset) +
              " others " + std::to_string(clip.others) + '\n';
      for (const auto& note : clip.notes)
        text += "    note number " + std::to_string(note.number) + " start " +
                number(note.start) + " length " + number(note.length) + " key " +
                std::to_string(note.key) + " velocity " + std::to_string(note.velocity) +
                " channel " + std::to_string(note.channel) + '\n';
      for (const auto& message : clip.controllers)
        text += "    controller name " + message.controller + " number " +
                std::to_string(message.number) + " beat " + number(message.beat) +
                " value " + std::to_string(message.value) + " channel " +
                std::to_string(message.channel) + '\n';
    }
  }
  for (const auto& other : view.others) {
    text += "other " + idText(other.id);
    if (!other.kind.empty()) text += " kind " + other.kind;
    text += " name " + quoted(other.name) + '\n';
  }
  for (const auto& problem : view.problems) {
    text += kindWord(problem.kind);
    if (problem.track != kNoNode) text += " track " + idText(problem.track);
    text += " text " + quoted(problem.text) + '\n';
  }
  return text;
}

} // namespace modular::daw
