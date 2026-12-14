#include "modular/FromChars.h"
#include "modular/GraphPersistence.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>

#include "modular/Supernode.h"

namespace modular {
namespace {

constexpr std::size_t kMaxFileBytes = 256 * 1024 * 1024;
// How many supernodes a file may hold one inside another. Save and Open both
// recurse once per level, so a hand-made file cannot exhaust the stack. The
// web build's default 64 KiB stack overflowed in Open at about 200 levels;
// 64 keeps a wide margin there and is far deeper than any project nests.
constexpr std::size_t kMaxNesting = 64;

void validateCodecs(std::span<const NodeCodec> codecs) {
  std::set<std::string> kinds;
  for (const auto& codec : codecs)
    if (codec.kind.empty() || !codec.matches || !codec.save || !codec.restore ||
        !kinds.insert(codec.kind).second)
      throw std::invalid_argument("persistence: invalid or duplicate node codec");
}

const NodeCodec& codecFor(const Node& node, std::span<const NodeCodec> codecs) {
  const NodeCodec* found = nullptr;
  for (const auto& codec : codecs) {
    if (!codec.matches(node)) continue;
    if (found) throw std::invalid_argument("save: ambiguous node codecs");
    found = &codec;
  }
  if (!found) throw std::invalid_argument("save: unsupported node kind; graph was not saved");
  return *found;
}

const NodeCodec& codecFor(const std::string& kind, std::span<const NodeCodec> codecs) {
  for (const auto& codec : codecs) if (codec.kind == kind) return codec;
  throw std::invalid_argument("open: unsupported node kind " + kind);
}

std::string hex(std::span<const std::byte> bytes) {
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  for (const auto byte : bytes) {
    const auto value = std::to_integer<unsigned>(byte);
    result += digits[value >> 4];
    result += digits[value & 15];
  }
  return result;
}

std::vector<std::byte> unhex(const std::string& text) {
  if (text.size() % 2) throw std::invalid_argument("open: malformed stored content");
  const auto digit = [](char c) -> unsigned {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    throw std::invalid_argument("open: malformed stored content");
  };
  std::vector<std::byte> result;
  for (std::size_t i = 0; i < text.size(); i += 2)
    result.push_back(static_cast<std::byte>((digit(text[i]) << 4) | digit(text[i + 1])));
  return result;
}

// Strict token parsing: no signed-to-unsigned wrap, unquoted text, trailing
// junk, unbounded count allocation or host-locale dependence.
class Reader {
public:
  explicit Reader(std::string text) : size_(text.size()), input_(std::move(text)) {
    input_.imbue(std::locale::classic());
  }
  void tag(const char* expected) {
    if (word() != expected)
      throw std::invalid_argument(std::string("open: expected ") + expected);
  }
  // The next token, or nothing at the end of the input.
  std::string word() {
    std::string actual;
    input_ >> actual;
    return actual;
  }
  template <class T> T number() {
    std::string text;
    T value{};
    if (!(input_ >> text)) throw std::invalid_argument("open: missing number");
    const auto parsed = modular::fromChars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
      throw std::invalid_argument("open: invalid number");
    return value;
  }
  std::uint32_t count() {
    const auto value = number<std::uint32_t>();
    if (value > size_) throw std::invalid_argument("open: count exceeds file size");
    return value;
  }
  std::string quoted() {
    std::string text;
    input_ >> std::ws;
    if (input_.peek() != '"' || !(input_ >> std::quoted(text)))
      throw std::invalid_argument("open: expected quoted text");
    return text;
  }
  void end() {
    tag("END");
    input_ >> std::ws;
    if (!input_.eof()) throw std::invalid_argument("open: trailing graph content");
  }
private:
  std::size_t size_;
  std::istringstream input_;
};

// Save writes the newest container version; Open reads every version so far.
// Versions 1 and 2 differ in PORT alone. Version 3 drops each node's POSITION,
// adds supernode and boundary records and adds the app part, the annotations,
// after the wires.
constexpr unsigned kWrittenVersion = 3;

// How a version 1 or 2 POSITION record reads as the graph editor's annotation,
// and how the editor writes one: x, then y.
std::string positionText(double x, double y) {
  if (!std::isfinite(x) || !std::isfinite(y))
    throw std::invalid_argument("open: position coordinates must be finite");
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10) << x << ' ' << y;
  return text.str();
}

// ANNOTATION depth supernode... node port "key" "value". The path of `depth`
// supernode ids leads from the top graph to the graph holding the node. Port 0
// puts the entry on the node itself.
void readAnnotations(Reader& input, Workspace& workspace) {
  input.tag("ANNOTATIONS");
  const auto count = input.count();
  for (std::uint32_t i = 0; i < count; ++i) {
    input.tag("ANNOTATION");
    GraphPath path(input.count());
    for (auto& supernode : path) supernode = input.number<NodeId>();
    const auto node = input.number<NodeId>();
    const auto port = input.number<PortId>();
    const auto key = input.quoted();
    auto value = input.quoted();
    bool present = false;
    try {
      present = workspace.annotation(path, node, port, key).has_value();
    } catch (const std::invalid_argument&) {
      throw std::invalid_argument("open: annotation names a missing node or port");
    }
    if (present) throw std::invalid_argument("open: duplicate annotation");
    // The node and port exist, so the key is all that can still be refused.
    try {
      workspace.setAnnotation(path, node, port, key, std::move(value));
    } catch (const std::invalid_argument&) {
      throw std::invalid_argument("open: annotation key needs an app prefix");
    }
  }
}

// Every entry in graph order, an inner graph's where its supernode stands, after
// the supernode's own. Writes to the caller's stream alone, which carries the
// classic locale: a second stream here would format ids by the global locale.
void writeAnnotations(std::ostream& output, const Workspace& workspace) {
  struct Entry {
    GraphPath path;
    NodeId node;
    Annotation annotation;
  };
  std::vector<Entry> entries;
  GraphPath path;
  const auto visit = [&](const auto& self, const Graph& graph) -> void {
    for (const auto node : graph.nodeIds()) {
      for (auto& entry : workspace.annotations(path, node))
        entries.push_back({path, node, std::move(entry)});
      if (const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(node))) {
        path.push_back(node);
        self(self, supernode->inner());
        path.pop_back();
      }
    }
  };
  visit(visit, workspace.graph());
  output << "ANNOTATIONS " << entries.size() << '\n';
  for (const auto& [where, node, entry] : entries) {
    output << "ANNOTATION " << where.size();
    for (const auto supernode : where) output << ' ' << supernode;
    output << ' ' << node << ' ' << entry.port << ' ' << std::quoted(entry.key) << ' '
           << std::quoted(entry.value) << '\n';
  }
}

