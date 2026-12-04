#include "Rules.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <set>
#include <typeinfo>
#include <utility>

#include "Project.h"
#include "modular/NodeWarnings.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::MainOutputNode;
using nodes::SoundFontNode;
using nodes::TimerNode;
namespace subtype = nodes::subtype;

template <class Keep>
std::size_t countPorts(std::span<const PortSpec> ports, Keep keep) {
  return static_cast<std::size_t>(std::count_if(
      ports.begin(), ports.end(), [&](const PortSpec& port) { return keep(port.type); }));
}

bool isAudio(PortType type) { return type.domain == Domain::Audio; }
bool isTransport(PortType type) { return type == PortType::event(subtype::Transport); }
bool isMidi(PortType type) { return type == PortType::event(subtype::Midi); }

// "track: needs exactly one transport input, has 2", or nothing.
void requireOne(std::vector<Violation>& found, std::size_t count, const std::string& what,
                NodeRef node) {
  if (count != 1)
    found.push_back({what + ", has " + std::to_string(count), {std::move(node)}});
}

bool declares(const Workspace& project, const GraphPath& path, NodeId node,
              const char* role) {
  return project.annotation(path, node, kNoPort, kRoleKey) == role;
}

// Whether `to` is reached from `from` along wires, leaving `from` by `port`
// only, or by any output for kNoPort.
bool reaches(const Graph& graph, NodeId from, PortId port, NodeId to) {
  std::vector<NodeId> next;
  std::set<NodeId> seen;
  for (const auto& wire : graph.connections())
    if (wire.srcNode == from && (port == kNoPort || wire.srcPort == port))
      next.push_back(wire.dstNode);
  while (!next.empty()) {
    const auto node = next.back();
    next.pop_back();
    if (node == to) return true;
    if (!seen.insert(node).second) continue;
    for (const auto& wire : graph.connections())
      if (wire.srcNode == node) next.push_back(wire.dstNode);
  }
  return false;
}

// Whether `to`'s input `port` is fed, along wires, from `from`.
bool fedBy(const Graph& graph, NodeId to, PortId port, NodeId from) {
  std::vector<NodeId> next;
  std::set<NodeId> seen;
  for (const auto& wire : graph.connections())
    if (wire.dstNode == to && wire.dstPort == port) next.push_back(wire.srcNode);
  while (!next.empty()) {
    const auto node = next.back();
    next.pop_back();
    if (node == from) return true;
    if (!seen.insert(node).second) continue;
    for (const auto& wire : graph.connections())
      if (wire.dstNode == node) next.push_back(wire.srcNode);
  }
  return false;
}

template <class T>
std::vector<NodeId> topLevel(const Graph& graph) {
  std::vector<NodeId> found;
  for (const auto id : graph.nodeIds())
    if (typeid(graph.node(id)) == typeid(T)) found.push_back(id);
  return found;
}

// Rule 1.
std::vector<Violation> trackShape(const Workspace& project) {
  std::vector<Violation> found;
  const auto& graph = project.graph();
  for (const auto id : graph.nodeIds()) {
    const auto* track = dynamic_cast<const Supernode*>(&graph.node(id));
    if (!track || !declares(project, {}, id, kTrackRole)) continue;
    requireOne(found, countPorts(track->inputs(), isTransport),
               "track: needs exactly one transport input", {{}, id});
    requireOne(found, countPorts(track->outputs(), isAudio),
               "track: needs exactly one audio output", {{}, id});
  }
  return found;
}

// Rule 2, at any depth.
void instrumentShapeIn(const Workspace& project, const Graph& graph, GraphPath& path,
                       std::vector<Violation>& found) {
  for (const auto id : graph.nodeIds()) {
    const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(id));
    if (!supernode) continue;
    if (declares(project, path, id, kInstrumentRole)) {
      requireOne(found, countPorts(supernode->inputs(), isMidi),
                 "instrument: needs exactly one MIDI input", {path, id});
      requireOne(found, countPorts(supernode->outputs(), isAudio),
                 "instrument: needs exactly one audio output", {path, id});
    }
    path.push_back(id);
    instrumentShapeIn(project, supernode->inner(), path, found);
    path.pop_back();
  }
}

std::vector<Violation> instrumentShape(const Workspace& project) {
  std::vector<Violation> found;
  GraphPath path;
  instrumentShapeIn(project, project.graph(), path, found);
  return found;
}

// Rule 3.
std::vector<Violation> timerAndOutput(const Workspace& project) {
  std::vector<Violation> found;
  const auto counted = [&](std::vector<NodeId> ids, const std::string& what) {
    if (ids.size() == 1) return;
    Violation violation{"project: needs exactly one " + what + ", has " +
                            std::to_string(ids.size()),
                        {}};
    for (const auto id : ids) violation.nodes.push_back({{}, id});
    found.push_back(std::move(violation));
  };
  counted(topLevel<TimerNode>(project.graph()), "timer");
  counted(topLevel<MainOutputNode>(project.graph()), "main output");
  return found;
}

std::string clipLabel(const Workspace& project, const GraphPath& path, NodeId clip) {
  const auto name = nameOf(project, path, clip);
  return name.empty() ? "clip" : "clip " + name;
}

