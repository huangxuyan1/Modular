#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Bounce.h"
#include "Playback.h"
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
  // spaces; double quotes keep spaces in one word, such as a path.
  // A play loop that stopped by itself on a failure prints its message first.
  std::string run(const std::string& line);

  // For a session made with stepByHand: runs one turn of the play loop, one
  // block. Returns whether it still plays.
  bool step() { return playback_.step(); }

  // The project, for tests and later commands: a graph and its annotations.
  Workspace& workspace() { return project_; }
  const Workspace& workspace() const { return project_; }

private:
  std::string command(const std::string& line);
  std::string play(const std::vector<std::string>& words);
  std::string stop(const std::vector<std::string>& words);

  Options options_;
  Workspace project_;
  Playback playback_; // after the project: it stops before the project goes
};

} // namespace modular::daw
