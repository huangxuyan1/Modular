#pragma once

#include <cstdint>
#include <vector>

#include "modular/Graph.h"

namespace modular::daw {

// What an Engine is compiled from: every node at every depth, as the object
// it is, with its ports, and every wire. Two shapes are equal exactly when an
// Engine compiled for one may go on running the other. So comparing the shape
// before and after a change tells a structural edit, which needs a recompile,
// from a value change, which needs none (ADR-0011): the play loop asks this of
// every change and keeps no list of commands.
//
// A node is told apart by its address. That is safe against a shape an Engine
// was compiled from, since the Engine keeps those nodes alive, and no new node
// can take the address of one of them.
class GraphShape {
public:
  explicit GraphShape(const Graph& graph);

  // Whether the node is in the graph, at any depth.
  bool holds(const Node* node) const;

  friend bool operator==(const GraphShape&, const GraphShape&) = default;

private:
  void read(const Graph& graph);

  std::vector<const Node*> nodes_;   // sorted
  std::vector<std::uint64_t> words_; // every id, port type and wire, in order
};

} // namespace modular::daw
