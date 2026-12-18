#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "modular/nodes/PluginList.h"

// The plugin list, tested through the real scan helper (MODULAR_PLUGIN_SCAN) over
// folders of Modular's own fixture plugins, copied from the build into a folder of the
// case's own: no test scans or writes the user's folders. Expected class ids are the
// fixtures' own (tests/fixtures/plugins/Fixture.h: "moduTest", the fixture's number and
// 1 for its processor), as VST3 prints them.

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

  // Writes to a bundle's library, as an update of the plugin does.
  void touch(std::string_view bundle) const {
    const auto name = fs::path(bundle).filename();
    const auto library = plugins() / bundle / "Contents" / "x86_64-win" / name;
    fs::last_write_time(library, fs::last_write_time(library) + std::chrono::hours(1));
  }

  // Bundles as a test names them: their paths in the plugins folder.
  std::string named(const std::vector<fs::path>& bundles) const {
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
  // Test Synth gains a window of its own with ticket 05, whose test checks this flag.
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
  CHECK(machine.named(list.scan()) == "TestGain.vst3 TestSynth.vst3 Vendor/TestMono.vst3");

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

  CHECK(machine.named(list.rescan()) ==
        "CrashesOnScan.vst3 NotAPlugin.vst3 TestSynth.vst3");
  CHECK(list.skipped() == skipped);
  CHECK(list.entries().size() == 1);

  // A skipped bundle that changes, as when its plugin is updated, is new to a start.
  machine.touch("NotAPlugin.vst3");
  CHECK(machine.named(listOn(machine).scan()) == "NotAPlugin.vst3");
}
