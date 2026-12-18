#include "modular/nodes/PluginList.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <random>
#include <stdexcept>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
#endif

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
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  return error == std::errc() && end == text.data() + text.size();
}

const PluginFormat* formatNamed(std::string_view name) {
  for (const auto* format : pluginFormats())
    if (format->name() == name) return format;
  return nullptr;
}

// Class ids compared letter for letter, either case: VST3's are hex digits, which a
// bundle's own list may write in lower case.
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
  const auto& r = plugin.reference;
  std::vector<std::string> fields = {
      "class", r.format, r.classId, r.bundle, r.name, r.vendor, r.version,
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

// What one run of the helper found in a bundle: its classes, and why it or a class
// of it was skipped.
struct Found {
  std::vector<PluginListEntry> classes;
  std::vector<std::string> refusals;
};

// What the helper wrote, or nothing when it did not finish writing it.
std::optional<Found> readFound(const fs::path& file) {
  std::ifstream in(file, std::ios::binary);
  Found found;
  std::string line;
  while (std::getline(in, line)) {
    auto fields = fieldsOf(line);
    if (!fields || fields->empty()) return std::nullopt;
    if ((*fields)[0] == "end") return found;
    if ((*fields)[0] == "skipped" && fields->size() == 2) {
      found.refusals.push_back(std::move((*fields)[1]));
      continue;
    }
    auto entry = entryOf(std::move(*fields));
    if (!entry) return std::nullopt;
    found.classes.push_back(std::move(*entry));
  }
  return std::nullopt;
}

// A file of the system's temporary folder for one run of the helper to write.
fs::path scratchFile() {
  std::random_device random;
  char name[48];
  std::snprintf(name, sizeof name, "modular-plugin-scan-%08x%08x.txt", random(),
                random());
  return fs::temp_directory_path() / name;
}

// ---- Running the helper

// How a run of the helper ended.
struct Ending {
  enum class Kind : std::uint8_t { kExited, kCrashed, kTimedOut };
  Kind kind = Kind::kExited;
  std::uint32_t code = 0; // the exit code, or what the crash was
};

#ifdef _WIN32

// An argument as the C runtime's command line reading takes it back.
std::wstring quoted(const std::wstring& argument) {
  if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
    return argument;
  std::wstring out = L"\"";
  for (auto at = argument.begin();; ++at) {
    std::size_t backslashes = 0;
    while (at != argument.end() && *at == L'\\') {
      ++at;
      ++backslashes;
    }
    if (at == argument.end()) {
      out.append(backslashes * 2, L'\\');
      break;
    }
    out.append(*at == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    out += *at;
  }
  return out + L'"';
}

// Runs `program` with `arguments`, each as the system spells it, with no window, and
// ends it once it runs past `limit`. Nothing when it would not start.
std::optional<Ending> run(const fs::path& program, const std::vector<fs::path>& arguments,
                          std::chrono::milliseconds limit) {
  std::wstring line = quoted(program.native());
  for (const auto& argument : arguments) line += L' ' + quoted(argument.native());
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE,
                      CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
    return std::nullopt;
  CloseHandle(process.hThread);
  Ending ending;
  if (WaitForSingleObject(process.hProcess, static_cast<DWORD>(limit.count())) ==
      WAIT_TIMEOUT) {
    TerminateProcess(process.hProcess, 1);
    WaitForSingleObject(process.hProcess, INFINITE);
    ending.kind = Ending::Kind::kTimedOut;
  } else {
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    ending.code = code;
    // An exception's status as the exit code, as Windows ends a process it crashed.
    if ((code & 0xC0000000u) == 0xC0000000u) ending.kind = Ending::Kind::kCrashed;
  }
  CloseHandle(process.hProcess);
  return ending;
}

std::string crashName(std::uint32_t code) {
  char text[32];
  std::snprintf(text, sizeof text, "exception 0x%08X", code);
  return text;
}

#else

// Runs `program` with `arguments`, its output going nowhere, and ends it once it runs
// past `limit`. Nothing when it would not start.
std::optional<Ending> run(const fs::path& program, const std::vector<fs::path>& arguments,
                          std::chrono::milliseconds limit) {
  posix_spawn_file_actions_t quiet;
  posix_spawn_file_actions_init(&quiet);
  for (int stream = 0; stream <= 2; ++stream)
    posix_spawn_file_actions_addopen(&quiet, stream, "/dev/null",
                                     stream == 0 ? O_RDONLY : O_WRONLY, 0);
  std::vector<std::string> texts = {program.native()};
  for (const auto& argument : arguments) texts.push_back(argument.native());
  std::vector<char*> argv;
  for (auto& text : texts) argv.push_back(text.data());
  argv.push_back(nullptr);
  pid_t child = 0;
  const int started =
      posix_spawn(&child, program.c_str(), &quiet, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&quiet);
  if (started != 0) return std::nullopt;
  const auto deadline = std::chrono::steady_clock::now() + limit;
  int status = 0;
  for (;;) {
    const pid_t done = waitpid(child, &status, WNOHANG);
    if (done == child) break;
    if (done < 0 && errno != EINTR) return Ending{Ending::Kind::kCrashed, 0};
    if (std::chrono::steady_clock::now() >= deadline) {
      kill(child, SIGKILL);
      while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
      }
      return Ending{Ending::Kind::kTimedOut, 0};
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (WIFSIGNALED(status))
    return Ending{Ending::Kind::kCrashed, static_cast<std::uint32_t>(WTERMSIG(status))};
  return Ending{Ending::Kind::kExited, static_cast<std::uint32_t>(WEXITSTATUS(status))};
}

std::string crashName(std::uint32_t signal) { return "signal " + std::to_string(signal); }

#endif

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

// A bundle is a file or a folder of files; a file added, removed, replaced or written
// changes its sizes or the latest of its modified times, which a folder's own time
// keeps for its entries. Each is asked of the file itself: what a folder's listing
// says of its files (std::filesystem::directory_entry's cache) can lag on Windows
// until a file is next opened, as a scan opens a plugin's library.
PluginList::Signature PluginList::signatureOf(const fs::path& bundle) {
  Signature signature;
  const auto note = [&](const fs::path& path) {
    std::error_code error;
    if (fs::is_regular_file(path, error)) {
      const auto size = fs::file_size(path, error);
      if (!error) signature.size += size;
    }
    const auto modified = fs::last_write_time(path, error);
    if (!error)
      signature.modified =
          std::max<std::int64_t>(signature.modified, modified.time_since_epoch().count());
  };
  note(bundle);
  std::error_code error;
  if (!fs::is_directory(bundle, error)) return signature;
  fs::recursive_directory_iterator at(bundle, fs::directory_options::skip_permission_denied,
                                      error);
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
        if (candidate->isBundle(at->path())) format = candidate;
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
  const fs::path out = scratchFile();
  const auto ending = run(helper_, {fs::path(scanned.format), scanned.bundle, out},
                          std::chrono::duration_cast<std::chrono::milliseconds>(
                              kPluginScanLimit));
  if (!ending) throw std::runtime_error("plugin list: the scan helper will not start");
  const std::string name = utf8(scanned.bundle.filename());
  const auto found = ending->kind == Ending::Kind::kExited && ending->code == 0
                         ? readFound(out)
                         : std::nullopt;
  std::error_code error;
  fs::remove(out, error);
  if (found) {
    scanned.classes = found->classes;
    for (auto& entry : scanned.classes) entry.bundle = scanned.bundle;
    scanned.refusals = found->refusals;
  } else if (ending->kind == Ending::Kind::kTimedOut) {
    scanned.refusals = {name + " took longer than " +
                        std::to_string(kPluginScanLimit.count()) + " s to scan"};
  } else if (ending->kind == Ending::Kind::kCrashed) {
    scanned.refusals = {name + " crashed its scan (" + crashName(ending->code) + ")"};
  } else if (ending->code != 0) {
    scanned.refusals = {name + " failed its scan (exit code " +
                        std::to_string(ending->code) + ")"};
  } else {
    scanned.refusals = {name + " ended its scan before it finished"};
  }
  return scanned;
}

void PluginList::flatten() {
  entries_.clear();
  skipped_.clear();
  for (const auto& bundle : bundles_) {
    entries_.insert(entries_.end(), bundle.classes.begin(), bundle.classes.end());
    for (const auto& reason : bundle.refusals) skipped_.push_back({bundle.bundle, reason});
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
    auto& f = *fields;
    if (f[0] == "bundle" && f.size() == 5) {
      Scanned bundle{f[1], pathOf(f[2]).make_preferred(), {}, {}, {}};
      if (!number(f[3], bundle.signature.modified) || !number(f[4], bundle.signature.size))
        return;
      bundles.push_back(std::move(bundle));
    } else if (bundles.empty()) {
      return;
    } else if (f[0] == "skipped" && f.size() == 2) {
      bundles.back().refusals.push_back(std::move(f[1]));
    } else if (auto entry = entryOf(std::move(f))) {
      entry->bundle = bundles.back().bundle;
      bundles.back().classes.push_back(std::move(*entry));
    } else {
      return;
    }
  }
  bundles_ = std::move(bundles);
  flatten();
}

void PluginList::write() const {
  const auto failed = [&] {
    throw std::runtime_error("plugin list: cannot write " + utf8(places_.file));
  };
  std::error_code error;
  fs::create_directories(places_.file.parent_path(), error);
  // Written beside it and then put in its place, so a list is never half written.
  const auto written = fs::path(places_.file).concat(".new");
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
      for (const auto& reason : bundle.refusals) out << joined({"skipped", reason}) << '\n';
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
    const auto& r = entry.plugin.reference;
    if (r.name != name || (!vendor.empty() && r.vendor != vendor) ||
        (!format.empty() && r.format != format) || !formatNamed(r.format))
      continue;
    matches.push_back(&entry);
    if (std::find(vendors.begin(), vendors.end(), r.vendor) == vendors.end())
      vendors.push_back(r.vendor);
  }
  if (vendors.size() > 1) {
    std::string named;
    for (const auto& one : vendors) named += (named.empty() ? "" : ", ") + one;
    throw std::invalid_argument("plugin list: plugins by more than one vendor are named " +
                                std::string(name) + " (" + named + "): name the vendor");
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
  if (!format) return 2;
  std::vector<std::string> lines;
  const auto refuse = [&](const std::string& reason) {
    lines.push_back(joined({"skipped", reason}));
  };
  try {
    for (const auto& plugin : format->classes(bundle)) {
      try {
        Unheard host;
        const auto instance = format->load(bundle, plugin.reference.classId, host);
        lines.push_back(classLine(plugin, instance->hasOwnWindow()));
      } catch (const std::invalid_argument& why) {
        refuse(plugin.reference.name + " would not load: " + why.what());
      }
    }
  } catch (const std::invalid_argument& why) {
    refuse(why.what());
  }
  std::ofstream file(out, std::ios::binary | std::ios::trunc);
  for (const auto& line : lines) file << line << '\n';
  file << "end\n";
  file.close();
  return file ? 0 : 3;
}

} // namespace modular::nodes
