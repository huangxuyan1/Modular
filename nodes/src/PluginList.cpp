#include "modular/nodes/PluginList.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "TimedRun.h"

namespace modular::nodes {

namespace fs = std::filesystem;

namespace {

constexpr std::string_view kListHeader = "modular.plugin-list/1";

std::string utf8(const fs::path& path) {
  const auto bytes = path.u8string();
  return {bytes.begin(), bytes.end()};
}

// A path with '/' between its parts, as every system reads it.
std::string genericUtf8(const fs::path& path) {
  const auto bytes = path.generic_u8string();
  return {bytes.begin(), bytes.end()};
}

fs::path pathOf(std::string_view text) {
  return fs::path(std::u8string(text.begin(), text.end()));
}

template <typename Number>
bool number(std::string_view text, Number& value) {
  const char* const last = text.data() + text.size();
  const auto [end, error] = std::from_chars(text.data(), last, value);
  return error == std::errc() && end == last;
}

const PluginFormat* formatNamed(std::string_view name) {
  for (const auto* format : pluginFormats())
    if (format->name() == name) return format;
  return nullptr;
}

// Class ids compared letter for letter, either case: a format spells its own ids in one
// case, and a bundle's list of the ids it replaces, or a project written by hand, may
// use the other.
bool sameId(std::string_view a, std::string_view b) {
  const auto lower = [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  };
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(),
                    [&](char x, char y) { return lower(x) == lower(y); });
}

// A variable of the environment, or nothing when it is unset or empty.
std::optional<fs::path> environment(const char* name) {
#ifdef _WIN32
  const std::wstring wide(name, name + std::char_traits<char>::length(name));
  const DWORD size = GetEnvironmentVariableW(wide.c_str(), nullptr, 0);
  if (size <= 1) return std::nullopt;
  std::wstring value(size, L'\0');
  value.resize(GetEnvironmentVariableW(wide.c_str(), value.data(), size));
  return fs::path(value);
#else
  const char* value = std::getenv(name);
  if (!value || !*value) return std::nullopt;
  return fs::path(value);
#endif
}

// Where the system keeps an app's own data for this user on this machine.
fs::path localApplicationData() {
#if defined(_WIN32)
  if (auto folder = environment("LOCALAPPDATA")) return *folder;
#elif defined(__APPLE__)
  if (auto home = environment("HOME")) return *home / "Library" / "Application Support";
#else
  if (auto data = environment("XDG_DATA_HOME")) return *data;
  if (auto home = environment("HOME")) return *home / ".local" / "share";
#endif
  throw std::runtime_error("plugin list: no local application data folder to keep it in");
}

// ---- The lines the helper writes and the list keeps: fields split by tabs, with
// tabs, line ends and backslashes escaped within a field.

std::string escaped(std::string_view text) {
  std::string out;
  for (const char c : text) switch (c) {
      case '\\': out += "\\\\"; break;
      case '\t': out += "\\t"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      default: out += c;
    }
  return out;
}

std::optional<std::string> unescaped(std::string_view text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] != '\\') {
      out += text[i];
      continue;
    }
    if (++i == text.size()) return std::nullopt;
    switch (text[i]) {
      case '\\': out += '\\'; break;
      case 't': out += '\t'; break;
      case 'n': out += '\n'; break;
      case 'r': out += '\r'; break;
      default: return std::nullopt;
    }
  }
  return out;
}

std::string joined(const std::vector<std::string>& fields) {
  std::string line;
  for (const auto& field : fields) {
    if (!line.empty()) line += '\t';
    line += escaped(field);
  }
  return line;
}

// A line's fields, or nothing for a line that is not one.
std::optional<std::vector<std::string>> fieldsOf(std::string_view line) {
  if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  std::vector<std::string> fields;
  for (;;) {
    const auto tab = line.find('\t');
    auto field = unescaped(line.substr(0, tab));
    if (!field) return std::nullopt;
    fields.push_back(std::move(*field));
    if (tab == std::string_view::npos) return fields;
    line.remove_prefix(tab + 1);
  }
}

