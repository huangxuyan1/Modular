#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/Graph.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/TimelineNodes.h"

// A clip chases its controllers (automation ticket 04): at an anchor that
// starts it playing from a beat in its window, and on reaching the window's
// start, it first sends the last message of each controller and channel its
// content sets before that beat. Checked by the MIDI the clip sends, at several
// block sizes, with anchors on odd frames.

using namespace modular;
using namespace modular::nodes;

namespace {

template <class T>
struct Placed {
  NodeId id = kNoNode;
  T* node = nullptr;
  T* operator->() const { return node; }
};

template <class T, class... Args>
Placed<T> place(Graph& g, Args&&... args) {
  const NodeId id = g.addNode<T>(std::forward<Args>(args)...);
  return Placed<T>{id, static_cast<T*>(&g.node(id))};
}

void render(Engine& e, std::uint64_t totalFrames, std::uint32_t block) {
  while (e.streamTime() < totalFrames) {
    const std::uint64_t remaining = totalFrames - e.streamTime();
    e.process(remaining < block ? static_cast<std::uint32_t>(remaining) : block);
  }
}

using Kind = TransportAnchor::Kind;
using AnchorRec = std::tuple<std::uint64_t, Kind, double, double>;

// Sends each listed anchor at its stream frame: a transport with no timer.
class AnchorsAt : public Node {
public:
  AnchorsAt(Graph& graph, std::vector<AnchorRec> anchors)
      : Node(graph), anchors_(std::move(anchors)) {
    out = addOutput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    const std::uint64_t start = ctx.blockStartFrame();
    for (const auto& [frame, kind, beat, tempo] : anchors_)
      if (frame >= start && frame < start + ctx.numFrames())
        ctx.eventsOut(out).push(Event::make(static_cast<std::uint32_t>(frame - start),
                                            TransportAnchor{kind, beat, tempo}));
  }
  PortId out;

private:
  std::vector<AnchorRec> anchors_;
};

// (stream frame, status, data1, data2) of one MIDI message.
using Sent = std::tuple<std::uint64_t, int, int, int>;

// Logs every MIDI message it is sent, whole, at its stream frame, in order.
class MidiLog : public Node {
public:
  explicit MidiLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Midi), "midi");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto m = e.as<MidiMsg>();
      seen.push_back({ctx.blockStartFrame() + e.offset, m.status, m.data1, m.data2});
    }
  }
  PortId in;
  std::vector<Sent> seen;
};

// Logs every transport anchor, at its stream frame.
class AnchorLog : public Node {
public:
  explicit AnchorLog(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Transport), "transport");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto anchor = e.as<TransportAnchor>();
      seen.push_back({ctx.blockStartFrame() + e.offset, anchor.kind, anchor.beat,
                      anchor.tempo});
    }
  }
  PortId in;
  std::vector<AnchorRec> seen;
};

constexpr MidiMsg on(int key) { return {0x90, static_cast<std::uint8_t>(key), 100}; }
constexpr MidiMsg off(int key) { return {0x80, static_cast<std::uint8_t>(key), 0}; }
// A control change, channel counted from 0.
constexpr MidiMsg cc(int number, int value, int channel = 0) {
  return {static_cast<std::uint8_t>(0xb0 | channel), static_cast<std::uint8_t>(number),
          static_cast<std::uint8_t>(value)};
}
// A pitch bend by its value, -8192 to 8191.
constexpr MidiMsg bend(int value, int channel = 0) {
  return {static_cast<std::uint8_t>(0xe0 | channel),
          static_cast<std::uint8_t>((value + 8192) & 0x7f),
          static_cast<std::uint8_t>((value + 8192) >> 7)};
}
// A channel pressure.
constexpr MidiMsg pressure(int value, int channel = 0) {
  return {static_cast<std::uint8_t>(0xd0 | channel), static_cast<std::uint8_t>(value), 0};
}

