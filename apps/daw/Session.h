#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Bounce.h"
#include "modular/Workspace.h"

// The DAW session: it owns the project and runs commands given as text,
// returning the text to print. daw_cli is a thin prompt around it, and tests
// drive it the same way, with no sound card.
namespace modular::daw {

class Session {
public:
  struct Options {
    // The Engine's block size for a bounce. Nothing heard depends on it.
    std::uint32_t blockFrames = kBounceBlockFrames;
  };

  // Starts with a new project, as `new` makes.
  Session();
  explicit Session(Options options);

  // Runs one command line and returns what to print: lines, each ending in a
  // newline, or nothing for a blank line. A command that fails returns one
  // line starting "error: " and has changed nothing. Words are separated by
  // spaces; double quotes keep spaces in one word, such as a path. After
  // Open, and after a command that changed the project, the violations and
  // node warnings follow (problemLines in Rules.h).
  std::string run(const std::string& line);

  // Whether `quit` has ended the session.
  bool quitting() const { return quitting_; }

  // The project, for tests and later commands: a graph and its annotations.
  Workspace& workspace() { return project_; }
  const Workspace& workspace() const { return project_; }

private:
  // Runs the command; run() adds what is wrong after it (Rules.h).
  std::string command(const std::string& line);

  // new, open, save and quit: the project as a whole (ProjectFile.h).
  std::string projectCommand(const std::vector<std::string>& words,
                             const std::string& armed);

  Options options_;
  Workspace project_;
  std::string file_;     // where save alone writes, as typed; empty for none
  std::string saved_;    // the project's snapshot at its last new, open or save
  std::string pending_;  // the command a notice asked to have repeated
  bool quitting_ = false;
  bool report_ = false;  // print the problems after this command, changed or not
};

} // namespace modular::daw