// Clip nodes anywhere but directly inside a top-level supernode that declares
// Track. One that declares it without its shape is left to rule 1.
void clipsOutside(const Workspace& project, const Graph& graph, GraphPath& path,
                  bool inTrack, std::vector<Violation>& found) {
  for (const auto id : graph.nodeIds()) {
    const auto& node = graph.node(id);
    if (typeid(node) == typeid(ClipNode) && !inTrack)
      found.push_back(
          {clipLabel(project, path, id) + ": outside any track", {{path, id}}});
    if (const auto* supernode = dynamic_cast<const Supernode*>(&node)) {
      const bool track = path.empty() && declares(project, path, id, kTrackRole);
      path.push_back(id);
      clipsOutside(project, supernode->inner(), path, track, found);
      path.pop_back();
    }
  }
}

// Rule 4. Where the top level lacks exactly one timer or main output, rule 3
// reports it and what would be wired to it is not checked.
std::vector<Violation> clipsHeard(const Workspace& project) {
  std::vector<Violation> found;
  const auto& graph = project.graph();
  const auto timer = timerOf(project);
  const auto output = mainOutputOf(project);
  for (const auto id : tracks(project)) {
    const auto& track = static_cast<const Supernode&>(graph.node(id));
    const auto& inner = track.inner();
    const auto transport =
        std::find_if(track.inputs().begin(), track.inputs().end(),
                     [](const PortSpec& port) { return isTransport(port.type); })->id;
    const auto audio =
        std::find_if(track.outputs().begin(), track.outputs().end(),
                     [](const PortSpec& port) { return isAudio(port.type); })->id;
    if (timer && !fedBy(graph, id, transport, *timer))
      found.push_back({"track: not driven by the timer", {{{}, id}}});
    if (output && !reaches(graph, id, audio, *output))
      found.push_back({"track: cannot be heard: its output does not reach the main output",
                       {{{}, id}}});
    const auto transportIn = track.boundaryFor(transport);
    const auto audioOut = track.boundaryFor(audio);
    for (const auto clip : clipsOf(project, id)) {
      const auto& node = static_cast<const ClipNode&>(inner.node(clip));
      const auto label = clipLabel(project, {id}, clip);
      if (!fedBy(inner, clip, node.transport(), transportIn))
        found.push_back(
            {label + ": not driven by the track's transport input", {{{id}, clip}}});
      if (!reaches(inner, clip, kNoPort, audioOut))
        found.push_back({label + ": cannot be heard: its output does not reach the "
                                 "track's output",
                         {{{id}, clip}}});
    }
  }
  GraphPath path;
  clipsOutside(project, graph, path, false, found);
  return found;
}

// "Bass: " for a node in, or of, a top-level node declaring Track and named.
std::string trackPrefix(const Workspace& project, const NodeRef& ref) {
  const auto top = ref.path.empty() ? ref.node : ref.path.front();
  if (!declares(project, {}, top, kTrackRole)) return {};
  const auto name = nameOf(project, {}, top);
  return name.empty() ? std::string() : name + ": ";
}

const Node& nodeAt(const Graph& graph, const NodeRef& ref) {
  const Graph* holder = &graph;
  for (const auto id : ref.path)
    holder = &static_cast<const Supernode&>(holder->node(id)).inner();
  return holder->node(ref.node);
}

std::string spelled(const std::filesystem::path& path) {
  const auto text = path.generic_u8string();
  return {text.begin(), text.end()};
}

// A linked soundfont's warning spells its file as the node holds it, a whole
// path; the DAW names it from the project file's folder, as the file does.
std::string fromProjectFolder(std::string text, const Node& node,
                              const std::filesystem::path& projectFile) {
  const auto* font = dynamic_cast<const SoundFontNode*>(&node);
  if (!font || !font->linked() || projectFile.empty()) return text;
  std::error_code error;
  const auto folder = std::filesystem::absolute(projectFile, error).parent_path();
  if (error) return text;
  const auto relative = font->linkedFile().lexically_relative(folder);
  const auto whole = spelled(font->linkedFile());
  const auto at = text.find(whole);
  if (relative.empty() || whole.empty() || at == std::string::npos) return text;
  return text.replace(at, whole.size(), spelled(relative));
}

} // namespace

bool hasTrackShape(const Supernode& supernode) {
  return countPorts(supernode.inputs(), isTransport) == 1 &&
         countPorts(supernode.outputs(), isAudio) == 1;
}

std::span<const Constraint> rules() {
  static const Constraint all[]{trackShape, instrumentShape, timerAndOutput, clipsHeard};
  return all;
}

std::vector<Violation> violations(const Workspace& project) {
  return checkConstraints(project, rules());
}

std::string problemLines(const Workspace& project,
                         const std::filesystem::path& projectFile) {
  std::string text;
  for (const auto& violation : violations(project))
    text += "violation: " +
            (violation.nodes.empty() ? std::string()
                                     : trackPrefix(project, violation.nodes.front())) +
            violation.text + '\n';
  for (const auto& warning : nodeWarnings(project.graph())) {
    const NodeRef ref{warning.path, warning.node};
    text += "warning: " + trackPrefix(project, ref) +
            fromProjectFolder(warning.text, nodeAt(project.graph(), ref), projectFile) +
            '\n';
  }
  return text;
}

std::string problemsView(const Workspace& project,
                         const std::filesystem::path& projectFile) {
  const auto text = problemLines(project, projectFile);
  return text.empty() ? "no problems\n" : text;
}

} // namespace modular::daw
