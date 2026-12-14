#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/Line.h"
#include "modular/nodes/LineNode.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"

// A line drawn through points (Line.h): its value at a beat and the shapes of
// its segments; the line node (LineNode.h) playing one as steps on a value
// wire, each point on its own beat's frame and each ramp on the grid, the same
// at every block size; and its codec, behind lineCodecs(). Every frame a step
// is expected on is worked out here from the tempo, not by the code under test.

using namespace modular;
using namespace modular::nodes;

namespace {

constexpr double kRate = 48000.0;
constexpr std::uint64_t kGrid = 48; // frames in a millisecond at 48 kHz
constexpr double kFloor = -96.0;
constexpr double kMinusInfinity = -std::numeric_limits<double>::infinity();
constexpr std::array<std::uint32_t, 6> kBlocks{1, 7, 64, 97, 509, 512};

template <class T> T& nodeAt(Graph& graph, NodeId id) {
  return static_cast<T&>(graph.node(id));
}

LinePoint point(double beat, double value, LineShape shape = LineShape::Straight,
                double tension = 0.0) {
  return {beat, value, shape, tension};
}

// Records the value on its input at every frame.
class ValueTrace : public Node {
public:
  explicit ValueTrace(Graph& graph) : Node(graph) {
    in = addInput(PortType::value(subtype::Float), "in");
  }
  void process(ProcessContext& ctx) override {
    const auto value = ctx.valueIn(in);
    for (std::uint32_t f = 0; f < ctx.numFrames(); ++f)
      values.push_back(value.valueAt<float>(f));
  }
  PortId in;
  std::vector<float> values;
};

void runTo(Engine& engine, std::uint32_t block, std::uint64_t end) {
  while (engine.streamTime() < end)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, end - engine.streamTime())));
}

// What a line node plays, frame by frame: a timer at `tempo` through a loop
// node into the line node and a trace. Each change happens between two blocks
// at its frame, which the blocks are cut to reach.
struct Play {
  double tempo = 120.0;
  std::vector<LinePoint> points;
  double floor = kFloor;
  bool play = true;
  double loopEnd = 0.0; // the loop on over [0, loopEnd) beats when more than 0
  std::uint64_t seekAt = 0;
  double seekTo = 0.0;
  std::uint64_t tempoAt = 0;
  double newTempo = 0.0;
  std::uint64_t editAt = 0;
  std::vector<LinePoint> edit;
  std::uint64_t stopAt = 0;
  std::uint64_t last = 4000;
};

std::vector<float> render(const Play& play, std::uint32_t block) {
  Graph graph;
  const auto timer = graph.addNode<TimerNode>(play.tempo);
  const auto loop = graph.addNode<LoopNode>(0.0, play.loopEnd > 0 ? play.loopEnd : 1000.0,
                                           play.loopEnd > 0);
  const auto line = graph.addNode<LineNode>(play.points, play.floor);
  const auto trace = graph.addNode<ValueTrace>();
  auto& timerNode = nodeAt<TimerNode>(graph, timer);
  auto& lineNode = nodeAt<LineNode>(graph, line);
  graph.connect(timer, timerNode.transport(), loop,
                nodeAt<LoopNode>(graph, loop).transportIn());
  graph.connect(loop, nodeAt<LoopNode>(graph, loop).transportOut(), line,
                lineNode.transport());
  graph.connect(line, lineNode.out(), trace, nodeAt<ValueTrace>(graph, trace).in);
  Engine engine(graph, kRate, block);
  if (play.play) timerNode.play();
  // The changes in frame order.
  struct Change {
    std::uint64_t at;
    int kind;
  };
  std::vector<Change> changes;
  if (play.seekAt) changes.push_back({play.seekAt, 0});
  if (play.tempoAt) changes.push_back({play.tempoAt, 1});
  if (play.editAt) changes.push_back({play.editAt, 2});
  if (play.stopAt) changes.push_back({play.stopAt, 3});
  std::sort(changes.begin(), changes.end(),
            [](const Change& a, const Change& b) { return a.at < b.at; });
  for (const auto& change : changes) {
    runTo(engine, block, change.at);
    if (change.kind == 0) timerNode.setPosition(play.seekTo);
    if (change.kind == 1) timerNode.setTempo(play.newTempo);
    if (change.kind == 2) lineNode.setPoints(play.edit);
    if (change.kind == 3) timerNode.stop();
  }
  runTo(engine, block, play.last);
  return nodeAt<ValueTrace>(graph, trace).values;
}

