#pragma once

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "ValueRamp.h"
#include "ValueRuns.h"

// The medium-agnostic half of the node library: sources, level, summing, and
// a sink. Nothing here knows what it is carrying — grep this file for "midi"
// and you get nothing, one layer up from the same rule about the kernel. A
// speech or transcription pipeline should be buildable from this file alone;
// anything that knows what a note is lives in MidiNodes.h.
//
// TriggerAtNode stands in for a transport's start signal, and ConstFloatNode
// for a value someone can drag; a real transport and a real control surface
// are just richer sets of nodes like these.
//
// Every node here takes the graph it is built into as its first constructor
// parameter (graph.addNode<GainNode>(1)), keeps the port ids that come back
// in its own members, and names those members again in process(). A port's
// position never appears.

namespace modular::nodes {

// --- sources -------------------------------------------------------------

// Emits one trigger event when stream time crosses a configured frame.
class TriggerAtNode : public Node {
public:
  TriggerAtNode(Graph& graph, std::uint64_t atFrame) : Node(graph), atFrame_(atFrame) {
    trigger_ = addOutput(PortType::event(subtype::Trigger), "trigger");
  }

  PortId trigger() const { return trigger_; }

  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    const std::uint64_t end = start + ctx.numFrames();
    if (atFrame_ >= start && atFrame_ < end) {
      ctx.eventsOut(trigger_)
          .push(Event::make(static_cast<std::uint32_t>(atFrame_ - start),
                            TriggerPayload{}));
    }
  }

private:
  PortId trigger_ = kNoPort;
  std::uint64_t atFrame_;
};

// Authored constant, and the value source a control is: it writes its value
// every block, so a value set between two blocks, with or without an Engine,
// is what the next block reads. The setter is not thread-safe; whoever runs
// the block loop calls it between blocks, never beside process().
class ConstFloatNode : public Node {
public:
  ConstFloatNode(Graph& graph, float v) : Node(graph), v_(v) {
    setConstant(v);
    value_ = addOutput(PortType::value(subtype::Float), "value");
  }

  PortId value() const { return value_; }

  float constant() const { return v_; }
  void setConstant(float value) {
    if (!std::isfinite(value))
      throw std::invalid_argument("constant: value must be finite");
    v_ = value;
  }

  void process(ProcessContext& ctx) override { ctx.valueOut(value_).set(v_); }

private:
  PortId value_ = kNoPort;
  float v_;
};

// --- processors ----------------------------------------------------------

// out = in * gain. Gain is a value input, read with its steps (Buffers.h). A
// change of gain is smoothed over ValueRamp's few milliseconds from the frame
// it lands on, a step's frame inside a block included, so moving it never
// clicks; an Engine starts it at its value.
class GainNode : public Node {
public:
  GainNode(Graph& graph, std::uint32_t channels) : Node(graph), channels_(channels) {
    if (channels == 0) throw std::invalid_argument("gain: needs at least one channel");
    in_ = addInput(PortType::audio(channels), "in");
    gain_ = addInput(PortType::value(subtype::Float), "gain");
    out_ = addOutput(PortType::audio(channels), "out");
  }

  // The node's two audio-and-a-control ports told apart by name rather than by
  // declaration order: whoever wires this asks for `gain()`, not for input 1.
  PortId in() const { return in_; }
  PortId gain() const { return gain_; }
  PortId out() const { return out_; }

  std::uint32_t channels() const { return channels_; }
  // Edit-only configuration. A wired control input is unaffected by this edit.
  void setChannels(Graph& graph, NodeId self, std::uint32_t channels) {
    if (channels == 0) throw std::invalid_argument("gain: needs at least one channel");
    const std::array changes{PortTypeChange{in_, PortType::audio(channels)},
                             PortTypeChange{out_, PortType::audio(channels)}};
    setPortTypes(graph, self, changes);
    channels_ = channels;
  }

  void prepare(const PrepareInfo& info) override { ramp_.prepare(info.sampleRate); }

  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    const auto out = ctx.audioOut(out_);
    const ValueView gain = ctx.valueIn(gain_);
    forEachRun(ctx, {gain_}, [&](std::uint32_t from, std::uint32_t to) {
      ramp_.target(gain.valueAt<float>(from));
      for (std::uint32_t i = from; i < to; ++i) {
        const float g = ramp_.next();
        for (std::uint32_t c = 0; c < channels_; ++c)
          out.channels[c][i] = in.channels[c][i] * g;
      }
    });
  }

private:
  PortId in_ = kNoPort, gain_ = kNoPort, out_ = kNoPort;
  std::uint32_t channels_;
  ValueRamp ramp_; // execution state, started again by each prepare()
};

