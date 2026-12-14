#include "Playback.h"

#if defined(_WIN32) || defined(__APPLE__)
#include <algorithm>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/Node.h"
#include "modular/nodes/AudioOutputNode.h"
#endif

namespace modular::daw {

#if defined(_WIN32) || defined(__APPLE__)
namespace {

// The private device graph's source: it hands on the one block the play loop
// copied into it.
class BlockSourceNode : public Node {
public:
  explicit BlockSourceNode(Graph& graph) : Node(graph) {
    out_ = addOutput(PortType::audio(2), "out");
  }
  PortId out() const { return out_; }

  void set(std::span<const float> left, std::span<const float> right) {
    left_ = left;
    right_ = right;
  }

  void prepare(const PrepareInfo&) override {}

  void process(ProcessContext& ctx) override {
    const auto out = ctx.audioOut(out_);
    const auto frames = std::min<std::size_t>(ctx.numFrames(), left_.size());
    std::copy_n(left_.data(), frames, out.channels[0]);
    std::copy_n(right_.data(), frames, out.channels[1]);
    std::fill(out.channels[0] + frames, out.channels[0] + ctx.numFrames(), 0.0f);
    std::fill(out.channels[1] + frames, out.channels[1] + ctx.numFrames(), 0.0f);
  }

private:
  PortId out_ = kNoPort;
  std::span<const float> left_, right_;
};

// The system's default output, WinMM's on Windows and Core Audio's on macOS: a
// private graph, a source wired into the audio output node, never authored and
// never saved. Its Engine
// waits when the device queue is full, and so paces Play. It runs once the
// device has played a block it was given.
class SystemDevice : public SoundDevice {
public:
  SystemDevice(double sampleRate, std::uint32_t maxBlockFrames) {
    const auto sourceId = graph_.addNode<BlockSourceNode>();
    const auto outputId = graph_.addNode<nodes::AudioOutputNode>(2u);
    source_ = &static_cast<BlockSourceNode&>(graph_.node(sourceId));
    output_ = &static_cast<nodes::AudioOutputNode&>(graph_.node(outputId));
    graph_.connect(sourceId, source_->out(), outputId, output_->in());
    engine_ = std::make_unique<Engine>(graph_, sampleRate, maxBlockFrames);
  }

  std::string write(std::span<const float> left, std::span<const float> right) override {
    source_->set(left, right);
    engine_->process(static_cast<std::uint32_t>(left.size()));
    if (output_->failed()) return output_->errorMessage();
    ++written_;
    if (written_ > output_->queued()) running_ = true;
    return {};
  }

  void finish() override { output_->drain(); }
  std::size_t queued() const override { return output_->queued(); }
  void drop() override {
    // What it dropped was never played: one not yet running still is not.
    written_ -= std::min(written_, output_->drop());
  }
  bool running() const override { return running_; }

private:
  Graph graph_;
  BlockSourceNode* source_ = nullptr;
  nodes::AudioOutputNode* output_ = nullptr;
  std::size_t written_ = 0;
  bool running_ = false;
  std::unique_ptr<Engine> engine_; // last: it goes before the graph
};

} // namespace

OpenDevice defaultDevice() {
  return [](double sampleRate,
            std::uint32_t maxBlockFrames) -> std::unique_ptr<SoundDevice> {
    return std::make_unique<SystemDevice>(sampleRate, maxBlockFrames);
  };
}
#else
OpenDevice defaultDevice() { return {}; }
#endif

} // namespace modular::daw