// class <format> <class id> <bundle> <name> <vendor> <version> <kind> <window>
//       <replaced id>...
std::string classLine(const PluginClass& plugin, bool ownWindow) {
  const auto& reference = plugin.reference;
  std::vector<std::string> fields = {"class",          reference.format,
                                     reference.classId, reference.bundle,
                                     reference.name,    reference.vendor,
                                     reference.version,
      plugin.kind == PluginKind::kInstrument ? "instrument" : "effect",
      ownWindow ? "window" : "no-window"};
  fields.insert(fields.end(), plugin.replaces.begin(), plugin.replaces.end());
  return joined(fields);
}

std::optional<PluginListEntry> entryOf(std::vector<std::string> fields) {
  if (fields.size() < 9 || fields[0] != "class") return std::nullopt;
  PluginListEntry entry;
  entry.plugin.reference = {fields[1], fields[2], fields[3],
                            fields[4], fields[5], fields[6]};
  if (fields[7] == "instrument")
    entry.plugin.kind = PluginKind::kInstrument;
  else if (fields[7] != "effect")
    return std::nullopt;
  if (fields[8] == "window")
    entry.ownWindow = true;
  else if (fields[8] != "no-window")
    return std::nullopt;
  entry.plugin.replaces.assign(std::make_move_iterator(fields.begin() + 9),
                               std::make_move_iterator(fields.end()));
  return entry;
}

// Takes a `class` or a `skipped` line into what a scan of `bundle` found; false for
// any other line.
bool take(std::vector<std::string> fields, const fs::path& bundle,
          std::vector<PluginListEntry>& classes, std::vector<std::string>& skipped) {
  if (fields.size() == 2 && fields[0] == "skipped") {
    skipped.push_back(std::move(fields[1]));
    return true;
  }
  auto entry = entryOf(std::move(fields));
  if (!entry) return false;
  entry->bundle = bundle;
  classes.push_back(std::move(*entry));
  return true;
}

// Reads what the helper wrote of `bundle`: false when it did not finish writing it.
bool readFound(const fs::path& file, const fs::path& bundle,
               std::vector<PluginListEntry>& classes, std::vector<std::string>& skipped) {
  std::ifstream in(file, std::ios::binary);
  std::string line;
  while (std::getline(in, line)) {
    auto fields = fieldsOf(line);
    if (!fields || fields->empty()) return false;
    if (fields->size() == 1 && (*fields)[0] == "end") return true;
    if (!take(std::move(*fields), bundle, classes, skipped)) return false;
  }
  return false;
}

// FNV-1a: a text's 64-bit digest.
std::uint64_t textDigest(std::string_view text) {
  std::uint64_t digest = 0xcbf29ce484222325u;
  for (const char c : text)
    digest = (digest ^ static_cast<unsigned char>(c)) * 0x100000001b3u;
  return digest;
}

// SplitMix64's finalizer: every bit of the result depends on every bit of `x`.
std::uint64_t mixed(std::uint64_t x) {
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9u;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebu;
  return x ^ (x >> 31);
}

// Sixteen random hex digits, for a file name no other run is using.
std::string randomName() {
  std::random_device random;
  char name[17];
  std::snprintf(name, sizeof name, "%08x%08x", random(), random());
  return name;
}

// Tells a plugin loaded only to be looked at nothing it would act on.
class Unheard final : public PluginHost {
public:
  void edited(const PluginEdit&) override {}
  void restartWanted() override {}
};

} // namespace

// ---- The list

PluginPlaces pluginPlaces() {
  PluginPlaces places;
  if (const auto folders = environment("MODULAR_PLUGIN_FOLDERS")) {
#ifdef _WIN32
    constexpr fs::path::value_type kSeparator = L';';
#else
    constexpr fs::path::value_type kSeparator = ':';
#endif
    const auto& text = folders->native();
    for (std::size_t from = 0; from <= text.size();) {
      auto to = text.find(kSeparator, from);
      if (to == fs::path::string_type::npos) to = text.size();
      if (to > from) places.folders.emplace_back(text.substr(from, to - from));
      from = to + 1;
    }
  } else {
    for (const auto* format : pluginFormats())
      for (auto& folder : format->folders())
        if (std::find(places.folders.begin(), places.folders.end(), folder) ==
            places.folders.end())
          places.folders.push_back(std::move(folder));
  }
  const auto file = environment("MODULAR_PLUGIN_LIST");
  places.file = file ? *file : localApplicationData() / "Modular" / "plugin-list.txt";
  return places;
}