// Version 1 stored one number per port: an audio port's channel count, or a
// value or event port's subtype. Version 2 stores the subtype, then the
// channel count, which is 0 for value and event ports.
PortSpec readPort(Reader& input, unsigned version) {
  input.tag("PORT");
  const auto id = input.number<PortId>();
  const auto domain = input.number<unsigned>();
  if (domain > static_cast<unsigned>(Domain::Event))
    throw std::invalid_argument("open: unsupported port domain");
  PortType type{static_cast<Domain>(domain)};
  if (version == 1 && type.domain == Domain::Audio) {
    type.channels = input.number<std::uint32_t>();
  } else if (version == 1) {
    type.sub = input.number<std::uint32_t>();
  } else {
    type.sub = input.number<std::uint32_t>();
    type.channels = input.number<std::uint32_t>();
  }
  return {id, type, input.quoted()};
}

std::vector<PortSpec> readPorts(Reader& input, const char* direction, unsigned version) {
  input.tag(direction);
  const auto count = input.count();
  std::vector<PortSpec> ports;
  for (std::uint32_t i = 0; i < count; ++i) ports.push_back(readPort(input, version));
  return ports;
}

void writePort(std::ostream& output, const PortSpec& port) {
  output << "PORT " << port.id << ' ' << static_cast<unsigned>(port.type.domain) << ' '
         << port.type.sub << ' ' << port.type.channels << ' ' << std::quoted(port.name)
         << '\n';
}

void writePorts(std::ostream& output, const char* direction,
                 std::span<const PortSpec> ports) {
  output << direction << ' ' << ports.size() << '\n';
  for (const auto& port : ports) writePort(output, port);
}

