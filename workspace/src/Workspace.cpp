#include "modular/Workspace.h"

#include <algorithm>
#include <stdexcept>

#include "modular/Supernode.h"

namespace modular {
namespace {

// A node's own entries sort before its ports' because no port id is lower.
static_assert(kNoPort == 0);

bool hasPort(const Node& node, PortId port) {
  const auto named = [port](const PortSpec& spec) { return spec.id == port; };
  return std::ranges::any_of(node.inputs(), named) ||
         std::ranges::any_of(node.outputs(), named);
}

void requirePrefixed(const std::string& key) {
  const auto dot = key.find('.');
  if (dot == std::string::npos || dot == 0 || dot + 1 == key.size())
    throw std::invalid_argument("annotation: key needs an app prefix");
}

} // namespace

const Node& Workspace::requireTarget(const GraphPath& path, NodeId node,
                                     PortId port) const {
  const Graph* graph = &graph_;
  for (const auto supernode : path) {
    const auto* holder = dynamic_cast<const Supernode*>(&graph->node(supernode));
    if (!holder)
      throw std::invalid_argument("annotation: path leads through no supernode");
    graph = &holder->inner();
  }
  const auto& owner = graph->node(node);
  if (port != kNoPort && !hasPort(owner, port))
    throw std::invalid_argument("annotation: unknown port");
  return owner;
}

void Workspace::setAnnotation(NodeId node, const std::string& key, std::string value) {
  setAnnotation({}, node, kNoPort, key, std::move(value));
}

void Workspace::setAnnotation(NodeId node, PortId port, const std::string& key,
                              std::string value) {
  setAnnotation({}, node, port, key, std::move(value));
}

void Workspace::setAnnotation(const GraphPath& path, NodeId node, PortId port,
                              const std::string& key, std::string value) {
  requireTarget(path, node, port);
  requirePrefixed(key);
  annotations_[Target{path, node, port, key}] = std::move(value);
}

std::optional<std::string> Workspace::annotation(NodeId node,
                                                 const std::string& key) const {
  return annotation({}, node, kNoPort, key);
}

std::optional<std::string> Workspace::annotation(NodeId node, PortId port,
                                                 const std::string& key) const {
  return annotation({}, node, port, key);
}

std::optional<std::string> Workspace::annotation(const GraphPath& path, NodeId node,
                                                 PortId port,
                                                 const std::string& key) const {
  requireTarget(path, node, port);
  const auto at = annotations_.find(Target{path, node, port, key});
  if (at == annotations_.end()) return std::nullopt;
  return at->second;
}

bool Workspace::removeAnnotation(NodeId node, const std::string& key) {
  return removeAnnotation({}, node, kNoPort, key);
}

bool Workspace::removeAnnotation(NodeId node, PortId port, const std::string& key) {
  return removeAnnotation({}, node, port, key);
}

bool Workspace::removeAnnotation(const GraphPath& path, NodeId node, PortId port,
                                 const std::string& key) {
  requireTarget(path, node, port);
  return annotations_.erase(Target{path, node, port, key}) != 0;
}

std::vector<Annotation> Workspace::annotations(NodeId node) const {
  return annotations({}, node);
}

std::vector<Annotation> Workspace::annotations(const GraphPath& path, NodeId node) const {
  const auto& owner = requireTarget(path, node, kNoPort);
  std::vector<Annotation> entries;
  for (auto at = annotations_.lower_bound(Target{path, node, kNoPort, {}});
       at != annotations_.end() && std::get<0>(at->first) == path &&
       std::get<1>(at->first) == node;
       ++at) {
    const auto port = std::get<2>(at->first);
    // A port the node has since dropped keeps nothing a caller can reach.
    if (port != kNoPort && !hasPort(owner, port)) continue;
    entries.push_back({port, std::get<3>(at->first), at->second});
  }
  return entries;
}

void Workspace::deleteNodeWithConnections(NodeId node) {
  const auto wires = graph_.connectionsOf(node);
  for (const auto& wire : wires) graph_.disconnect(wire.dstNode, wire.dstPort);
  graph_.removeNode(node);
  // The node's own entries, under the empty path.
  auto at = annotations_.lower_bound(Target{GraphPath{}, node, kNoPort, {}});
  while (at != annotations_.end() && std::get<0>(at->first).empty() &&
         std::get<1>(at->first) == node)
    at = annotations_.erase(at);
  // Everything inside a supernode: every path that starts with its id.
  at = annotations_.lower_bound(Target{GraphPath{node}, kNoNode, kNoPort, {}});
  while (at != annotations_.end() && !std::get<0>(at->first).empty() &&
         std::get<0>(at->first).front() == node)
    at = annotations_.erase(at);
}

} // namespace modular