// The same at every block size, and returned.
std::vector<float> renderAtEveryBlock(const Play& play) {
  const auto first = render(play, 1);
  REQUIRE(first.size() == play.last);
  for (const auto block : kBlocks) {
    CAPTURE(block);
    CHECK(render(play, block) == first);
  }
  return first;
}

double perBeat(double tempo) { return kRate * 60.0 / tempo; }

// The frame a beat falls on from an anchor at `frame` and `beat`, as a clip
// rounds it.
std::uint64_t frameOfBeat(double beat, double tempo, std::uint64_t anchorFrame = 0,
                          double anchorBeat = 0.0) {
  return anchorFrame +
         static_cast<std::uint64_t>(std::llround((beat - anchorBeat) * perBeat(tempo)));
}

// The frames on which the trace changes.
std::vector<std::uint64_t> changesOf(const std::vector<float>& values) {
  std::vector<std::uint64_t> frames;
  for (std::size_t f = 1; f < values.size(); ++f)
    if (values[f] != values[f - 1]) frames.push_back(f);
  return frames;
}

// A curve's share written out here: (1 - e^(-6 t x)) / (1 - e^(-6 t)).
double share(double x, double tension) {
  if (tension == 0.0) return x;
  const double k = 6.0 * tension;
  return (1.0 - std::exp(-k * x)) / (1.0 - std::exp(-k));
}

} // namespace

// --- the line --------------------------------------------------------------------

TEST_CASE("a line holds its first point's value before it and its last one's after "
          "it, and each shape between") {
  const std::vector<LinePoint> line{point(1.0, 2.0), point(3.0, 6.0, LineShape::Hold),
                                    point(5.0, 10.0, LineShape::Curve, 0.5),
                                    point(7.0, 0.0, LineShape::Curve, -1.0),
                                    point(8.0, -4.0)};
  CHECK(lineValueAt(line, 0.0, kFloor) == 2.0);
  CHECK(lineValueAt(line, 1.0, kFloor) == 2.0);
  CHECK(lineValueAt(line, 2.0, kFloor) == 4.0);
  CHECK(lineValueAt(line, 2.5, kFloor) == 5.0);
  CHECK(lineValueAt(line, 3.0, kFloor) == 6.0);
  CHECK(lineValueAt(line, 4.999, kFloor) == 6.0);
  CHECK(lineValueAt(line, 5.0, kFloor) == 10.0);
  CHECK(lineValueAt(line, 6.0, kFloor) ==
        doctest::Approx(10.0 - 10.0 * share(0.5, 0.5)).epsilon(1e-12));
  CHECK(lineValueAt(line, 7.5, kFloor) ==
        doctest::Approx(0.0 - 4.0 * share(0.5, -1.0)).epsilon(1e-12));
  CHECK(lineValueAt(line, 8.0, kFloor) == -4.0);
  CHECK(lineValueAt(line, 1000.0, kFloor) == -4.0);

  // Several on one beat: the last holds there, and its segment leaves it.
  const std::vector<LinePoint> jump{point(0.0, 1.0), point(2.0, 5.0), point(2.0, -5.0),
                                    point(4.0, 5.0)};
  CHECK(lineValueAt(jump, 1.0, kFloor) == 3.0);
  CHECK(lineValueAt(jump, 2.0, kFloor) == -5.0);
  CHECK(lineValueAt(jump, 3.0, kFloor) == 0.0);

  // One point is the line everywhere.
  const std::vector<LinePoint> one{point(4.0, -3.0)};
  for (const double beat : {0.0, 4.0, 9.0}) CHECK(lineValueAt(one, beat, kFloor) == -3.0);
}