PluginList::PluginList(PluginPlaces places, fs::path helper)
    : places_(std::move(places)), helper_(std::move(helper)) {
  read();
}

std::vector<fs::path> PluginList::scan() { return scanBundles(false); }

std::vector<fs::path> PluginList::rescan() { return scanBundles(true); }

// A bundle is a file or a folder of files. Each file's modified time and its place in
// the bundle go into a digest, and the sizes into a sum, so a file added, removed,
// renamed or written changes one or the other, whichever way its time moves: an
// installer may put back a file with a time older than the one it replaces. Each is
// asked of the file itself, since what a folder's listing says of its files
// (std::filesystem::directory_entry's cache) can lag on Windows until a file is next
// opened, as a scan opens a plugin's library.
PluginList::Signature PluginList::signatureOf(const fs::path& bundle) {
  Signature signature;
  const auto note = [&](const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return;
    const auto size = fs::file_size(path, error);
    if (!error) signature.size += size;
    const auto modified = fs::last_write_time(path, error);
    if (error) return;
    // A sum of each file's share, so the order a folder lists them in does not count.
    const auto place = textDigest(genericUtf8(path.lexically_relative(bundle)));
    const auto time = static_cast<std::uint64_t>(modified.time_since_epoch().count());
    signature.modified += mixed(place ^ mixed(time));
  };
  note(bundle);
  std::error_code error;
  if (!fs::is_directory(bundle, error)) return signature;
  fs::recursive_directory_iterator at(
      bundle, fs::directory_options::skip_permission_denied, error);
  for (; !error && at != fs::recursive_directory_iterator(); at.increment(error))
    note(at->path());
  return signature;
}

std::vector<fs::path> PluginList::scanBundles(bool all) {
  // Every bundle of a format in the folders, folder by folder, each folder's in the
  // order of their paths. A folder that is no bundle is searched, to a depth.
  constexpr int kDeepest = 8;
  std::vector<std::pair<const PluginFormat*, fs::path>> found;
  for (const auto& folder : places_.folders) {
    std::vector<std::pair<const PluginFormat*, fs::path>> here;
    std::error_code error;
    fs::recursive_directory_iterator at(folder,
                                        fs::directory_options::follow_directory_symlink |
                                            fs::directory_options::skip_permission_denied,
                                        error);
    for (; !error && at != fs::recursive_directory_iterator(); at.increment(error)) {
      const PluginFormat* format = nullptr;
      for (const auto* candidate : pluginFormats())
        if (!format && candidate->isBundle(at->path())) format = candidate;
      if (format) {
        here.emplace_back(format, at->path().lexically_normal());
        at.disable_recursion_pending();
      } else if (at.depth() >= kDeepest) {
        at.disable_recursion_pending();
      }
    }
    std::sort(here.begin(), here.end(),
              [](const auto& a, const auto& b) { return a.second < b.second; });
    for (auto& bundle : here)
      if (std::none_of(found.begin(), found.end(),
                       [&](const auto& known) { return known.second == bundle.second; }))
        found.push_back(std::move(bundle));
  }

  // A bundle unchanged since its scan keeps what that found, skipped or not, unless
  // every bundle is scanned again; one no longer found is dropped.
  std::vector<Scanned> next;
  std::vector<fs::path> scanned;
  for (auto& [format, bundle] : found) {
    const std::string name(format->name());
    const auto signature = signatureOf(bundle);
    const auto known = std::find_if(bundles_.begin(), bundles_.end(), [&](const auto& b) {
      return b.format == name && b.bundle == bundle;
    });
    if (!all && known != bundles_.end() && known->signature == signature) {
      next.push_back(*known);
      continue;
    }
    next.push_back(scanOne(name, bundle, signature));
    scanned.push_back(bundle);
  }
  bundles_ = std::move(next);
  flatten();
  write();
  return scanned;
}

