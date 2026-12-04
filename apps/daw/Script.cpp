#include "Script.h"

#include <string>

namespace modular::daw {

bool runScript(Session& session, std::istream& in, std::ostream& out) {
  bool succeeded = true;
  std::string line;
  while (std::getline(in, line)) {
    const auto first = line.find_first_not_of(" \t\r");
    if (first == std::string::npos || line[first] == '#') continue;
    out << session.run(line) << std::flush;
    if (session.failed()) succeeded = false;
  }
  return succeeded;
}

} // namespace modular::daw