// Sums audio inputs into one. The graph rejects fan-in — exactly one
// connection per input — because merging needs a policy, and holding one
// would force the kernel to interpret what it carries. This node *is* that
// policy for audio: plain summation, no scaling, since level is a gain's job.
//
// Its inputs are a homogeneous set, which is the one place order still means
// something: in(3) is the fourth input this node declared, and it resolves to
// an id. That ordering lives in the node's own vector, not in the graph.
// Summation follows it, so the result does not depend on block size.
class MixNode : public Node {
public:
  MixNode(Graph& graph, std::uint32_t inputCount, std::uint32_t channels)
      : Node(graph), channels_(channels) {
    if (inputCount == 0) throw std::invalid_argument("mix: needs at least one input");
    if (channels == 0) throw std::invalid_argument("mix: needs at least one channel");
    for (std::uint32_t i = 0; i < inputCount; ++i)
      ins_.push_back(addInput(PortType::audio(channels), "in" + std::to_string(i)));
    out_ = addOutput(PortType::audio(channels), "out");
  }

  PortId in(std::uint32_t index) const { return ins_[index]; }
  PortId out() const { return out_; }

  std::uint32_t inputCount() const { return static_cast<std::uint32_t>(ins_.size()); }
  std::uint32_t channels() const { return channels_; }

  // Edit-only. Shrinking removes trailing inputs under RESTRICT; growing mints
  // new ids. Validate the whole request before changing arity or channel count.
  void configure(Graph& graph, NodeId self, std::uint32_t count,
                 std::uint32_t channels) {
    if (&graph.node(self) != this)
      throw std::invalid_argument("configure: node does not belong to this graph and id");
    if (count == 0) throw std::invalid_argument("mix: needs at least one input");
    if (channels == 0) throw std::invalid_argument("mix: needs at least one channel");
    if (count > ins_.size()) requirePortCapacity(count - ins_.size());
    for (std::size_t i = count; i < ins_.size(); ++i)
      if (!graph.connectionsOf(self, ins_[i]).empty())
        throw std::invalid_argument("mix: input is still wired; disconnect first");
    std::vector<PortTypeChange> changes{{out_, PortType::audio(channels)}};
    for (const auto port : ins_) changes.push_back({port, PortType::audio(channels)});
    ins_.reserve(count);
    setPortTypes(graph, self, changes);
    while (ins_.size() > count) graph.removePort(self, ins_.back());
    while (ins_.size() < count)
      ins_.push_back(addInput(PortType::audio(channels),
                              "in" + std::to_string(ins_.size())));
    channels_ = channels;
  }

  void process(ProcessContext& ctx) override {
    const auto out = ctx.audioOut(out_);
    const std::uint32_t frames = ctx.numFrames();
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < frames; ++i) out.channels[c][i] = 0.0f;
    for (const PortId port : ins_) {
      const auto in = ctx.audioIn(port);
      for (std::uint32_t c = 0; c < channels_; ++c)
        for (std::uint32_t i = 0; i < frames; ++i) out.channels[c][i] += in.channels[c][i];
    }
  }

private:
  void portRemoved(PortId port) override { std::erase(ins_, port); }
  // Every input is in ins_ in list order, so the port's place there is its
  // place in inputs(). The output is never removed.
  void portRestored(PortId port) override {
    const auto ports = inputs();
    for (std::size_t i = 0; i < ports.size(); ++i)
      if (ports[i].id == port)
        ins_.insert(ins_.begin() + static_cast<std::ptrdiff_t>(i), port);
  }

  std::vector<PortId> ins_;
  PortId out_ = kNoPort;
  std::uint32_t channels_;
};

// Merges event inputs of one subtype into one output: MixNode's job, for
// events. It never reads a payload, so any subtype merges, fixed at
// construction for every input and the output alike.
//
// Each block the output carries every input's events by offset. Ties go by
// input order, then by each input's own order, so the result depends on the
// streams and this node's input order alone: not on block size, wiring order
// or node ids. Nothing is dropped, cut or delayed, because no node downstream
// can recover a lost event. The output buffer holds however many a block
// brings; its growth is the block loop's one allowed allocation, push().
//
// Inputs form a homogeneous set, like the mixer's, all named "in": a number in
// the name would go stale once a middle input is removed. Their order lives in
// the node's own vector.
class EventMergeNode : public Node {
public:
  EventMergeNode(Graph& graph, std::uint32_t subtypeId, std::uint32_t inputCount = 2)
      : Node(graph), subtype_(subtypeId) {
    ins_.reserve(inputCount);
    for (std::uint32_t i = 0; i < inputCount; ++i)
      ins_.push_back(addInput(PortType::event(subtypeId), "in"));
    out_ = addOutput(PortType::event(subtypeId), "out");
  }

