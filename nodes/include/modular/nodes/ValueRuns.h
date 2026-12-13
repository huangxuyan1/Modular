#pragma once

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <utility>

#include "modular/Node.h"

// How a node follows the steps on its value inputs (Buffers.h): in runs. A
// run is a stretch of the block over which none of the inputs steps, so each
// holds one value from the run's first frame to its last.
//
// A node that acts on valueAt(from) at each run's first frame hears every
// step on its own frame, and the frames it acts on do not depend on how they
// are cut into blocks. It acts on the value, not on the run: a block's first
// run starts where the block does, whether or not anything changed there.

namespace modular::nodes {

// Calls run(from, to) for each run of the block over the value inputs
// `ports`, in frame order. A block of no frames gets one empty run, so a node
// that writes a value output in its runs still writes it every block.
template <class Run>
void forEachRun(const ProcessContext& ctx, std::span<const PortId> ports, Run&& run) {
  const std::uint32_t frames = ctx.numFrames();
  std::uint32_t from = 0;
  do {
    std::uint32_t to = frames;
    for (const PortId port : ports) to = std::min(to, ctx.valueIn(port).nextStep(from));
    run(from, to);
    from = to;
  } while (from < frames);
}

template <class Run>
void forEachRun(const ProcessContext& ctx, std::initializer_list<PortId> ports,
                Run&& run) {
  forEachRun(ctx, std::span<const PortId>(ports.begin(), ports.size()),
             std::forward<Run>(run));
}

} // namespace modular::nodes