TEST_CASE("a curve's tension bends the segment by its formula, 0 being the straight "
          "line, and a tension and its negative mirror each other") {
  for (const double tension : {-1.0, -0.6, -0.05, 0.0, 0.3, 1.0}) {
    CAPTURE(tension);
    CHECK(curveShare(0.0, tension) == 0.0);
    CHECK(curveShare(1.0, tension) == doctest::Approx(1.0).epsilon(1e-15));
    for (const double x : {0.1, 0.25, 0.5, 0.9}) {
      CAPTURE(x);
      CHECK(curveShare(x, tension) == doctest::Approx(share(x, tension)).epsilon(1e-12));
      CHECK(curveShare(x, tension) ==
            doctest::Approx(1.0 - curveShare(1.0 - x, -tension)).epsilon(1e-12));
    }
  }
  CHECK(curveShare(0.37, 0.0) == 0.37);
  CHECK(curveShare(0.5, 1.0) == doctest::Approx(1.0 / (1.0 + std::exp(-3.0))));
  CHECK(curveShare(0.5, 1.0) > 0.95);
  CHECK(curveShare(0.5, -1.0) < 0.05);
  // Moves fast first for a positive tension, slowly first for a negative one.
  CHECK(curveShare(0.2, 0.5) > 0.2);
  CHECK(curveShare(0.2, -0.5) < 0.2);
}

TEST_CASE("a point at minus infinity is minus infinity on its beat and through a held "
          "segment, and counts as the floor inside a ramp") {
  const std::vector<LinePoint> line{point(0.0, kMinusInfinity), point(4.0, -12.0),
                                    point(6.0, kMinusInfinity, LineShape::Hold),
                                    point(8.0, -6.0, LineShape::Curve, 0.5),
                                    point(10.0, kMinusInfinity)};
  CHECK(lineValueAt(line, 0.0, kFloor) == kMinusInfinity);
  CHECK(lineValueAt(line, 1.0, kFloor) == -96.0 + 84.0 / 4.0);
  CHECK(lineValueAt(line, 5.0, kFloor) == -54.0);
  CHECK(lineValueAt(line, 6.0, kFloor) == kMinusInfinity);
  CHECK(lineValueAt(line, 7.0, kFloor) == kMinusInfinity);
  CHECK(lineValueAt(line, 9.0, kFloor) ==
        doctest::Approx(-6.0 - 90.0 * share(0.5, 0.5)).epsilon(1e-12));
  CHECK(lineValueAt(line, 10.0, kFloor) == kMinusInfinity);
  CHECK(lineValueAt(line, 20.0, kFloor) == kMinusInfinity);
  CHECK(lineValueAt(line, 1.0, -60.0) == -60.0 + 48.0 / 4.0);
}

TEST_CASE("checkLine refuses what makes no line") {
  const auto refused = [](std::vector<LinePoint> points, double floor = kFloor) {
    CHECK_THROWS_AS(checkLine(points, floor), std::invalid_argument);
    Graph graph;
    CHECK_THROWS_AS(graph.addNode<LineNode>(points, floor), std::invalid_argument);
    CHECK(graph.nodeIds().empty());
  };
  refused({});
  refused({point(-0.5, 1.0)});
  refused({point(std::numeric_limits<double>::infinity(), 1.0)});
  refused({point(std::numeric_limits<double>::quiet_NaN(), 1.0)});
  refused({point(2.0, 1.0), point(1.0, 1.0)});
  refused({point(0.0, std::numeric_limits<double>::quiet_NaN())});
  refused({point(0.0, std::numeric_limits<double>::infinity())});
  refused({point(0.0, 1.0, LineShape::Straight, 0.5)});
  refused({point(0.0, 1.0, LineShape::Hold, -0.5)});
  refused({point(0.0, 1.0, LineShape::Curve, 1.5)});
  refused({point(0.0, 1.0, LineShape::Curve, std::numeric_limits<double>::quiet_NaN())});
  refused({point(0.0, 1.0, static_cast<LineShape>(3))});
  refused({point(0.0, 1.0)}, kMinusInfinity);
  refused({point(0.0, 1.0)}, std::numeric_limits<double>::quiet_NaN());

  // What it takes: equal beats, minus infinity, every tension from -1 to 1.
  CHECK_NOTHROW(checkLine(std::vector<LinePoint>{point(0.0, kMinusInfinity),
                                                 point(1.0, 2.0, LineShape::Curve, -1.0),
                                                 point(1.0, 3.0, LineShape::Curve, 1.0),
                                                 point(1.0, 3.0, LineShape::Hold)},
                          kFloor));
  // A refused edit changes nothing.
  Graph graph;
  auto& node = nodeAt<LineNode>(
      graph, graph.addNode<LineNode>(std::vector<LinePoint>{point(0.0, 1.0)}, kFloor));
  CHECK_THROWS_AS(node.setPoints({}), std::invalid_argument);
  CHECK(node.points() == std::vector<LinePoint>{point(0.0, 1.0)});
}

