#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "modular/Graph.h"
#include "modular/nodes/PluginList.h"
#include "modular/nodes/PluginNode.h"

// The plugin list, tested through the real scan helper (MODULAR_PLUGIN_SCAN) over
// folders of Modular's own fixture plugins, copied from the build into a folder of the
// case's own: no test scans or writes the user's folders. Expected class ids are the
// fixtures' own (tests/fixtures/plugins/Fixture.h: "moduTest", the fixture's number and
// 1 for its processor), as VST3 prints them.

using namespace modular;
using namespace modular::nodes;
namespace fs = std::filesystem;

namespace doctest {
template <>
struct StringMaker<std::vector<SkippedBundle>> {
  static String convert(const std::vector<SkippedBundle>& skipped) {
    std::string text = "{";
    for (const auto& one : skipped) {
      const auto bundle = one.bundle.u8string();
      text += "\n  " + std::string(bundle.begin(), bundle.end()) + ": " + one.reason;
    }
    return (text + " }").c_str();
  }
};
} // namespace doctest

namespace {

constexpr std::string_view kTestSynthId = "6D6F6475546573740000000100000001";
constexpr std::string_view kTestDelayId = "6D6F6475546573740000000200000001";
constexpr std::string_view kTestGainId = "6D6F6475546573740000000300000001";
constexpr std::string_view kTestMonoId = "6D6F6475546573740000000400000001";

// A folder of the case's own: plugins installed in it, and the list's file.
class Machine {
public:
  Machine() {
    if (!fs::create_directories(plugins()))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Machine() {
    std::error_code error;
    fs::remove_all(root_, error);
  }
  Machine(const Machine&) = delete;
  Machine& operator=(const Machine&) = delete;

  fs::path plugins() const { return root_ / "plugins"; }
  PluginPlaces places() const { return {{plugins()}, root_ / "app data" / "list.txt"}; }

  // Installs a fixture's bundle, "TestSynth.vst3", by copying it from the build into
  // the plugins folder, or a folder in it; returns where it went.
  fs::path install(std::string_view bundle, const fs::path& into = {}) const {
    fs::path from = fs::path(MODULAR_PLUGIN_FIXTURES) / bundle;
    if (!fs::exists(from)) from = fs::path(MODULAR_PLUGIN_SCAN_FIXTURES) / bundle;
    const fs::path to = plugins() / into / bundle;
    fs::create_directories(to.parent_path());
    fs::copy(from, to, fs::copy_options::recursive);
    return to;
  }

  // Puts back a bundle's library as an update of the plugin may: a file of the same
  // size, with a time older than the one it replaces and than the bundle's folders.
  void touch(std::string_view bundle) const {
    const auto name = fs::path(bundle).filename();
    const auto library = plugins() / bundle / "Contents" / "x86_64-win" / name;
    fs::last_write_time(library, fs::last_write_time(library) - std::chrono::hours(24));
  }

  // Bundles as a test names them: their paths in the plugins folder.
  std::string shown(const std::vector<fs::path>& bundles) const {
    std::string text;
    for (const auto& bundle : bundles) {
      const auto name = bundle.lexically_relative(plugins()).generic_u8string();
      text += (text.empty() ? "" : " ") + std::string(name.begin(), name.end());
    }
    return text;
  }

private:
  fs::path root_ =
      fs::temp_directory_path() /
      ("modular-plugin-list-" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
};

// The two variables a test sets, unset while it runs and put back as they were after.
class Variables {
public:
  Variables() {
    for (const auto* name : kNames) {
      const char* value = std::getenv(name);
      kept_.push_back(value ? std::optional<std::string>(value) : std::nullopt);
      _putenv_s(name, "");
    }
  }
  ~Variables() {
    for (std::size_t i = 0; i < std::size(kNames); ++i)
      _putenv_s(kNames[i], kept_[i].value_or("").c_str());
  }
  Variables(const Variables&) = delete;
  Variables& operator=(const Variables&) = delete;

private:
  static constexpr const char* kNames[] = {"MODULAR_PLUGIN_FOLDERS",
                                           "MODULAR_PLUGIN_LIST"};
  std::vector<std::optional<std::string>> kept_;
};

PluginList listOn(const Machine& machine) {
  return PluginList(machine.places(), MODULAR_PLUGIN_SCAN);
}

// Every field of every entry, a line each, as a test compares two lists.
std::string listed(const PluginList& list) {
  std::string text;
  for (const auto& entry : list.entries()) {
    const auto& r = entry.plugin.reference;
    const auto bundle = entry.bundle.u8string();
    text += r.format + " " + r.classId + " " + r.bundle + " " + r.name + " " + r.vendor +
            " " + r.version + " " +
            (entry.plugin.kind == PluginKind::kInstrument ? "instrument" : "effect") +
            (entry.ownWindow ? " window" : " no-window") + " at " +
            std::string(bundle.begin(), bundle.end());
    for (const auto& id : entry.plugin.replaces) text += " replaces " + id;
    text += "\n";
  }
  return text;
}

const PluginListEntry& entryNamed(const PluginList& list, std::string_view name) {
  for (const auto& entry : list.entries())
    if (entry.plugin.reference.name == name) return entry;
  throw std::runtime_error("no entry named " + std::string(name));
}

} // namespace

TEST_CASE("a start lists every class of the fixtures with its fields") {
  Machine machine;
  for (const auto* bundle : {"TestSynth.vst3", "TestDelay.vst3", "TestGain.vst3",
                             "TestMono.vst3"})
    machine.install(bundle);
  auto list = listOn(machine);
  list.scan();

  REQUIRE(list.entries().size() == 4);
  CHECK(list.skipped().empty());
  const struct {
    std::string_view name, id, bundle;
    PluginKind kind;
  } expected[] = {
      {"Test Delay", kTestDelayId, "TestDelay.vst3", PluginKind::kEffect},
      {"Test Gain", kTestGainId, "TestGain.vst3", PluginKind::kEffect},
      {"Test Mono", kTestMonoId, "TestMono.vst3", PluginKind::kEffect},
      {"Test Synth", kTestSynthId, "TestSynth.vst3", PluginKind::kInstrument},
  };
  for (std::size_t i = 0; i < std::size(expected); ++i) {
    CAPTURE(expected[i].name);
    const auto& entry = list.entries()[i]; // in the order of their bundles' paths
    CHECK(entry.plugin.reference.format == "VST3");
    CHECK(entry.plugin.reference.classId == expected[i].id);
    CHECK(entry.plugin.reference.bundle == expected[i].bundle);
    CHECK(entry.plugin.reference.name == expected[i].name);
    CHECK(entry.plugin.reference.vendor == "Modular Tests");
    CHECK(entry.plugin.reference.version == "1.0.0");
    CHECK(entry.plugin.kind == expected[i].kind);
    CHECK(entry.bundle == machine.plugins() / expected[i].bundle);
  }
  // Of the fixtures only Test Synth has a window of its own (plugin-hosting 05).
  CHECK(entryNamed(list, "Test Synth").ownWindow);
  for (const auto* name : {"Test Delay", "Test Gain", "Test Mono"})
    CHECK_FALSE(entryNamed(list, name).ownWindow);
}

TEST_CASE("a bundle that is no plugin, crashes its scan or hangs it is skipped and "
          "named, and the rest are listed") {
  Machine machine;
  for (const auto* bundle : {"CrashesOnScan.vst3", "HangsOnScan.vst3", "NotAPlugin.vst3",
                             "TestSynth.vst3"})
    machine.install(bundle);
  auto list = listOn(machine);
  const auto started = std::chrono::steady_clock::now();
  list.scan();
  const auto took = std::chrono::steady_clock::now() - started;

  REQUIRE(list.entries().size() == 1);
  CHECK(list.entries()[0].plugin.reference.name == "Test Synth");
  const std::vector<SkippedBundle> skipped = {
      {machine.plugins() / "CrashesOnScan.vst3",
       "CrashesOnScan.vst3 crashed its scan (exception 0xC0000005)"},
      {machine.plugins() / "HangsOnScan.vst3", "HangsOnScan.vst3 took longer than 10 s "
                                               "to scan"},
      {machine.plugins() / "NotAPlugin.vst3",
       "NotAPlugin.vst3 is not a plugin: it has no plugin factory"},
  };
  CHECK(list.skipped() == skipped);
  // Hangs on scan was given its 10 s and no more than a few beyond.
  CHECK(took >= std::chrono::seconds(10));
  CHECK(took < std::chrono::seconds(20));
}

TEST_CASE("a second start scans nothing, and lists and skips what the first found") {
  Machine machine;
  for (const auto* bundle : {"CrashesOnScan.vst3", "NotAPlugin.vst3", "TestGain.vst3",
                             "TestSynth.vst3"})
    machine.install(bundle);
  auto first = listOn(machine);
  CHECK(first.scan().size() == 4);
  REQUIRE(first.entries().size() == 2);
  REQUIRE(first.skipped().size() == 2);
  CHECK(first.scan().empty());

  auto second = listOn(machine); // the next start, reading the list's file
  CHECK(listed(second) == listed(first));
  CHECK(second.skipped() == first.skipped());
  CHECK(second.scan().empty());
  CHECK(listed(second) == listed(first));
  CHECK(second.skipped() == first.skipped());
}

TEST_CASE("a start scans the bundles installed or changed since the last, and forgets "
          "those removed") {
  Machine machine;
  machine.install("TestDelay.vst3");
  machine.install("TestSynth.vst3");
  listOn(machine).scan();

  // Since then: two installed, one of them in a vendor's folder; one updated; one
  // removed.
  machine.install("TestGain.vst3");
  machine.install("TestMono.vst3", "Vendor");
  machine.touch("TestSynth.vst3");
  fs::remove_all(machine.plugins() / "TestDelay.vst3");
  auto list = listOn(machine);
  CHECK(machine.shown(list.scan()) ==
        "TestGain.vst3 TestSynth.vst3 Vendor/TestMono.vst3");

  std::vector<std::string> names;
  for (const auto& entry : list.entries()) names.push_back(entry.plugin.reference.name);
  CHECK(names == std::vector<std::string>{"Test Gain", "Test Synth", "Test Mono"});
  CHECK(entryNamed(list, "Test Mono").bundle ==
        machine.plugins() / "Vendor" / "TestMono.vst3");
  CHECK(listOn(machine).scan().empty());
}

TEST_CASE("a skipped bundle stays skipped until a rescan, which scans every bundle "
          "again") {
  Machine machine;
  for (const auto* bundle : {"CrashesOnScan.vst3", "NotAPlugin.vst3", "TestSynth.vst3"})
    machine.install(bundle);
  listOn(machine).scan();

  auto list = listOn(machine);
  const auto skipped = list.skipped();
  REQUIRE(skipped.size() == 2);
  CHECK(list.scan().empty());
  CHECK(list.skipped() == skipped);

  CHECK(machine.shown(list.rescan()) ==
        "CrashesOnScan.vst3 NotAPlugin.vst3 TestSynth.vst3");
  CHECK(list.skipped() == skipped);
  CHECK(list.entries().size() == 1);

  // A skipped bundle that changes, as when its plugin is updated, is new to a start.
  machine.touch("NotAPlugin.vst3");
  CHECK(machine.shown(listOn(machine).scan()) == "NotAPlugin.vst3");
}

TEST_CASE("a file that is no list is read as an empty one, and a helper that will not "
          "start changes nothing") {
  Machine machine;
  machine.install("TestSynth.vst3");
  fs::create_directories(machine.places().file.parent_path());
  {
    std::ofstream file(machine.places().file, std::ios::binary);
    file << "modular.plugin-list/1\nbundle\tVST3\n";
  }
  auto list = listOn(machine);
  CHECK(list.entries().empty());
  CHECK(machine.shown(list.scan()) == "TestSynth.vst3");
  CHECK(listOn(machine).entries().size() == 1);

  machine.touch("TestSynth.vst3");
  PluginList helperless(machine.places(), machine.plugins() / "no-such-helper.exe");
  CHECK_THROWS_WITH_AS(helperless.scan(), "plugin list: the scan helper will not start",
                       std::runtime_error);
  CHECK(helperless.entries().size() == 1);
  CHECK(listOn(machine).entries().size() == 1);
}

TEST_CASE("the list finds a saved class by its id or by an id it replaces, and a node "
          "loads what it finds") {
  Machine machine;
  machine.install("TestGain.vst3");
  machine.install("TestSynth.vst3");
  auto list = listOn(machine);
  list.scan();

  const PluginReference synth = {"VST3",          std::string(kTestSynthId),
                                 "TestSynth.vst3", "Test Synth",
                                 "Modular Tests", "1.0.0"};
  auto found = list.find(synth);
  REQUIRE(found);
  CHECK(found->format == pluginFormats().front());
  CHECK(found->bundle == machine.plugins() / "TestSynth.vst3");
  CHECK(found->classId == kTestSynthId);

  // Test Gain's moduleinfo.json says it replaces the id an older Test Gain had.
  CHECK(entryNamed(list, "Test Gain").plugin.replaces ==
        std::vector<std::string>{"6D6F6475546573740000000300000009"});
  CHECK(entryNamed(list, "Test Synth").plugin.replaces.empty());
  const PluginReference olderGain = {"VST3",      "6d6f6475546573740000000300000009",
                                     "Gain.vst3", "Test Gain (old)",
                                     "Modular Tests", "0.9"};
  found = list.find(olderGain);
  REQUIRE(found);
  CHECK(found->bundle == machine.plugins() / "TestGain.vst3");
  CHECK(found->classId == kTestGainId);

  CHECK_FALSE(list.find({"VST3", "6D6F6475546573740000000900000001", "", "", "", ""}));
  CHECK_FALSE(list.find({"CLAP", std::string(kTestSynthId), "", "", "", ""}));

  // The list is the resolver a plugin node asks.
  Graph graph;
  auto& node = static_cast<PluginNode&>(
      graph.node(graph.addNode<PluginNode>(list, PluginSetup{olderGain})));
  CHECK(node.loaded());
  CHECK(node.reference().classId == kTestGainId);
  CHECK(node.reference().name == "Test Gain");
}

TEST_CASE("a name finds its class, a vendor or a format choosing between plugins of "
          "one name") {
  Machine machine;
  // A list an earlier start kept, of made-up plugins this machine does not have.
  const auto at = [&](std::string_view bundle) {
    const auto path = (machine.plugins() / bundle).generic_u8string();
    return std::string(path.begin(), path.end());
  };
  fs::create_directories(machine.places().file.parent_path());
  {
    std::ofstream file(machine.places().file, std::ios::binary);
    file << "modular.plugin-list/1\n"
         << "bundle\tVST3\t" << at("Echo.vst3") << "\t1\t2\n"
         << "class\tVST3\tAC0E0000000000000000000000000001\tEcho.vst3\tEcho\tAcme\t2.0"
            "\teffect\tno-window\n"
         << "bundle\tVST3\t" << at("Beta/Echo.vst3") << "\t1\t2\n"
         << "class\tVST3\tBE7A0000000000000000000000000001\tEcho.vst3\tEcho\tBeta\t1.1"
            "\teffect\twindow\n"
         << "bundle\tCLAP\t" << at("Pad.clap") << "\t1\t2\n"
         << "class\tCLAP\tcom.acme.pad\tPad.clap\tPad\tAcme\t1.0\tinstrument\twindow\n"
         << "bundle\tVST3\t" << at("Pad.vst3") << "\t1\t2\n"
         << "class\tVST3\tAC0E0000000000000000000000000002\tPad.vst3\tPad\tAcme\t1.0"
            "\tinstrument\twindow\n"
         << "bundle\tVST3\t" << at("Shared/Pad.vst3") << "\t1\t2\n"
         << "class\tVST3\tAC0E0000000000000000000000000002\tPad.vst3\tPad\tAcme\t0.9"
            "\tinstrument\twindow\n";
  }
  const auto list = listOn(machine);
  REQUIRE(list.entries().size() == 5);

  CHECK_THROWS_WITH_AS(list.named("Echo"),
                       "plugin list: plugins by more than one vendor are named Echo "
                       "(Acme, Beta): name the vendor",
                       std::invalid_argument);
  const auto* echo = list.named("Echo", "Beta");
  REQUIRE(echo);
  CHECK(echo->plugin.reference.classId == "BE7A0000000000000000000000000001");
  CHECK(echo->ownWindow);
  CHECK(list.named("Echo", "Acme")->plugin.reference.version == "2.0");
  CHECK_FALSE(list.named("Echo", "Gamma"));
  CHECK_FALSE(list.named("Reverb"));

  // Pad is listed in a format this build does not have before VST3: VST3 is meant,
  // and of the two bundles holding its class, the first listed.
  const auto* pad = list.named("Pad");
  REQUIRE(pad);
  CHECK(pad->plugin.reference.format == "VST3");
  CHECK(pad->bundle == machine.plugins() / "Pad.vst3");
  CHECK(list.named("Pad", "Acme", "VST3") == pad);
  CHECK_FALSE(list.named("Pad", "", "CLAP"));

  const auto found =
      list.find({"VST3", "ac0e0000000000000000000000000002", "", "", "", ""});
  REQUIRE(found);
  CHECK(found->bundle == machine.plugins() / "Pad.vst3");
}

TEST_CASE("the places are the standard folders and the local application data folder, "
          "unless the two variables name others") {
  const Variables variables; // put back as they were after the case
  REQUIRE(std::getenv("LOCALAPPDATA"));
  REQUIRE(std::getenv("CommonProgramFiles"));
  const fs::path local = std::getenv("LOCALAPPDATA");
  const fs::path common = std::getenv("CommonProgramFiles");
  auto places = pluginPlaces();
  CHECK(places.folders ==
        std::vector<fs::path>{local / "Programs" / "Common" / "VST3", common / "VST3"});
  CHECK(places.file == local / "Modular" / "plugin-list.txt");

  Machine machine;
  const auto a = machine.plugins() / "a", b = machine.plugins() / "b";
  const auto folders = a.string() + ";" + b.string();
  const auto file = (machine.plugins() / "list.txt").string();
  _putenv_s("MODULAR_PLUGIN_FOLDERS", folders.c_str());
  _putenv_s("MODULAR_PLUGIN_LIST", file.c_str());
  places = pluginPlaces();
  CHECK(places.folders == std::vector<fs::path>{a, b});
  CHECK(places.file == fs::path(file));
}