// One run of the helper over a bundle, and what it found or why it found nothing.
PluginList::Scanned PluginList::scanOne(std::string format, fs::path bundle,
                                        Signature signature) const {
  Scanned scanned{std::move(format), std::move(bundle), signature, {}, {}};
  const fs::path out =
      fs::temp_directory_path() / ("modular-plugin-scan-" + randomName());
  const auto end = runTimed(helper_, {fs::path(scanned.format), scanned.bundle, out},
                            std::chrono::duration_cast<std::chrono::milliseconds>(
                                kPluginScanLimit));
  if (!end) throw std::runtime_error("plugin list: the scan helper will not start");
  const bool found = end->kind == RunEnd::Kind::kExited && end->code == 0 &&
                     readFound(out, scanned.bundle, scanned.classes, scanned.skipped);
  std::error_code error;
  fs::remove(out, error);
  if (found) return scanned;
  scanned.classes.clear();
  const std::string name = utf8(scanned.bundle.filename());
  if (end->kind == RunEnd::Kind::kTimedOut)
    scanned.skipped = {name + " took longer than " +
                       std::to_string(kPluginScanLimit.count()) + " s to scan"};
  else if (end->kind == RunEnd::Kind::kCrashed)
    scanned.skipped = {name + " crashed its scan (" + crashName(end->code) + ")"};
  else if (end->code != 0)
    scanned.skipped = {name + " failed its scan (exit code " +
                       std::to_string(end->code) + ")"};
  else
    scanned.skipped = {name + " ended its scan before it finished"};
  return scanned;
}

void PluginList::flatten() {
  entries_.clear();
  skipped_.clear();
  for (const auto& bundle : bundles_) {
    entries_.insert(entries_.end(), bundle.classes.begin(), bundle.classes.end());
    for (const auto& reason : bundle.skipped) skipped_.push_back({bundle.bundle, reason});
  }
}

// The list's file:
//
//   modular.plugin-list/1
//   bundle <format> <path> <modified> <size>
//   class ...     each class the bundle's scan listed, as the helper writes it
//   skipped <reason>
//
// with a bundle line for each bundle, in order, followed by what its scan found. The
// file only saves scanning again, so one that is no such list is read as empty.
void PluginList::read() {
  std::ifstream in(places_.file, std::ios::binary);
  std::string line;
  if (!std::getline(in, line)) return;
  if (!line.empty() && line.back() == '\r') line.pop_back();
  if (line != kListHeader) return;
  std::vector<Scanned> bundles;
  while (std::getline(in, line)) {
    auto fields = fieldsOf(line);
    if (!fields || fields->empty()) return;
    if ((*fields)[0] == "bundle" && fields->size() == 5) {
      Scanned bundle{(*fields)[1], pathOf((*fields)[2]).make_preferred(), {}, {}, {}};
      if (!number((*fields)[3], bundle.signature.modified) ||
          !number((*fields)[4], bundle.signature.size))
        return;
      bundles.push_back(std::move(bundle));
      continue;
    }
    if (bundles.empty()) return;
    auto& last = bundles.back();
    if (!take(std::move(*fields), last.bundle, last.classes, last.skipped)) return;
  }
  bundles_ = std::move(bundles);
  flatten();
}