// --- the line node ---------------------------------------------------------------

TEST_CASE("every point's value is a step on its own beat's frame, at every block size") {
  constexpr double kTempo = 127.0;
  Play play;
  play.tempo = kTempo;
  play.points = {point(0.0, 1.0, LineShape::Hold), point(1.375, 2.0, LineShape::Hold),
                 point(2.75, -3.0, LineShape::Hold), point(3.125, 4.5, LineShape::Hold)};
  play.last = frameOfBeat(4.0, kTempo);
  const auto values = renderAtEveryBlock(play);
  std::vector<std::uint64_t> frames;
  for (const auto& each : play.points) frames.push_back(frameOfBeat(each.beat, kTempo));
  CHECK(frames[1] % 2 == 1); // odd frames
  CHECK(changesOf(values) ==
        std::vector<std::uint64_t>(frames.begin() + 1, frames.end()));
  for (std::size_t i = 0; i < frames.size(); ++i) {
    CAPTURE(i);
    CHECK(values[frames[i]] == static_cast<float>(play.points[i].value));
    if (i > 0)
      CHECK(values[frames[i] - 1] == static_cast<float>(play.points[i - 1].value));
  }
}

TEST_CASE("a straight segment steps on the grid between its points' frames, and a held "
          "one adds no step") {
  constexpr double kTempo = 127.0;
  Play play;
  play.tempo = kTempo;
  play.points = {point(0.5, 0.0), point(2.5, 10.0, LineShape::Hold), point(3.0, 4.0)};
  play.last = frameOfBeat(3.5, kTempo);
  const auto values = renderAtEveryBlock(play);
  const auto first = frameOfBeat(0.5, kTempo), second = frameOfBeat(2.5, kTempo),
             third = frameOfBeat(3.0, kTempo);
  for (std::uint64_t f = 0; f < play.last; ++f) {
    CAPTURE(f);
    float expected = 0.0f;
    if (f >= third) expected = 4.0f;
    else if (f >= second) expected = 10.0f;
    else if (f >= first) {
      // The last grid frame at or before f, counted from Play at frame 0.
      const auto grid = f / kGrid * kGrid;
      expected = grid <= first
                     ? 0.0f
                     : static_cast<float>(10.0 * (grid / perBeat(kTempo) - 0.5) / 2.0);
    }
    REQUIRE(values[f] == expected);
  }
  // Each step on a grid frame or a point's.
  for (const auto f : changesOf(values)) {
    CAPTURE(f);
    CHECK((f % kGrid == 0 || f == second || f == third));
  }
}

TEST_CASE("a curved segment steps on the grid along its curve, either way it bends") {
  constexpr double kTempo = 90.0;
  for (const double tension : {0.7, -0.4}) {
    CAPTURE(tension);
    Play play;
    play.tempo = kTempo;
    play.points = {point(0.0, -24.0, LineShape::Curve, tension), point(1.0, 0.0)};
    play.last = frameOfBeat(1.25, kTempo);
    const auto values = renderAtEveryBlock(play);
    const auto end = frameOfBeat(1.0, kTempo);
    for (std::uint64_t f = 0; f < end; f += 13) {
      CAPTURE(f);
      const auto grid = f / kGrid * kGrid;
      const double x = grid / perBeat(kTempo);
      CHECK(values[f] == doctest::Approx(-24.0 + 24.0 * share(x, tension)).epsilon(1e-6));
    }
    CHECK(values[end] == 0.0f);
    CHECK(values[end - 1] != 0.0f);
  }
}

