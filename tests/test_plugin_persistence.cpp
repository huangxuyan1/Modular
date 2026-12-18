#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <cstdint>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"
#include "modular/nodes/PluginNode.h"
#include "modular/nodes/PluginPersistence.h"

// The plugin node's saved form, modular.plugin/1 (docs/graph-persistence.md). The cases
// before the fixture plugins' need no format, so they run in every build, the web
// build's included, where every plugin is missing.

using namespace modular;
using namespace modular::nodes;

namespace {

// A machine with no plugin installed, as every machine is to a build with no format.
class Nowhere : public PluginResolver {
public:
  std::optional<InstalledPlugin> find(const PluginReference&) const override {
    return std::nullopt;
  }
};

// Test Synth as a project names it (tests/fixtures/plugins/TestSynth.cpp).
const PluginReference kSynth = {"VST3", "6D6F6475546573740000000100000001",
                                "TestSynth.vst3", "Test Synth", "Modular Tests",
                                "1.0.0"};

// Made-up bytes a missing plugin keeps as its state.
const std::vector<std::uint8_t> kKeptState = {'V', 'S', 'T', '3', 0, 1, 2, 3, 0xfe, 0xff};

std::string save(const Workspace& workspace, const PluginResolver& resolver) {
  std::ostringstream out;
  saveGraph(workspace, out, pluginCodecs(resolver));
  return out.str();
}

// Text as the container quotes it.
std::string quoted(const std::string& text) {
  std::ostringstream out;
  out << std::quoted(text);
  return out.str();
}

Workspace open(const std::string& text, const PluginResolver& resolver) {
  std::istringstream in(text);
  return openGraph(in, pluginCodecs(resolver));
}

PluginNode& pluginAt(Workspace& workspace, NodeId id) {
  return static_cast<PluginNode&>(workspace.graph().node(id));
}

} // namespace

TEST_CASE("a missing plugin saves what it was given and reopens with it, byte for byte") {
  const Nowhere nowhere;
  Workspace workspace;
  PluginSetup setup;
  setup.reference = kSynth;
  setup.kind = PluginKind::kInstrument;
  setup.state = kKeptState;
  setup.paramInputs = {1, 5};
  const NodeId id = workspace.graph().addNode<PluginNode>(nowhere, setup);
  pluginAt(workspace, id).setParam(1, 0.25);

  const auto saved = save(workspace, nowhere);
  // The saved form's own lines, which the container quotes as a node's settings.
  const std::string settings =
      "plugin \"VST3\" \"6D6F6475546573740000000100000001\" \"TestSynth.vst3\" "
      "\"Test Synth\" \"Modular Tests\" \"1.0.0\"\n"
      "state 10\n"
      "inputs 2 1 5\n"
      "values 1 1 0.25\n"
      "preset \"\"\n"
      "moved 0\n";
  const std::string expected = R"(MODULAR_GRAPH 3
NEXT 13
NODES 1
NODE 12 "modular.plugin/1"
SETTINGS )" + quoted(settings) + R"(
CONTENT "5653543300010203feff"
INPUTS 10
PORT 1 2 2 0 "midi"
PORT 2 1 3 0 "sustain"
PORT 3 1 3 0 "mod-wheel"
PORT 4 1 3 0 "volume"
PORT 5 1 3 0 "pan"
PORT 6 1 3 0 "expression"
PORT 7 1 3 0 "pitch-bend"
PORT 8 1 3 0 "pressure"
PORT 9 1 3 0 "param 1"
PORT 10 1 3 0 "param 5"
OUTPUTS 1
PORT 11 0 0 2 "out"
WIRES 0
ANNOTATIONS 0
END
)";
  CHECK(saved == expected);

  auto reopened = open(saved, nowhere);
  auto& node = pluginAt(reopened, id);
  CHECK_FALSE(node.loaded());
  CHECK(node.warnings() ==
        std::vector<std::string>{"cannot find Test Synth (Modular Tests 1.0.0)"});
  CHECK(node.reference() == kSynth);
  CHECK(node.kind() == PluginKind::kInstrument);
  CHECK(node.channels() == 2);
  CHECK(node.state() == kKeptState);
  CHECK(node.paramInputs() == std::vector<PluginParamId>{1, 5});
  CHECK(node.paramInput(5) == 10);
  CHECK(node.paramValue(1) == 0.25);
  CHECK(save(reopened, nowhere) == saved);
}

#ifdef MODULAR_VST3

// The cases on Modular's own fixture plugins (tests/fixtures/plugins/), in a build with
// the VST3 format.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "PluginFixtures.h"

using modular::test::FixtureResolver;

namespace {

constexpr PluginParamId kLevel = 1;            // Test Synth's
constexpr PluginParamId kGain = 1, kBypass = 2; // Test Gain's

PluginSetup setupOf(const FixtureResolver& fixtures, std::string_view name) {
  PluginSetup setup;
  setup.reference = fixtures.reference(name);
  return setup;
}

// Calls one of the fixtures' hooks (tests/fixtures/plugins/Fixture.h) in a bundle a node
// loaded, standing in for a person at the plugin's own window.
template <class... Args>
void hook(const FixtureResolver& fixtures, const char* bundle, const char* name,
          Args... args) {
  const auto library = fixtures.bundle(bundle) / "Contents" / "x86_64-win" / bundle;
  HMODULE module = LoadLibraryW(library.c_str());
  REQUIRE(module != nullptr);
  using Hook = void (*)(Args...);
  const auto call =
      reinterpret_cast<Hook>(reinterpret_cast<void*>(GetProcAddress(module, name)));
  REQUIRE(call != nullptr);
  call(args...);
  FreeLibrary(module);
}

// The settings Save wrote for the node with this id in a saved file.
std::string settingsIn(const std::string& file, NodeId id) {
  std::istringstream in(file);
  std::string word;
  while (in >> word)
    if (word == "NODE") {
      NodeId at = 0;
      std::string kind, settings;
      in >> at >> std::quoted(kind) >> word >> std::quoted(settings);
      if (at == id) return settings;
    }
  FAIL("no node " << id);
  return {};
}

} // namespace

TEST_CASE("the sound sheet lists each param moved from its default in the plugin's words") {
  const FixtureResolver fixtures;
  Workspace workspace;
  const NodeId id =
      workspace.graph().addNode<PluginNode>(fixtures, setupOf(fixtures, "Test Gain"));
  auto& gain = pluginAt(workspace, id);
  CHECK(gain.sheet() == PluginSheet{}); // as its maker set it

  gain.setParam(kGain, 0.25);
  CHECK(gain.sheet() ==
        PluginSheet{"", {{kGain, "Gain", 0.25, "-6.0 dB"}}}); // Bypass is at its default
  CHECK(settingsIn(save(workspace, fixtures), id).ends_with(
      "preset \"\"\nmoved 1\nparam 1 \"Gain\" 0.25 \"-6.0 dB\"\n"));

  // A knob a person turns in the plugin's own window, which no value set says.
  hook(fixtures, "TestGain.vst3", "ModularFixtureTouch", 1u, 0.125);
  CHECK(gain.sheet() == PluginSheet{"", {{kGain, "Gain", 0.125, "-12.0 dB"}}});
  CHECK(settingsIn(save(workspace, fixtures), id).ends_with(
      "moved 1\nparam 1 \"Gain\" 0.125 \"-12.0 dB\"\n"));
}

#endif
