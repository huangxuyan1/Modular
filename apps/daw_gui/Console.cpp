#include "Console.h"

namespace daw_gui {

void Console::send(const std::string& line) {
  if (line.find_first_not_of(" \t") == std::string::npos) return;
  std::string reply = session_.run(line);
  entries_.push_back({line, std::move(reply), session_.failed()});
}

void Console::open(const std::string& file) { send("open \"" + file + '"'); }

} // namespace daw_gui