// One graph's records: its id history, its nodes and its wires. A supernode's
// record holds its inner graph's records the same way, closed by
// END_SUPERNODE, so serialization never flattens. A boundary node's record is
// its direction, as seen from outside, and the one port it exposes.
void writeGraph(std::ostream& text, const Graph& graph, std::span<const NodeCodec> codecs,
                std::size_t depth) {
  text << "NEXT " << graph.nextIdentity() << "\nNODES " << graph.nodeCount() << '\n';
  for (const auto id : graph.nodeIds()) {
    const auto& node = graph.node(id);
    if (const auto* supernode = dynamic_cast<const Supernode*>(&node)) {
      if (depth + 1 > kMaxNesting)
        throw std::invalid_argument("save: supernodes nested too deeply");
      text << "SUPERNODE " << id << '\n';
      writeGraph(text, supernode->inner(), codecs, depth + 1);
      text << "END_SUPERNODE\n";
    } else if (const auto* boundary = dynamic_cast<const BoundaryNode*>(&node)) {
      if (depth == 0)
        throw std::invalid_argument("save: boundary node outside a supernode");
      text << "BOUNDARY " << id << ' '
           << (boundary->direction() == BoundaryDirection::Input ? "input" : "output")
           << '\n';
      writePort(text, boundary->exposed());
    } else {
      const auto& codec = codecFor(node, codecs);
      const auto content = codec.save(node);
      text << "NODE " << id << ' ' << std::quoted(codec.kind)
           << "\nSETTINGS " << std::quoted(content.settings)
           << "\nCONTENT " << std::quoted(hex(content.stored)) << '\n';
      writePorts(text, "INPUTS", node.inputs());
      writePorts(text, "OUTPUTS", node.outputs());
    }
  }
  text << "WIRES " << graph.connections().size() << '\n';
  for (const auto& wire : graph.connections())
    text << "WIRE " << wire.srcNode << ' ' << wire.srcPort << ' '
         << wire.dstNode << ' ' << wire.dstPort << '\n';
}

// Whether a wire names a supernode port that no boundary node inside exposes
// on the given side of its face: Output for the wire's source, Input for its end.
bool unexposed(const Graph& graph, NodeId node, PortId port, BoundaryDirection side) {
  const auto ids = graph.nodeIds();
  if (std::ranges::find(ids, node) == ids.end()) return false;
  const auto* supernode = dynamic_cast<const Supernode*>(&graph.node(node));
  if (!supernode) return false;
  const auto face =
      side == BoundaryDirection::Output ? supernode->outputs() : supernode->inputs();
  return std::ranges::none_of(face,
                              [port](const PortSpec& spec) { return spec.id == port; });
}

struct OpenContext {
  std::span<const NodeCodec> codecs;
  unsigned version;
  // Versions 1 and 2 keep each node's layout in its record; Open carries it
  // into the app part once the top graph is built. They hold no supernode
  // records, so every position here belongs to a top-graph node.
  std::vector<std::pair<NodeId, std::string>> positions;
};

