#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <array>
#include <cstdint>
#include <sstream>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/Payloads.h"
#include "modular/nodes/PrimitivePersistence.h"

// The live event node (LiveEventNode.h), by the events its output carries and
// the frame each lands on, the same however frames are cut into blocks; and its
// codec, behind liveEventCodecs().

using namespace modular;
using namespace modular::nodes;

namespace {

struct Received {
  std::uint64_t frame; // in stream time
  MidiMsg message;
};

// Records what reaches its input, each event at its frame in stream time.
class RecorderNode : public Node {
public:
  explicit RecorderNode(Graph& graph) : Node(graph) {
    in_ = addInput(PortType::event(subtype::Midi), "in");
  }
  PortId in() const { return in_; }
  void process(ProcessContext& ctx) override {
    for (const Event& event : ctx.eventsIn(in_))
      received.push_back({ctx.blockStartFrame() + event.offset, event.as<MidiMsg>()});
  }
  std::vector<Received> received;

private:
  PortId in_ = kNoPort;
};

// A live event node wired into a recorder, in `graph`.
struct Wired {
  explicit Wired(Graph& graph)
      : live(graph.addNode<LiveEventNode>(subtype::Midi)),
        recorder(graph.addNode<RecorderNode>()),
        source(static_cast<LiveEventNode&>(graph.node(live))),
        heard(static_cast<RecorderNode&>(graph.node(recorder)).received) {
    graph.connect(live, source.out(), recorder,
                  static_cast<RecorderNode&>(graph.node(recorder)).in());
  }
  NodeId live, recorder;
  LiveEventNode& source;
  std::vector<Received>& heard;
};

constexpr std::array<std::uint32_t, 6> kBlockSizes{1, 7, 64, 97, 509, 512};

} // namespace

TEST_CASE("a live event node sends each event the frames after the next block's start "
          "it was asked to, however the stream is cut") {
  for (const auto frames : kBlockSizes) {
    CAPTURE(frames);
    Graph graph;
    Wired wired(graph);
    Engine engine(graph, 48000.0, frames);
    // Sent before any block, then after 1009 frames of blocks.
    wired.source.send(MidiMsg{0x90, 60, 100});
    wired.source.send(MidiMsg{0x80, 60, 0}, 1201);
    wired.source.send(MidiMsg{0x90, 62, 90}, 1201); // after the note-off on its frame
    while (engine.streamTime() < 1009) engine.process(frames);
    const auto sentAt = engine.streamTime();
    REQUIRE(sentAt + 13 < 1201);
    wired.source.send(MidiMsg{0x90, 64, 80}, 13);
    while (engine.streamTime() < 3000) engine.process(frames);
    const auto& heard = wired.heard;
    REQUIRE(heard.size() == 4);
    CHECK(heard[0].frame == 0);
    CHECK(heard[0].message.data1 == 60);
    CHECK(heard[1].frame == sentAt + 13);
    CHECK(heard[1].message.data1 == 64);
    CHECK(heard[2].frame == 1201);
    CHECK(heard[2].message.status == 0x80);
    CHECK(heard[3].frame == 1201);
    CHECK(heard[3].message.data1 == 62);
  }
}

TEST_CASE("a live event node's flush sends what it holds on the next block's first "
          "frame, in order, and a new running life starts with nothing held") {
  Graph graph;
  Wired wired(graph);
  {
    Engine engine(graph, 48000.0, 64);
    wired.source.send(MidiMsg{0x90, 60, 100});
    wired.source.send(MidiMsg{0x80, 60, 0}, 24000);
    engine.process(64);
    wired.source.flush();
    wired.source.send(MidiMsg{0x90, 67, 100});
    engine.process(64);
    const auto& heard = wired.heard;
    REQUIRE(heard.size() == 3);
    CHECK(heard[1].frame == 64);
    CHECK(heard[1].message.status == 0x80);
    CHECK(heard[2].frame == 64);
    CHECK(heard[2].message.data1 == 67);
    // Nothing more: the note-off went with the flush.
    for (int i = 0; i < 500; ++i) engine.process(64);
    CHECK(heard.size() == 3);
    wired.source.send(MidiMsg{0x80, 67, 0}, 24000);
  }
  // A new Engine prepares it again: what it held was meant for the last one.
  wired.heard.clear();
  Engine again(graph, 48000.0, 64);
  for (int i = 0; i < 500; ++i) again.process(64);
  CHECK(wired.heard.empty());
}

