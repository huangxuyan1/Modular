#include <iostream>
#include <string>

#include "Session.h"

// daw_cli: a prompt around the DAW session. One command per line, plain text
// back; the program ends with its input (Ctrl+Z then Enter on Windows,
// Ctrl+D elsewhere). docs/daw.md lists the commands.
int main() {
  modular::daw::Session session;
  std::string line;
  std::cout << "daw> " << std::flush;
  while (std::getline(std::cin, line)) {
    std::cout << session.run(line) << "daw> " << std::flush;
  }
  std::cout << '\n';
  return 0;
}
