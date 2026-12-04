#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <cstdint>
#include <sstream>
#include <string>
#include <typeinfo>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/PrimitivePersistence.h"

// The main output node (MainOutputNode.h) and its codec, behind
// mainOutputCodecs(): the block it hands whatever runs the engine, and what a
// project file holds of it.

using namespace modular;
using namespace modular::nodes;

namespace {

// A stereo ramp: frame f of the stream is (f, -f) / 1000, so any block's
// samples say which frames they are.
class StereoRamp : public Node {
public:
  explicit StereoRamp(Graph& graph) : Node(graph) {
    out = addOutput(PortType::audio(2), "out");
  }
  void process(ProcessContext& ctx) override {
    const auto audio = ctx.audioOut(out);
    for (std::uint32_t i = 0; i < ctx.numFrames(); ++i) {
      const auto frame = static_cast<float>(ctx.blockStartFrame() + i);
      audio.channels[0][i] = frame / 1000.0f;
      audio.channels[1][i] = -frame / 1000.0f;
    }
  }
  PortId out = kNoPort;
};

struct RampGraph {
  Graph graph;
  NodeId ramp = kNoNode, output = kNoNode;
  RampGraph() {
    ramp = graph.addNode<StereoRamp>();
    output = graph.addNode<MainOutputNode>();
    graph.connect(ramp, static_cast<StereoRamp&>(graph.node(ramp)).out, output,
                  mainOutput().in());
  }
  MainOutputNode& mainOutput() {
    return static_cast<MainOutputNode&>(graph.node(output));
  }
};

// Every frame the main output handed over, block after block, as (left, right).
std::vector<std::pair<float, float>> collect(RampGraph& ramp, std::uint32_t maxBlock,
                                             const std::vector<std::uint32_t>& blocks) {
  std::vector<std::pair<float, float>> frames;
  Engine engine(ramp.graph, 48000, maxBlock);
  for (const auto block : blocks) {
    engine.process(block);
    const auto& output = ramp.mainOutput();
    REQUIRE(output.frames() == block);
    REQUIRE(output.left().size() == block);
    REQUIRE(output.right().size() == block);
    for (std::uint32_t i = 0; i < block; ++i)
      frames.push_back({output.left()[i], output.right()[i]});
  }
  return frames;
}

std::vector<NodeCodec> outputClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), mainOutputCodecs().begin(), mainOutputCodecs().end());
  return codecs;
}

} // namespace

TEST_CASE("the main output has one stereo input and no output") {
  Graph graph;
  const auto id = graph.addNode<MainOutputNode>();
  const auto& node = static_cast<const MainOutputNode&>(graph.node(id));
  REQUIRE(node.inputs().size() == 1);
  CHECK(node.inputs()[0].id == node.in());
  CHECK(node.inputs()[0].type == PortType::audio(2));
  CHECK(node.outputs().empty());
  CHECK(node.frames() == 0);
  CHECK(node.left().empty());
}

TEST_CASE("the main output hands over each block it was given, at any block size") {
  RampGraph whole;
  const auto expected = collect(whole, 512, {512, 512});
  REQUIRE(expected.size() == 1024);
  CHECK(expected[1023] == std::pair{1.023f, -1.023f});
  for (const auto& blocks : {std::vector<std::uint32_t>{1, 63, 448, 512},
                             std::vector<std::uint32_t>{7, 101, 389, 17, 510}}) {
    RampGraph ramp;
    CHECK(collect(ramp, 512, blocks) == expected);
  }
}

TEST_CASE("an unwired main output hands over silence") {
  Graph graph;
  const auto id = graph.addNode<MainOutputNode>();
  Engine engine(graph, 48000, 64);
  engine.process(37);
  const auto& node = static_cast<const MainOutputNode&>(graph.node(id));
  REQUIRE(node.frames() == 37);
  for (std::uint32_t i = 0; i < 37; ++i) {
    CHECK(node.left()[i] == 0.0f);
    CHECK(node.right()[i] == 0.0f);
  }
}

