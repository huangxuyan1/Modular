#pragma once

#include <string>
#include <vector>

#include "Session.h"

// The console onto the DAW session: the window's one way into the project
// (ADR-0009). Every line goes through the session's run(), the call daw_cli
// makes, and is kept with its reply for the console pane to list.
namespace daw_gui {

struct ConsoleEntry {
  std::string line;   // the command line as sent
  std::string reply;  // what the session returned, as daw_cli would print it
  bool failed = false;
};

class Console {
public:
  explicit Console(modular::daw::Session& session) : session_(session) {}

  // Sends one command line to the session and lists it with its reply. A line
  // of nothing but spaces and tabs is not sent and not listed.
  void send(const std::string& line);
  // Sends `open "<file>"`, as `daw_gui <project file>` does first.
  void open(const std::string& file);

  const std::vector<ConsoleEntry>& entries() const { return entries_; }
  // Whether `quit` has ended the session, so the window closes.
  bool quitting() const { return session_.quitting(); }

private:
  modular::daw::Session& session_;
  std::vector<ConsoleEntry> entries_;
};

} // namespace daw_gui
