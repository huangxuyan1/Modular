#include "GraphShape.h"

#include <algorithm>
#include <functional>
#include <span>

#include "modular/Supernode.h"

namespace modular::daw {

GraphShape::GraphShape(const Graph& graph) {
  read(graph);
  std::sort(nodes_.begin(), nodes_.end(), std::less<const Node*>());
}

bool GraphShape::holds(const Node* node) const {
  return std::binary_search(nodes_.begin(), nodes_.end(), node,
                            std::less<const Node*>());
}

void GraphShape::read(const Graph& graph) {
  const auto ports = [this](std::span<const PortSpec> list) {
    words_.push_back(list.size());
    for (const PortSpec& port : list)
      words_.insert(words_.end(),
                    {port.id, static_cast<std::uint64_t>(port.type.domain),
                     port.type.sub, port.type.channels});
  };
  // Each list is written with its length first, so no two graphs spell the
  // same words.
  words_.push_back(graph.nodeCount());
  for (const auto id : graph.nodeIds()) {
    const Node& node = graph.node(id);
    nodes_.push_back(&node);
    words_.push_back(id);
    words_.push_back(reinterpret_cast<std::uintptr_t>(&node));
    ports(node.inputs());
    ports(node.outputs());
    const auto* supernode = dynamic_cast<const Supernode*>(&node);
    words_.push_back(supernode ? 1 : 0);
    if (supernode) read(supernode->inner());
  }
  words_.push_back(graph.connections().size());
  for (const Connection& wire : graph.connections())
    words_.insert(words_.end(),
                  {wire.srcNode, wire.srcPort, wire.dstNode, wire.dstPort});
}

} // namespace modular::daw
