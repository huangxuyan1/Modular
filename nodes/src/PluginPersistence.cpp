#include "modular/nodes/PluginPersistence.h"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iterator>
#include <limits>
#include <locale>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>
#include <vector>

#include "modular/nodes/PluginNode.h"

namespace modular::nodes {
namespace {

// What a node's settings hold, read or about to be written.
struct Record {
  PluginReference reference;
  std::uint64_t stateBytes = 0;
  std::vector<PluginParamId> inputs;
  std::vector<std::pair<PluginParamId, double>> values;
  SoundSheet sheet;
};

// A node's kind and the width of its audio ports.
struct Layout {
  PluginKind kind = PluginKind::kInstrument;
  std::uint32_t channels = 2;
};

// A reference the saved form can name: a format it knows, with a class id of that
// format's shape. It knows its formats by name, not by what this build can load, so a
// build with no format still opens a project that names one, with the plugin missing.
void checkReference(const PluginReference& reference, const std::string& context) {
  if (reference.format != "VST3")
    throw std::invalid_argument(context + ": unknown plugin format " + reference.format);
  const auto& id = reference.classId;
  if (id.size() != 32 || !std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
      }))
    throw std::invalid_argument(context + ": a VST3 class id is 32 hex digits");
}

// A param's value, 0 to 1; false for NaN.
bool isNormalized(double value) { return value >= 0 && value <= 1; }

// The ports a plugin node of this layout has with `params` param inputs: an
// instrument's notes and seven controls, or an effect's sound in, then its param
// inputs, and its sound out.
bool hasOwnPorts(std::span<const PortSpec> inputs, std::span<const PortSpec> outputs,
                 Layout layout, std::size_t params) {
  const auto value = PortType::value(subtype::Float);
  std::vector<PortType> wanted;
  if (layout.kind == PluginKind::kInstrument) {
    wanted.push_back(PortType::event(subtype::Midi));
    wanted.insert(wanted.end(), kInstrumentControlCount, value);
  } else {
    wanted.push_back(PortType::audio(layout.channels));
  }
  wanted.insert(wanted.end(), params, value);
  const auto same = [](const PortSpec& port, PortType type) { return port.type == type; };
  return inputs.size() == wanted.size() &&
         std::equal(inputs.begin(), inputs.end(), wanted.begin(), same) &&
         outputs.size() == 1 && outputs[0].type == PortType::audio(layout.channels);
}

// The layout saved ports have: an instrument's if they start with notes, an effect's if
// with sound, as wide as its sound out.
Layout layoutOf(const NodePorts& ports, std::size_t params) {
  const auto refuse = [] {
    return std::invalid_argument(
        "open: a plugin node's ports are not an instrument's or an effect's");
  };
  if (ports.inputs.empty() || ports.outputs.size() != 1) throw refuse();
  Layout layout;
  layout.channels = ports.outputs[0].type.channels;
  if (layout.channels != 1 && layout.channels != 2) throw refuse();
  if (ports.inputs[0].type.domain != Domain::Event) layout.kind = PluginKind::kEffect;
  if (!hasOwnPorts(ports.inputs, ports.outputs, layout, params)) throw refuse();
  return layout;
}

std::string settingsOf(const Record& saved) {
  std::ostringstream out;
  out.imbue(std::locale::classic());
  out << std::setprecision(std::numeric_limits<double>::max_digits10);
  const auto& r = saved.reference;
  out << "plugin " << std::quoted(r.format) << ' ' << std::quoted(r.classId) << ' '
      << std::quoted(r.bundle) << ' ' << std::quoted(r.name) << ' '
      << std::quoted(r.vendor) << ' ' << std::quoted(r.version) << '\n';
  out << "state " << saved.stateBytes << '\n';
  out << "inputs " << saved.inputs.size();
  for (const auto id : saved.inputs) out << ' ' << id;
  out << "\nvalues " << saved.values.size();
  for (const auto& [id, value] : saved.values) out << ' ' << id << ' ' << value;
  out << "\npreset " << std::quoted(saved.sheet.preset) << '\n';
  out << "moved " << saved.sheet.moved.size() << '\n';
  for (const auto& param : saved.sheet.moved)
    out << "param " << param.id << ' ' << std::quoted(param.name) << ' ' << param.value
        << ' ' << std::quoted(param.text) << '\n';
  return out.str();
}

// Reads the settings settingsOf() writes, word by word in the classic locale. Anything
// malformed, missing or trailing is the one error.
class SettingsReader {
public:
  explicit SettingsReader(const std::string& text) : size_(text.size()), input_(text) {
    input_.imbue(std::locale::classic());
  }
  static std::invalid_argument invalid() {
    return std::invalid_argument("open: invalid plugin settings");
  }
  void tag(std::string_view expected) {
    std::string word;
    if (!(input_ >> word) || word != expected) throw invalid();
  }
  template <class T>
  T number() {
    std::string text;
    T value{};
    if (!(input_ >> text)) throw invalid();
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size())
      throw invalid();
    return value;
  }
  std::size_t count() {
    const auto value = number<std::uint64_t>();
    if (value > size_) throw invalid();
    return static_cast<std::size_t>(value);
  }
  std::string quoted() {
    std::string text;
    input_ >> std::ws;
    if (input_.peek() != '"' || !(input_ >> std::quoted(text))) throw invalid();
    return text;
  }
  void end() {
    input_ >> std::ws;
    if (!input_.eof()) throw invalid();
  }