TEST_CASE("a ramp from minus infinity counts as the floor inside it, and the point is "
          "minus infinity on its own frame") {
  constexpr double kTempo = 120.0;
  Play play;
  play.tempo = kTempo;
  play.points = {point(0.0, kMinusInfinity), point(1.0, -6.0, LineShape::Hold),
                 point(2.0, kMinusInfinity, LineShape::Hold)};
  play.last = frameOfBeat(2.5, kTempo);
  const auto values = renderAtEveryBlock(play);
  const float silence = -std::numeric_limits<float>::infinity();
  CHECK(values[0] == silence);
  CHECK(values[kGrid - 1] == silence);
  CHECK(values[kGrid] == doctest::Approx(-96.0 + 90.0 * kGrid / perBeat(kTempo)));
  CHECK(values[frameOfBeat(1.0, kTempo)] == -6.0f);
  CHECK(values[frameOfBeat(2.0, kTempo) - 1] == -6.0f);
  CHECK(values[frameOfBeat(2.0, kTempo)] == silence);
  CHECK(values.back() == silence);
}

TEST_CASE("a seek into a ramp steps from the seek's frame on a grid counted from it") {
  constexpr double kTempo = 120.0;
  Play play;
  play.tempo = kTempo;
  play.points = {point(0.0, 0.0), point(8.0, 80.0)};
  play.seekAt = 1001;
  play.seekTo = 3.3;
  play.last = 3001;
  const auto values = renderAtEveryBlock(play);
  // From Play at frame 0, then from the seek.
  CHECK(values[1000] == doctest::Approx(10.0 * (960 / perBeat(kTempo))));
  CHECK(values[1001] == doctest::Approx(10.0 * 3.3));
  CHECK(values[1001 + kGrid - 1] == values[1001]);
  CHECK(values[1001 + kGrid] == doctest::Approx(10.0 * (3.3 + kGrid / perBeat(kTempo))));
  for (const auto f : changesOf(values)) {
    CAPTURE(f);
    CHECK((f < 1001 ? f % kGrid == 0 : (f - 1001) % kGrid == 0));
  }
}

TEST_CASE("every pass of a loop steps alike, sample for sample") {
  constexpr double kTempo = 127.0;
  Play play;
  play.tempo = kTempo;
  play.loopEnd = 2.0;
  play.points = {point(0.25, 1.0, LineShape::Curve, 0.3), point(1.0, 5.0),
                 point(1.75, -2.0, LineShape::Hold)};
  const auto wrap = frameOfBeat(2.0, kTempo);
  play.last = 3 * wrap + 17;
  const auto values = renderAtEveryBlock(play);
  for (std::uint64_t f = 0; f < wrap; ++f) {
    REQUIRE(values[wrap + f] == values[f]);
    REQUIRE(values[2 * wrap + f] == values[f]);
  }
  CHECK(values[wrap - 1] == -2.0f);
  CHECK(values[wrap] == 1.0f);
}

TEST_CASE("a tempo change moves the points that follow it with the beat") {
  constexpr double kTempo = 120.0, kSlower = 90.0;
  Play play;
  play.tempo = kTempo;
  play.points = {point(0.0, 0.0, LineShape::Hold), point(3.0, 1.0, LineShape::Hold)};
  play.tempoAt = 30000;
  play.newTempo = kSlower;
  play.last = 90000;
  const auto values = renderAtEveryBlock(play);
  const double beatThen = 30000 / perBeat(kTempo);
  const auto frame = frameOfBeat(3.0, kSlower, 30000, beatThen);
  CHECK(changesOf(values) == std::vector<std::uint64_t>{frame});
}