Sent sent(std::uint64_t frame, const MidiMsg& m) {
  return {frame, m.status, m.data1, m.data2};
}

// The frame a beat is due on after an anchor at frame `from` saying `beat`,
// worked out here from the tempo: 48000 frames a second.
std::uint64_t due(std::uint64_t from, double anchorBeat, double tempo, double beat) {
  const double perBeat = 48000.0 * 60.0 / tempo;
  return from + static_cast<std::uint64_t>(std::llround((beat - anchorBeat) * perBeat));
}

// What one clip sends when the listed anchors drive it.
std::vector<Sent> playClip(double start, double length, double offset,
                           std::vector<ClipNode::Entry> entries,
                           std::vector<AnchorRec> anchors, std::uint64_t frames,
                           std::uint32_t block) {
  Graph graph;
  const auto transport = place<AnchorsAt>(graph, std::move(anchors));
  const auto clip = place<ClipNode>(graph, start, length, std::move(entries), offset);
  const auto log = place<MidiLog>(graph);
  graph.connect(transport.id, transport->out, clip.id, clip->transport());
  graph.connect(clip.id, clip->midi(), log.id, log->in);
  Engine engine(graph, 48000, block);
  render(engine, frames, block);
  return log->seen;
}

const std::uint32_t kBlocks[]{1, 7, 64, 331, 4096};

// A played part: notes, a pedal pressed, let go and pressed again, a mod
// wheel, a pitch bend and a channel pressure, on two channels.
std::vector<ClipNode::Entry> performance() {
  return {{0.0, on(60)},        {0.25, cc(64, 127)},   {1.0 / 3.0, bend(-1234)},
          {0.5, cc(64, 100, 1)}, {0.5, cc(1, 30)},     {0.75, pressure(40, 1)},
          {1.0, cc(1, 60)},     {1.0, cc(64, 0)},      {1.25, cc(64, 127)},
          {1.5, cc(1, 90)},     {1.5, on(62)},         {2.0, off(60)},
          {2.5, off(62)},       {3.0, cc(64, 0)}};
}

// What the performance has set before beat 1.5: the last of each controller
// and channel, in the order of the clip.
std::vector<MidiMsg> setBefore1_5() {
  return {bend(-1234), cc(64, 100, 1), pressure(40, 1), cc(1, 60), cc(64, 127)};
}

} // namespace

TEST_CASE("a clip played from a beat first sends the last message of each controller "
          "and channel before it, on the anchor's frame and before its notes") {
  constexpr double kTempo = 133.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    const auto heard = playClip(0.0, 8.0, 0.0, performance(),
                                {{977, Kind::PlayFrom, 1.5, kTempo}}, 40000, block);
    std::vector<Sent> expected;
    for (const auto& m : setBefore1_5()) expected.push_back(sent(977, m));
    // Then the messages at the anchor's beat and after, as before; key 60
    // began earlier, so neither it nor its note-off is sent.
    expected.push_back(sent(977, cc(1, 90)));
    expected.push_back(sent(977, on(62)));
    expected.push_back(sent(due(977, 1.5, kTempo, 2.5), off(62)));
    expected.push_back(sent(due(977, 1.5, kTempo, 3.0), cc(64, 0)));
    CHECK(heard == expected);
  }
}

TEST_CASE("a clip played from beat 0 sends its messages and nothing more") {
  constexpr double kTempo = 133.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    const auto heard = playClip(0.0, 8.0, 0.0, performance(),
                                {{101, Kind::PlayFrom, 0.0, kTempo}}, 80000, block);
    std::vector<Sent> expected;
    for (const auto& entry : performance())
      expected.push_back(sent(due(101, 0.0, kTempo, entry.beat), entry.message));
    CHECK(heard == expected);
    // A clip starting later, played from before it, sends nothing first either.
    const auto later = playClip(2.0, 8.0, 0.0, performance(),
                                {{101, Kind::PlayFrom, 1.0, kTempo}}, 30000, block);
    REQUIRE_FALSE(later.empty());
    CHECK(later.front() == sent(due(101, 1.0, kTempo, 2.0), on(60)));
  }
}

