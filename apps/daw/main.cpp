#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "Script.h"
#include "Session.h"

// daw_cli [--script <file>] [project file]: a prompt around the DAW session.
// One command per line, plain text back; the program ends at `quit` or with
// its input (Ctrl+Z then Enter on Windows, Ctrl+D elsewhere). A project file
// given as the argument is opened first. With --script it runs the file's
// commands with no prompt and exits, non-zero when a command failed.
// docs/daw.md lists the commands.
namespace {

constexpr char kUsage[] = "usage: daw_cli [--script <file>] [project file]\n";

// Paths arrive as the system spells them and leave as UTF-8, as the session
// reads every path.
std::string utf8(const std::filesystem::path& path) {
  const auto spelled = path.u8string();
  return std::string(spelled.begin(), spelled.end());
}

// Opens the project file, if one was given, and says whether that went well.
bool openFirst(modular::daw::Session& session, const std::optional<std::string>& file) {
  if (!file) return true;
  std::cout << session.run("open \"" + *file + '"');
  return !session.failed();
}

int prompt(const std::optional<std::string>& file) {
  modular::daw::Session session;
  // The sound device opens now, in the background, so Play finds it running.
  // A script opens it only when it plays.
  session.openDevice();
  openFirst(session, file);
  std::string line;
  bool first = true;
  std::cout << "daw> " << std::flush;
  while (std::getline(std::cin, line)) {
    if (first) modular::daw::dropByteOrderMark(line);
    first = false;
    std::cout << session.run(line);
    if (session.quitting()) return 0;
    std::cout << "daw> " << std::flush;
  }
  std::cout << '\n';
  return 0;
}

// The project is opened before the script runs; a project that does not open
// runs no script, so its commands never act on a project nobody asked for.
int script(const std::filesystem::path& path, const std::optional<std::string>& file) {
  std::ifstream in(path, std::ios::binary);
  if (!in || std::filesystem::is_directory(path)) {
    std::cout << "error: file: cannot read " << utf8(path) << '\n';
    return 1;
  }
  modular::daw::Session session;
  if (!openFirst(session, file)) return 1;
  return modular::daw::runScript(session, in, std::cout) ? 0 : 1;
}

template <class Char>
int start(int argc, Char** argv) {
  std::vector<std::filesystem::path> args(argv + 1, argv + argc);
  std::optional<std::filesystem::path> scriptFile;
  if (!args.empty() && args[0] == "--script") {
    if (args.size() < 2) {
      std::cerr << kUsage;
      return 2;
    }
    scriptFile = args[1];
    args.erase(args.begin(), args.begin() + 2);
  }
  if (args.size() > 1 || (!args.empty() && args[0] == "--script")) {
    std::cerr << kUsage;
    return 2;
  }
  std::optional<std::string> project;
  if (!args.empty()) project = utf8(args[0]);
  return scriptFile ? script(*scriptFile, project) : prompt(project);
}

} // namespace

#ifdef _WIN32
// Wide arguments, so a file name outside the ANSI code page arrives whole.
int wmain(int argc, wchar_t** argv) { return start(argc, argv); }
#else
int main(int argc, char** argv) { return start(argc, argv); }
#endif
