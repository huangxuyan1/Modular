#include "SystemChoosers.h"

#include <cstdio>
#include <optional>
#include <string>

// zenity's file chooser, run as a command; without zenity every chooser counts as
// cancelled. Each command is a fixed text, with nothing from the user in it.
namespace daw_gui {
namespace {

std::optional<std::string> run(const std::string& command) {
  FILE* const pipe = popen(command.c_str(), "r");
  if (!pipe) return std::nullopt;
  std::string chosen;
  char part[4096];
  while (std::fgets(part, sizeof part, pipe)) chosen += part;
  if (pclose(pipe) != 0) return std::nullopt;
  while (!chosen.empty() && chosen.back() == '\n') chosen.pop_back();
  if (chosen.empty()) return std::nullopt;
  return chosen;
}

std::optional<std::string> choose(bool saving, const char* kind, const char* pattern) {
  std::string command = "zenity --file-selection";
  if (saving) command += " --save --confirm-overwrite";
  command += std::string(" --file-filter='") + kind + " | " + pattern + "'";
  command += " --file-filter='All files | *' 2>/dev/null";
  return run(command);
}

} // namespace

FileChoosers systemChoosers() {
  return {[] { return choose(false, "Modular project", "*.modular"); },
          [] { return choose(true, "Modular project", "*.modular"); },
          [] { return choose(true, "WAV file", "*.wav"); },
          [] { return choose(false, "SoundFont", "*.sf2"); }};
}

} // namespace daw_gui