TEST_CASE("a seek chases from its new beat after releasing what is held, and a tempo "
          "change chases nothing") {
  constexpr double kTempo = 133.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Played from beat 0 at frame 101, the tempo changed at frame 9011 (beat
    // 0.41...), then sought to beat 1.5 at frame 30011 with key 60 held.
    const double tempoBeat = (9011 - 101) / (48000.0 * 60.0 / kTempo);
    const auto heard = playClip(0.0, 8.0, 0.0, performance(),
                                {{101, Kind::PlayFrom, 0.0, kTempo},
                                 {9011, Kind::Tempo, tempoBeat, 97.0},
                                 {30011, Kind::PlayFrom, 1.5, 97.0}},
                                80000, block);
    std::vector<Sent> expected;
    for (const auto& entry : performance()) {
      if (entry.beat >= tempoBeat) break;
      expected.push_back(sent(due(101, 0.0, kTempo, entry.beat), entry.message));
    }
    for (const auto& entry : performance()) {
      if (entry.beat < tempoBeat) continue;
      const auto frame = due(9011, tempoBeat, 97.0, entry.beat);
      if (frame >= 30011) break;
      expected.push_back(sent(frame, entry.message));
    }
    expected.push_back(sent(30011, off(60)));
    for (const auto& m : setBefore1_5()) expected.push_back(sent(30011, m));
    expected.push_back(sent(30011, cc(1, 90)));
    expected.push_back(sent(30011, on(62)));
    expected.push_back(sent(due(30011, 1.5, 97.0, 2.5), off(62)));
    expected.push_back(sent(due(30011, 1.5, 97.0, 3.0), cc(64, 0)));
    CHECK(heard == expected);
  }
}

TEST_CASE("a clip chases what its whole content sets, from a beat in its window or "
          "on reaching the window's start, and nothing once the window has ended") {
  // The window is content beats 1 to 3, on the timeline from beat 4 to 6. A
  // pan and a mod wheel are set before it, as in a clip trimmed at its start
  // or the second half of a split (user, held-pedal question).
  const std::vector<ClipNode::Entry> entries{
      {0.25, cc(10, 64)}, {0.5, cc(1, 11)}, {1.0, cc(1, 22)},  {2.0, on(60)},
      {2.5, cc(7, 33)},   {3.0, cc(7, 44)}, {3.5, cc(7, 55)},  {3.5, off(60)}};
  // What the window sends from its start, as frames after a start on `from`
  // under one anchor (frame `anchor`, beat `beat`, tempo 133), chase first.
  const auto fromStart = [](std::uint64_t anchor, double beat) {
    const auto at = [&](double timelineBeat) {
      return due(anchor, beat, 133.0, timelineBeat);
    };
    return std::vector<Sent>{sent(at(4.0), cc(10, 64)), sent(at(4.0), cc(1, 11)),
                             sent(at(4.0), cc(1, 22)),  sent(at(5.0), on(60)),
                             sent(at(5.5), cc(7, 33)),  sent(at(6.0), cc(7, 44)),
                             sent(at(6.0), off(60))};
  };
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Past the end the window has ended: nothing, as for its notes.
    CHECK(playClip(4.0, 2.0, 1.0, entries, {{977, Kind::PlayFrom, 10.0, 133.0}}, 20000,
                   block)
              .empty());
    // On its end: what is set before it, then the message on the end itself.
    CHECK(playClip(4.0, 2.0, 1.0, entries, {{977, Kind::PlayFrom, 6.0, 133.0}}, 20000,
                   block) ==
          std::vector<Sent>{sent(977, cc(10, 64)), sent(977, cc(1, 22)),
                            sent(977, cc(7, 33)), sent(977, cc(7, 44))});
    // Inside: the pan from before the window too; the mod wheel set there was
    // set again inside it.
    const auto end = due(977, 5.0, 133.0, 6.0);
    CHECK(playClip(4.0, 2.0, 1.0, entries, {{977, Kind::PlayFrom, 5.0, 133.0}}, 40000,
                   block) ==
          std::vector<Sent>{sent(977, cc(10, 64)), sent(977, cc(1, 22)),
                            sent(977, on(60)), sent(due(977, 5.0, 133.0, 5.5), cc(7, 33)),
                            sent(end, cc(7, 44)), sent(end, off(60))});
    // From its start, and played into it from before: what is set before the
    // window, on the start's frame, then the message on the start itself.
    CHECK(playClip(4.0, 2.0, 1.0, entries, {{977, Kind::PlayFrom, 4.0, 133.0}}, 100000,
                   block) == fromStart(977, 4.0));
    CHECK(playClip(4.0, 2.0, 1.0, entries, {{977, Kind::PlayFrom, 3.0, 133.0}}, 100000,
                   block) == fromStart(977, 3.0));
    // Played into it across a tempo change just after its start, 108 frames
    // on, in the start's block at some sizes: the chase leaves under the old
    // tempo, with the start's other messages.
    const auto change = due(977, 3.0, 133.0, 4.005);
    const auto after = [&](double beat) { return due(change, 4.005, 90.0, beat); };
    const auto atStart = due(977, 3.0, 133.0, 4.0);
    CHECK(playClip(4.0, 2.0, 1.0, entries,
                   {{977, Kind::PlayFrom, 3.0, 133.0},
                    {change, Kind::Tempo, 4.005, 90.0}},
                   100000, block) ==
          std::vector<Sent>{sent(atStart, cc(10, 64)), sent(atStart, cc(1, 11)),
                            sent(atStart, cc(1, 22)), sent(after(5.0), on(60)),
                            sent(after(5.5), cc(7, 33)), sent(after(6.0), cc(7, 44)),
                            sent(after(6.0), off(60))});
  }
}

