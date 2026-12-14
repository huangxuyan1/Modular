#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <tuple>
#include <typeinfo>
#include <utility>
#include <vector>

#include "modular/Engine.h"
#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/TimelineNodes.h"

// The timer's and the clip's codecs, behind timelineCodecs(): what they save,
// what a reopened graph plays, and every refusal.

using namespace modular;
using namespace modular::nodes;

namespace {

// What a client that saves timelines passes: the primitives' codecs and,
// beside them, the timeline's.
std::vector<NodeCodec> timelineClientCodecs() {
  std::vector<NodeCodec> codecs(primitiveCodecs().begin(), primitiveCodecs().end());
  codecs.insert(codecs.end(), timelineCodecs().begin(), timelineCodecs().end());
  return codecs;
}

// (stream frame, status, data1, data2), in the order the events arrived.
using Arrival = std::tuple<std::uint64_t, int, int, int>;

class MidiArrivals : public Node {
public:
  explicit MidiArrivals(Graph& graph) : Node(graph) {
    in = addInput(PortType::event(subtype::Midi), "in");
  }
  void process(ProcessContext& ctx) override {
    for (const Event& e : ctx.eventsIn(in)) {
      const auto m = e.as<MidiMsg>();
      seen.push_back({ctx.blockStartFrame() + e.offset, m.status, m.data1, m.data2});
    }
  }
  PortId in;
  std::vector<Arrival> seen;
};

// Beats that only all 17 significant digits recover.
const double kThird = 1.0 / 3;
const double kTenthsSum = 0.1 + 0.2; // 0.30000000000000004
const double kTempo = 100.0 / 3;   // 33.333333333333336

// A timer at an awkward tempo, two clips on its wire and a merge of their MIDI.
// The second clip holds two of one key, overlapping, and a program change.
struct TimelineGraph {
  Workspace workspace;
  NodeId timer = kNoNode, first = kNoNode, second = kNoNode, merge = kNoNode;
  TimelineGraph() {
    auto& graph = workspace.graph();
    timer = graph.addNode<TimerNode>(kTempo);
    std::vector<ClipNode::Entry> firstEntries{
        {0.0, {0x90, 60, 100}}, {kThird, {0x90, 64, 90}},
        {1.0 + kTenthsSum, {0x80, 60, 0}}, {2.0 + kThird, {0x80, 64, 0}}};
    first = graph.addNode<ClipNode>(kThird, 4.0 + kTenthsSum, std::move(firstEntries));
    second = graph.addNode<ClipNode>(1.5, 2.0, std::vector<ClipNode::Entry>{
        {0.0, {0xc1, 9, 0}}, {0.0, {0x91, 67, 80}}, {0.25, {0x91, 67, 70}},
        {0.5 + kTenthsSum, {0x81, 67, 0}}, {1.75, {0x81, 67, 0}}});
    merge = graph.addNode<EventMergeNode>(subtype::Midi, 2);
    const auto transport = timerNode().transport();
    auto& mergeNode = static_cast<EventMergeNode&>(graph.node(merge));
    for (const auto [clip, input] : {std::pair{first, 0u}, std::pair{second, 1u}}) {
      auto& node = static_cast<ClipNode&>(graph.node(clip));
      graph.connect(timer, transport, clip, node.transport());
      graph.connect(clip, node.midi(), merge, mergeNode.in(input));
    }
  }
  TimerNode& timerNode() {
    return static_cast<TimerNode&>(workspace.graph().node(timer));
  }
};

std::vector<NodeCodec> savingCodecs() {
  auto codecs = timelineClientCodecs();
  codecs.insert(codecs.end(), eventMergeCodecs().begin(), eventMergeCodecs().end());
  return codecs;
}

std::string saved(const Workspace& workspace) {
  std::ostringstream text;
  saveGraph(workspace, text, savingCodecs());
  return text.str();
}

Workspace reopen(const std::string& text) {
  std::istringstream input(text);
  return openGraph(input, savingCodecs());
}

// Plays from beat zero, changes the tempo at frame 30011 and logs the merge's
// output to frame 250000, at 48 kHz: every note of both clips.
std::vector<Arrival> render(Workspace& workspace, const TimelineGraph& ids,
                            std::uint32_t block) {
  auto& graph = workspace.graph();
  const auto logId = graph.addNode<MidiArrivals>();
  auto& log = static_cast<MidiArrivals&>(graph.node(logId));
  graph.connect(ids.merge, static_cast<EventMergeNode&>(graph.node(ids.merge)).out(),
                logId, log.in);
  auto& timer = static_cast<TimerNode&>(graph.node(ids.timer));
  Engine engine(graph, 48000, block);
  const auto runTo = [&](std::uint64_t end) {
    while (engine.streamTime() < end)
      engine.process(static_cast<std::uint32_t>(
          std::min<std::uint64_t>(block, end - engine.streamTime())));
  };
  timer.play();
  runTo(30011);
  timer.setTempo(timer.tempo() * 1.5);
  runTo(250000);
  return log.seen;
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

// The SETTINGS and decoded CONTENT saved for node `id`.
std::pair<std::string, std::string> contentOf(const std::string& text, NodeId id) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto settings = text.find("SETTINGS \"", node) + 10;
  const auto content = text.find("CONTENT \"", node) + 9;
  return {text.substr(settings, text.find('"', settings) - settings),
          unhex(text.substr(content, text.find('"', content) - content))};
}

// `text` with node `id`'s SETTINGS and CONTENT replaced.
std::string withContent(std::string text, NodeId id, const std::string& settings,
                        const std::string& content) {
  const auto node = text.find("NODE " + std::to_string(id) + " ");
  REQUIRE(node != std::string::npos);
  const auto replace = [&](const std::string& field, const std::string& value) {
    const auto start = text.find(field + " \"", node) + field.size() + 2;
    text.replace(start, text.find('"', start) - start, value);
  };
  replace("SETTINGS", settings);
  replace("CONTENT", hex(content));
  return text;
}

} // namespace

