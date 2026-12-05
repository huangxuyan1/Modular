#include "Playback.h"

#include <atomic>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include "Project.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {

using nodes::LoopNode;
using nodes::MainOutputNode;
using nodes::TimerNode;

struct Playback::Loop {
  Loop(Graph& graph, TimerNode& timer, LoopNode* loop, const MainOutputNode& output,
       std::unique_ptr<SoundDevice> device, std::uint32_t blockFrames,
       std::function<void()> afterBlock)
      : timer(timer), loop(loop), output(output), device(std::move(device)),
        engine(graph, kPlayRate, blockFrames), blockFrames(blockFrames),
        afterBlock(std::move(afterBlock)) {}

  // One block through the project and out to the device. On a failure it
  // keeps the message and marks the loop done.
  bool turn() {
    engine.process(blockFrames);
    // A node reports a failure rather than throwing while it processes.
    auto message = engine.errorMessage();
    if (message.empty() && afterBlock) afterBlock();
    if (message.empty()) message = device->write(output.left(), output.right());
    if (message.empty()) return true;
    fail(std::move(message));
    return false;
  }

  void fail(std::string message) {
    failure = std::move(message);
    done.store(true, std::memory_order_release);
  }

  TimerNode& timer;
  LoopNode* loop; // the transport's, or none for a bare timer
  const MainOutputNode& output;
  std::unique_ptr<SoundDevice> device;
  Engine engine;
  std::uint32_t blockFrames;
  std::function<void()> afterBlock;
  std::atomic<bool> quit{false};
  std::atomic<bool> done{false};
  std::string failure; // written by the loop before `done`
  std::thread worker;
};

Playback::Playback(OpenDevice open, std::uint32_t blockFrames, bool stepByHand)
    : open_(std::move(open)), blockFrames_(blockFrames), stepByHand_(stepByHand) {}

Playback::~Playback() { stop(); }

double Playback::start(Workspace& project, std::function<void()> afterBlock) {
  if (loop_) throw std::logic_error("play: already playing");
  const auto transport = transportNodes(project);
  const auto outputId = mainOutputOf(project);
  if (!transport || !outputId)
    throw std::invalid_argument(
        "play: the project needs exactly one timer and one main output");
  if (!open_) throw std::invalid_argument("play: there is no sound device");
  if (blockFrames_ == 0) throw std::invalid_argument("play: block size must be positive");
  auto& graph = project.graph();
  auto& timer = *transport->timer;
  auto* loopNode = transport->loop;
  const auto& output = static_cast<const MainOutputNode&>(graph.node(*outputId));

  auto device = open_(kPlayRate, blockFrames_);
  if (!device) throw std::invalid_argument("play: there is no sound device");
  auto loop =
      std::make_unique<Loop>(graph, timer, loopNode, output, std::move(device),
                             blockFrames_, std::move(afterBlock));
  const double from = timer.position();
  // What is heard until the first block runs.
  if (loopNode) loopNode->setPosition(from);
  timer.play();
  if (!stepByHand_) {
    auto* running = loop.get();
    try {
      loop->worker = std::thread([running] {
        try {
          while (!running->quit.load(std::memory_order_acquire) && running->turn()) {
          }
        } catch (const std::exception& error) {
          running->fail(error.what());
        }
      });
    } catch (const std::system_error&) {
      // A build without threads, such as the web one: nothing has played.
      timer.stop();
      throw std::invalid_argument("play: cannot start a thread to play on");
    }
  }
  loop_ = std::move(loop);
  return from;
}

void Playback::stop() {
  if (!loop_) return;
  loop_->quit.store(true, std::memory_order_release);
  if (loop_->worker.joinable()) loop_->worker.join();
  // After a failure the device has nothing worth playing out.
  if (!loop_->done.load(std::memory_order_acquire)) loop_->device->finish();
  // The Engine and the device go first; then the timer keeps the beat heard,
  // which the loop node knows where there is one.
  auto& timer = loop_->timer;
  auto* loop = loop_->loop;
  loop_.reset();
  timer.stop();
  if (loop) timer.setPosition(loop->position());
}

std::string Playback::reap() {
  if (!loop_ || !loop_->done.load(std::memory_order_acquire)) return {};
  auto message = loop_->failure;
  stop();
  return message;
}

bool Playback::step() {
  if (!stepByHand_) throw std::logic_error("play: not stepped by hand");
  if (!loop_ || loop_->done.load(std::memory_order_acquire)) return false;
  return loop_->turn();
}

} // namespace modular::daw