TEST_CASE("a point too far off for any frame is never reached") {
  for (const auto shape : {LineShape::Hold, LineShape::Straight}) {
    Play play;
    play.points = {point(0.0, 1.0, shape), point(1e300, 2.0)};
    play.last = 3000;
    const auto values = renderAtEveryBlock(play);
    CHECK(std::all_of(values.begin(), values.end(), [](float v) { return v == 1.0f; }));
  }
}

TEST_CASE("points set between two blocks are found again at the next block, from the "
          "same anchor") {
  constexpr double kTempo = 113.0;
  Play before;
  before.tempo = kTempo;
  before.points = {point(0.0, 0.0), point(4.0, 40.0)};
  before.last = 9000;
  Play after = before;
  after.points = {point(0.0, 10.0, LineShape::Curve, -0.5), point(2.0, -10.0),
                  point(3.0, 7.0, LineShape::Hold)};
  Play edited = before;
  edited.editAt = 4321;
  edited.edit = after.points;
  const auto first = render(before, 1), second = render(after, 1);
  const auto values = renderAtEveryBlock(edited);
  for (std::uint64_t f = 0; f < edited.last; ++f)
    REQUIRE(values[f] == (f < edited.editAt ? first[f] : second[f]));
}

TEST_CASE("before Play the line holds its value at beat 0, and stopped it holds its "
          "value at the beat it stopped at") {
  constexpr double kTempo = 120.0;
  Play idle;
  idle.tempo = kTempo;
  idle.play = false;
  idle.points = {point(0.0, 3.0), point(4.0, 7.0)};
  idle.last = 500;
  const auto still = renderAtEveryBlock(idle);
  CHECK(std::all_of(still.begin(), still.end(), [](float v) { return v == 3.0f; }));

  Play stopped = idle;
  stopped.play = true;
  stopped.stopAt = 12000; // beat 0.5
  stopped.last = 20000;
  const auto values = renderAtEveryBlock(stopped);
  CHECK(values[11999] == static_cast<float>(3.0 + 11952 / perBeat(kTempo)));
  for (std::uint64_t f = 12000; f < 20000; ++f) REQUIRE(values[f] == 3.5f);
}

// --- the codec -------------------------------------------------------------------

namespace {

std::vector<NodeCodec> lineClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), timelineCodecs().begin(), timelineCodecs().end());
  codecs.insert(codecs.end(), lineCodecs().begin(), lineCodecs().end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, lineClientCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, lineClientCodecs());
}

std::string hex(const std::string& text) {
  constexpr char kDigits[] = "0123456789abcdef";
  std::string result;
  for (const unsigned char c : text) {
    result += kDigits[c >> 4];
    result += kDigits[c & 15];
  }
  return result;
}

std::string unhex(const std::string& text) {
  std::string result;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2)
    result += static_cast<char>(std::stoi(text.substr(i, 2), nullptr, 16));
  return result;
}

// Node `id`'s field in `text`: "SETTINGS" or "CONTENT", decoded.
std::string field(const std::string& text, NodeId id, const std::string& name) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto start = text.find(name + " \"", node) + name.size() + 2;
  const auto value = text.substr(start, text.find('"', start) - start);
  return name == "CONTENT" ? unhex(value) : value;
}

// `text` with node `id`'s SETTINGS and decoded CONTENT replaced.
std::string withContent(std::string text, NodeId id, const std::string& settings,
                        const std::string& content) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto replace = [&](const std::string& name, const std::string& value) {
    const auto start = text.find(name + " \"", node) + name.size() + 2;
    text.replace(start, text.find('"', start) - start, value);
  };
  replace("SETTINGS", settings);
  replace("CONTENT", hex(content));
  return text;
}

