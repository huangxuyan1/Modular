#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "ValueRuns.h"

// Small nodes that work on value wires alone: a select, a sum, a node that
// turns decibels into a gain, and a product. An app puts them between a value
// source and the value input it feeds, so that something else can take the
// source's place, be added on top, be scaled or be written in other units,
// while the input reads one wire as before. Nothing here knows who feeds them
// or why.
//
// Each follows the steps on its inputs in runs (ValueRuns.h) and writes its
// output's steps on the frames they fall on, so a step passes through a chain
// of them on its own frame.

namespace modular::nodes {

// Passes one of its two value inputs, `first` or `second`, to `out`, as its
// switch, a setting, picks. The value picked passes byte for byte, whatever it
// holds, and so does each of its steps, on its frame; an unwired input passes
// as an empty value, which reads as zero. The switch is set between blocks, as
// every setting is.
class SelectNode : public Node {
public:
  enum class Pick : std::uint8_t { First, Second };

  explicit SelectNode(Graph& graph, Pick pick = Pick::First) : Node(graph), pick_(pick) {
    first_ = addInput(PortType::value(subtype::Float), "first");
    second_ = addInput(PortType::value(subtype::Float), "second");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId first() const { return first_; }
  PortId second() const { return second_; }
  PortId out() const { return out_; }

  Pick pick() const { return pick_; }
  void setPick(Pick pick) { pick_ = pick; }

  void process(ProcessContext& ctx) override {
    const PortId picked = pick_ == Pick::First ? first_ : second_;
    const ValueView in = ctx.valueIn(picked);
    ValueSlot& out = ctx.valueOut(out_);
    forEachRun(ctx, {picked}, [&](std::uint32_t from, std::uint32_t) {
      const auto bytes = in.bytesAt(from);
      out.stepBytes(from, bytes.data(), bytes.size());
    });
  }

private:
  PortId first_ = kNoPort, second_ = kNoPort, out_ = kNoPort;
  Pick pick_;
};

// Adds its value inputs into `out`: the first as it is, then each of the
// others in input order, so one input passes bit for bit, and a node with no
// inputs writes 0. It steps wherever an input steps. Arity varies as the
// any-set node's does: inputs are a homogeneous set all named `in`,
// appendInput() adds one after the others, and graph.removePort() removes any
// one, a middle one included, unless it is wired. An unwired input reads zero.
class SumNode : public Node {
public:
  SumNode(Graph& graph, std::uint32_t inputCount) : Node(graph) {
    ins_.reserve(inputCount);
    for (std::uint32_t i = 0; i < inputCount; ++i)
      ins_.push_back(addInput(PortType::value(subtype::Float), "in"));
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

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

  void process(ProcessContext& ctx) override {
    ValueSlot& out = ctx.valueOut(out_);
    forEachRun(ctx, ins_, [&](std::uint32_t from, std::uint32_t) {
      float total = 0.0f;
      for (std::size_t i = 0; i < ins_.size(); ++i) {
        const float value = ctx.valueIn(ins_[i]).valueAt<float>(from);
        total = i == 0 ? value : total + value;
      }
      out.step(from, total);
    });
  }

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

// Turns a level in decibels on `decibels` into the factor a gain multiplies by,
// on `gain`: 10^(dB / 20), worked out in double and written as a float. It
// holds +6 dB at most, so a louder value gives +6 dB's factor. Minus infinity,
// and a non-number, give 0: silence. It turns each step on the step's frame.
class DecibelsToGainNode : public Node {
public:
  // The loudest level the node passes, in decibels.
  static constexpr double kMostDecibels = 6.0;

  explicit DecibelsToGainNode(Graph& graph) : Node(graph) {
    decibels_ = addInput(PortType::value(subtype::Float), "decibels");
    gain_ = addOutput(PortType::value(subtype::Float), "gain");
  }

  PortId decibels() const { return decibels_; }
  PortId gain() const { return gain_; }

  // The factor the node writes for a level: what an app setting a gain from
  // decibels may write itself, to be heard the same.
  static float gainOf(float decibels) {
    if (!(decibels > -std::numeric_limits<float>::infinity())) return 0.0f;
    const double held = std::min(static_cast<double>(decibels), kMostDecibels);
    return static_cast<float>(std::pow(10.0, held / 20.0));
  }

  void process(ProcessContext& ctx) override {
    const ValueView decibels = ctx.valueIn(decibels_);
    ValueSlot& gain = ctx.valueOut(gain_);
    forEachRun(ctx, {decibels_}, [&](std::uint32_t from, std::uint32_t) {
      gain.step(from, gainOf(decibels.valueAt<float>(from)));
    });
  }

private:
  PortId decibels_ = kNoPort, gain_ = kNoPort;
};

// Multiplies the value on `in` by the value on `by`, into `out`: worked out in
// double and written as a float, a zero always as +0, so a product with 0
// added to a sum passes the sum's other inputs bit for bit. It steps wherever
// either input steps. An unwired input reads zero.
class ProductNode : public Node {
public:
  explicit ProductNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::value(subtype::Float), "in");
    by_ = addInput(PortType::value(subtype::Float), "by");
    out_ = addOutput(PortType::value(subtype::Float), "out");
  }

  PortId in() const { return in_; }
  PortId by() const { return by_; }
  PortId out() const { return out_; }

  // What the node writes for two values.
  static float productOf(float value, float by) {
    return static_cast<float>(static_cast<double>(value) * static_cast<double>(by)) +
           0.0f;
  }

  void process(ProcessContext& ctx) override {
    const ValueView in = ctx.valueIn(in_);
    const ValueView by = ctx.valueIn(by_);
    ValueSlot& out = ctx.valueOut(out_);
    forEachRun(ctx, {in_, by_}, [&](std::uint32_t from, std::uint32_t) {
      out.step(from, productOf(in.valueAt<float>(from), by.valueAt<float>(from)));
    });
  }

private:
  PortId in_ = kNoPort, by_ = kNoPort, out_ = kNoPort;
};

} // namespace modular::nodes
