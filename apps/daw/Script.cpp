#include "Script.h"

#include <string>

namespace modular::daw {

bool runScript(Session& session, std::istream& in, std::ostream& out) {
  bool succeeded = true;
  bool first = true;
  std::string line;
  while (std::getline(in, line)) {
    if (first) dropByteOrderMark(line);
    first = false;
    const auto begin = line.find_first_not_of(" \t\r");
    if (begin == std::string::npos || line[begin] == '#') continue;
    out << session.run(line) << std::flush;
    if (session.failed()) succeeded = false;
    // A quit that got the unsaved-changes notice: nobody can answer it, so
    // it is repeated, as a person would to quit without saving.
    const auto end = line.find_last_not_of(" \t\r");
    if (!session.quitting() && !session.failed() &&
        line.substr(begin, end - begin + 1) == "quit")
      out << session.run(line) << std::flush;
    if (session.quitting()) break;
  }
  return succeeded;
}

void dropByteOrderMark(std::string& line) {
  if (line.rfind("\xEF\xBB\xBF", 0) == 0) line.erase(0, 3);
}

} // namespace modular::daw