TEST_CASE("the timer saves its tempo and not its position, with all 17 digits") {
  TimelineGraph authored;
  authored.timerNode().setPosition(7.25);
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.timer) +
                  " \"modular.timer/1\"\nSETTINGS \"33.333333333333336\"\n"
                  "CONTENT \"\"\n") !=
        std::string::npos);
  auto reopened = reopen(text);
  auto& timer = static_cast<TimerNode&>(reopened.graph().node(authored.timer));
  REQUIRE(typeid(timer) == typeid(TimerNode));
  CHECK(timer.tempo() == kTempo);
  CHECK(timer.position() == 0);
  CHECK_FALSE(timer.playing());
  CHECK(timer.transport() == authored.timerNode().transport());
}

TEST_CASE("the clip saves its start, its length, its offset and its notes, and they "
          "reopen exactly") {
  TimelineGraph authored;
  static_cast<ClipNode&>(authored.workspace.graph().node(authored.second))
      .setWindow(1.5, 1.25, kThird);
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.first) + " \"modular.clip/2\"\n") !=
        std::string::npos);
  CHECK(contentOf(text, authored.second).second.starts_with(
      "1.5 1.25 0.33333333333333331 5\n"));
  const auto [settings, content] = contentOf(text, authored.first);
  CHECK(settings.empty());
  CHECK(content == "0.33333333333333331 4.2999999999999998 0 4\n"
                   "0 144 60 100\n"
                   "0.33333333333333331 144 64 90\n"
                   "1.3 128 60 0\n"
                   "2.3333333333333335 128 64 0\n");
  auto reopened = reopen(text);
  for (const auto id : {authored.first, authored.second}) {
    CAPTURE(id);
    const auto& before =
        static_cast<const ClipNode&>(authored.workspace.graph().node(id));
    const auto& after = static_cast<const ClipNode&>(reopened.graph().node(id));
    REQUIRE(typeid(after) == typeid(ClipNode));
    CHECK(after.start() == before.start());
    CHECK(after.length() == before.length());
    CHECK(after.offset() == before.offset());
    REQUIRE(after.entries().size() == before.entries().size());
    for (std::size_t i = 0; i < after.entries().size(); ++i) {
      CAPTURE(i);
      CHECK(after.entries()[i].beat == before.entries()[i].beat);
      CHECK(after.entries()[i].message.status == before.entries()[i].message.status);
      CHECK(after.entries()[i].message.data1 == before.entries()[i].message.data1);
      CHECK(after.entries()[i].message.data2 == before.entries()[i].message.data2);
    }
    CHECK(after.transport() == before.transport());
    CHECK(after.midi() == before.midi());
  }
  // An empty clip is a valid clip.
  Workspace empty;
  const auto id =
      empty.graph().addNode<ClipNode>(0.0, 0.0, std::vector<ClipNode::Entry>{});
  const auto emptyText = saved(empty);
  CHECK(contentOf(emptyText, id).second == "0 0 0 0\n");
  auto reopenedEmpty = reopen(emptyText);
  CHECK(static_cast<const ClipNode&>(reopenedEmpty.graph().node(id)).entries().empty());
}