private:
  std::size_t size_;
  std::istringstream input_;
};

double valueOf(SettingsReader& input) {
  const auto value = input.number<double>();
  if (!isNormalized(value))
    throw std::invalid_argument("open: a plugin param's value is from 0 to 1");
  return value;
}

Record readSettings(const std::string& text) {
  SettingsReader input(text);
  Record saved;
  auto& r = saved.reference;
  input.tag("plugin");
  r.format = input.quoted();
  r.classId = input.quoted();
  r.bundle = input.quoted();
  r.name = input.quoted();
  r.vendor = input.quoted();
  r.version = input.quoted();
  input.tag("state");
  saved.stateBytes = input.number<std::uint64_t>();
  input.tag("inputs");
  saved.inputs.resize(input.count());
  for (auto& id : saved.inputs) id = input.number<PluginParamId>();
  input.tag("values");
  saved.values.resize(input.count());
  for (auto& [id, value] : saved.values) {
    id = input.number<PluginParamId>();
    value = valueOf(input);
  }
  input.tag("preset");
  saved.sheet.preset = input.quoted();
  input.tag("moved");
  saved.sheet.moved.resize(input.count());
  for (auto& param : saved.sheet.moved) {
    input.tag("param");
    param.id = input.number<PluginParamId>();
    param.name = input.quoted();
    param.value = valueOf(input);
    param.text = input.quoted();
  }
  input.end();
  return saved;
}

// Whether a list names one param twice.
template <class T, class Id>
bool namesTwice(const std::vector<T>& list, Id id) {
  std::vector<PluginParamId> ids;
  std::transform(list.begin(), list.end(), std::back_inserter(ids), id);
  std::sort(ids.begin(), ids.end());
  return std::adjacent_find(ids.begin(), ids.end()) != ids.end();
}

void checkRecord(const Record& saved, const NodeContent& content) {
  checkReference(saved.reference, "open");
  if (content.stored.size() != saved.stateBytes)
    throw std::invalid_argument(
        "open: a plugin's state is not the size its record gives");
  if (namesTwice(saved.inputs, [](PluginParamId id) { return id; }))
    throw std::invalid_argument("open: a plugin param has one value input at most");
  if (namesTwice(saved.values, [](const auto& value) { return value.first; }))
    throw std::invalid_argument("open: a plugin param has one value set at most");
  if (namesTwice(saved.sheet.moved,
                 [](const SoundSheet::Param& param) { return param.id; }))
    throw std::invalid_argument("open: a plugin's sound sheet names a param twice");
}

NodeContent savePlugin(const Node& n) {
  const auto& node = static_cast<const PluginNode&>(n);
  checkReference(node.reference(), "save");
  const auto inputs = node.paramInputs();
  if (!hasOwnPorts(node.inputs(), node.outputs(), {node.kind(), node.channels()},
                   inputs.size()))
    throw std::invalid_argument("save: a plugin node's ports are not its own");
  const auto state = node.state();
  Record saved{node.reference(), state.size(), inputs, {}, node.sheet()};
  // Each param set by hand, at the value the plugin holds for it now: a knob turned in
  // its own window or a state set since then moved it past what was set. A missing
  // node holds what it was given.
  for (const auto& [param, value] : node.setValues())
    saved.values.emplace_back(param, node.paramValue(param).value_or(value));
  NodeContent content{settingsOf(saved), {}};
  content.stored.reserve(state.size());
  for (const auto byte : state) content.stored.push_back(static_cast<std::byte>(byte));
  return content;
}

NodeId restorePlugin(Graph& g, NodeId id, const NodePorts& ports,
                     const NodeContent& content, const PluginResolver& resolver) {
  auto saved = readSettings(content.settings);
  checkRecord(saved, content);
  const auto layout = layoutOf(ports, saved.inputs.size());
  PluginSetup setup{std::move(saved.reference), layout.kind, layout.channels, {},
                    std::move(saved.inputs), std::move(saved.sheet)};
  setup.state.reserve(content.stored.size());
  for (const auto byte : content.stored)
    setup.state.push_back(std::to_integer<std::uint8_t>(byte));
  g.restoreNode<PluginNode>(id, ports, resolver, std::move(setup));
  auto& node = static_cast<PluginNode&>(g.node(id));
  // A value for a param the installed plugin no longer has is dropped with the param.
  for (const auto& [param, value] : saved.values)
    if (!node.loaded() || node.paramValue(param)) node.setParam(param, value);
  return id;
}

} // namespace

std::vector<NodeCodec> pluginCodecs(const PluginResolver& resolver) {
  return {NodeCodec{
      "modular.plugin/1",
      [](const Node& n) { return typeid(n) == typeid(PluginNode); },
      savePlugin,
      [&resolver](Graph& g, NodeId id, const NodePorts& ports,
                  const NodeContent& content) {
        return restorePlugin(g, id, ports, content, resolver);
      }}};
}

} // namespace modular::nodes
