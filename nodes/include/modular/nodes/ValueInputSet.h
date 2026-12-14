#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"

// What a node with any number of value inputs shares, whatever it makes of
// them: its variable arity (CONTEXT.md). Its inputs are a value input set: a
// homogeneous set, all named `in`, in an order the node keeps. Its one output
// is a value named `out`. appendInput() adds an input after the others, and
// graph.removePort() removes any one, a middle one included, unless it is
// wired; a removal undone puts the input back where it was. The any-set node
// (MixerNodes.h) and the sum (ValueNodes.h) are such nodes, each with its own
// process().

namespace modular::nodes {

class ValueInputSetNode : public Node {
public:
  PortId in(std::uint32_t index) const { return ins_[index]; }
  PortId out() const { return out_; }

  std::uint32_t inputCount() const { return static_cast<std::uint32_t>(ins_.size()); }

  // Edit-only. Adds one input after the others with a newly minted id.
  PortId appendInput() {
    // Reserve first, so a port once minted is always recorded here.
    ins_.reserve(ins_.size() + 1);
    ins_.push_back(addInput(PortType::value(subtype::Float), "in"));
    return ins_.back();
  }

protected:
  ValueInputSetNode(Graph& graph, std::uint32_t inputCount) : Node(graph) {
    ins_.reserve(inputCount);
    for (std::uint32_t i = 0; i < inputCount; ++i)
      ins_.push_back(addInput(PortType::value(subtype::Float), "in"));
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  // The inputs in their order, for process().
  std::span<const PortId> ins() const { return ins_; }

private:
  void portRemoved(PortId port) override { std::erase(ins_, port); }
  // Every input is in ins_ in list order, so the port's place there is its
  // place in inputs().
  void portRestored(PortId port) override {
    const auto ports = inputs();
    for (std::size_t i = 0; i < ports.size(); ++i)
      if (ports[i].id == port)
        ins_.insert(ins_.begin() + static_cast<std::ptrdiff_t>(i), port);
  }

  std::vector<PortId> ins_;
  PortId out_ = kNoPort;
};

} // namespace modular::nodes
