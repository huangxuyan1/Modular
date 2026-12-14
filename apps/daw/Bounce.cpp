#include "Bounce.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

#include "Project.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {
namespace {

using nodes::ClipNode;
using nodes::LoopNode;
using nodes::MainOutputNode;
using nodes::TimerNode;

// The web render's ring-out rule (apps/web/Instrument.cpp): at most this long
// past the song, kept through its last frame at or above -80 dBFS.
constexpr double kTailSeconds = 2;
constexpr float kTailThreshold = 1e-4f;

// The latest end of any clip in the graph, at any depth: what is heard.
double songEnd(const Graph& graph) {
  double end = 0.0;
  for (const auto id : graph.nodeIds()) {
    const auto& node = graph.node(id);
    if (const auto* clip = dynamic_cast<const ClipNode*>(&node))
      end = std::max(end, clip->start() + clip->length());
    else if (const auto* supernode = dynamic_cast<const Supernode*>(&node))
      end = std::max(end, songEnd(supernode->inner()));
  }
  return end;
}

// Puts the timer back where it was, however the render ends.
class TimerRestore {
public:
  explicit TimerRestore(TimerNode& timer)
      : timer_(timer), position_(timer.position()), playing_(timer.playing()) {}
  ~TimerRestore() {
    timer_.stop();
    timer_.setPosition(position_);
    if (playing_) timer_.play();
  }
  TimerRestore(const TimerRestore&) = delete;
  TimerRestore& operator=(const TimerRestore&) = delete;

private:
  TimerNode& timer_;
  double position_;
  bool playing_;
};

// Switches the loop off for the render and back as it was, however the
// render ends: a bounce plays the whole song through once.
class LoopRestore {
public:
  explicit LoopRestore(LoopNode* loop) : loop_(loop), on_(loop && loop->on()) {
    if (loop_) loop_->setOn(false);
  }
  ~LoopRestore() {
    if (loop_) loop_->setOn(on_);
  }
  LoopRestore(const LoopRestore&) = delete;
  LoopRestore& operator=(const LoopRestore&) = delete;

private:
  LoopNode* loop_;
  bool on_;
};

} // namespace

Rendering renderSong(Workspace& project, std::uint32_t blockFrames) {
  const auto transport = transportNodes(project);
  const auto outputId = mainOutputOf(project);
  if (!transport || !outputId)
    throw std::invalid_argument(
        "bounce: the project needs exactly one timer and one main output");
  if (blockFrames == 0)
    throw std::invalid_argument("bounce: block size must be positive");
  auto& graph = project.graph();
  auto& timer = *transport->timer;
  const auto& output = static_cast<const MainOutputNode&>(graph.node(*outputId));

  // A 16-bit stereo WAV counts its data in 32 bits: refuse a longer song
  // before rendering any of it.
  // As the loop node plays it, through its tempo line while that plays.
  const double end = songEnd(graph);
  const double song =
      transport->loop ? transport->loop->framesToBeat(timer.tempo(), end, kBounceRate)
                      : end * nodes::framesPerBeat(kBounceRate, timer.tempo());
  const double mostFrames =
      (static_cast<double>(std::numeric_limits<std::uint32_t>::max()) - 36.0) / 4.0;
  if (!(song + kTailSeconds * kBounceRate <= mostFrames))
    throw std::invalid_argument("bounce: the song is too long for a WAV file");
  const auto songFrames = static_cast<std::uint64_t>(std::llround(song));
  Rendering rendering;
  if (songFrames == 0) return rendering;
  const auto total = songFrames + static_cast<std::uint64_t>(kTailSeconds * kBounceRate);
  rendering.interleaved.reserve(2 * total);

  {
    TimerRestore restore(timer);
    LoopRestore loop(transport->loop);
    timer.stop();
    timer.setPosition(0.0);
    timer.play();
    Engine engine(graph, kBounceRate, blockFrames);
    while (engine.streamTime() < total) {
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(blockFrames, total - engine.streamTime())));
      for (std::uint32_t i = 0; i < output.frames(); ++i) {
        rendering.interleaved.push_back(output.left()[i]);
        rendering.interleaved.push_back(output.right()[i]);
      }
    }
    // A node reports a failure rather than throwing while it processes.
    if (const auto error = engine.errorMessage(); !error.empty())
      throw std::runtime_error(error);
  }

  // The song's frames whole, then the tail through its last loud frame.
  auto frames = total;
  while (frames > songFrames &&
         !(std::abs(rendering.interleaved[2 * frames - 2]) >= kTailThreshold ||
           std::abs(rendering.interleaved[2 * frames - 1]) >= kTailThreshold))
    --frames;
  rendering.interleaved.resize(2 * frames);
  rendering.frames = frames;
  for (const float sample : rendering.interleaved)
    if (!(std::abs(sample) <= 1.0f)) ++rendering.clipped;
  return rendering;
}

} // namespace modular::daw
