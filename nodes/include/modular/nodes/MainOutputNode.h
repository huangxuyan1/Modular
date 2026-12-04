#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

#include "modular/Graph.h"
#include "modular/Node.h"

namespace modular::nodes {

// Where a project's sound leaves the graph: stereo audio in, nothing out, and
// no device. After each block, whatever runs the Engine takes that block from
// here, for a sound card or for a file; the node never knows which. So the
// graph that is bounced is the graph that plays, and neither holds a device.
//
// It keeps one block: process() copies its input into buffers sized at
// prepare(), and left() and right() show the frames of the last block until
// the next one. Read them on the thread that runs the Engine, between blocks.
class MainOutputNode : public Node {
public:
  explicit MainOutputNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::audio(2), "in");
  }

  PortId in() const { return in_; }

  // The last block's frames; none before the first block of an Engine.
  std::uint32_t frames() const { return frames_; }
  std::span<const float> left() const { return {left_.data(), frames_}; }
  std::span<const float> right() const { return {right_.data(), frames_}; }

  void prepare(const PrepareInfo& info) override {
    left_.assign(info.maxBlockFrames, 0.0f);
    right_.assign(info.maxBlockFrames, 0.0f);
    frames_ = 0;
  }

  void process(ProcessContext& ctx) override {
    const auto in = ctx.audioIn(in_);
    frames_ = ctx.numFrames();
    std::copy_n(in.channels[0], frames_, left_.data());
    std::copy_n(in.channels[1], frames_, right_.data());
  }

private:
  PortId in_ = kNoPort;
  std::vector<float> left_, right_;
  std::uint32_t frames_ = 0;
};

} // namespace modular::nodes