// The user's split, a clip over bars 1 to 8 (beats 0 to 32) cut at bar 4 (beat
// 12): the pedal goes down at bar 3 and up at bar 6, with a key under it at
// bar 5. `clip split` copies the clip and trims the copy's start, so the
// right-hand clip still holds the press, before its window.
std::vector<ClipNode::Entry> pedalled() {
  return {{8.0, cc(64, 127)}, {16.0, on(62)},  {17.0, off(62)},
          {20.0, cc(64, 0)},  {24.0, on(64)},  {25.0, off(64)}};
}

// What the track sends with the clip whole, or split at beat 12 into two clips
// merged in the order `clip split` adds them, when the anchors drive it.
std::vector<Sent> playPedalled(bool split, std::vector<AnchorRec> anchors,
                               std::uint64_t frames, std::uint32_t block) {
  Graph graph;
  const auto transport = place<AnchorsAt>(graph, std::move(anchors));
  const auto left = place<ClipNode>(graph, 0.0, split ? 12.0 : 32.0, pedalled());
  const auto right = place<ClipNode>(graph, 12.0, 20.0, pedalled(), 12.0);
  const auto merge = place<EventMergeNode>(graph, subtype::Midi, 2);
  const auto log = place<MidiLog>(graph);
  graph.connect(transport.id, transport->out, left.id, left->transport());
  graph.connect(left.id, left->midi(), merge.id, merge->in(0));
  if (split) {
    graph.connect(transport.id, transport->out, right.id, right->transport());
    graph.connect(right.id, right->midi(), merge.id, merge->in(1));
  }
  graph.connect(merge.id, merge->out(), log.id, log->in);
  Engine engine(graph, 48000, block);
  render(engine, frames, block);
  return log->seen;
}