  PortId in(std::uint32_t index) const { return ins_[index]; }
  PortId out() const { return out_; }

  std::uint32_t inputCount() const { return static_cast<std::uint32_t>(ins_.size()); }
  std::uint32_t eventSubtype() const { return subtype_; }

  // Edit-only. Adds one input after the others with a newly minted id. Any
  // input, a middle one included, is removed with graph.removePort(), which
  // refuses a wired one; with none left, the merge emits nothing.
  PortId appendInput() {
    // Reserve first, so a port once minted is always recorded here.
    ins_.reserve(ins_.size() + 1);
    ins_.push_back(addInput(PortType::event(subtype_), "in"));
    return ins_.back();
  }

  // One cursor per input, sized between blocks so process() never allocates:
  // here when the node starts running, and in portsChanged() when an input is
  // added or removed while it runs (ADR-0011). A cursor holds nothing from
  // one block to the next, so sizing them again loses nothing.
  void prepare(const PrepareInfo&) override {
    cursors_.assign(ins_.size(), Cursor{});
    queued_.clear();
  }
  void portsChanged(const PrepareInfo&) override {
    cursors_.assign(ins_.size(), Cursor{});
  }

  // Between blocks only. Sends the payload, of this merge's subtype, on the
  // first frame of the next block, before anything the inputs carry there.
  // For whoever takes a source away while the merge runs and has to finish
  // what that source began (ADR-0011).
  template <class T>
  void sendNext(const T& payload) {
    queued_.push_back(Event::make(0, payload));
  }

  void process(ProcessContext& ctx) override {
    assert(cursors_.size() == ins_.size());
    // Only inputs carrying events this block, kept in input order.
    std::size_t live = 0;
    for (const PortId port : ins_) {
      const EventBuffer& in = ctx.eventsIn(port);
      if (!in.empty()) cursors_[live++] = {in.begin(), in.end()};
    }
    // Take the earliest head each time. The strict comparison keeps the first
    // input on a tie, and each input's own events leave in their order, so the
    // output fills in final order and push() always appends.
    EventBuffer& out = ctx.eventsOut(out_);
    for (const Event& event : queued_) out.push(event);
    queued_.clear(); // keeps its storage
    for (;;) {
      Cursor* next = nullptr;
      for (std::size_t i = 0; i < live; ++i) {
        Cursor& cursor = cursors_[i];
        if (cursor.at != cursor.end &&
            (next == nullptr || cursor.at->offset < next->at->offset))
          next = &cursor;
      }
      if (next == nullptr) break;
      out.push(*next->at++);
    }
    // No view outlives the call.
    for (std::size_t i = 0; i < live; ++i) cursors_[i] = Cursor{};
  }

private:
  // A read position in one input's buffer, valid only within process().
  struct Cursor {
    const Event* at = nullptr;
    const Event* end = nullptr;
  };

  void portRemoved(PortId port) override { std::erase(ins_, port); }
  // Every input is in ins_ in list order, so the port's place there is its
  // place in inputs(). The output is never removed.
  void portRestored(PortId port) override {
    const auto ports = inputs();
    for (std::size_t i = 0; i < ports.size(); ++i)
      if (ports[i].id == port)
        ins_.insert(ins_.begin() + static_cast<std::ptrdiff_t>(i), port);
  }

  std::vector<PortId> ins_;
  PortId out_ = kNoPort;
  std::uint32_t subtype_;
  std::vector<Cursor> cursors_; // one per input, sized between blocks
  std::vector<Event> queued_;   // sendNext(): what the next block sends first
};

// --- sinks ---------------------------------------------------------------

// Accumulates its audio input into memory (interleaved). A test/offline sink.
class CaptureSinkNode : public Node {
public:
  CaptureSinkNode(Graph& graph, std::uint32_t channels)
      : Node(graph), channels_(channels) {
    in_ = addInput(PortType::audio(channels), "in");
  }

  PortId in() const { return in_; }

  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i)
      for (std::uint32_t c = 0; c < channels_; ++c)
        samples_.push_back(in.channels[c][i]);
  }

  std::uint32_t channels() const { return channels_; }
  const std::vector<float>& samples() const { return samples_; }

private:
  PortId in_ = kNoPort;
  std::uint32_t channels_;
  std::vector<float> samples_; // interleaved
};

} // namespace modular::nodes