void PluginList::write() const {
  // Written beside the file and then put in its place, so a list is never half
  // written; under a name of its own, as two apps may start at once.
  const auto written = fs::path(places_.file).concat("." + randomName() + ".new");
  std::error_code error;
  const auto failed = [&] {
    fs::remove(written, error);
    throw std::runtime_error("plugin list: cannot write " +
                             utf8(places_.file.filename()));
  };
  fs::create_directories(places_.file.parent_path(), error);
  {
    std::ofstream out(written, std::ios::binary | std::ios::trunc);
    out << kListHeader << '\n';
    for (const auto& bundle : bundles_) {
      out << joined({"bundle", bundle.format, genericUtf8(bundle.bundle),
                     std::to_string(bundle.signature.modified),
                     std::to_string(bundle.signature.size)})
          << '\n';
      for (const auto& entry : bundle.classes)
        out << classLine(entry.plugin, entry.ownWindow) << '\n';
      for (const auto& reason : bundle.skipped)
        out << joined({"skipped", reason}) << '\n';
    }
    out.close();
    if (!out) failed();
  }
  fs::rename(written, places_.file, error);
  if (error) failed();
}

std::optional<InstalledPlugin> PluginList::find(const PluginReference& wanted) const {
  const PluginFormat* format = formatNamed(wanted.format);
  if (!format) return std::nullopt;
  const auto inFormat = [&](const PluginListEntry& entry) {
    return entry.plugin.reference.format == wanted.format;
  };
  const auto installed = [&](const PluginListEntry& entry) {
    return InstalledPlugin{format, entry.bundle, entry.plugin.reference.classId};
  };
  for (const auto& entry : entries_)
    if (inFormat(entry) && sameId(entry.plugin.reference.classId, wanted.classId))
      return installed(entry);
  for (const auto& entry : entries_)
    if (inFormat(entry) &&
        std::any_of(entry.plugin.replaces.begin(), entry.plugin.replaces.end(),
                    [&](const std::string& id) { return sameId(id, wanted.classId); }))
      return installed(entry);
  return std::nullopt;
}

const PluginListEntry* PluginList::named(std::string_view name, std::string_view vendor,
                                         std::string_view format) const {
  std::vector<const PluginListEntry*> matches;
  std::vector<std::string> vendors;
  for (const auto& entry : entries_) {
    const auto& reference = entry.plugin.reference;
    if (reference.name != name || (!vendor.empty() && reference.vendor != vendor) ||
        (!format.empty() && reference.format != format) || !formatNamed(reference.format))
      continue;
    matches.push_back(&entry);
    if (std::find(vendors.begin(), vendors.end(), reference.vendor) == vendors.end())
      vendors.push_back(reference.vendor);
  }
  if (vendors.size() > 1) {
    std::string listed;
    for (const auto& one : vendors) listed += (listed.empty() ? "" : ", ") + one;
    throw std::invalid_argument(
        "plugin list: plugins by more than one vendor are named " + std::string(name) +
        " (" + listed + "): name the vendor");
  }
  for (const auto* inOrder : pluginFormats())
    for (const auto* match : matches)
      if (match->plugin.reference.format == inOrder->name()) return match;
  return nullptr;
}

// ---- The helper's side

int scanPluginBundle(std::string_view formatName, const fs::path& bundle,
                     const fs::path& out) {
  const PluginFormat* format = formatNamed(formatName);
  if (!format) return kPluginScanMisused;
  std::vector<std::string> lines;
  const auto skip = [&](const std::string& reason) {
    lines.push_back(joined({"skipped", reason}));
  };
  // A format's refusals are worded without a folder; anything else a plugin throws is
  // worded here, since its own text may name one.
  try {
    for (const auto& plugin : format->classes(bundle)) {
      const std::string& name = plugin.reference.name;
      try {
        Unheard host;
        const auto instance = format->load(bundle, plugin.reference.classId, host);
        lines.push_back(classLine(plugin, instance->hasOwnWindow()));
      } catch (const std::invalid_argument& why) {
        skip(name + " would not load: " + why.what());
      } catch (...) {
        skip(name + " would not load: it failed while loading");
      }
    }
  } catch (const std::invalid_argument& why) {
    skip(why.what());
  } catch (...) {
    skip(utf8(bundle.filename()) + " failed while its classes were listed");
  }
  std::ofstream file(out, std::ios::binary | std::ios::trunc);
  for (const auto& line : lines) file << line << '\n';
  file << "end\n";
  file.close();
  return file ? 0 : kPluginScanUnwritten;
}

} // namespace modular::nodes
