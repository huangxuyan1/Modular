#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <future>
#include <optional>
#include <string>

#include "modular/nodes/PluginList.h"

// The editor's plugin list and the picker over it (docs/graph-editor.md#host-a-plugin).
// Built with MODULAR_VST3 alone, as the list is.

namespace modular::editor {

// The plugin list the editor keeps (docs/node-io.md#the-plugin-list), at the places
// pluginPlaces() gives, and its scans. A scan runs on a thread of its own, so the window
// stays responsive: it runs the scan helper once per bundle and loads no plugin in this
// process. The window's thread reads the list; a scan works on a copy, which poll()
// takes once it has ended.
class PluginCatalog {
public:
  // Reads the list kept at pluginPlaces(), to be scanned by plugin_scan beside this
  // program. Never throws: with no place to keep a list there is none, and summary()
  // says why.
  PluginCatalog();
  // Waits for a scan under way, which ends within the helper's time limit per bundle.
  ~PluginCatalog();
  PluginCatalog(const PluginCatalog&) = delete;
  PluginCatalog& operator=(const PluginCatalog&) = delete;

  // Starts a scan of the bundles new or changed since their last scan (PluginList::
  // scan()), unless one is under way or there is no list.
  void scan() { start(false); }
  // The same for every bundle (PluginList::rescan()).
  void rescan() { start(true); }
  // On the window's thread: takes a scan that has ended. True when it took one.
  bool poll();
  bool scanning() const;
  // The list as the last scan left it; null when there is none.
  const nodes::PluginList* list() const;
  // Goes up each time the list changes or a scan starts or ends, so a picker that shows
  // it knows to show it again.
  std::uint64_t generation() const { return generation_; }
  // A line for a person: how many plugins are listed and how many bundles skipped, or
  // that a scan is under way, or the trouble.
  std::wstring summary() const;

private:
  struct Scanned {
    std::optional<nodes::PluginList> list;
    std::string trouble;
  };

  void start(bool everything);

  std::optional<nodes::PluginList> list_;
  std::string trouble_; // why there is no list, or why the last scan failed
  std::future<Scanned> scan_;
  std::uint64_t generation_ = 0;
};

// Opens the picker, modal to `owner`: a box that filters the catalog's plugins by name
// and vendor, the list of those it finds, what the last scan skipped, and a Rescan
// button that scans every bundle again. Returns the plugin chosen, or nothing when the
// person cancels.
std::optional<nodes::PluginClass> pickPlugin(HWND owner, PluginCatalog& catalog);

// The picker's title and its controls, as a person finds them.
inline constexpr wchar_t kPickerTitle[] = L"Choose a plugin";
inline constexpr int kPickerFilter = 1001;
inline constexpr int kPickerList = 1002;
inline constexpr int kPickerNote = 1003;
inline constexpr int kPickerRescan = 1004;

} // namespace modular::editor
