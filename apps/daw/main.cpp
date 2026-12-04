#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "Script.h"
#include "Session.h"

// daw_cli: a prompt around the DAW session. One command per line, plain text
// back; the program ends with its input (Ctrl+Z then Enter on Windows,
// Ctrl+D elsewhere). With --script <file> it runs the file's commands with no
// prompt and exits, non-zero when a command failed. docs/daw.md lists the
// commands.
namespace {

constexpr char kUsage[] = "usage: daw_cli [--script <file>]\n";

int prompt() {
  modular::daw::Session session;
  std::string line;
  std::cout << "daw> " << std::flush;
  while (std::getline(std::cin, line)) {
    std::cout << session.run(line) << "daw> " << std::flush;
  }
  std::cout << '\n';
  return 0;
}

int script(const std::filesystem::path& file) {
  std::ifstream in(file, std::ios::binary);
  if (!in || std::filesystem::is_directory(file)) {
    const auto name = file.u8string();
    std::cout << "error: file: cannot read " << std::string(name.begin(), name.end())
              << '\n';
    return 1;
  }
  modular::daw::Session session;
  return modular::daw::runScript(session, in, std::cout) ? 0 : 1;
}

template <class Char>
int run(int argc, Char** argv) {
  if (argc == 1) return prompt();
  if (argc == 3 && std::filesystem::path(argv[1]) == "--script")
    return script(std::filesystem::path(argv[2]));
  std::cerr << kUsage;
  return 2;
}

} // namespace

#ifdef _WIN32
// The wide arguments, so a script's path may hold any character.
int wmain(int argc, wchar_t** argv) { return run(argc, argv); }
#else
int main(int argc, char** argv) { return run(argc, argv); }
#endif
