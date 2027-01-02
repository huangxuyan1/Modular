#include "modular/nodes/PrimitivePersistence.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <limits>
#include <locale>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <typeinfo>
#include <vector>

#include "modular/nodes/BasicNodes.h"
#include "modular/nodes/ControllerNode.h"
#include "modular/nodes/LineNode.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/MainOutputNode.h"
#include "modular/nodes/MidiFileNode.h"
#include "modular/nodes/MixerNodes.h"
#include "modular/nodes/ModulatorNodes.h"
#include "modular/nodes/ManualTriggerNode.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"
#include "modular/nodes/ValueNodes.h"
#include "modular/nodes/WavRecorderNode.h"
#ifdef _WIN32
#include "modular/nodes/AudioOutputNode.h"
#endif

namespace modular::nodes {
namespace {

// Node-owned text inside the container's opaque bytes. Decimal timestamps use
// max_digits10 (17) for the authored double, never prepared sample frames.
class ContentReader {
public:
  explicit ContentReader(const NodeContent& content) : size_(content.stored.size()) {
    input_.imbue(std::locale::classic());
    std::string text;
    text.reserve(size_);
    for (const auto byte : content.stored) text += std::to_integer<char>(byte);
    input_.str(std::move(text));
  }
  template <class T> T number() {
    std::string text;
    T value{};
    if (!(input_ >> text))
      throw std::invalid_argument("open: missing stored node content");
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size())
      throw std::invalid_argument("open: invalid stored node number");
    return value;
  }
  std::size_t count() {
    const auto count = number<std::size_t>();
    if (count > size_) throw std::invalid_argument("open: stored count exceeds content");
    return count;
  }
  MidiMsg message() {
    const auto status = number<std::uint8_t>();
    const auto data1 = number<std::uint8_t>();
    const auto data2 = number<std::uint8_t>();
    return {status, data1, data2};
  }
  void end() {
    input_ >> std::ws;
    if (!input_.eof()) throw std::invalid_argument("open: trailing stored node content");
  }
private:
  std::size_t size_;
  std::istringstream input_;
};

// A double as a line is written, at the stream's precision, or "-inf".
void writeLineNumber(std::ostream& text, double value) {
  if (std::isinf(value) && value < 0) text << "-inf";
  else text << value;
}

// A line's points (Line.h) as the line node's and the loop node's codecs write
// them: "beat value shape tension" per point, the shape 0 straight, 1 hold or 2
// curve, at the stream's precision.
void writeLinePoints(std::ostream& text, std::span<const LinePoint> points) {
  for (const auto& point : points) {
    text << point.beat << ' ';
    writeLineNumber(text, point.value);
    text << ' ' << static_cast<unsigned>(point.shape) << ' ' << point.tension << '\n';
  }
}

// `count` points as writeLinePoints writes them. The shape is checked here;
// whoever takes the points checks the rest.
std::vector<LinePoint> readLinePoints(ContentReader& input, std::size_t count) {
  std::vector<LinePoint> points;
  for (std::size_t i = 0; i < count; ++i) {
    LinePoint point;
    point.beat = input.number<double>();
    point.value = input.number<double>();
    const auto shape = input.number<unsigned>();
    if (shape > 2) throw std::invalid_argument("open: a line point's shape is 0 to 2");
    point.shape = static_cast<LineShape>(shape);
    point.tension = input.number<double>();
    points.push_back(point);
  }
  return points;
}

NodeContent storedText(std::string settings, const std::string& text) {
  NodeContent content{std::move(settings), {}};
  content.stored.reserve(text.size());
  for (const auto c : text) content.stored.push_back(static_cast<std::byte>(c));
  return content;
}

void writeMessage(std::ostream& text, MidiMsg message) {
  text << ' ' << unsigned(message.status) << ' ' << unsigned(message.data1)
       << ' ' << unsigned(message.data2) << '\n';
}

void requireEmpty(const NodeContent& content) {
  if (!content.settings.empty() || !content.stored.empty())
    throw std::invalid_argument("open: unexpected node content");
}

void validateBlock(std::span<const MidiBlockNode::Entry> entries) {
  std::uint64_t previous = 0;
  for (const auto& entry : entries) {
    if (entry.offsetFrames < previous || !entry.msg.isValidChannelMessage())
      throw std::invalid_argument("midi block: invalid stored order or channel message");
    previous = entry.offsetFrames;
  }
}

template <class T>
T setting(const NodeContent& content) {
  T value{};
  const auto& text = content.settings;
  const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
  if (!content.stored.empty() || result.ec != std::errc{} ||
      result.ptr != text.data() + text.size())
    throw std::invalid_argument("open: invalid primitive authored content");
  return value;
}

void requirePorts(const Node& node, std::span<const PortType> inputs,
                  std::span<const PortType> outputs) {
  const auto check = [](std::span<const PortSpec> ports, std::span<const PortType> types) {
    if (ports.size() != types.size())
      throw std::invalid_argument("save: unsupported primitive port configuration");
    for (std::size_t i = 0; i < ports.size(); ++i)
      if (ports[i].type != types[i])
        throw std::invalid_argument("save: unsupported primitive port type");
  };
  check(node.inputs(), inputs);
  check(node.outputs(), outputs);
}

// The codec of a node whose inputs are a value input set (ValueInputSet.h),
// the any-set node's or the sum's: nothing in SETTINGS or CONTENT, and its
// saved input list supplies its arity, order, ids and names, as the event
// merge's does.
template <class T>
NodeCodec valueInputSetCodec(std::string kind) {
  return {std::move(kind),
          [](const Node& n) { return typeid(n) == typeid(T); },
          [](const Node& n) {
            const auto& node = static_cast<const T&>(n);
            const auto value = PortType::value(subtype::Float);
            const std::vector inputs(node.inputCount(), value);
            const std::array outputs{value};
            requirePorts(node, inputs, outputs);
            return NodeContent{};
          },
          [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
            requireEmpty(content);
            return g.restoreNode<T>(id, ports,
                                    static_cast<std::uint32_t>(ports.inputs.size()));
          }};
}

// Reads one codec's SETTINGS text token by token in the classic locale. Every
// failure throws the one error its codec names.
class SettingsReader {
public:
  SettingsReader(const std::string& text, const char* error)
      : input_(text), error_(error) {
    input_.imbue(std::locale::classic());
  }
  std::invalid_argument invalid() const { return std::invalid_argument(error_); }
  // The next token, or an empty string at the end.
  std::string word() {
    std::string token;
    input_ >> token;
    return token;
  }
  template <class T> void number(T& value) {
    const auto token = word();
    const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
    if (token.empty() || result.ec != std::errc{} ||
        result.ptr != token.data() + token.size())
      throw invalid();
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
  std::istringstream input_;
  const char* error_;
};

// modular.soundfont/1 and /2 SETTINGS: "loaded bank program voiceLimit", or
// "empty voiceLimit" for a node with no soundfont, in classic-locale decimal.
struct SoundFontSettings {
  std::optional<SoundFont::PresetNumber> preset; // none for an empty node
  std::uint32_t voiceLimit = 0;
};

SoundFontSettings soundFontSettings(const std::string& text) {
  SettingsReader input(text, "open: invalid soundfont settings");
  SoundFontSettings settings;
  const auto state = input.word();
  if (state == "loaded") {
    settings.preset.emplace();
    input.number(settings.preset->bank);
    input.number(settings.preset->program);
  } else if (state != "empty") {
    throw input.invalid();
  }
  input.number(settings.voiceLimit);
  input.end();
  return settings;
}

// modular.soundfont-link/1 and /2 SETTINGS: `linked "path" bank program
// voiceLimit`, or `empty voiceLimit` for a node never given a file. The path
// is the linked file's, relative to the graph file's folder, in UTF-8 with
// forward slashes and std::quoted escaping; the numbers are classic-locale
// decimal.
struct SoundFontLinkSettings {
  std::optional<std::string> link; // none for an empty node
  SoundFont::PresetNumber preset;
  std::uint32_t voiceLimit = 0;
};

// A saved link is a relative path as Save writes one, on every platform: not
// empty, no backslash, no leading slash and no drive.
bool isSavedLink(const std::string& link) {
  return !link.empty() && link.find('\\') == std::string::npos && link[0] != '/' &&
         !(link.size() >= 2 && link[1] == ':');
}

SoundFontLinkSettings soundFontLinkSettings(const std::string& text) {
  SettingsReader input(text, "open: invalid soundfont link settings");
  SoundFontLinkSettings settings;
  const auto state = input.word();
  if (state == "linked") {
    settings.link = input.quoted();
    input.number(settings.preset.bank);
    input.number(settings.preset.program);
  } else if (state != "empty") {
    throw input.invalid();
  }
  input.number(settings.voiceLimit);
  input.end();
  if (settings.link && !isSavedLink(*settings.link))
    throw std::invalid_argument("open: soundfont link is not a relative path");
  return settings;
}

std::string utf8(const std::filesystem::path& path) {
  const auto text = path.generic_u8string();
  return std::string(text.begin(), text.end());
}

// A path made absolute and tidy as text, with no trailing separator, so two of
// them compare element by element. An empty path is the current folder.
std::filesystem::path anchored(const std::filesystem::path& path,
                               std::error_code& error) {
  auto result = std::filesystem::absolute(path.empty() ? "." : path, error)
                    .lexically_normal();
  if (!result.has_filename() && result.has_parent_path()) result = result.parent_path();
#ifdef _WIN32
  // Windows spells one drive two ways, c: and C:, which compare unequal as text.
  auto text = result.native();
  if (text.size() >= 2 && text[1] == L':' && text[0] >= L'a' && text[0] <= L'z') {
    text[0] = static_cast<wchar_t>(text[0] - L'a' + L'A');
    result = std::filesystem::path(std::move(text));
  }
#endif
  return result;
}

// The link Save writes for a file: its path relative to the graph file's
// folder. Never an absolute path; where there is no relative one it refuses.
std::string relativeLink(const std::filesystem::path& file,
                         const std::filesystem::path& folder) {
  std::error_code error;
  const auto target = anchored(file, error);
  const auto base = error ? std::filesystem::path{} : anchored(folder, error);
  const auto relative = error ? std::filesystem::path{} : target.lexically_relative(base);
  const auto link = utf8(relative);
  if (!isSavedLink(link) || relative.has_root_path())
    throw std::invalid_argument("save: no relative path to linked file " + utf8(file));
  return link;
}

// A soundfont node's own ports: `midi`, then its seven control inputs if it
// has them, and `out`.
void requireSoundFontPorts(const SoundFontNode& node) {
  std::vector inputs{PortType::event(subtype::Midi)};
  if (node.hasControlInputs())
    inputs.insert(inputs.end(), SoundFontNode::kControlCount,
                  PortType::value(subtype::Float));
  const std::array outputs{PortType::audio(2)};
  requirePorts(node, inputs, outputs);
}

// Each soundfont codec has two versions, which differ in the node's ports
// alone: version 1 is a node without control inputs and version 2 one with
// them, its saved input list holding the seven. A node saves as the version
// it is, so a project saved before control inputs existed saves the same
// bytes again.
using SoundFontControls = SoundFontNode::Controls;

bool isSoundFontNode(const Node& node, SoundFontControls controls) {
  return typeid(node) == typeid(SoundFontNode) &&
         static_cast<const SoundFontNode&>(node).hasControlInputs() ==
             (controls == SoundFontControls::kInputs);
}

NodeContent saveWholeSoundFont(const Node& n) {
  const auto& node = static_cast<const SoundFontNode&>(n);
  requireSoundFontPorts(node);
  // "empty" would drop the link and the preset the node still remembers.
  if (!node.ready() && node.linked())
    throw std::invalid_argument("save: linked soundfont file cannot be played");
  std::ostringstream settings;
  settings.imbue(std::locale::classic());
  if (!node.ready()) {
    settings << "empty " << node.voiceLimit();
    return NodeContent{settings.str(), {}};
  }
  settings << "loaded " << node.bank() << ' ' << node.program() << ' '
           << node.voiceLimit();
  const auto bytes = std::as_bytes(node.soundFont().bytes());
  return NodeContent{settings.str(), std::vector<std::byte>(bytes.begin(), bytes.end())};
}

NodeId restoreWholeSoundFont(Graph& g, NodeId id, const NodePorts& ports,
                             const NodeContent& content, SoundFontControls controls) {
  const auto settings = soundFontSettings(content.settings);
  if (!settings.preset) {
    if (!content.stored.empty())
      throw std::invalid_argument("open: empty soundfont node has content");
    g.restoreNode<SoundFontNode>(id, ports, controls);
  } else {
    std::vector<std::uint8_t> bytes(content.stored.size());
    std::transform(content.stored.begin(), content.stored.end(), bytes.begin(),
                   [](std::byte b) { return std::to_integer<std::uint8_t>(b); });
    // The same parser as a load, so a file that no longer parses fails here.
    g.restoreNode<SoundFontNode>(id, ports, SoundFont::parse(bytes), controls);
    static_cast<SoundFontNode&>(g.node(id))
        .setPreset(settings.preset->bank, settings.preset->program);
  }
  static_cast<SoundFontNode&>(g.node(id)).setVoiceLimit(settings.voiceLimit);
  return id;
}

NodeContent saveLinkedSoundFont(const Node& n, const std::filesystem::path& folder) {
  const auto& node = static_cast<const SoundFontNode&>(n);
  requireSoundFontPorts(node);
  std::ostringstream settings;
  settings.imbue(std::locale::classic());
  if (node.linked()) {
    // The link and the wanted preset, also while the file cannot be played.
    settings << "linked " << std::quoted(relativeLink(node.linkedFile(), folder)) << ' '
             << node.bank() << ' ' << node.program() << ' ' << node.voiceLimit();
  } else if (node.ready()) {
    throw std::invalid_argument("save: soundfont node has no linked file");
  } else {
    settings << "empty " << node.voiceLimit();
  }
  return NodeContent{settings.str(), {}};
}

NodeId restoreLinkedSoundFont(Graph& g, NodeId id, const NodePorts& ports,
                              const NodeContent& content, const LinkedFiles& files,
                              SoundFontControls controls) {
  const auto settings = soundFontLinkSettings(content.settings);
  if (!content.stored.empty())
    throw std::invalid_argument("open: soundfont link has stored content");
  g.restoreNode<SoundFontNode>(id, ports, controls);
  auto& node = static_cast<SoundFontNode&>(g.node(id));
  if (settings.link) {
    const auto bytes = files.load(*settings.link);
    node.restoreLink(
        (files.folder / std::filesystem::u8path(*settings.link)).lexically_normal(),
        bytes ? std::optional<std::span<const std::uint8_t>>(*bytes) : std::nullopt,
        settings.preset.bank, settings.preset.program);
  }
  node.setVoiceLimit(settings.voiceLimit);
  return id;
}

} // namespace

std::span<const NodeCodec> primitiveCodecs() {
  static const NodeCodec codecs[]{
    {"modular.wav-recorder/1",
     [](const Node& n) { return typeid(n) == typeid(WavRecorderNode); },
     [](const Node& n) {
       const auto& node = static_cast<const WavRecorderNode&>(n);
       const std::array inputs{PortType::audio(node.channels()),
           PortType::event(subtype::Trigger), PortType::event(subtype::Trigger)};
       requirePorts(node, inputs, {});
       const auto path = node.directory().u8string();
       std::ostringstream settings;
       settings.imbue(std::locale::classic());
       settings << node.channels() << ' ' << std::quoted(std::string(path.begin(), path.end()))
                << ' ' << std::quoted(node.prefix());
       return NodeContent{settings.str(), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       std::istringstream settings(content.settings);
       settings.imbue(std::locale::classic());
       std::uint32_t channels = 0;
       std::string directory, prefix;
       if (!content.stored.empty() ||
           !(settings >> channels >> std::quoted(directory) >> std::quoted(prefix)))
         throw std::invalid_argument("open: invalid recorder settings");
       settings >> std::ws;
       if (!settings.eof()) throw std::invalid_argument("open: trailing recorder settings");
       return g.restoreNode<WavRecorderNode>(id, ports,
           std::filesystem::u8path(directory), std::move(prefix), channels);
     }},
    {"modular.const-float/1",
     [](const Node& n) { return typeid(n) == typeid(ConstFloatNode); },
     [](const Node& n) {
       const auto& node = static_cast<const ConstFloatNode&>(n);
       const std::array outputs{PortType::value(subtype::Float)};
       requirePorts(node, {}, outputs);
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<float>::max_digits10)
            << node.constant();
       return NodeContent{text.str(), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<ConstFloatNode>(id, ports, setting<float>(content));
     }},
    {"modular.gain/1",
     [](const Node& n) { return typeid(n) == typeid(GainNode); },
     [](const Node& n) {
       const auto& node = static_cast<const GainNode&>(n);
       const std::array inputs{PortType::audio(node.channels()),
                               PortType::value(subtype::Float)};
       const std::array outputs{PortType::audio(node.channels())};
       requirePorts(node, inputs, outputs);
       return NodeContent{std::to_string(node.channels()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<GainNode>(id, ports, setting<std::uint32_t>(content));
     }},
    {"modular.mix/1",
     [](const Node& n) { return typeid(n) == typeid(MixNode); },
     [](const Node& n) {
       const auto& node = static_cast<const MixNode&>(n);
       if (node.inputCount() == 0)
         throw std::invalid_argument("save: mixer needs at least one input");
       const std::vector inputs(node.inputCount(), PortType::audio(node.channels()));
       const std::array outputs{PortType::audio(node.channels())};
       requirePorts(node, inputs, outputs);
       return NodeContent{std::to_string(node.channels()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<MixNode>(id, ports,
           static_cast<std::uint32_t>(ports.inputs.size()), setting<std::uint32_t>(content));
     }},
    {"modular.manual-trigger/1",
     [](const Node& n) { return typeid(n) == typeid(ManualTriggerNode); },
     [](const Node& n) {
       const auto& node = static_cast<const ManualTriggerNode&>(n);
       const std::array outputs{PortType::event(subtype::Trigger)};
       requirePorts(node, {}, outputs);
       return NodeContent{node.label() == ManualTriggerNode::Label::Start ? "start" : "stop", {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       if (!content.stored.empty() ||
           (content.settings != "start" && content.settings != "stop"))
         throw std::invalid_argument("open: invalid manual trigger label");
       return g.restoreNode<ManualTriggerNode>(id, ports, content.settings == "start"
           ? ManualTriggerNode::Label::Start : ManualTriggerNode::Label::Stop);
     }},
    {"modular.sine-synth/1",
     [](const Node& n) { return typeid(n) == typeid(SineSynthNode); },
     [](const Node& node) {
       const std::array inputs{PortType::event(subtype::Midi)};
       const std::array outputs{PortType::audio(1)};
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<SineSynthNode>(id, ports);
     }},
    {"modular.voice-allocator/1",
     [](const Node& n) { return typeid(n) == typeid(VoiceAllocatorNode); },
     [](const Node& n) {
       const auto& node = static_cast<const VoiceAllocatorNode&>(n);
       if (node.voiceCount() == 0)
         throw std::invalid_argument("save: allocator needs at least one voice");
       const std::array inputs{PortType::event(subtype::Midi)};
       const std::vector outputs(node.voiceCount(), PortType::event(subtype::Midi));
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<VoiceAllocatorNode>(id, ports,
           static_cast<std::uint32_t>(ports.outputs.size()));
     }},
    {"modular.midi-block/1",
     [](const Node& n) { return typeid(n) == typeid(MidiBlockNode); },
     [](const Node& n) {
       const auto& node = static_cast<const MidiBlockNode&>(n);
       const std::array inputs{PortType::event(subtype::Trigger),
                               PortType::event(subtype::Trigger)};
       const std::array outputs{PortType::event(subtype::Midi)};
       requirePorts(node, inputs, outputs);
       validateBlock(node.entries());
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << node.entries().size() << '\n';
       for (const auto& entry : node.entries()) {
         text << entry.offsetFrames;
         writeMessage(text, entry.msg);
       }
       return storedText("", text.str());
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       if (!content.settings.empty())
         throw std::invalid_argument("open: unexpected midi block settings");
       ContentReader input(content);
       const auto count = input.count();
       std::vector<MidiBlockNode::Entry> entries;
       for (std::size_t i = 0; i < count; ++i) {
         const auto offset = input.number<std::uint64_t>();
         entries.push_back({offset, input.message()});
       }
       input.end();
       validateBlock(entries);
       return g.restoreNode<MidiBlockNode>(id, ports, std::move(entries));
     }},
    {"modular.midi-file/1",
     [](const Node& n) { return typeid(n) == typeid(MidiFileNode); },
     [](const Node& n) {
       const auto& node = static_cast<const MidiFileNode&>(n);
       const std::array inputs{PortType::event(subtype::Trigger),
                               PortType::event(subtype::Trigger)};
       const std::array outputs{PortType::event(subtype::Midi)};
       requirePorts(node, inputs, outputs);
       if (!node.ready()) return NodeContent{"empty", {}};
       const auto& file = node.file();
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<double>::max_digits10)
            << file.durationSeconds() << ' ' << file.skippedSysExEvents()
            << ' ' << file.entries().size() << '\n';
       for (const auto& entry : file.entries()) {
         text << entry.seconds;
         writeMessage(text, entry.message);
       }
       return storedText("loaded", text.str());
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       if (content.settings == "empty" && content.stored.empty())
         return g.restoreNode<MidiFileNode>(id, ports);
       if (content.settings != "loaded")
         throw std::invalid_argument("open: invalid midi file content state");
       ContentReader input(content);
       const auto duration = input.number<double>();
       const auto skipped = input.number<std::uint32_t>();
       const auto count = input.count();
       std::vector<MidiFile::Entry> entries;
       for (std::size_t i = 0; i < count; ++i) {
         const auto seconds = input.number<double>();
         entries.push_back({seconds, input.message()});
       }
       input.end();
       return g.restoreNode<MidiFileNode>(id, ports,
           MidiFile::fromEntries(std::move(entries), duration, skipped));
     }},
#ifdef _WIN32
    {"modular.windows-audio-output/1",
     [](const Node& n) { return typeid(n) == typeid(AudioOutputNode); },
     [](const Node& n) {
       const auto& node = static_cast<const AudioOutputNode&>(n);
       const std::array inputs{PortType::audio(node.channels())};
       requirePorts(node, inputs, {});
       return NodeContent{std::to_string(node.channels()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<AudioOutputNode>(id, ports, setting<std::uint32_t>(content));
     }},
#endif
  };
  return codecs;
}

std::span<const NodeCodec> soundFontCodecs() {
  const auto codec = [](const char* kind, SoundFontControls controls) {
    return NodeCodec{
        kind, [controls](const Node& n) { return isSoundFontNode(n, controls); },
        saveWholeSoundFont,
        [controls](Graph& g, NodeId id, const NodePorts& ports,
                   const NodeContent& content) {
          return restoreWholeSoundFont(g, id, ports, content, controls);
        }};
  };
  static const NodeCodec codecs[]{
      codec("modular.soundfont/1", SoundFontControls::kHeld),
      codec("modular.soundfont/2", SoundFontControls::kInputs),
  };
  return codecs;
}

LinkedFiles linkedFilesBeside(const std::filesystem::path& graphFile) {
  std::error_code error;
  auto folder = std::filesystem::absolute(graphFile, error).parent_path();
  if (error) throw std::invalid_argument("persistence: invalid graph file path");
  auto load = [folder](const std::string& relativePath)
      -> std::optional<LinkedFiles::Bytes> {
    const auto file = folder / std::filesystem::u8path(relativePath);
    // A folder of that name opens on some systems and has no size to read.
    std::error_code missing;
    if (!std::filesystem::is_regular_file(file, missing)) return std::nullopt;
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input) return std::nullopt;
    const auto size = input.tellg();
    if (size < 0) return std::nullopt;
    LinkedFiles::Bytes bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    input.read(reinterpret_cast<char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
    if (!input) return std::nullopt;
    return bytes;
  };
  return {std::move(folder), std::move(load)};
}

std::vector<NodeCodec> soundFontLinkCodecs(LinkedFiles files) {
  if (!files.load)
    throw std::invalid_argument("persistence: a link codec needs a loader");
  const auto codec = [&files](const char* kind, SoundFontControls controls) {
    return NodeCodec{
        kind, [controls](const Node& n) { return isSoundFontNode(n, controls); },
        [folder = files.folder](const Node& n) { return saveLinkedSoundFont(n, folder); },
        [files, controls](Graph& g, NodeId id, const NodePorts& ports,
                          const NodeContent& content) {
          return restoreLinkedSoundFont(g, id, ports, content, files, controls);
        }};
  };
  return {codec("modular.soundfont-link/1", SoundFontControls::kHeld),
          codec("modular.soundfont-link/2", SoundFontControls::kInputs)};
}

std::span<const NodeCodec> eventMergeCodecs() {
  // SETTINGS is the subtype in decimal; the saved input list supplies the
  // arity, the order and each input's id and name, as the mixer's does.
  static const NodeCodec codecs[]{
    {"modular.event-merge/1",
     [](const Node& n) { return typeid(n) == typeid(EventMergeNode); },
     [](const Node& n) {
       const auto& node = static_cast<const EventMergeNode&>(n);
       const auto type = PortType::event(node.eventSubtype());
       const std::vector inputs(node.inputCount(), type);
       const std::array outputs{type};
       requirePorts(node, inputs, outputs);
       return NodeContent{std::to_string(node.eventSubtype()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<EventMergeNode>(id, ports, setting<std::uint32_t>(content),
           static_cast<std::uint32_t>(ports.inputs.size()));
     }},
  };
  return codecs;
}

std::span<const NodeCodec> liveEventCodecs() {
  // SETTINGS is the subtype in decimal. What the node was sent is execution
  // state: nothing is stored.
  static const NodeCodec codecs[]{
    {"modular.live-events/1",
     [](const Node& n) { return typeid(n) == typeid(LiveEventNode); },
     [](const Node& n) {
       const auto& node = static_cast<const LiveEventNode&>(n);
       const std::array outputs{PortType::event(node.eventSubtype())};
       requirePorts(node, {}, outputs);
       return NodeContent{std::to_string(node.eventSubtype()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       const auto subtypeId = setting<std::uint32_t>(content);
       if (!ports.inputs.empty() || ports.outputs.size() != 1 ||
           ports.outputs[0].type != PortType::event(subtypeId))
         throw std::invalid_argument("open: live events: unexpected ports");
       return g.restoreNode<LiveEventNode>(id, ports, subtypeId);
     }},
  };
  return codecs;
}

namespace {

// A clip from its saved content: version 2 has an offset after the length,
// version 1 none.
NodeId restoreClip(Graph& g, NodeId id, const NodePorts& ports,
                   const NodeContent& content, bool hasOffset) {
  if (!content.settings.empty())
    throw std::invalid_argument("open: unexpected clip settings");
  ContentReader input(content);
  const auto start = input.number<double>();
  const auto length = input.number<double>();
  const auto offset = hasOffset ? input.number<double>() : 0.0;
  const auto count = input.count();
  std::vector<ClipNode::Entry> entries;
  for (std::size_t i = 0; i < count; ++i) {
    const auto beat = input.number<double>();
    entries.push_back({beat, input.message()});
  }
  input.end();
  return g.restoreNode<ClipNode>(id, ports, start, length, std::move(entries), offset);
}

// Whether the timer holds 4/4 from beat 0 and no other time signature: the
// list a timer saved before time signatures opens with.
bool inFourFourAlone(const Node& n) {
  const auto& signatures = static_cast<const TimerNode&>(n).signatures();
  return signatures.size() == 1 && signatures[0] == TimeSignature{};
}

// Whether an LFO is one beat long at phase 0, as every LFO was before it had a
// length and a phase.
bool atLfoDefaults(const Node& n) {
  const auto& node = static_cast<const LfoNode&>(n);
  return node.length() == LfoNode::Length{} && node.phase() == 0.0;
}

// An LFO's wave by its name, modular.lfo/1's SETTINGS, checking its ports
// first.
std::string lfoWave(const Node& n) {
  const auto& node = static_cast<const LfoNode&>(n);
  const auto value = PortType::value(subtype::Float);
  const std::array inputs{PortType::event(subtype::Transport), value, value};
  const std::array outputs{value};
  requirePorts(node, inputs, outputs);
  return LfoNode::nameOf(node.wave());
}

// modular.lfo/2's SETTINGS: the wave, the length's unit and amount and the
// phase.
std::string lfoWaveLengthAndPhase(const Node& n) {
  const auto& node = static_cast<const LfoNode&>(n);
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10) << lfoWave(n)
       << ' ' << LfoNode::nameOf(node.length().unit) << ' ' << node.length().amount << ' '
       << node.phase();
  return text.str();
}

// Whether the loop node holds no tempo line and has the line's switch on: the
// loop node saved before tempo lines, which opens so.
bool withoutTempoLine(const Node& n) {
  const auto& node = static_cast<const LoopNode&>(n);
  return node.tempoLine().empty() && node.tempoLineOn();
}

// A loop node's CONTENT in either version: "start end on", the range with 17
// significant digits and 1 or 0; then, for version 2, its tempo line.
std::string loopContent(const Node& n, bool withLine) {
  const auto& node = static_cast<const LoopNode&>(n);
  const std::array transport{PortType::event(subtype::Transport)};
  requirePorts(node, transport, transport);
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10) << node.start()
       << ' ' << node.end() << ' ' << (node.on() ? 1 : 0) << '\n';
  if (withLine) {
    text << (node.tempoLineOn() ? 1 : 0) << ' ' << node.tempoLine().size() << '\n';
    writeLinePoints(text, node.tempoLine());
  }
  return text.str();
}

// A loop node from its saved content, in version 2 with its tempo line. The
// node refuses a range and a line as it refuses them from any caller; both
// are checked before it is in the graph.
NodeId restoreLoop(Graph& g, NodeId id, const NodePorts& ports,
                   const NodeContent& content, bool withLine) {
  if (!content.settings.empty())
    throw std::invalid_argument("open: unexpected loop settings");
  ContentReader input(content);
  const auto start = input.number<double>();
  const auto end = input.number<double>();
  const auto on = input.number<unsigned>();
  unsigned lineOn = 1;
  std::vector<LinePoint> line;
  if (withLine) {
    lineOn = input.number<unsigned>();
    line = readLinePoints(input, input.count());
  }
  input.end();
  if (on > 1) throw std::invalid_argument("open: a loop's switch is 0 or 1");
  if (lineOn > 1) throw std::invalid_argument("open: a tempo line's switch is 0 or 1");
  LoopNode::checkTempoLine(line);
  const auto restored = g.restoreNode<LoopNode>(id, ports, start, end, on == 1);
  auto& node = static_cast<LoopNode&>(g.node(restored));
  node.setTempoLine(std::move(line));
  node.setTempoLineOn(lineOn == 1);
  return restored;
}

// A timer's SETTINGS in either version: its tempo with 17 significant digits.
std::string timerSettings(const Node& n) {
  const auto& node = static_cast<const TimerNode&>(n);
  const std::array outputs{PortType::event(subtype::Transport)};
  requirePorts(node, {}, outputs);
  std::ostringstream text;
  text.imbue(std::locale::classic());
  text << std::setprecision(std::numeric_limits<double>::max_digits10) << node.tempo();
  return text.str();
}

} // namespace

std::span<const NodeCodec> timelineCodecs() {
  static const NodeCodec codecs[]{
    // SETTINGS is the tempo in beats per minute with 17 significant digits;
    // the position is where the user is, not what they authored. A timer in
    // 4/4 alone saves version 1, with no CONTENT, the bytes it saved before it
    // had time signatures; any other list saves version 2.
    {"modular.timer/1",
     [](const Node& n) { return typeid(n) == typeid(TimerNode) && inFourFourAlone(n); },
     [](const Node& n) { return NodeContent{timerSettings(n), {}}; },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<TimerNode>(id, ports, setting<double>(content));
     }},
    // CONTENT is "count", then "beat numerator denominator" per time signature
    // change, beats with 17 significant digits. The timer checks the list as
    // it checks one from any caller.
    {"modular.timer/2",
     [](const Node& n) { return typeid(n) == typeid(TimerNode) && !inFourFourAlone(n); },
     [](const Node& n) {
       const auto& node = static_cast<const TimerNode&>(n);
       const auto settings = timerSettings(node);
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<double>::max_digits10)
            << node.signatures().size() << '\n';
       for (const auto& signature : node.signatures())
         text << signature.beat << ' ' << signature.numerator << ' '
              << signature.denominator << '\n';
       return storedText(settings, text.str());
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       // The tempo, read as version 1 reads its SETTINGS alone.
       const auto tempo = setting<double>(NodeContent{content.settings, {}});
       ContentReader input(content);
       const auto count = input.count();
       std::vector<TimeSignature> signatures;
       for (std::size_t i = 0; i < count; ++i) {
         TimeSignature signature;
         signature.beat = input.number<double>();
         signature.numerator = input.number<std::uint32_t>();
         signature.denominator = input.number<std::uint32_t>();
         signatures.push_back(signature);
       }
       input.end();
       checkTimeSignatures(signatures); // before the node is in the graph
       const auto restored = g.restoreNode<TimerNode>(id, ports, tempo);
       static_cast<TimerNode&>(g.node(restored)).setSignatures(std::move(signatures));
       return restored;
     }},
    // CONTENT is "start length offset count", then "beat status data1 data2"
    // per entry, beats with 17 significant digits. The clip's constructor
    // checks what it would refuse from any caller: the window, beats and
    // order, and messages.
    {"modular.clip/2",
     [](const Node& n) { return typeid(n) == typeid(ClipNode); },
     [](const Node& n) {
       const auto& node = static_cast<const ClipNode&>(n);
       const std::array inputs{PortType::event(subtype::Transport)};
       const std::array outputs{PortType::event(subtype::Midi)};
       requirePorts(node, inputs, outputs);
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<double>::max_digits10)
            << node.start() << ' ' << node.length() << ' ' << node.offset() << ' '
            << node.entries().size() << '\n';
       for (const auto& entry : node.entries()) {
         text << entry.beat;
         writeMessage(text, entry.message);
       }
       return storedText("", text.str());
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return restoreClip(g, id, ports, content, true);
     }},
    // Version 1, saved before a clip had an offset: "start length count" and
    // the entries. It opens with no offset, so the window is the clip's start
    // and length as before. Nothing saves it: Save writes version 2.
    {"modular.clip/1",
     [](const Node&) { return false; },
     [](const Node&) -> NodeContent {
       throw std::logic_error("save: modular.clip/1 is only opened");
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return restoreClip(g, id, ports, content, false);
     }},
    // CONTENT is "start end on": the range in beats with 17 significant digits
    // and 1 or 0. The position is what was heard, not what was authored. A loop
    // node with no tempo line and the line's switch on saves version 1, the
    // bytes it saved before it had a tempo line; any other saves version 2.
    {"modular.loop/1",
     [](const Node& n) { return typeid(n) == typeid(LoopNode) && withoutTempoLine(n); },
     [](const Node& n) { return storedText("", loopContent(n, false)); },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return restoreLoop(g, id, ports, content, false);
     }},
    // CONTENT is version 1's line, then "on count", the tempo line's switch, 1
    // or 0, and how many points it holds, then "beat tempo shape tension" per
    // point, with 17 significant digits and the shape 0 straight, 1 hold or 2
    // curve.
    {"modular.loop/2",
     [](const Node& n) { return typeid(n) == typeid(LoopNode) && !withoutTempoLine(n); },
     [](const Node& n) { return storedText("", loopContent(n, true)); },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return restoreLoop(g, id, ports, content, true);
     }},
  };
  return codecs;
}

std::span<const NodeCodec> mainOutputCodecs() {
  // Nothing in SETTINGS or CONTENT: the node is its one stereo input.
  static const NodeCodec codecs[]{
    {"modular.main-output/1",
     [](const Node& n) { return typeid(n) == typeid(MainOutputNode); },
     [](const Node& n) {
       const std::array inputs{PortType::audio(2)};
       requirePorts(n, inputs, {});
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       if (!content.settings.empty() || !content.stored.empty())
         throw std::invalid_argument("open: unexpected main output content");
       return g.restoreNode<MainOutputNode>(id, ports);
     }},
  };
  return codecs;
}

std::span<const NodeCodec> mixerCodecs() {
  // Only the meter has a setting, its channel count. The pan node and the gate
  // are their ports; the any-set node's inputs are a value input set. Ramps and
  // peaks are execution state and are not saved.
  static const NodeCodec codecs[]{
    {"modular.pan/1",
     [](const Node& n) { return typeid(n) == typeid(PanNode); },
     [](const Node& node) {
       const std::array inputs{PortType::audio(2), PortType::value(subtype::Float)};
       const std::array outputs{PortType::audio(2)};
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<PanNode>(id, ports);
     }},
    valueInputSetCodec<AnySetNode>("modular.any-set/1"),
    {"modular.mute-solo-gate/1",
     [](const Node& n) { return typeid(n) == typeid(MuteSoloGateNode); },
     [](const Node& node) {
       const auto value = PortType::value(subtype::Float);
       const std::array inputs{value, value, value};
       const std::array outputs{value};
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<MuteSoloGateNode>(id, ports);
     }},
    {"modular.level-meter/1",
     [](const Node& n) { return typeid(n) == typeid(LevelMeterNode); },
     [](const Node& n) {
       const auto& node = static_cast<const LevelMeterNode&>(n);
       const std::array inputs{PortType::audio(node.channels())};
       const std::array outputs{PortType::audio(node.channels())};
       requirePorts(node, inputs, outputs);
       return NodeContent{std::to_string(node.channels()), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       return g.restoreNode<LevelMeterNode>(id, ports, setting<std::uint32_t>(content));
     }},
  };
  return codecs;
}

std::span<const NodeCodec> lineCodecs() {
  // CONTENT is "floor count", then "beat value shape tension" per point, with
  // 17 significant digits and a value at minus infinity as -inf; the shape is
  // 0 straight, 1 hold, 2 curve. The node's constructor refuses what checkLine
  // refuses from any caller.
  static const NodeCodec codecs[]{
    {"modular.line/1",
     [](const Node& n) { return typeid(n) == typeid(LineNode); },
     [](const Node& n) {
       const auto& node = static_cast<const LineNode&>(n);
       const std::array inputs{PortType::event(subtype::Transport)};
       const std::array outputs{PortType::value(subtype::Float)};
       requirePorts(node, inputs, outputs);
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<double>::max_digits10)
            << node.floor() << ' ' << node.points().size() << '\n';
       writeLinePoints(text, node.points());
       return storedText("", text.str());
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       if (!content.settings.empty())
         throw std::invalid_argument("open: unexpected line settings");
       ContentReader input(content);
       const auto floor = input.number<double>();
       auto points = readLinePoints(input, input.count());
       input.end();
       return g.restoreNode<LineNode>(id, ports, std::move(points), floor);
     }},
  };
  return codecs;
}

std::span<const NodeCodec> valueCodecs() {
  // The select's one setting is its switch, 0 for its first input and 1 for its
  // second. The sum's inputs are a value input set, as the any-set node's are.
  // The decibels-to-gain node is its ports.
  static const NodeCodec codecs[]{
    {"modular.select/1",
     [](const Node& n) { return typeid(n) == typeid(SelectNode); },
     [](const Node& n) {
       const auto& node = static_cast<const SelectNode&>(n);
       const auto value = PortType::value(subtype::Float);
       const std::array inputs{value, value};
       const std::array outputs{value};
       requirePorts(node, inputs, outputs);
       return NodeContent{node.pick() == SelectNode::Pick::First ? "0" : "1", {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       const auto pick = setting<unsigned>(content);
       if (pick > 1) throw std::invalid_argument("open: a select's switch is 0 or 1");
       return g.restoreNode<SelectNode>(
           id, ports, pick == 0 ? SelectNode::Pick::First : SelectNode::Pick::Second);
     }},
    valueInputSetCodec<SumNode>("modular.sum/1"),
    {"modular.decibels-to-gain/1",
     [](const Node& n) { return typeid(n) == typeid(DecibelsToGainNode); },
     [](const Node& node) {
       const auto value = PortType::value(subtype::Float);
       const std::array inputs{value};
       const std::array outputs{value};
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<DecibelsToGainNode>(id, ports);
     }},
    {"modular.product/1",
     [](const Node& n) { return typeid(n) == typeid(ProductNode); },
     [](const Node& node) {
       const auto value = PortType::value(subtype::Float);
       const std::array inputs{value, value};
       const std::array outputs{value};
       requirePorts(node, inputs, outputs);
       return NodeContent{};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       requireEmpty(content);
       return g.restoreNode<ProductNode>(id, ports);
     }},
  };
  return codecs;
}

std::span<const NodeCodec> modulatorCodecs() {
  static const NodeCodec codecs[]{
    // SETTINGS is the wave's name: sine, triangle, square, rising-saw or
    // falling-saw. Its rate and depth are value inputs, fed by whatever feeds
    // them; its place in the wave is execution state. An LFO one beat long at
    // phase 0 saves version 1, the bytes it saved before it had a length and a
    // phase; any other saves version 2.
    {"modular.lfo/1",
     [](const Node& n) { return typeid(n) == typeid(LfoNode) && atLfoDefaults(n); },
     [](const Node& n) { return NodeContent{lfoWave(n), {}}; },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       const auto wave = LfoNode::waveNamed(content.settings);
       if (!wave || !content.stored.empty())
         throw std::invalid_argument("open: invalid lfo settings");
       return g.restoreNode<LfoNode>(id, ports, *wave);
     }},
    // SETTINGS is "wave unit length phase": version 1's wave, `beats` or `ms`,
    // the length in those units and the phase in degrees, with 17 significant
    // digits. The LFO checks the length and the phase as it checks them from
    // any caller.
    {"modular.lfo/2",
     [](const Node& n) { return typeid(n) == typeid(LfoNode) && !atLfoDefaults(n); },
     [](const Node& n) { return NodeContent{lfoWaveLengthAndPhase(n), {}}; },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       SettingsReader input(content.settings, "open: invalid lfo settings");
       const auto wave = LfoNode::waveNamed(input.word());
       const auto unit = LfoNode::unitNamed(input.word());
       LfoNode::Length length;
       double phase = 0.0;
       input.number(length.amount);
       input.number(phase);
       input.end();
       if (!wave || !unit || !content.stored.empty()) throw input.invalid();
       length.unit = *unit;
       if (!LfoNode::validLength(length) || !LfoNode::validPhase(phase))
         throw input.invalid();
       return g.restoreNode<LfoNode>(id, ports, *wave, length, phase);
     }},
    // SETTINGS is "channels attack release", the times in milliseconds with 17
    // significant digits. The envelope is execution state.
    {"modular.envelope-follower/1",
     [](const Node& n) { return typeid(n) == typeid(EnvelopeFollowerNode); },
     [](const Node& n) {
       const auto& node = static_cast<const EnvelopeFollowerNode&>(n);
       const auto value = PortType::value(subtype::Float);
       const std::array inputs{PortType::event(subtype::Transport),
                               PortType::audio(node.channels()), value};
       const std::array outputs{value};
       requirePorts(node, inputs, outputs);
       std::ostringstream text;
       text.imbue(std::locale::classic());
       text << std::setprecision(std::numeric_limits<double>::max_digits10)
            << node.channels() << ' ' << node.attack() << ' ' << node.release();
       return NodeContent{text.str(), {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       SettingsReader input(content.settings, "open: invalid envelope follower settings");
       std::uint32_t channels = 0;
       double attack = 0.0, release = 0.0;
       input.number(channels);
       input.number(attack);
       input.number(release);
       input.end();
       if (!content.stored.empty() || channels == 0 ||
           !EnvelopeFollowerNode::validTime(attack) ||
           !EnvelopeFollowerNode::validTime(release))
         throw input.invalid();
       return g.restoreNode<EnvelopeFollowerNode>(id, ports, channels, attack, release);
     }},
  };
  return codecs;
}

std::span<const NodeCodec> controllerCodecs() {
  // SETTINGS is the controllers it follows, in its outputs' order, each named
  // as the node names it and one space apart: "cc64 cc1 pitch-bend", or empty
  // for none. Each output is one of them, named so; what each holds is
  // execution state.
  static const NodeCodec codecs[]{
    {"modular.controller/1",
     [](const Node& n) { return typeid(n) == typeid(ControllerNode); },
     [](const Node& n) {
       const auto& node = static_cast<const ControllerNode&>(n);
       const std::array inputs{PortType::event(subtype::Transport),
                               PortType::event(subtype::Midi)};
       const std::vector outputs(node.followed().size(), PortType::value(subtype::Float));
       requirePorts(node, inputs, outputs);
       std::string settings;
       for (const auto controller : node.followed()) {
         if (!settings.empty()) settings += ' ';
         settings += ControllerNode::nameOf(controller);
       }
       return NodeContent{settings, {}};
     },
     [](Graph& g, NodeId id, const NodePorts& ports, const NodeContent& content) {
       const auto invalid = [] {
         return std::invalid_argument("open: invalid controller node settings");
       };
       if (!content.stored.empty()) throw invalid();
       std::vector<ControllerNode::Controller> followed;
       const auto& text = content.settings;
       for (std::size_t from = 0; !text.empty() && from <= text.size();) {
         const auto space = std::min(text.find(' ', from), text.size());
         const auto word = std::string_view(text).substr(from, space - from);
         const auto controller = ControllerNode::controllerNamed(word);
         if (!controller ||
             std::find(followed.begin(), followed.end(), *controller) != followed.end())
           throw invalid();
         followed.push_back(*controller);
         from = space + 1;
       }
       if (followed.size() != ports.outputs.size()) throw invalid();
       for (std::size_t i = 0; i < followed.size(); ++i)
         if (ports.outputs[i].name != ControllerNode::nameOf(followed[i]))
           throw invalid();
       return g.restoreNode<ControllerNode>(id, ports, followed);
     }},
  };
  return codecs;
}

} // namespace modular::nodes