// The messages, less a controller's that only sets again the value already in
// force on its channel: what changes what is heard.
std::vector<Sent> changes(const std::vector<Sent>& seen) {
  std::vector<Sent> kept;
  std::vector<std::pair<int, int>> set; // (status and data1, value) in force
  for (const Sent& each : seen) {
    const auto& [frame, status, data1, data2] = each;
    if ((status & 0xf0) == 0xb0) {
      const auto key = status * 128 + data1;
      const auto found = std::find_if(set.begin(), set.end(),
                                      [&](const auto& kv) { return kv.first == key; });
      if (found != set.end() && found->second == data2) continue;
      if (found != set.end()) found->second = data2;
      else set.push_back({key, data2});
    }
    kept.push_back(each);
  }
  return kept;
}

TEST_CASE("the right-hand clip of a split inherits the pedal held at its start (user, "
          "held-pedal question)") {
  constexpr double kTempo = 133.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Sought to bar 5: the pedal is down, as in the clip before the split.
    const std::vector<AnchorRec> seek{{977, Kind::PlayFrom, 16.0, kTempo}};
    const auto sought = playPedalled(true, seek, 200000, block);
    REQUIRE_FALSE(sought.empty());
    CHECK(sought.front() == sent(977, cc(64, 127)));
    CHECK(sought == playPedalled(false, seek, 200000, block));
    // Played from bar 1: the pedal goes down and up on the same frames as
    // before the split. The right-hand clip sets it down again at its start,
    // where it already is.
    const std::vector<AnchorRec> play{{101, Kind::PlayFrom, 0.0, kTempo}};
    const auto played = playPedalled(true, play, 600000, block);
    const auto whole = playPedalled(false, play, 600000, block);
    CHECK(changes(played) == changes(whole));
    CHECK(std::count(played.begin(), played.end(),
                     sent(due(101, 0.0, kTempo, 12.0), cc(64, 127))) == 1);
    CHECK(played.size() == whole.size() + 1);
  }
}

TEST_CASE("a loop inside the right-hand clip of a split starts each pass with the pedal "
          "held at the clip's start") {
  constexpr double kTempo = 240.0;
  constexpr double kStart = 16.0, kEnd = 21.0; // bar 5 to bar 6:2
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, kTempo);
    const auto loop = place<LoopNode>(graph, kStart, kEnd, true);
    const auto left = place<ClipNode>(graph, 0.0, 12.0, pedalled());
    const auto right = place<ClipNode>(graph, 12.0, 20.0, pedalled(), 12.0);
    const auto merge = place<EventMergeNode>(graph, subtype::Midi, 2);
    const auto log = place<MidiLog>(graph);
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    for (const auto& clip : {left, right})
      graph.connect(loop.id, loop->transportOut(), clip.id, clip->transport());
    graph.connect(left.id, left->midi(), merge.id, merge->in(0));
    graph.connect(right.id, right->midi(), merge.id, merge->in(1));
    graph.connect(merge.id, merge->out(), log.id, log->in);
    Engine engine(graph, 48000, block);
    timer->setPosition(kStart);
    render(engine, 101, block);
    timer->play();
    // One frame before the third pass ends.
    const auto first = due(101, kStart, kTempo, kEnd);
    const auto second = due(first, kStart, kTempo, kEnd);
    const auto third = due(second, kStart, kTempo, kEnd);
    render(engine, third, block);
    // Each pass: the pedal down, the key under it, then the pedal up.
    std::vector<Sent> expected;
    for (const auto pass : {std::uint64_t{101}, first, second}) {
      expected.push_back(sent(pass, cc(64, 127)));
      expected.push_back(sent(pass, on(62)));
      expected.push_back(sent(due(pass, kStart, kTempo, 17.0), off(62)));
      expected.push_back(sent(due(pass, kStart, kTempo, 20.0), cc(64, 0)));
    }
    CHECK(log->seen == expected);
  }
}

