#include "Playback.h"

#include <atomic>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "GraphShape.h"
#include "Project.h"
#include "Transport.h"
#include "modular/Engine.h"
#include "modular/Supernode.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/TimelineNodes.h"

namespace modular::daw {

using nodes::ClipNode;
using nodes::EventMergeNode;
using nodes::LoopNode;
using nodes::MainOutputNode;
using nodes::MidiMsg;
using nodes::TimerNode;

namespace {

// The timer and the main output a project plays through, and the loop node
// beside the timer, or none for a bare timer.
struct Ends {
  TimerNode* timer;
  LoopNode* loop;
  const MainOutputNode* output;
};

Ends endsOf(Workspace& project) {
  const auto transport = transportNodes(project);
  const auto output = mainOutputOf(project);
  if (!transport || !output)
    throw std::invalid_argument(
        "play: the project needs exactly one timer and one main output");
  return {transport->timer, transport->loop,
          &static_cast<const MainOutputNode&>(project.graph().node(*output))};
}

// A clip and the MIDI merge it feeds. Should the clip leave the graph while
// it holds notes, the merge is where they are released.
struct Feed {
  const ClipNode* clip;
  EventMergeNode* merge;
};

void feedsOf(Graph& graph, std::vector<Feed>& feeds) {
  for (const auto id : graph.nodeIds()) {
    auto& node = graph.node(id);
    if (auto* supernode = dynamic_cast<Supernode*>(&node)) {
      feedsOf(supernode->inner(), feeds);
    } else if (const auto* clip = dynamic_cast<const ClipNode*>(&node)) {
      for (const auto& wire : graph.connectionsOf(id, clip->midi()))
        if (auto* merge = dynamic_cast<EventMergeNode*>(&graph.node(wire.dstNode));
            merge && merge->eventSubtype() == nodes::subtype::Midi)
          feeds.push_back({clip, merge});
    }
  }
}

} // namespace

struct Playback::Loop {
  Loop(Workspace& project, Ends ends, std::unique_ptr<SoundDevice> device,
       std::uint32_t blockFrames, std::function<void()> afterBlock)
      : timer(ends.timer), loop(ends.loop), output(ends.output),
        device(std::move(device)),
        engine(std::make_unique<Engine>(project.graph(), kPlayRate, blockFrames)),
        blockFrames(blockFrames), afterBlock(std::move(afterBlock)) {
    compiledFor(project);
  }

  // One block through the project and out to the device. On a failure it
  // keeps the message and marks the loop done.
  bool turn() {
    engine->process(blockFrames);
    // A node reports a failure rather than throwing while it processes.
    auto message = engine->errorMessage();
    if (message.empty() && afterBlock) afterBlock();
    if (message.empty()) message = device->write(output->left(), output->right());
    if (message.empty()) return true;
    fail(std::move(message));
    return false;
  }

  void fail(std::string message) {
    failure = std::move(message);
    done.store(true, std::memory_order_release);
  }

  // Notes what the Engine now runs.
  void compiledFor(Workspace& project) {
    shape.emplace(project.graph());
    feeds.clear();
    feedsOf(project.graph(), feeds);
  }

  // The beat that is heard: the loop node's where there is one.
  double heard() const { return loop ? loop->position() : timer->position(); }

  // Set at start and by follow(), between blocks.
  TimerNode* timer;
  LoopNode* loop; // the transport's, or none for a bare timer
  const MainOutputNode* output;
  std::unique_ptr<SoundDevice> device;
  std::unique_ptr<Engine> engine;
  std::uint32_t blockFrames;
  // The shape the Engine was compiled for; none after a recompile that
  // failed, when the next follow() must recompile whatever the shape.
  std::optional<GraphShape> shape;
  std::vector<Feed> feeds;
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
  const auto ends = endsOf(project);
  if (!open_) throw std::invalid_argument("play: there is no sound device");
  if (blockFrames_ == 0) throw std::invalid_argument("play: block size must be positive");

