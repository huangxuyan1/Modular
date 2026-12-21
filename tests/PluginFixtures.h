#pragma once

// A resolver over Modular's fixture plugins (tests/fixtures/plugins/), which the build
// puts under MODULAR_PLUGIN_FIXTURES: what the plugin list is to the apps, for tests.
// It reads each bundle in the folder through the build's first format, VST3.

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "modular/nodes/PluginFormat.h"

namespace modular::test {

class FixtureResolver : public nodes::PluginResolver {
public:
  FixtureResolver() : folder_(MODULAR_PLUGIN_FIXTURES) {
    const auto formats = nodes::pluginFormats();
    if (formats.empty()) throw std::logic_error("fixtures: this build has no format");
    format_ = formats.front();
    for (const auto& entry : std::filesystem::directory_iterator(folder_)) {
      if (entry.path().extension() != ".vst3") continue;
      try {
        for (auto& found : format_->classes(entry.path()))
          classes_.push_back({std::move(found), entry.path()});
      } catch (const std::invalid_argument&) {
        // Not a plugin, as a scan would skip it.
      }
    }
  }

  // The fixture whose class has this name, as a project names it.
  nodes::PluginReference reference(std::string_view name) const {
    for (const auto& known : classes_)
      if (known.described.reference.name == name) return known.described.reference;
    throw std::invalid_argument("fixtures: no class named " + std::string(name));
  }

  // A bundle of the folder by its file name, "TestSynth.vst3".
  std::filesystem::path bundle(std::string_view name) const { return folder_ / name; }

  // As a machine where the class is not installed.
  void remove(const std::string& classId) { removed_.insert(classId); }
  // As an installed class that lists `oldId` among the ids it replaces.
  void replace(const std::string& oldId, const std::string& classId) {
    replaced_[oldId] = classId;
  }
  // As a class installed in another bundle, which may not hold it or be no plugin.
  void move(const std::string& classId, std::filesystem::path bundle) {
    moved_[classId] = std::move(bundle);
  }

  std::optional<nodes::InstalledPlugin> find(
      const nodes::PluginReference& wanted) const override {
    auto id = wanted.classId;
    if (const auto by = replaced_.find(id); by != replaced_.end()) id = by->second;
    if (removed_.contains(id)) return std::nullopt;
    if (const auto at = moved_.find(id); at != moved_.end())
      return nodes::InstalledPlugin{format_, at->second, id};
    for (const auto& known : classes_)
      if (known.described.reference.classId == id)
        return nodes::InstalledPlugin{format_, known.bundle, id};
    return std::nullopt;
  }

private:
  struct Known {
    nodes::PluginClass described;
    std::filesystem::path bundle;
  };

  std::filesystem::path folder_;
  const nodes::PluginFormat* format_ = nullptr;
  std::vector<Known> classes_;
  std::set<std::string> removed_;
  std::map<std::string, std::string> replaced_;
  std::map<std::string, std::filesystem::path> moved_;
};

} // namespace modular::test