TEST_CASE("each pass of a loop starts with the controllers set before the loop's "
          "start") {
  constexpr double kTempo = 133.0;
  constexpr double kStart = 0.5, kEnd = 2.0;
  const std::vector<ClipNode::Entry> entries{
      {0.125, cc(1, 20)}, {0.25, cc(64, 127)}, {0.5, on(60)},     {1.25, cc(1, 80)},
      {1.5, off(60)},     {1.75, cc(64, 0)},   {3.0, cc(64, 127)}};
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    Graph graph;
    const auto timer = place<TimerNode>(graph, kTempo);
    const auto loop = place<LoopNode>(graph, kStart, kEnd, true);
    const auto clip = place<ClipNode>(graph, 0.0, 4.0, entries);
    const auto anchors = place<AnchorLog>(graph);
    const auto log = place<MidiLog>(graph);
    graph.connect(timer.id, timer->transport(), loop.id, loop->transportIn());
    graph.connect(loop.id, loop->transportOut(), clip.id, clip->transport());
    graph.connect(loop.id, loop->transportOut(), anchors.id, anchors->in);
    graph.connect(clip.id, clip->midi(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    // One frame before the third wrap.
    const auto first = due(101, 0.0, kTempo, kEnd);
    const auto second = due(first, kStart, kTempo, kEnd);
    const auto third = due(second, kStart, kTempo, kEnd);
    render(engine, third, block);
    REQUIRE(anchors->seen ==
            std::vector<AnchorRec>{{101, Kind::PlayFrom, 0.0, kTempo},
                                   {first, Kind::PlayFrom, kStart, kTempo},
                                   {second, Kind::PlayFrom, kStart, kTempo}});
    std::vector<Sent> expected;
    for (const auto& entry : entries)
      if (entry.beat < kEnd) expected.push_back(sent(due(101, 0.0, kTempo, entry.beat),
                                                     entry.message));
    for (const auto wrap : {first, second}) {
      expected.push_back(sent(wrap, cc(1, 20)));
      expected.push_back(sent(wrap, cc(64, 127)));
      for (const auto& entry : entries)
        if (entry.beat >= kStart && entry.beat < kEnd)
          expected.push_back(sent(due(wrap, kStart, kTempo, entry.beat), entry.message));
    }
    CHECK(log->seen == expected);
  }
}

TEST_CASE("where two clips of a track chase one controller, the merge's input order "
          "decides") {
  for (const bool swapped : {false, true}) {
    for (const std::uint32_t block : kBlocks) {
      CAPTURE(swapped);
      CAPTURE(block);
      Graph graph;
      const auto transport = place<AnchorsAt>(
          graph, std::vector<AnchorRec>{{977, Kind::PlayFrom, 1.0, 133.0}});
      const auto first = place<ClipNode>(
          graph, 0.0, 4.0,
          std::vector<ClipNode::Entry>{{0.5, cc(1, 10)}, {2.0, cc(1, 11)}});
      const auto second = place<ClipNode>(
          graph, 0.0, 4.0, std::vector<ClipNode::Entry>{{0.25, cc(1, 99)}});
      const auto merge = place<EventMergeNode>(graph, subtype::Midi, 2);
      const auto log = place<MidiLog>(graph);
      for (const auto& clip : {first, second})
        graph.connect(transport.id, transport->out, clip.id, clip->transport());
      graph.connect(first.id, first->midi(), merge.id, merge->in(swapped ? 1 : 0));
      graph.connect(second.id, second->midi(), merge.id, merge->in(swapped ? 0 : 1));
      graph.connect(merge.id, merge->out(), log.id, log->in);
      Engine engine(graph, 48000, block);
      render(engine, 10000, block);
      CHECK(log->seen == (swapped ? std::vector<Sent>{sent(977, cc(1, 99)),
                                                      sent(977, cc(1, 10))}
                                  : std::vector<Sent>{sent(977, cc(1, 10)),
                                                      sent(977, cc(1, 99))}));
    }
  }
}

TEST_CASE("a place anchor starts a clip that follows nothing with a chase, and moves "
          "no clip that follows") {
  constexpr double kTempo = 133.0;
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    const auto joined = playClip(0.0, 8.0, 0.0, performance(),
                                 {{30011, Kind::Place, 1.5, kTempo}}, 40000, block);
    REQUIRE(joined.size() >= 5);
    std::vector<Sent> chased(joined.begin(), joined.begin() + 5);
    std::vector<Sent> expected;
    for (const auto& m : setBefore1_5()) expected.push_back(sent(30011, m));
    CHECK(chased == expected);
    // One that follows ignores it, and sends nothing more.
    const auto plain = playClip(0.0, 8.0, 0.0, performance(),
                                {{101, Kind::PlayFrom, 0.0, kTempo}}, 80000, block);
    CHECK(playClip(0.0, 8.0, 0.0, performance(),
                   {{101, Kind::PlayFrom, 0.0, kTempo},
                    {30011, Kind::Place, 1.5, kTempo}},
                   80000, block) == plain);
  }
}

