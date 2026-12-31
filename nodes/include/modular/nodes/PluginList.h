#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "PluginFormat.h"

// The plugin list (docs/node-io.md#the-plugin-list): the plugin classes installed on
// this machine, found by a scan that runs each bundle in a helper program, and kept in
// a file outside any project that every app shares. It is the resolver the apps hand a
// plugin node. Portable C++: only the formats behind the seam load bundles.

namespace modular::nodes {

// One plugin class the scan found.
struct PluginListEntry {
  PluginClass plugin;           // its reference, its kind and the ids it replaces
  std::filesystem::path bundle; // where it is installed, on this machine alone
  bool ownWindow = false;       // whether it has a window of its own to open
};

// What the scan could not list, and why: a whole bundle, or one class of it.
struct SkippedBundle {
  std::filesystem::path bundle;
  std::string reason; // "Synth.vst3 took longer than 10 s to scan"

  bool operator==(const SkippedBundle&) const = default;
};

// Where the list looks for bundles and where it keeps itself.
struct PluginPlaces {
  std::vector<std::filesystem::path> folders; // searched, with their subfolders
  std::filesystem::path file;                 // the list's own file
};

// The places the apps use: each format's standard folders, in the formats' order,
// and plugin-list.txt in a Modular folder in the user's local application data
// folder. For tests and scripts only, two variables replace them when set:
// MODULAR_PLUGIN_FOLDERS the folders (separated as in PATH) and MODULAR_PLUGIN_LIST
// the file. Throws std::runtime_error when there is no such folder to keep it in.
PluginPlaces pluginPlaces();

// How long one run of the scan helper may take before its bundle is skipped.
inline constexpr std::chrono::seconds kPluginScanLimit{10};

class PluginList final : public PluginResolver {
public:
  // Reads the list kept in places.file, if there is one: a file that is no list is
  // read as an empty one, which the next scan rewrites. `helper` is the scan helper,
  // the plugin_scan program.
  PluginList(PluginPlaces places, std::filesystem::path helper);

  // What a start does: scans each bundle in the folders that is new, or whose files
  // changed (by modified time and size) since its last scan, skipped or not; keeps
  // what it knew of the others, and drops those no longer there. Each bundle is
  // scanned by one run of the helper: one that crashes, fails or runs past
  // kPluginScanLimit leaves its bundle skipped. Writes the list's file and returns
  // the bundles it scanned. Throws std::runtime_error when the helper will not start,
  // leaving the list as it was, or when the file cannot be written, the list in
  // memory then being the scan's.
  std::vector<std::filesystem::path> scan();
  // Scans every bundle in the folders again, those skipped included.
  std::vector<std::filesystem::path> rescan();

  // Every class listed, bundle by bundle in the order found: folder by folder, each
  // folder's bundles by their paths, each bundle's classes in its own order.
  const std::vector<PluginListEntry>& entries() const { return entries_; }
  // What the scans could not list, in the same order.
  const std::vector<SkippedBundle>& skipped() const { return skipped_; }

  // The class a saved reference names, in its format: one with its class id, else one
  // listing that id among those it replaces; of several, the first listed. Nothing
  // when none is listed, or its format is not in this build.
  std::optional<InstalledPlugin> find(const PluginReference& wanted) const override;

  // The class a command line names: by name, with a vendor or format to choose
  // between plugins of the same name. With no format, the first format in the fixed
  // order (pluginFormats()) that has one; of several in a format, the first listed.
  // Null when none matches. Throws std::invalid_argument when plugins by different
  // vendors match and no vendor was given.
  const PluginListEntry* named(std::string_view name, std::string_view vendor = {},
                               std::string_view format = {}) const;

private:
  // What a bundle's files were when it was last scanned.
  struct Signature {
    std::uint64_t modified = 0; // each file's modified time and place, digested
    std::uint64_t size = 0;     // the sizes of its files together
    bool operator==(const Signature&) const = default;
  };
  // A bundle as its last scan found it.
  struct Scanned {
    std::string format;
    std::filesystem::path bundle;
    Signature signature;
    std::vector<PluginListEntry> classes;
    std::vector<std::string> skipped; // why it, or a class of it, was skipped
  };

  static Signature signatureOf(const std::filesystem::path& bundle);
  std::vector<std::filesystem::path> scanBundles(bool all);
  Scanned scanOne(std::string format, std::filesystem::path bundle,
                  Signature signature) const;
  void flatten();
  void read();
  void write() const;

  PluginPlaces places_;
  std::filesystem::path helper_;
  std::vector<Scanned> bundles_; // every bundle the list knows, in order
  std::vector<PluginListEntry> entries_;
  std::vector<SkippedBundle> skipped_;
};

// The scan helper's work for one bundle, which the plugin_scan program runs: lists the
// classes `bundle` holds in `format`, loads each to ask whether it has a window of its
// own, and writes what it found to `out` for the list to read. Returns the program's
// exit code: 0 once `out` is written, what it skipped included, else one of these.
int scanPluginBundle(std::string_view format, const std::filesystem::path& bundle,
                     const std::filesystem::path& out);
// The helper's own exit codes beside 0: asked wrongly (other arguments, or a format
// this build lacks), or unable to write what it found. Neither is 3, which the C
// runtime's abort() exits with.
inline constexpr int kPluginScanMisused = 64;
inline constexpr int kPluginScanUnwritten = 65;

} // namespace modular::nodes