TEST_CASE("a reopened timer and clips render the originals' events at any block size") {
  const auto text = saved(TimelineGraph{}.workspace);
  for (const std::uint32_t block : {17u, 64u, 509u}) {
    CAPTURE(block);
    TimelineGraph original;
    const auto expected = render(original.workspace, original, block);
    REQUIRE(expected.size() == 9);
    auto reopened = reopen(text);
    CHECK(render(reopened, original, block) == expected);
  }
}

TEST_CASE("saving a timeline during a run writes the same bytes as saving idle") {
  TimelineGraph authored;
  const auto idle = saved(authored.workspace);
  auto& graph = authored.workspace.graph();
  Engine engine(graph, 48000, 127);
  authored.timerNode().play();
  for (int i = 0; i < 400; ++i) engine.process(127); // notes held, the position moved
  CHECK(authored.timerNode().position() > 0.5);
  CHECK(saved(authored.workspace) == idle);
}

TEST_CASE("the primitive codecs alone refuse a graph holding a timer or a clip") {
  Workspace timerOnly;
  timerOnly.graph().addNode<TimerNode>();
  Workspace clipOnly;
  clipOnly.graph().addNode<ClipNode>(0.0, 1.0, std::vector<ClipNode::Entry>{});
  for (auto* authored : {&timerOnly, &clipOnly}) {
    const auto text = saved(*authored);
    const auto kind = authored == &timerOnly ? "modular.timer/1" : "modular.clip/2";
    Workspace current;
    const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
    std::istringstream input(text);
    CHECK_THROWS_WITH_AS(current = openGraph(input, primitiveCodecs()),
                         (std::string("open: unsupported node kind ") + kind).c_str(),
                         std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    std::ostringstream unsaved;
    CHECK_THROWS_WITH_AS(saveGraph(*authored, unsaved, primitiveCodecs()),
                         "save: unsupported node kind; graph was not saved",
                         std::invalid_argument);
    CHECK(unsaved.str().empty());
  }
}

TEST_CASE("malformed saved timer content fails open and keeps the current graph") {
  TimelineGraph authored;
  const auto text = saved(authored.workspace);
  {
    std::istringstream input(withContent(text, authored.timer, "120", ""));
    const auto reopened = openGraph(input, savingCodecs());
    const auto& timer =
        static_cast<const TimerNode&>(reopened.graph().node(authored.timer));
    CHECK(timer.tempo() == 120);
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       {"", ""}, {"x", ""}, {"120 junk", ""}, {" 120", ""}, {"120 ", ""}, {"+120", ""},
       {"0", ""}, {"-120", ""}, {"nan", ""}, {"inf", ""}, {"1e999", ""}, {"120", "0"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(withContent(text, authored.timer, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
}

// --- the timer's time signatures (modular.timer/2) ----------------------------

TEST_CASE("a timer with time signatures saves version 2 holding them, and they reopen "
          "exactly; one in 4/4 alone still saves version 1") {
  TimelineGraph authored;
  const std::vector<TimeSignature> list{
      {0.0, 7, 8}, {10.5, 3, 4}, {37.125, 64, 32}, {200.0, 1, 1}};
  authored.timerNode().setSignatures(list);
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.timer) + " \"modular.timer/2\"\n") !=
        std::string::npos);
  const auto [settings, content] = contentOf(text, authored.timer);
  CHECK(settings == "33.333333333333336");
  CHECK(content == "4\n0 7 8\n10.5 3 4\n37.125 64 32\n200 1 1\n");
  auto reopened = reopen(text);
  const auto& timer =
      static_cast<const TimerNode&>(reopened.graph().node(authored.timer));
  REQUIRE(typeid(timer) == typeid(TimerNode));
  CHECK(timer.tempo() == kTempo);
  CHECK(timer.signatures() == list);
  CHECK(saved(reopened) == text);

  // Changed back to 4/4 alone, it saves the bytes it saved before it had any.
  const auto before = saved(TimelineGraph{}.workspace);
  authored.timerNode().setSignatures({{0.0, 4, 4}});
  CHECK(saved(authored.workspace) == before);
  // A first signature other than 4/4 is a list to save.
  authored.timerNode().setSignatures({{0.0, 3, 4}});
  CHECK(contentOf(saved(authored.workspace), authored.timer).second == "1\n0 3 4\n");
}

TEST_CASE("a timer saved as version 1 opens in 4/4") {
  TimelineGraph authored;
  const auto text = saved(authored.workspace);
  REQUIRE(text.find("\"modular.timer/1\"") != std::string::npos);
  const auto reopened = reopen(text);
  const auto& timer =
      static_cast<const TimerNode&>(reopened.graph().node(authored.timer));
  CHECK(timer.tempo() == kTempo);
  CHECK(timer.signatures() == std::vector<TimeSignature>{{0.0, 4, 4}});
}

TEST_CASE("malformed saved time signatures fail open and keep the current graph") {
  TimelineGraph authored;
  authored.timerNode().setSignatures({{0.0, 4, 4}, {8.0, 3, 4}});
  const auto text = saved(authored.workspace);
  REQUIRE(text.find("\"modular.timer/2\"") != std::string::npos);
  {
    std::istringstream input(withContent(text, authored.timer, "90", "1\n0 6 8\n"));
    const auto reopened = openGraph(input, savingCodecs());
    const auto& timer =
        static_cast<const TimerNode&>(reopened.graph().node(authored.timer));
    CHECK(timer.tempo() == 90);
    CHECK(timer.signatures() == std::vector<TimeSignature>{{0.0, 6, 8}});
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       // The tempo, as version 1 refuses it.
       {"", "1\n0 4 4\n"}, {"x", "1\n0 4 4\n"}, {"0", "1\n0 4 4\n"},
       {"-120", "1\n0 4 4\n"}, {"nan", "1\n0 4 4\n"}, {"120 ", "1\n0 4 4\n"},
       // The count, and counts the changes do not fill.
       {"120", ""}, {"120", "x"}, {"120", "-1"}, {"120", "0"},
       {"120", "99999999999\n0 4 4\n"}, {"120", "2\n0 4 4\n"},
       {"120", "1\n0 4 4\n8 3 4\n"}, {"120", "1\n0 4\n"},
       // Malformed numbers.
       {"120", "1\nx 4 4\n"}, {"120", "1\n0 x 4\n"}, {"120", "1\n0 4 x\n"},
       {"120", "1\n0 4.5 4\n"}, {"120", "1\n0 -4 4\n"}, {"120", "1\n0 4 1e1\n"},
       // A list the timer refuses: the first not at beat 0, the limits, the order,
       // the 32nd notes.
       {"120", "1\n4 4 4\n"}, {"120", "1\n0 0 4\n"}, {"120", "1\n0 65 4\n"},
       {"120", "1\n0 4 3\n"}, {"120", "1\n0 4 64\n"}, {"120", "1\n0 4 0\n"},
       {"120", "2\n0 4 4\n0 3 4\n"}, {"120", "3\n0 4 4\n8 3 4\n6 3 4\n"},
       {"120", "2\n0 4 4\n-8 3 4\n"}, {"120", "2\n0 4 4\nnan 3 4\n"},
       {"120", "2\n0 4 4\ninf 3 4\n"}, {"120", "2\n0 4 4\n8.01 3 4\n"},
       {"120", "2\n0 4 4\n1e300 3 4\n"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(withContent(text, authored.timer, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
}

TEST_CASE("malformed saved clip content fails open and keeps the current graph") {
  TimelineGraph authored;
  const auto text = saved(authored.workspace);
  {
    std::istringstream input(
        withContent(text, authored.first, "", "0 1 0.25 1\n0.5 144 60 100\n"));
    CHECK_NOTHROW(openGraph(input, savingCodecs()));
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       // Settings, and missing or malformed start, length, offset and count.
       {"x", "0 1 0 0"}, {"", ""}, {"", "0"}, {"", "0 1"}, {"", "x 1 0 0"},
       {"", "0 x 0 0"}, {"", "-1 1 0 0"}, {"", "nan 1 0 0"}, {"", "inf 1 0 0"},
       {"", "0 -1 0 0"}, {"", "0 inf 0 0"},
       {"", "0 1 0 -1"}, {"", "0 1 0 x"}, {"", "0 1 0 99999999999"},
       {"", "0 1 0 18446744073709551616"},
       {"", "0 1 0"}, {"", "0 1 x 0"}, {"", "0 1 -0.5 0"}, {"", "0 1 nan 0"},
       {"", "0 1 inf 0"},
       // Counts that the entries do not fill.
       {"", "0 1 0 1"}, {"", "0 1 0 2 0 144 60 100"}, {"", "0 1 0 1 0 144 60"},
       // Malformed beats and numbers.
       {"", "0 1 0 1 x 144 60 100"}, {"", "0 1 0 1 -0.5 144 60 100"},
       {"", "0 1 0 1 nan 144 60 100"}, {"", "0 1 0 1 inf 144 60 100"},
       {"", "0 1 0 1 0 x 60 100"}, {"", "0 1 0 1 0 144 60 1e2"},
       // Messages that are not MIDI channel messages.
       {"", "0 1 0 1 0 256 60 100"}, {"", "0 1 0 1 0 240 60 100"},
       {"", "0 1 0 1 0 127 60 100"}, {"", "0 1 0 1 0 144 128 100"},
       {"", "0 1 0 1 0 144 60 128"}, {"", "0 1 0 1 0 192 9 1"},
       // Unordered beats, and trailing content.
       {"", "0 1 0 2 0.5 144 60 100 0.25 128 60 0"},
       {"", "0 1 0 0 junk"}, {"", "0 1 0 1 0 144 60 100 0"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(withContent(text, authored.first, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
}

TEST_CASE("a clip saved before the offset existed opens with none and plays the same") {
  TimelineGraph authored;
  const auto text = saved(authored.workspace);
  // What version 1 of the clip's kind saved: no offset.
  auto old = text;
  for (const auto id : {authored.first, authored.second}) {
    const auto kind = "NODE " + std::to_string(id) + " \"modular.clip/";
    const auto at = old.find(kind + "2\"");
    REQUIRE(at != std::string::npos);
    old.replace(at + kind.size(), 1, "1");
    auto content = contentOf(old, id).second;
    const auto offset = content.find(" 0 ");
    REQUIRE(offset != std::string::npos);
    content.erase(offset, 2);
    old = withContent(old, id, "", content);
  }
  CHECK(old.find("modular.clip/2") == std::string::npos);
  CHECK(contentOf(old, authored.first).second.starts_with(
      "0.33333333333333331 4.2999999999999998 4\n"));
  auto reopened = reopen(old);
  for (const auto id : {authored.first, authored.second}) {
    const auto& clip = static_cast<const ClipNode&>(reopened.graph().node(id));
    CHECK(clip.offset() == 0);
  }
  // It saves as version 2, as the original did.
  CHECK(saved(reopened) == text);
  for (const std::uint32_t block : {17u, 64u, 509u}) {
    CAPTURE(block);
    auto original = reopen(text);
    auto older = reopen(old);
    CHECK(render(older, authored, block) == render(original, authored, block));
  }
  // Version 1 refuses what it always refused.
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& content : {"0 1 1", "0 1 0 0", "0 -1 0"}) {
    CAPTURE(content);
    std::istringstream input(withContent(old, authored.first, "", content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  }
}

TEST_CASE("a saved timeline port of another type fails open and keeps the graph") {
  TimelineGraph authored;
  const auto text = saved(authored.workspace);
  const auto transport = std::to_string(authored.timerNode().transport());
  // The timer's transport output saved as a trigger output instead.
  const auto port = "PORT " + transport + " 2 5 ";
  const auto at = text.find(port);
  REQUIRE(at != std::string::npos);
  auto changed = text;
  changed.replace(at, port.size(), "PORT " + transport + " 2 1 ");
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  std::istringstream input(changed);
  CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
  CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
}

namespace {
// A derived node may own more than its base's codec would save.
class DerivedTimerNode : public TimerNode {
public:
  using TimerNode::TimerNode;
};
class DerivedClipNode : public ClipNode {
public:
  using ClipNode::ClipNode;
};
} // namespace

TEST_CASE("the timeline codecs save only an exact timer or clip with its own ports") {
  const auto codecs = timelineClientCodecs();
  std::ostringstream output;
  Workspace derivedTimer;
  derivedTimer.graph().addNode<DerivedTimerNode>(120.0);
  CHECK_THROWS_WITH_AS(saveGraph(derivedTimer, output, codecs),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  Workspace derivedClip;
  derivedClip.graph().addNode<DerivedClipNode>(0.0, 1.0, std::vector<ClipNode::Entry>{});
  CHECK_THROWS_WITH_AS(saveGraph(derivedClip, output, codecs),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  Workspace mute;
  const auto id =
      mute.graph().addNode<ClipNode>(0.0, 1.0, std::vector<ClipNode::Entry>{});
  mute.graph().removePort(id, static_cast<ClipNode&>(mute.graph().node(id)).midi());
  CHECK_THROWS_WITH_AS(saveGraph(mute, output, codecs),
                       "save: unsupported primitive port configuration",
                       std::invalid_argument);
  CHECK(output.str().empty());
}

// --- the loop node ----------------------------------------------------------

namespace {

// A timer, a loop node with a range only 17 digits recover, and a clip behind
// it.
struct LoopGraph {
  Workspace workspace;
  NodeId timer = kNoNode, loop = kNoNode, clip = kNoNode;
  LoopGraph() {
    auto& graph = workspace.graph();
    timer = graph.addNode<TimerNode>(kTempo);
    loop = graph.addNode<LoopNode>(kThird, 2.0 + kThird, true);
    clip = graph.addNode<ClipNode>(0.0, 2.0, std::vector<ClipNode::Entry>{
        {0.5, {0x90, 60, 100}}, {1.0, {0x80, 60, 0}}, {1.25, {0x90, 62, 100}}});
    graph.connect(timer, static_cast<TimerNode&>(graph.node(timer)).transport(), loop,
                  loopNode().transportIn());
    graph.connect(loop, loopNode().transportOut(), clip,
                  static_cast<ClipNode&>(graph.node(clip)).transport());
  }
  LoopNode& loopNode() { return static_cast<LoopNode&>(workspace.graph().node(loop)); }
};

// Plays from beat zero for several passes and logs the clip's output.
std::vector<Arrival> renderLoop(Workspace& workspace, const LoopGraph& ids,
                                std::uint32_t block) {
  auto& graph = workspace.graph();
  const auto logId = graph.addNode<MidiArrivals>();
  auto& log = static_cast<MidiArrivals&>(graph.node(logId));
  graph.connect(ids.clip, static_cast<ClipNode&>(graph.node(ids.clip)).midi(), logId,
                log.in);
  static_cast<TimerNode&>(graph.node(ids.timer)).play();
  Engine engine(graph, 48000, block);
  while (engine.streamTime() < 600000)
    engine.process(static_cast<std::uint32_t>(
        std::min<std::uint64_t>(block, 600000 - engine.streamTime())));
  return log.seen;
}

} // namespace

TEST_CASE("the loop node saves its range and its switch, and they reopen exactly") {
  LoopGraph authored;
  const auto text = saved(authored.workspace);
  CHECK(contentOf(text, authored.loop) ==
        std::pair<std::string, std::string>{
            "", "0.33333333333333331 2.3333333333333335 1\n"});
  auto reopened = reopen(text);
  const auto& loop = static_cast<const LoopNode&>(reopened.graph().node(authored.loop));
  REQUIRE(typeid(loop) == typeid(LoopNode));
  CHECK(loop.start() == kThird);
  CHECK(loop.end() == 2.0 + kThird);
  CHECK(loop.on());
  CHECK(loop.transportIn() == authored.loopNode().transportIn());
  CHECK(loop.transportOut() == authored.loopNode().transportOut());

  authored.loopNode().setOn(false);
  authored.loopNode().setRange(0.0, 4.0);
  CHECK(contentOf(saved(authored.workspace), authored.loop).second == "0 4 0\n");
}

TEST_CASE("a reopened loop plays what the original plays, at any block size") {
  LoopGraph authored;
  const auto text = saved(authored.workspace);
  const auto original = renderLoop(authored.workspace, authored, 331);
  REQUIRE(original.size() > 6); // several passes
  for (const std::uint32_t block : {1u, 64u, 331u, 4096u}) {
    CAPTURE(block);
    auto reopened = reopen(text);
    CHECK(renderLoop(reopened, authored, block) == original);
  }
}

TEST_CASE("malformed saved loop content fails open and keeps the current graph") {
  LoopGraph authored;
  const auto text = saved(authored.workspace);
  {
    std::istringstream input(withContent(text, authored.loop, "", "2 6 0\n"));
    const auto reopened = openGraph(input, savingCodecs());
    const auto& loop = static_cast<const LoopNode&>(reopened.graph().node(authored.loop));
    CHECK(loop.start() == 2.0);
    CHECK(loop.end() == 6.0);
    CHECK_FALSE(loop.on());
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       {"x", "0 4 1"}, {"", ""}, {"", "0"}, {"", "0 4"}, {"", "x 4 1"}, {"", "0 x 1"},
       {"", "0 4 x"}, {"", "0 4 2"}, {"", "0 4 -1"}, {"", "-1 4 1"}, {"", "nan 4 1"},
       {"", "0 inf 1"}, {"", "4 4 1"}, {"", "4 2 1"}, {"", "0 0.0625 1 0"},
       {"", "0 0.06 1"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(withContent(text, authored.loop, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
  }
}

namespace {
class DerivedLoopNode : public LoopNode {
public:
  using LoopNode::LoopNode;
};
} // namespace

TEST_CASE("the loop codec saves only an exact loop node with its own ports") {
  const auto codecs = timelineClientCodecs();
  std::ostringstream output;
  Workspace derived;
  derived.graph().addNode<DerivedLoopNode>(0.0, 4.0);
  CHECK_THROWS_WITH_AS(saveGraph(derived, output, codecs),
                       "save: unsupported node kind; graph was not saved",
                       std::invalid_argument);
  Workspace deaf;
  const auto id = deaf.graph().addNode<LoopNode>(0.0, 4.0);
  auto& deafNode = static_cast<LoopNode&>(deaf.graph().node(id));
  deaf.graph().removePort(id, deafNode.transportIn());
  CHECK_THROWS_WITH_AS(saveGraph(deaf, output, codecs),
                       "save: unsupported primitive port configuration",
                       std::invalid_argument);
  Workspace bare; // the primitive codecs alone do not know it
  bare.graph().addNode<LoopNode>(0.0, 4.0);
  CHECK_THROWS_AS(saveGraph(bare, output, primitiveCodecs()), std::invalid_argument);
  CHECK(output.str().empty());
}

// --- the loop node's tempo line (modular.loop/2) ---------------------------------

namespace {

// A tempo line whose beats and tempos only 17 digits recover, with each shape.
const std::vector<LinePoint> kTempoLine{{0.0, kTempo, LineShape::Straight, 0.0},
                                        {kThird, 90.0, LineShape::Curve, -0.25},
                                        {2.0 + kTenthsSum, 140.0, LineShape::Hold, 0.0}};

} // namespace

TEST_CASE("a loop node with a tempo line saves version 2 holding it and its switch, "
          "and they reopen exactly; one with neither still saves version 1") {
  const auto before = saved(LoopGraph{}.workspace);
  LoopGraph authored;
  authored.loopNode().setTempoLine(kTempoLine);
  authored.loopNode().setTempoLineOn(false);
  const auto text = saved(authored.workspace);
  CHECK(text.find("NODE " + std::to_string(authored.loop) + " \"modular.loop/2\"\n") !=
        std::string::npos);
  CHECK(contentOf(text, authored.loop) ==
        std::pair<std::string, std::string>{
            "", "0.33333333333333331 2.3333333333333335 1\n"
                "0 3\n"
                "0 33.333333333333336 0 0\n"
                "0.33333333333333331 90 2 -0.25\n"
                "2.2999999999999998 140 1 0\n"});
  auto reopened = reopen(text);
  const auto& loop = static_cast<const LoopNode&>(reopened.graph().node(authored.loop));
  REQUIRE(typeid(loop) == typeid(LoopNode));
  CHECK(loop.start() == kThird);
  CHECK(loop.end() == 2.0 + kThird);
  CHECK(loop.on());
  CHECK(loop.tempoLine() == kTempoLine);
  CHECK_FALSE(loop.tempoLineOn());
  CHECK(saved(reopened) == text);

  // Switched on, and a switch off with no line, are each saved as they are.
  authored.loopNode().setTempoLineOn(true);
  CHECK(contentOf(saved(authored.workspace), authored.loop).second.starts_with(
      "0.33333333333333331 2.3333333333333335 1\n1 3\n"));
  authored.loopNode().setTempoLine({});
  authored.loopNode().setTempoLineOn(false);
  const auto off = saved(authored.workspace);
  CHECK(off.find("\"modular.loop/2\"") != std::string::npos);
  CHECK(contentOf(off, authored.loop).second ==
        "0.33333333333333331 2.3333333333333335 1\n0 0\n");
  CHECK_FALSE(static_cast<const LoopNode&>(reopen(off).graph().node(authored.loop))
                  .tempoLineOn());
  // With no line and the switch on, the bytes it saved before it had either.
  authored.loopNode().setTempoLineOn(true);
  CHECK(saved(authored.workspace) == before);
}

TEST_CASE("a loop node saved as version 1 opens with no tempo line, switched on") {
  LoopGraph authored;
  const auto text = saved(authored.workspace);
  REQUIRE(text.find("\"modular.loop/1\"") != std::string::npos);
  const auto reopened = reopen(text);
  const auto& loop = static_cast<const LoopNode&>(reopened.graph().node(authored.loop));
  CHECK(loop.tempoLine().empty());
  CHECK(loop.tempoLineOn());
  CHECK_FALSE(loop.playsTempoLine());
}

TEST_CASE("a reopened tempo line plays what the original plays, at any block size") {
  LoopGraph authored;
  authored.loopNode().setTempoLine(kTempoLine);
  const auto text = saved(authored.workspace);
  const auto original = renderLoop(authored.workspace, authored, 331);
  REQUIRE(original.size() > 6);
  LoopGraph plain;
  CHECK(renderLoop(plain.workspace, plain, 331) != original); // the line is heard
  for (const std::uint32_t block : {1u, 64u, 331u, 4096u}) {
    CAPTURE(block);
    auto reopened = reopen(text);
    CHECK(renderLoop(reopened, authored, block) == original);
  }
}

TEST_CASE("malformed saved tempo lines fail open and keep the current graph") {
  LoopGraph authored;
  authored.loopNode().setTempoLine(kTempoLine);
  const auto text = saved(authored.workspace);
  REQUIRE(text.find("\"modular.loop/2\"") != std::string::npos);
  {
    std::istringstream input(
        withContent(text, authored.loop, "", "2 6 0\n0 1\n4 60 1 0\n"));
    const auto reopened = openGraph(input, savingCodecs());
    const auto& loop = static_cast<const LoopNode&>(reopened.graph().node(authored.loop));
    CHECK(loop.start() == 2.0);
    CHECK(loop.tempoLine() == std::vector<LinePoint>{{4.0, 60.0, LineShape::Hold, 0.0}});
    CHECK_FALSE(loop.tempoLineOn());
  }
  Workspace current;
  const auto id = current.graph().addNode<ConstFloatNode>(0.625f);
  for (const auto& [settings, content] : std::vector<std::pair<std::string, std::string>>{
       // The range and the loop's switch, as version 1 refuses them.
       {"x", "0 4 1\n1 1\n0 120 0 0\n"}, {"", "0 4 2\n1 1\n0 120 0 0\n"},
       {"", "4 2 1\n1 1\n0 120 0 0\n"}, {"", "0 4 1"},
       // The line's switch and count, and counts the points do not fill.
       {"", "0 4 1\n2 1\n0 120 0 0\n"}, {"", "0 4 1\nx 1\n0 120 0 0\n"},
       {"", "0 4 1\n1\n"}, {"", "0 4 1\n1 x\n"}, {"", "0 4 1\n1 -1\n"},
       {"", "0 4 1\n1 99999999999\n0 120 0 0\n"}, {"", "0 4 1\n1 2\n0 120 0 0\n"},
       {"", "0 4 1\n1 1\n0 120 0 0\n4 90 0 0\n"}, {"", "0 4 1\n1 1\n0 120 0\n"},
       // Malformed numbers and shapes.
       {"", "0 4 1\n1 1\nx 120 0 0\n"}, {"", "0 4 1\n1 1\n0 x 0 0\n"},
       {"", "0 4 1\n1 1\n0 120 x 0\n"}, {"", "0 4 1\n1 1\n0 120 0 x\n"},
       {"", "0 4 1\n1 1\n0 120 3 0\n"}, {"", "0 4 1\n1 1\n0 120 -1 0\n"},
       {"", "0 4 1\n1 1\n0 120 0.5 0\n"},
       // A line the loop node refuses: no tempo, the order, the beats, a tension.
       {"", "0 4 1\n1 1\n0 0 0 0\n"}, {"", "0 4 1\n1 1\n0 -120 0 0\n"},
       {"", "0 4 1\n1 1\n0 inf 0 0\n"}, {"", "0 4 1\n1 1\n0 -inf 0 0\n"},
       {"", "0 4 1\n1 1\n0 nan 0 0\n"}, {"", "0 4 1\n1 2\n4 120 0 0\n2 90 0 0\n"},
       {"", "0 4 1\n1 1\n-1 120 0 0\n"}, {"", "0 4 1\n1 1\nnan 120 0 0\n"},
       {"", "0 4 1\n1 1\n0 120 2 1.5\n"}, {"", "0 4 1\n1 1\n0 120 0 0.5\n"}}) {
    CAPTURE(settings);
    CAPTURE(content);
    std::istringstream input(withContent(text, authored.loop, settings, content));
    CHECK_THROWS_AS(current = openGraph(input, savingCodecs()), std::invalid_argument);
    CHECK(current.graph().nodeIds() == std::vector<NodeId>{id});
    CHECK(static_cast<ConstFloatNode&>(current.graph().node(id)).constant() == 0.625f);
  }
}
