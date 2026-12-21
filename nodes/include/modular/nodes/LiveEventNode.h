#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "modular/Node.h"

namespace modular::nodes {

// An event source its client writes between blocks: each event sent goes out
// on its output a chosen number of frames after the first frame of the next
// block, counted in the frames this node processes, so where it lands does not
// depend on how the stream is cut into blocks. Events due on one frame leave
// in the order they were sent. It never reads a payload, so it serves any
// event subtype; a DAW's keyboard sends its notes through one.
//
// What it holds is execution state, never authored content: nothing it was
// sent is saved, and a new running life starts with nothing queued, since
// what was sent for an earlier life was meant for nodes that have since been
// prepared again (ADR-0011).
class LiveEventNode : public Node {
public:
  LiveEventNode(Graph& graph, std::uint32_t subtypeId)
      : Node(graph), subtype_(subtypeId) {
    out_ = addOutput(PortType::event(subtypeId), "out");
  }

  PortId out() const { return out_; }
  std::uint32_t eventSubtype() const { return subtype_; }

  // Between blocks only. Queues the payload, of this node's subtype, to go
  // out `after` frames from the first frame of the next block, after anything
  // already queued for the same frame. It may allocate, here and never in
  // process().
  template <class T>
  void send(const T& payload, std::uint64_t after = 0) {
    const auto due = elapsed_ + after;
    const auto at = std::upper_bound(
        queued_.begin(), queued_.end(), due,
        [](std::uint64_t frame, const Queued& queued) { return frame < queued.due; });
    queued_.insert(at, Queued{due, Event::make(0, payload)});
  }

  // Between blocks only. Everything still queued goes out on the first frame
  // of the next block instead, in its order: what was to end later ends now.
  void flush() {
    for (auto& queued : queued_) queued.due = elapsed_;
  }

  // Between blocks only. Everything queued and not yet sent, in its order,
  // each at offset 0: for whoever takes the node away while it runs and has to
  // finish what it began (ADR-0011).
  std::vector<Event> pending() const {
    std::vector<Event> events;
    events.reserve(queued_.size());
    for (const auto& queued : queued_) events.push_back(queued.event);
    return events;
  }

  void prepare(const PrepareInfo&) override {
    queued_.clear();
    elapsed_ = 0;
  }

  void process(ProcessContext& ctx) override {
    const std::uint64_t end = elapsed_ + ctx.numFrames();
    EventBuffer& out = ctx.eventsOut(out_);
    std::size_t sent = 0;
    for (; sent < queued_.size() && queued_[sent].due < end; ++sent) {
      Event event = queued_[sent].event;
      event.offset = static_cast<std::uint32_t>(queued_[sent].due - elapsed_);
      out.push(event);
    }
    queued_.erase(queued_.begin(), queued_.begin() + static_cast<std::ptrdiff_t>(sent));
    elapsed_ = end;
  }

private:
  struct Queued {
    std::uint64_t due; // in this node's frames, counted from its prepare()
    Event event;
  };

  std::uint32_t subtype_;
  PortId out_ = kNoPort;
  std::vector<Queued> queued_; // in the order they go out
  std::uint64_t elapsed_ = 0;  // frames processed in this running life
};

} // namespace modular::nodes
