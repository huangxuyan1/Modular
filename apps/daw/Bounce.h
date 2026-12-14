#pragma once

#include <cstdint>
#include <vector>

#include "modular/Workspace.h"

// Bounce: the project's own graph, run as fast as it can from beat 0, read
// block by block from its main output. Nothing is added to the graph, taken
// from it or swapped in it; whatever plays is what is bounced.
namespace modular::daw {

inline constexpr double kBounceRate = 48000.0;
inline constexpr std::uint32_t kBounceBlockFrames = 512;

struct Rendering {
  std::vector<float> interleaved; // left, right, left, right ...
  std::uint64_t frames = 0;
  std::uint64_t clipped = 0; // samples beyond full scale, which the WAV clamps
};

// Renders from beat 0 to the end of the last clip, anywhere in the graph, its
// frame worked out by the tempo steps the loop node plays (LoopNode::framesToBeat),
// plus the ring-out rule the web render uses: at most two seconds more, cut
// after the last frame where either channel reaches -80 dBFS. A project with
// no clip renders no frames. The timer is played from beat 0 and afterwards
// stopped and set back to where it was, playing or not; the loop node, where
// the transport has one, is switched off for the render and back as it was,
// so a bounce ignores the loop; nothing else is touched. Throws without
// exactly one timer (transportNodes, Transport.h) and one main output, and
// when a node reports a failure. The result does not depend on `blockFrames`.
Rendering renderSong(Workspace& project, std::uint32_t blockFrames = kBounceBlockFrames);

} // namespace modular::daw
