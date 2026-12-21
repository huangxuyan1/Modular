#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Audition.h"
#include "Bounce.h"
#include "Mixer.h"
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
  // newline, or nothing for a blank line. While playing every command runs
  // but new, open and bounce: a command's change is made between two blocks
  // of the play loop, which follows it (Playback.h, ADR-0011), and whatever
  // the command reads from disk is read before that. Each command but new,
  // open, save, quit, undo and redo runs as one batch of the workspace's
  // journal (ADR-0010), labelled with the line as typed: `undo` takes back the
  // newest batch that changed the project and `redo` makes it again, each
  // printing that label.
  // A command that fails returns one line starting "error: ", and its batch's
  // rollback leaves the project as it was. Words are separated by
  // spaces; double quotes keep spaces in one word, such as a path. A line
  // "gesture <key> <command>" runs the command with the key as its batch's
  // merge key and the command alone as its label. After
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
  // Whether `undo` and `redo` have a step to take: what greys a window's
  // Undo and Redo.
  bool canUndo() const { return project_.canUndo(); }
  bool canRedo() const { return project_.canRedo(); }

  // Opens the sound device now, in the background, when it is always on
  // (`device`): a program calls it as it starts, so the first Play finds the
  // device running. A device that fails to open is opened again at Play. The
  // project's Engine starts in it at the first Play or audition.
  void openDevice() { playback_.openDevice(); }

  // For a session made with stepByHand: runs one turn of the play loop, one
  // block, while the sound device is open, playing or stopped, as the device's
  // thread would. Returns whether the song still plays.
  bool step() { return playback_.step(); }

  // How many Engines have been built since the session began: one each time
  // the Engine starts (a Play or an audition with none running), and one at
  // each structural edit made while it runs, playing or stopped. A value
  // change builds none. For tests: nothing heard tells the two apart.
  std::uint64_t enginesBuilt() const { return playback_.enginesBuilt(); }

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
  // undo and redo: they walk the journal and are no batch of it.
  std::string walk(const std::vector<std::string>& words);
  // Every other command but the ones that read a file, run inside the batch
  // command() opened for it.
  std::string batched(const std::vector<std::string>& words);
  // Takes back the open batch of a command that failed.
  void rollBack();
  // While playing, notes the meters of the project as it is now. Called with
  // the play loop held.
  void findMeters() noexcept;
  std::string play(const std::vector<std::string>& words);
  std::string stop(const std::vector<std::string>& words);
  std::string device(const std::vector<std::string>& words);
  // Sounds a key on a track (Audition.h): no batch and no change, but in a
  // project saved before tracks had live notes, which this line gives them as
  // its batch, labelled and merged as the line asks.
  std::string audition(const std::vector<std::string>& words, const std::string& label,
                       const std::string& mergeKey);

  Options options_;
  Workspace project_;
  bool failed_ = false;
  std::string file_;     // where save alone writes, as typed; empty for none
  std::string saved_;    // the project's snapshot at its last new, open or save
  std::string pending_;  // the command a notice asked to have repeated
  bool quitting_ = false;
  bool report_ = false;  // print the problems after this command, changed or not
  LevelMeters meters_;   // while playing; the play loop writes them
  Playback playback_; // last: it stops before the project goes
};

} // namespace modular::daw