TEST_CASE("a clip whose content, start or window is edited while it plays finds its "
          "place again, and chases only a window's start still ahead") {
  const std::vector<ClipNode::Entry> entries{
      {0.0, on(60)}, {1.0, cc(1, 50)}, {2.75, off(60)}, {3.0, cc(1, 70)}};
  // Played from beat 0 at frame 101 at tempo 120, edited at frame 60007, beat
  // 2.4958..., with key 60 held: it is released there.
  const auto played = [&](const auto& edit, std::uint32_t block) {
    Graph graph;
    const auto timer = place<TimerNode>(graph, 120.0);
    const auto clip = place<ClipNode>(graph, 0.0, 4.0, entries);
    const auto log = place<MidiLog>(graph);
    graph.connect(timer.id, timer->transport(), clip.id, clip->transport());
    graph.connect(clip.id, clip->midi(), log.id, log->in);
    Engine engine(graph, 48000, block);
    render(engine, 101, block);
    timer->play();
    render(engine, 60007, block);
    edit(*clip.node);
    render(engine, 110003, block);
    return log->seen;
  };
  for (const std::uint32_t block : kBlocks) {
    CAPTURE(block);
    // Controllers added before the playhead and after it: only the later one
    // is sent.
    CHECK(played(
              [](ClipNode& clip) {
                clip.setEntries({{0.0, on(60)}, {0.5, cc(7, 100)}, {1.0, cc(1, 50)},
                                 {2.75, cc(7, 30)}, {2.75, off(60)}, {3.0, cc(1, 70)}});
              },
              block) == std::vector<Sent>{sent(101, on(60)), sent(24101, cc(1, 50)),
                                          sent(60007, off(60)), sent(66101, cc(7, 30)),
                                          sent(72101, cc(1, 70))});
    // Moved half a beat later: the playhead is now at content beat 1.9958,
    // with cc1 50 behind it, and it is not sent again.
    CHECK(played([](ClipNode& clip) { clip.setStart(0.5); }, block) ==
          std::vector<Sent>{sent(101, on(60)), sent(24101, cc(1, 50)),
                            sent(60007, off(60)), sent(84101, cc(1, 70))});
    // A window trimmed to begin at content beat 1.5, where it sits: cc1 50,
    // now before the window, is not sent.
    CHECK(played([](ClipNode& clip) { clip.setWindow(1.5, 2.5, 1.5); }, block) ==
          std::vector<Sent>{sent(101, on(60)), sent(24101, cc(1, 50)),
                            sent(60007, off(60)), sent(72101, cc(1, 70))});
    // A window trimmed to begin at content beat 3, ahead of the playhead: on
    // reaching its start it sends what is set before it, as a clip played
    // into does.
    CHECK(played([](ClipNode& clip) { clip.setWindow(3.0, 1.0, 3.0); }, block) ==
          std::vector<Sent>{sent(101, on(60)), sent(24101, cc(1, 50)),
                            sent(60007, off(60)), sent(72101, cc(1, 50)),
                            sent(72101, cc(1, 70))});
  }
}