TEST_CASE("a live event node's pending events are what it holds, in its order, and it "
          "goes on holding them") {
  Graph graph;
  Wired wired(graph);
  Engine engine(graph, 48000.0, 64);
  wired.source.send(MidiMsg{0x80, 60, 0}, 100);
  wired.source.send(MidiMsg{0x90, 60, 100}, 50);
  const auto pending = wired.source.pending();
  REQUIRE(pending.size() == 2);
  CHECK(pending[0].as<MidiMsg>().status == 0x90);
  CHECK(pending[1].as<MidiMsg>().status == 0x80);
  for (int i = 0; i < 4; ++i) engine.process(64);
  REQUIRE(wired.heard.size() == 2);
  CHECK(wired.heard[0].frame == 50);
  CHECK(wired.heard[1].frame == 100);
  CHECK(wired.source.pending().empty());
}

TEST_CASE("a live event node saves its subtype and nothing it was sent") {
  Workspace project;
  Wired wired(project.graph());
  wired.source.send(MidiMsg{0x90, 60, 100}, 7);
  const auto codecs = liveEventCodecs();
  std::ostringstream saved;
  // The recorder has no codec: the node is saved alone.
  auto& top = project.graph();
  const auto recorderIn = static_cast<RecorderNode&>(top.node(wired.recorder)).in();
  top.disconnect(wired.recorder, recorderIn);
  top.removeNode(wired.recorder);
  saveGraph(project, saved, codecs);
  CHECK(saved.str().find("\"modular.live-events/1\"\nSETTINGS \"" +
                         std::to_string(subtype::Midi) + "\"\nCONTENT \"\"\n") !=
        std::string::npos);
  std::istringstream in(saved.str());
  auto opened = openGraph(in, codecs);
  auto& graph = opened.graph();
  const auto& node = graph.node(wired.live);
  REQUIRE(typeid(node) == typeid(LiveEventNode));
  const auto& reopened = static_cast<const LiveEventNode&>(node);
  CHECK(reopened.eventSubtype() == subtype::Midi);
  CHECK(reopened.out() == wired.source.out());
  // Run, it sends nothing: what it was sent was not saved.
  const auto recorder = graph.addNode<RecorderNode>();
  auto& received = static_cast<RecorderNode&>(graph.node(recorder));
  graph.connect(wired.live, reopened.out(), recorder, received.in());
  Engine engine(graph, 48000.0, 64);
  for (int i = 0; i < 10; ++i) engine.process(64);
  CHECK(received.received.empty());
}

TEST_CASE("the live event codec refuses content the node would not have saved") {
  Workspace project;
  project.graph().addNode<LiveEventNode>(subtype::Midi);
  const auto codecs = liveEventCodecs();
  std::ostringstream saved;
  saveGraph(project, saved, codecs);
  const std::string good = saved.str();
  const auto setting = "SETTINGS \"" + std::to_string(subtype::Midi) + "\"";
  for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
           {setting, "SETTINGS \"x\""},
           {setting, "SETTINGS \"" + std::to_string(subtype::Midi + 1) + "\""},
           {"CONTENT \"\"", "CONTENT \"notes\""}}) {
    CAPTURE(to);
    auto bad = good;
    REQUIRE(bad.find(from) != std::string::npos);
    bad.replace(bad.find(from), from.size(), to);
    std::istringstream in(bad);
    CHECK_THROWS(openGraph(in, codecs));
  }
}