Graph readGraph(Reader& reader, OpenContext& context, std::size_t depth) {
  reader.tag("NEXT");
  Graph graph(reader.number<std::uint64_t>());
  reader.tag("NODES");
  const auto count = reader.count();
  // A supernode's face is its inner graph's boundary nodes. Each inner graph is
  // put in place once every node of this graph is restored, so restoring a
  // sibling never counts an inner graph's ids as this graph's.
  std::vector<std::pair<NodeId, Graph>> innerGraphs;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto record = reader.word();
    if (record == "SUPERNODE" && context.version >= 3) {
      const auto id = reader.number<NodeId>();
      if (depth + 1 > kMaxNesting)
        throw std::invalid_argument("open: supernodes nested too deeply");
      graph.restoreNode<Supernode>(id, NodePorts{});
      auto contents = readGraph(reader, context, depth + 1);
      reader.tag("END_SUPERNODE");
      innerGraphs.emplace_back(id, std::move(contents));
    } else if (record == "BOUNDARY" && context.version >= 3) {
      if (depth == 0)
        throw std::invalid_argument("open: boundary node outside a supernode");
      const auto id = reader.number<NodeId>();
      const auto side = reader.word();
      if (side != "input" && side != "output")
        throw std::invalid_argument("open: unknown boundary direction");
      const auto direction =
          side == "input" ? BoundaryDirection::Input : BoundaryDirection::Output;
      auto port = readPort(reader, context.version);
      NodePorts ports;
      auto& face = direction == BoundaryDirection::Input ? ports.outputs : ports.inputs;
      face.push_back(port);
      graph.restoreNode<BoundaryNode>(id, ports, direction, port.type, port.name);
    } else if (record == "NODE") {
      const auto id = reader.number<NodeId>();
      const auto& codec = codecFor(reader.quoted(), context.codecs);
      reader.tag("SETTINGS");
      NodeContent content{reader.quoted(), {}};
      reader.tag("CONTENT");
      content.stored = unhex(reader.quoted());
      if (context.version < 3) {
        reader.tag("POSITION");
        const auto x = reader.number<double>();
        context.positions.emplace_back(id, positionText(x, reader.number<double>()));
      }
      const NodePorts ports{readPorts(reader, "INPUTS", context.version),
                            readPorts(reader, "OUTPUTS", context.version)};
      if (codec.restore(graph, id, ports, content) != id)
        throw std::invalid_argument("open: node codec changed identity");
    } else {
      throw std::invalid_argument(context.version < 3 ? "open: expected NODE"
                                                      : "open: expected a node record");
    }
  }
  for (auto& [id, contents] : innerGraphs)
    static_cast<Supernode&>(graph.node(id)).inner() = std::move(contents);
  reader.tag("WIRES");
  const auto wires = reader.count();
  for (std::uint32_t i = 0; i < wires; ++i) {
    reader.tag("WIRE");
    const auto srcNode = reader.number<NodeId>();
    const auto srcPort = reader.number<PortId>();
    const auto dstNode = reader.number<NodeId>();
    const auto dstPort = reader.number<PortId>();
    try {
      graph.connect(srcNode, srcPort, dstNode, dstPort);
    } catch (const std::invalid_argument&) {
      if (unexposed(graph, srcNode, srcPort, BoundaryDirection::Output) ||
          unexposed(graph, dstNode, dstPort, BoundaryDirection::Input))
        throw std::invalid_argument("open: wire names a port no boundary node exposes");
      throw;
    }
  }
  return graph;
}

} // namespace

void saveGraph(const Workspace& workspace, std::ostream& output,
                std::span<const NodeCodec> codecs) {
  validateCodecs(codecs);
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10);
  text << "MODULAR_GRAPH " << kWrittenVersion << '\n';
  writeGraph(text, workspace.graph(), codecs, 0);
  writeAnnotations(text, workspace);
  text << "END\n";
  const auto encoded = text.str();
  if (encoded.size() > kMaxFileBytes)
    throw std::invalid_argument("save: graph exceeds 256 MiB format limit");
  output.write(encoded.data(), static_cast<std::streamsize>(encoded.size()));
  if (!output) throw std::invalid_argument("save: could not write graph");
}

Workspace openGraph(std::istream& input, std::span<const NodeCodec> codecs) {
  validateCodecs(codecs);
  std::string bytes;
  std::array<char, 4096> chunk{};
  while (input.read(chunk.data(), chunk.size()) || input.gcount()) {
    if (bytes.size() + input.gcount() > kMaxFileBytes)
      throw std::invalid_argument("open: graph exceeds 256 MiB format limit");
    bytes.append(chunk.data(), static_cast<std::size_t>(input.gcount()));
  }
  if (input.bad() || !input.eof()) throw std::invalid_argument("open: could not read graph");
  Reader reader(std::move(bytes));
  reader.tag("MODULAR_GRAPH");
  const auto version = reader.number<unsigned>();
  if (version < 1 || version > kWrittenVersion)
    throw std::invalid_argument("open: unsupported graph version");
  OpenContext context{codecs, version, {}};
  Workspace workspace;
  workspace.graph() = readGraph(reader, context, 0);
  for (auto& [id, position] : context.positions)
    workspace.setAnnotation(id, kGraphEditorPositionKey, std::move(position));
  if (version >= 3) readAnnotations(reader, workspace);
  reader.end();
  return workspace;
}

} // namespace modular
