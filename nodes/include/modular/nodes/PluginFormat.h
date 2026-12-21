#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "modular/Node.h"
#include "Payloads.h"

// The format seam of plugin hosting (docs/node-io.md#pluginnode): everything a plugin
// format does differently, behind interfaces that name no format's types. PluginNode
// holds a plugin of any format through them; VST3 is the only format built
// (nodes/src/Vst3Format.cpp, with MODULAR_VST3), and a later format or a sandbox sits
// behind the same interfaces. Nothing here is VST3's but the word in a format's name.

namespace modular::nodes {

// What a project names a plugin by: what it is, never where it is installed
// (ADR-0013). Every field is text, so a format keeps its own spelling of each.
struct PluginReference {
  std::string format;  // "VST3"
  std::string classId; // the format's id for the class: VST3's 32 hex digits
  std::string bundle;  // the bundle's file name, "Synth.vst3", never a folder
  std::string name;
  std::string vendor;
  std::string version;

  bool operator==(const PluginReference&) const = default;
};

// How a message names a plugin: "Synth (Vendor 1.2)", or less where a field is empty.
std::string describe(const PluginReference& reference);

// What a plugin is for, which decides a node's ports: an instrument takes notes and
// makes sound, an effect takes sound and makes sound.
enum class PluginKind : std::uint8_t { kInstrument, kEffect };

// One class a bundle holds, as its format reads it from the bundle.
struct PluginClass {
  PluginReference reference;
  PluginKind kind = PluginKind::kEffect;
  // The class ids it takes the place of, as its bundle lists them: a project saved
  // with one of them finds this class (ADR-0013).
  std::vector<std::string> replaces;
};

using PluginParamId = std::uint32_t;

// One of a plugin's params. Its value is normalized, 0 to 1.
struct PluginParam {
  PluginParamId id = 0;
  std::string name;
  double defaultValue = 0;
  bool automatable = false; // a host may move it; only these are listed to a user
  bool bypass = false;      // the plugin's own on/off
};

// The seven instrument controls a soundfont instrument has (SoundFontNode::Control), in
// the same order, as a plugin instrument takes them. Each is a MIDI controller the
// plugin maps to a param of its own, if it maps it.
enum class InstrumentControl : std::uint8_t {
  kSustain,    // CC 64
  kModWheel,   // CC 1
  kVolume,     // CC 7
  kPan,        // CC 10
  kExpression, // CC 11
  kPitchBend,  // the pitch wheel
  kPressure,   // channel pressure
};
inline constexpr std::size_t kInstrumentControlCount = 7;

// What a plugin's own window did, reported in order on the plugin's thread: a param's
// gesture (begin, its values, end), and "changed" for a change that is no param, such
// as a sample it loaded.
struct PluginEdit {
  enum class Kind : std::uint8_t { kBegin, kValue, kEnd, kChanged };
  Kind kind = Kind::kChanged;
  PluginParamId param = 0; // for all but kChanged
  double value = 0;        // for kValue
};

// The most events one block hands a plugin; a format drops and counts the rest.
inline constexpr std::uint32_t kPluginEventCapacity = 512;

// The widths a plugin took on its main audio buses, 0 where it has none.
struct PluginWidths {
  std::uint32_t in = 0;
  std::uint32_t out = 0;
};

// What a loaded plugin tells whoever holds it. Called on the plugin's thread, though a
// careless plugin may call from another; an implementation stays safe beside process().
class PluginHost {
public:
  virtual ~PluginHost() = default;
  // An edit made in the plugin's own window. A kValue edit is also a value the plugin's
  // processor has not heard yet: the host hands it over at its next block.
  virtual void edited(const PluginEdit& edit) = 0;
  // The plugin asks to be set up again: a new latency, new params or new buses.
  virtual void restartWanted() = 0;
};

// A plugin's own window: the interface the plugin draws, open in a native parent window
// an app made (CONTEXT.md, "Plugin window"). Closed when destroyed, which must happen
// before the plugin it belongs to goes; it keeps the plugin's library loaded till then.
class PluginOwnWindow {
public:
  struct Size {
    std::uint32_t width = 0, height = 0;
  };
  virtual ~PluginOwnWindow() = default;
  virtual Size size() const = 0;
  // Whether a person may resize it, as the plugin says.
  virtual bool resizable() const = 0;
  // Offers the plugin a size a person dragged its window to. It may take one near it
  // that it allows, which size() then reads; false if it keeps its own size.
  virtual bool resize(Size size) = 0;
  // Called when the plugin asks for another size; the handler answers whether its
  // window took it. With none set the plugin's request is refused.
  virtual void onResize(std::function<bool(Size)> handler) = 0;
};

// A plugin loaded from its bundle: one instance of one class. Every call but those
// marked as the processing thread's is made on the thread that loaded it; the
// processing thread's run between start() and stop(), never beside another call but
// those of a careless plugin.
class PluginInstance {
public:
  virtual ~PluginInstance() = default;

  // The class as loaded: its own reference, with the installed id and version.
  virtual const PluginClass& loaded() const = 0;