struct LineGraph {
  Workspace workspace;
  NodeId line = kNoNode;
  LineGraph() {
    auto& graph = workspace.graph();
    const auto timer = graph.addNode<TimerNode>(100.0);
    line = graph.addNode<LineNode>(
        std::vector<LinePoint>{point(0.0, kMinusInfinity),
                               point(0.1, -6.25, LineShape::Curve, -0.375),
                               point(4.0, 1.0 / 3.0, LineShape::Hold),
                               point(4.0, 6.0, LineShape::Curve, 1.0)},
        -96.0);
    graph.connect(timer, nodeAt<TimerNode>(graph, timer).transport(), line,
                  nodeAt<LineNode>(graph, line).transport());
  }
};

} // namespace

TEST_CASE("the line node saves its floor and its points as drawn and reopens with its "
          "ports, playing the same") {
  LineGraph authored;
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.line) + " \"modular.line/1\"\n") !=
        std::string::npos);
  CHECK(field(text, authored.line, "SETTINGS").empty());
  CHECK(field(text, authored.line, "CONTENT") ==
        "-96 4\n"
        "0 -inf 0 0\n"
        "0.10000000000000001 -6.25 2 -0.375\n"
        "4 0.33333333333333331 1 0\n"
        "4 6 2 1\n");

  auto reopened = reopen(text);
  auto& graph = reopened.graph();
  const auto& before = nodeAt<LineNode>(authored.workspace.graph(), authored.line);
  const auto& after = nodeAt<LineNode>(graph, authored.line);
  CHECK(after.points() == before.points());
  CHECK(after.floor() == -96.0);
  CHECK(after.transport() == before.transport());
  CHECK(after.out() == before.out());
  CHECK(graph.connectionsOf(authored.line).size() == 1);
  CHECK(saved(reopened) == text);
}

TEST_CASE("the line codec refuses malformed content and changes nothing") {
  LineGraph authored;
  const auto text = saved(authored.workspace);
  const auto refused = [&](const std::string& settings, const std::string& content) {
    CAPTURE(settings);
    CAPTURE(content);
    Workspace current;
    const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
    std::istringstream input(withContent(text, authored.line, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, lineClientCodecs()),
                    std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  };
  // As saved it opens.
  CHECK_NOTHROW(reopen(withContent(text, authored.line, "", "-96 1\n0 1 0 0\n")));
  refused("1", "-96 1\n0 1 0 0\n");                // settings
  refused("", "");                                 // nothing
  refused("", "-96\n");                            // no count
  refused("", "-96 0\n");                          // no point
  refused("", "-96 2\n0 1 0 0\n");                 // a point missing
  refused("", "-96 99999\n0 1 0 0\n");             // a count past the content
  refused("", "-96 1\n0 1 0 0\n7\n");              // trailing
  refused("", "-96 1\n0 1 3 0\n");                 // no such shape
  refused("", "-96 1\n0 1 0 0.5\n");               // a straight segment's tension
  refused("", "-96 1\n0 1 1 1\n");                 // a held segment's tension
  refused("", "-96 1\n0 1 2 1.5\n");               // past a curve's range
  refused("", "-96 2\n1 1 0 0\n0 1 0 0\n");        // out of order
  refused("", "-96 1\n-1 1 0 0\n");                // before beat 0
  refused("", "-96 1\ninf 1 0 0\n");               // no finite beat
  refused("", "-96 1\n0 nan 0 0\n");               // no number
  refused("", "-96 1\n0 inf 0 0\n");               // plus infinity
  refused("", "-inf 1\n0 1 0 0\n");                // no finite floor
  refused("", "-96 1\n0 one 0 0\n");               // not a number
  refused("", "-96 1\n0 1 -1 0\n");                // a negative shape
}

TEST_CASE("the line node saves only through lineCodecs") {
  Workspace alone;
  alone.graph().addNode<LineNode>(std::vector<LinePoint>{point(0.0, 1.0)}, kFloor);
  std::ostringstream text;
  CHECK_THROWS_AS(saveGraph(alone, text, primitiveCodecs()), std::invalid_argument);
  std::vector<NodeCodec> withTimeline(primitiveCodecs().begin(), primitiveCodecs().end());
  withTimeline.insert(withTimeline.end(), timelineCodecs().begin(),
                      timelineCodecs().end());
  CHECK_THROWS_AS(saveGraph(alone, text, withTimeline), std::invalid_argument);
}
