#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"
#include "Payloads.h"
#include "ValueRamp.h"
#include "ValueRuns.h"

// The small nodes a mixer strip is built from, beside BasicNodes.h's gain and
// value source: a stereo balance, the two pieces of a mute-and-solo gate, and a
// level meter. Each control arrives on a value input, so whatever drives it,
// a value source today or an automation lane later, changes nothing here.
// Each reads its value inputs in runs (ValueRuns.h), so a step on the wire is
// heard on its own frame.
//
// A flag on a value wire is set when its value is at least one half. Anything
// below, a non-number included, is not set. The flag nodes write 1 or 0.

namespace modular::nodes {

inline bool flagIsSet(float flag) { return flag >= 0.5f; }

// Stereo in, stereo out, a balance on the `pan` value input from -1, full
// left, through 0, the centre, to 1, full right. Left of centre the right
// channel falls linearly to silence and the left passes untouched; right of
// centre the reverse. The centre passes both channels bit for bit. A value
// past either end is held there and a non-number is the centre. A change is
// smoothed as the gain's is.
class PanNode : public Node {
public:
  explicit PanNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::audio(2), "in");
    pan_ = addInput(PortType::value(subtype::Float), "pan");
    out_ = addOutput(PortType::audio(2), "out");
  }

  PortId in() const { return in_; }
  PortId pan() const { return pan_; }
  PortId out() const { return out_; }

  void prepare(const PrepareInfo& info) override { ramp_.prepare(info.sampleRate); }

  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    const auto out = ctx.audioOut(out_);
    const ValueView pan = ctx.valueIn(pan_);
    forEachRun(ctx, {pan_}, [&](std::uint32_t from, std::uint32_t to) {
      const float value = pan.valueAt<float>(from);
      ramp_.target(std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f);
      for (std::uint32_t i = from; i < to; ++i) {
        const float p = ramp_.next();
        out.channels[0][i] = in.channels[0][i] * (p > 0.0f ? 1.0f - p : 1.0f);
        out.channels[1][i] = in.channels[1][i] * (p < 0.0f ? 1.0f + p : 1.0f);
      }
    });
  }

private:
  PortId in_ = kNoPort, pan_ = kNoPort, out_ = kNoPort;
  ValueRamp ramp_; // execution state, started again by each prepare()
};

// Says whether any of its value inputs is set: 1 if one is, else 0, so a node
// with no inputs writes 0. Arity varies as the event merge's does: inputs are a
// homogeneous set all named `in`, appendInput() adds one after the others, and
// graph.removePort() removes any one, a middle one included, unless it is wired.
class AnySetNode : public Node {
public:
  AnySetNode(Graph& graph, std::uint32_t inputCount) : Node(graph) {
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
      bool any = false;
      for (const PortId port : ins_)
        any = any || flagIsSet(ctx.valueIn(port).valueAt<float>(from));
      out.step(from, any ? 1.0f : 0.0f);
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

// Works out whether a strip sounds from its `mute` and `solo` flags and the
// `any solo` flag of the whole mix: it sounds when it is not muted and either
// nothing is soloed or it is. `sounds` is 1 or 0, made to feed a gain, whose
// smoothing turns a mute into a short fade rather than a click. Unwired, it
// sounds.
class MuteSoloGateNode : public Node {
public:
  explicit MuteSoloGateNode(Graph& graph) : Node(graph) {
    mute_ = addInput(PortType::value(subtype::Float), "mute");
    solo_ = addInput(PortType::value(subtype::Float), "solo");
    anySolo_ = addInput(PortType::value(subtype::Float), "any solo");
    sounds_ = addOutput(PortType::value(subtype::Float), "sounds");
  }

  PortId mute() const { return mute_; }
  PortId solo() const { return solo_; }
  PortId anySolo() const { return anySolo_; }
  PortId sounds() const { return sounds_; }

  void process(ProcessContext& ctx) override {
    ValueSlot& out = ctx.valueOut(sounds_);
    forEachRun(ctx, {mute_, solo_, anySolo_}, [&](std::uint32_t from, std::uint32_t) {
      const auto flag = [&](PortId port) {
        return flagIsSet(ctx.valueIn(port).valueAt<float>(from));
      };
      const bool sounds = !flag(mute_) && (!flag(anySolo_) || flag(solo_));
      out.step(from, sounds ? 1.0f : 0.0f);
    });
  }

private:
  PortId mute_ = kNoPort, solo_ = kNoPort, anySolo_ = kNoPort, sounds_ = kNoPort;
};

// Passes its audio through unchanged and keeps the largest magnitude of any
// sample on any channel since the peak was last taken. takePeak() is read
// between blocks, on the thread that runs the Engine, never beside process().
// The peak is execution state: each prepare() starts it at zero, and it is
// never saved. A non-number sample does not raise it.
class LevelMeterNode : public Node {
public:
  LevelMeterNode(Graph& graph, std::uint32_t channels)
      : Node(graph), channels_(channels) {
    if (channels == 0)
      throw std::invalid_argument("level meter: needs at least one channel");
    in_ = addInput(PortType::audio(channels), "in");
    out_ = addOutput(PortType::audio(channels), "out");
  }

  PortId in() const { return in_; }
  PortId out() const { return out_; }

  std::uint32_t channels() const { return channels_; }

  // The peak since the last call, which starts the next one at zero.
  float takePeak() {
    const float peak = peak_;
    peak_ = 0.0f;
    return peak;
  }

  void prepare(const PrepareInfo&) override { peak_ = 0.0f; }

  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    const auto out = ctx.audioOut(out_);
    for (std::uint32_t c = 0; c < channels_; ++c)
      for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) {
        const float sample = in.channels[c][i];
        out.channels[c][i] = sample;
        const float magnitude = std::abs(sample);
        if (magnitude > peak_) peak_ = magnitude;
      }
  }

private:
  PortId in_ = kNoPort, out_ = kNoPort;
  std::uint32_t channels_;
  float peak_ = 0.0f;
};

} // namespace modular::nodes