  auto device = open_(kPlayRate, blockFrames_);
  if (!device) throw std::invalid_argument("play: there is no sound device");
  auto loop = std::make_unique<Loop>(project, ends, std::move(device), blockFrames_,
                                     std::move(afterBlock));
  auto& timer = *ends.timer;
  auto* loopNode = ends.loop;
  const double from = timer.position();
  // What is heard until the first block runs.
  if (loopNode) loopNode->setPosition(from);
  timer.play();
  if (!stepByHand_) {
    auto* running = loop.get();
    try {
      loop->worker = std::thread([this, running] { work(*running); });
    } catch (const std::system_error&) {
      // A build without threads, such as the web one: nothing has played.
      timer.stop();
      throw std::invalid_argument("play: cannot start a thread to play on");
    }
  }
  loop_ = std::move(loop);
  ++built_;
  return from;
}

// The worker's loop. It never waits for the lock: it tries, and looks at
// `quit` again, so stop() can end it while its caller holds the lock.
void Playback::work(Loop& loop) {
  // `done` is also set by settle(), from the thread that edits.
  while (!loop.quit.load(std::memory_order_acquire) &&
         !loop.done.load(std::memory_order_acquire)) {
    std::unique_lock<std::mutex> block(block_, std::defer_lock);
    if (waiting_.load(std::memory_order_acquire) > 0 || !block.try_lock()) {
      std::this_thread::yield();
      continue;
    }
    // A failure is noted under the lock, as settle() notes one.
    try {
      if (!loop.turn()) return;
    } catch (const std::exception& error) {
      loop.fail(error.what());
      return;
    }
  }
}

void Playback::stop() {
  if (!loop_) return;
  loop_->quit.store(true, std::memory_order_release);
  if (loop_->worker.joinable()) loop_->worker.join();
  // After a failure the device has nothing worth playing out.
  if (!loop_->done.load(std::memory_order_acquire)) loop_->device->finish();
  // The Engine and the device go first; then the timer keeps the beat heard,
  // which the loop node knows where there is one.
  auto& timer = *loop_->timer;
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
  const std::lock_guard<std::mutex> block(block_);
  return loop_->turn();
}

std::unique_lock<std::mutex> Playback::hold() {
  waiting_.fetch_add(1, std::memory_order_acq_rel);
  std::unique_lock<std::mutex> held(block_);
  waiting_.fetch_sub(1, std::memory_order_acq_rel);
  return held;
}

void Playback::follow(Workspace& project) {
  if (!loop_ || loop_->done.load(std::memory_order_acquire)) return;
  auto& loop = *loop_;
  const GraphShape shape(project.graph());
  if (loop.shape == shape) return; // a value change: the Engine runs on

  const auto ends = endsOf(project);
  // What the clips this edit took away still hold. They are read now: the
  // recompile releases those clips, and nothing may keep them after it.
  std::vector<std::pair<EventMergeNode*, MidiMsg>> releases;
  for (const Feed& feed : loop.feeds)
    if (!shape.holds(feed.clip) && shape.holds(feed.merge))
      for (const MidiMsg& message : feed.clip->releases())
        releases.emplace_back(feed.merge, message);

  // A timer the edit replaced hands over now, while the Engine still keeps
  // it alive: the recompile releases it, and the journal may not hold it. The
  // new one goes on from the beat that is heard, which a loop node that left
  // with the old timer knew.
  const bool replaced = ends.timer != loop.timer;
  const double place = loop.heard();
  if (replaced) loop.timer->stop();

  // If this throws, the running Engine is whole but may not run the edited
  // graph, and carried nodes may have been told of ports the caller now takes
  // back: whatever the shape then is, the next follow() recompiles.
  loop.shape.reset();
  try {
    auto next = std::make_unique<Engine>(project.graph(), std::move(*loop.engine));
    loop.engine = std::move(next);
  } catch (...) {
    if (replaced) loop.timer->play();
    throw;
  }
  ++built_;
  loop.compiledFor(project);

  for (const auto& [merge, message] : releases) merge->sendNext(message);
  if (replaced) {
    ends.timer->setPosition(place);
    if (ends.loop) ends.loop->setPosition(place);
    ends.timer->play();
  }
  loop.timer = ends.timer;
  loop.loop = ends.loop;
  loop.output = ends.output;
  // A new timer's first block sends a play-from, which says as much.
  loop.timer->announce();
}

void Playback::settle(Workspace& project) noexcept {
  try {
    follow(project);
  } catch (const std::exception& error) {
    loop_->fail(error.what());
  } catch (...) {
    loop_->fail("play: the project cannot run");
  }
}

} // namespace modular::daw
