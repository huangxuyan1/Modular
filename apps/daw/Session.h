#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Bounce.h"
#include "Playback.h"
#include "ViewData.h"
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
    // Where Play sends its sound: the default device unless a test brings
    // its own. Empty means there is no sound device.
    OpenDevice device = defaultDevice();
    // Play runs on a worker thread; a test may step it by hand instead.
    bool stepByHand = false;
  };

  // Starts with a new project, as `new` makes.
  Session();
  explicit Session(Options options);

  // Runs one command line and returns what to print: lines, each ending in a
  // newline, or nothing for a blank line. A command that fails returns one
  // line starting "error: " and has changed nothing. Words are separated by
  // spaces; double quotes keep spaces in one word, such as a path. After
  // Open, after Play starts, before bounce, and after a command that changed
  // the project, the violations and node warnings follow (problemLines in
  // Views.h). A play loop that stopped by itself on a failure prints its
  // message first.
  std::string run(const std::string& line);

  // Whether the last command run failed: its reply was an "error: " line.
  // False before any command and after a blank line.
  bool failed() const { return failed_; }
  // Whether `quit` has ended the session.
  bool quitting() const { return quitting_; }
  // The file `save` alone writes to, as it was typed; empty while the project
  // has none. A window's title names it.
  const std::string& file() const { return file_; }
  // Whether the project differs from its snapshot at its last new, open or
  // save: what makes new, open and quit ask first.
  bool unsaved() const;

  // For a session made with stepByHand: runs one turn of the play loop, one
  // block. Returns whether it still plays.
  bool step() { return playback_.step(); }

  // The structured view data of the project as it is now (ViewData.h): what
  // every view prints, read again on each call. A window draws from it.
  ViewData view() const;

  // The project, for tests and later commands: a graph and its annotations.
  Workspace& workspace() { return project_; }
  const Workspace& workspace() const { return project_; }

private:
  // Runs the command; run() adds what is wrong after it (Rules.h).
  std::string command(const std::string& line);

  // new, open, save and quit: the project as a whole (ProjectFile.h).
  std::string projectCommand(const std::vector<std::string>& words,
                             const std::string& armed);
  std::string play(const std::vector<std::string>& words);
  std::string stop(const std::vector<std::string>& words);

  Options options_;
  Workspace project_;
  bool failed_ = false;
  std::string file_;     // where save alone writes, as typed; empty for none
  std::string saved_;    // the project's snapshot at its last new, open or save
  std::string pending_;  // the command a notice asked to have repeated
  bool quitting_ = false;
  bool report_ = false;  // print the problems after this command, changed or not
  Playback playback_; // last: it stops before the project goes
};

} // namespace modular::daw
