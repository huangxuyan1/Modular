#include <filesystem>
#include <iostream>
#include <string>

#include "Session.h"

// daw_cli [project file]: a prompt around the DAW session. One command per
// line, plain text back; the program ends at `quit` or with its input (Ctrl+Z
// then Enter on Windows, Ctrl+D elsewhere). A project file given as the
// argument is opened first. docs/daw.md lists the commands.
namespace {

// `file` is UTF-8, as the session reads every path.
int prompt(const std::string* file) {
  modular::daw::Session session;
  if (file) std::cout << session.run("open \"" + *file + '"');
  std::string line;
  std::cout << "daw> " << std::flush;
  while (std::getline(std::cin, line)) {
    std::cout << session.run(line);
    if (session.quitting()) return 0;
    std::cout << "daw> " << std::flush;
  }
  std::cout << '\n';
  return 0;
}

} // namespace

#ifdef _WIN32
// Wide arguments, so a file name outside the ANSI code page arrives whole.
int wmain(int argc, wchar_t** argv) {
  if (argc > 2) {
    std::cerr << "usage: daw_cli [project file]\n";
    return 2;
  }
  if (argc < 2) return prompt(nullptr);
  const auto spelled = std::filesystem::path(argv[1]).u8string();
  const std::string file(spelled.begin(), spelled.end());
  return prompt(&file);
}
#else
int main(int argc, char** argv) {
  if (argc > 2) {
    std::cerr << "usage: daw_cli [project file]\n";
    return 2;
  }
  if (argc < 2) return prompt(nullptr);
  const std::string file(argv[1]);
  return prompt(&file);
}
#endif