TEST_CASE("a new Engine starts the main output with no block") {
  RampGraph ramp;
  {
    Engine engine(ramp.graph, 48000, 64);
    engine.process(64);
  }
  Engine engine(ramp.graph, 48000, 32);
  CHECK(ramp.mainOutput().frames() == 0);
  engine.process(29);
  CHECK(ramp.mainOutput().frames() == 29);
  CHECK(ramp.mainOutput().left()[0] == 0.0f);
}

TEST_CASE("the main output saves as modular.main-output/1 and reopens wired") {
  Workspace workspace;
  auto& graph = workspace.graph();
  const auto mix = graph.addNode<MixNode>(1, 2);
  const auto output = graph.addNode<MainOutputNode>();
  const auto in = static_cast<MainOutputNode&>(graph.node(output)).in();
  graph.connect(mix, static_cast<MixNode&>(graph.node(mix)).out(), output, in);

  std::stringstream file;
  saveGraph(workspace, file, outputClientCodecs());
  CHECK(file.str().find("modular.main-output/1") != std::string::npos);
  const auto reopened = openGraph(file, outputClientCodecs());
  const auto& node = reopened.graph().node(output);
  CHECK(typeid(node) == typeid(MainOutputNode));
  CHECK(static_cast<const MainOutputNode&>(node).in() == in);
  REQUIRE(reopened.graph().connections().size() == 1);
  CHECK(reopened.graph().connections()[0].dstPort == in);

  std::stringstream again;
  saveGraph(reopened, again, outputClientCodecs());
  CHECK(again.str() == file.str());
}

TEST_CASE("the primitive codecs alone refuse a graph holding a main output") {
  Workspace workspace;
  workspace.graph().addNode<MainOutputNode>();
  std::stringstream file;
  CHECK_THROWS_AS(saveGraph(workspace, file, primitiveCodecs()), std::invalid_argument);
}

TEST_CASE("malformed saved main output content fails open") {
  Workspace workspace;
  workspace.graph().addNode<MainOutputNode>();
  std::stringstream file;
  saveGraph(workspace, file, outputClientCodecs());
  const auto saved = file.str();
  const auto kind = saved.find("\"modular.main-output/1\"");
  REQUIRE(kind != std::string::npos);
  // A main output has no settings and no stored content. Each edit puts one
  // there.
  const auto replaceLine = [&](const std::string& tag, const std::string& line) {
    const auto at = saved.find(tag, kind);
    REQUIRE(at != std::string::npos);
    auto edited = saved;
    edited.replace(at, saved.find('\n', at) - at, line);
    return edited;
  };
  for (const auto& edited : {replaceLine("SETTINGS", "SETTINGS \"1\""),
                             replaceLine("CONTENT", "CONTENT \"31\"")}) {
    std::stringstream broken(edited);
    CHECK_THROWS_WITH_AS(openGraph(broken, outputClientCodecs()),
                         "open: unexpected main output content", std::invalid_argument);
  }
}

TEST_CASE("a main output of another input type is neither saved nor reopened") {
  Workspace workspace;
  workspace.graph().addNode<MainOutputNode>();
  std::stringstream file;
  saveGraph(workspace, file, outputClientCodecs());
  auto saved = file.str();
  // Its saved input is "PORT id domain subtype channels name": audio, subtype
  // 0, two channels. Make it one channel.
  const auto port = saved.find("PORT ", saved.find("modular.main-output/1"));
  REQUIRE(port != std::string::npos);
  const auto channels = saved.find(" 0 0 2 ", port);
  REQUIRE(channels != std::string::npos);
  saved.replace(channels, 7, " 0 0 1 ");
  std::stringstream broken(saved);
  CHECK_THROWS_AS(openGraph(broken, outputClientCodecs()), std::invalid_argument);
}