  // Asks for `channels` on the main audio buses the kind uses (an effect's input and
  // every output) and returns what the plugin took. Not while started.
  virtual PluginWidths arrange(PluginKind kind, std::uint32_t channels) = 0;

  // Every param, automatable or not, in the plugin's order.
  virtual std::vector<PluginParam> params() = 0;
  virtual double paramValue(PluginParamId id) = 0;
  virtual std::string paramText(PluginParamId id, double value) = 0;
  // Moves a param in the plugin's own controls, its window's side. Its processor hears
  // it only through paramStep().
  virtual void setParamValue(PluginParamId id, double value) = 0;

  // The name of the preset the plugin says it is on, as a sound sheet shows it; empty
  // when it says none.
  virtual std::string presetName() = 0;

  // The plugin's whole state, in the format's own layout.
  virtual std::vector<std::uint8_t> state() = 0;
  // Throws std::invalid_argument, worded without a path, for bytes that are not a state
  // of this class or of `savedClassId` (a class it replaces), or that it refuses.
  virtual void setState(std::span<const std::uint8_t> state,
                        const std::string& savedClassId) = 0;

  // A run: why the plugin will not run at this rate and block, or nothing once it runs.
  virtual std::optional<std::string> start(const PrepareInfo& info) = 0;
  virtual void stop() noexcept = 0;
  // The frames its output lags its input, as it last said.
  virtual std::uint32_t latency() = 0;

  // The processing thread's. A block is: beginBlock(), its notes and steps in frame
  // order, then process().
  virtual void beginBlock() noexcept = 0;
  // A note-on, a note-off or a key's pressure, at a frame of the block.
  virtual void note(std::uint32_t frame, const MidiMsg& message) noexcept = 0;
  // From `frame` on the param is `value`, having been `before` until then.
  virtual void paramStep(PluginParamId id, std::uint32_t frame, double before,
                         double value) noexcept = 0;
  // The same for an instrument control, normalized: through the plugin's own mapping.
  virtual void controlStep(InstrumentControl control, std::uint32_t frame, double before,
                           double value) noexcept = 0;
  // Runs the block on the main buses' channels, as many as arrange() returned. False
  // when the plugin failed; it then wrote nothing that counts.
  virtual bool process(std::uint32_t frames, std::uint64_t streamFrame,
                       std::span<float* const> in,
                       std::span<float* const> out) noexcept = 0;
  // Events the blocks of a run could not hand over, beyond kPluginEventCapacity in one.
  virtual std::uint64_t dropped() const noexcept = 0;

  // Whether the plugin has a window of its own that openOwnWindow() can open here.
  virtual bool hasOwnWindow() = 0;
  // Opens the plugin's own window into `parent`, a native window handle (an HWND on
  // Windows); null when the plugin has none. Throws std::runtime_error, with a reason
  // that names neither the plugin nor a folder, when it has one that would not open
  // there.
  virtual std::unique_ptr<PluginOwnWindow> openOwnWindow(void* parent) = 0;
};

// A plugin format: how its bundles are read and its classes loaded.
class PluginFormat {
public:
  virtual ~PluginFormat() = default;
  virtual std::string_view name() const = 0;
  // The folders this system installs the format's bundles in, in the order a class
  // installed in two is found: for VST3, the user's own folder, then the shared one.
  virtual std::vector<std::filesystem::path> folders() const = 0;
  // Whether a file or folder is one of the format's bundles, by its name alone.
  virtual bool isBundle(const std::filesystem::path& path) const = 0;
  // Every plugin class the bundle holds. Throws std::invalid_argument with a reason
  // that names the bundle by its file name alone.
  virtual std::vector<PluginClass> classes(const std::filesystem::path& bundle) const = 0;
  // Loads the class `classId` from the bundle, telling `host` its news. Throws
  // std::invalid_argument with a reason that names no folder.
  virtual std::unique_ptr<PluginInstance> load(const std::filesystem::path& bundle,
                                               const std::string& classId,
                                               PluginHost& host) const = 0;
};

// The formats this build has, in the fixed order a name is looked up in: VST3 first.
// Empty in a build without one, such as the web build.
std::span<const PluginFormat* const> pluginFormats();

// Where a class a reference names is installed. Never saved: a project holds the
// reference alone (ADR-0013).
struct InstalledPlugin {
  const PluginFormat* format = nullptr;
  std::filesystem::path bundle;
  std::string classId; // the installed class's own, which may replace the saved one
};

// Finds the installed class for a saved reference: the apps pass the plugin list, tests
// one over the fixture folder.
class PluginResolver {
public:
  virtual ~PluginResolver() = default;
  // By the reference's class id, or a class that lists it among the ids it replaces;
  // nothing when no such class is installed.
  virtual std::optional<InstalledPlugin> find(const PluginReference& wanted) const = 0;
};

// Handles the window messages waiting for the calling thread, which plugins post to
// themselves: the apps call it between commands on the thread that made their plugins.
// It returns once none is waiting. Elsewhere than Windows it does nothing yet.
void pumpPluginMessages();

} // namespace modular::nodes
