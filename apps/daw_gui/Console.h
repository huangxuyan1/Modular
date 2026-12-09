#pragma once

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "Session.h"
#include "ViewData.h"

// The console onto the DAW session: the window's one way into the project
// (ADR-0009). Every line goes through the session's run(), the call daw_cli
// makes, and is kept with its reply for the console pane to list. Between
// lines it reads the session: the view data, the project's file, whether it
// has unsaved changes and whether undo and redo have a step to take.
namespace daw_gui {

struct ConsoleEntry {
  std::string line;   // the command line as sent
  std::string reply;  // what the session returned, as daw_cli would print it
  bool failed = false;
};

class Console {
public:
  // Where lines run: here, in send(), or on a worker thread of the console's
  // own, so that a slow command, such as a bounce, does not hold up the window.
  // The web build has no threads; the window runs lines on the worker.
  enum class Running { Here, OnWorker };

  explicit Console(modular::daw::Session& session, Running running = Running::Here);
  ~Console();
  Console(const Console&) = delete;
  Console& operator=(const Console&) = delete;

  // Sends one command line to the session and lists it with its reply. A line
  // of nothing but spaces and tabs is not sent and not listed.
  void send(const std::string& line);
  // Sends the lines in order and stops at the first that fails: the lines
  // after it are not sent. One gesture that needs several lines sends them so.
  void send(const std::vector<std::string>& lines);
  // Sends `open "<file>"`, as `daw_gui <project file>` does first.
  void open(const std::string& file);

  // Takes in the lines the worker has finished and, when no line is running,
  // reads the session again after a line ran, and on every call while the song
  // plays, so the playhead moves. The window calls it once a frame; with lines
  // run here, send() calls it.
  void update();
  // Waits until every line sent has run, then update(). Not while held.
  void finish();
  // For tests, with lines run on the worker: while held, the worker starts no
  // line, so a line sent waits as it would behind a slow one; let go, it runs
  // the lines waiting. A line already running finishes either way.
  void hold(bool held);
  // Whether a line is waiting or running on the worker, or has run and not yet
  // been taken in by update().
  bool busy() const;

  const std::vector<ConsoleEntry>& entries() const { return entries_; }
  // The lines listed, as a script for `daw_cli --script`: each line that did
  // not fail, in the order sent, typed or not, ending in a newline. Replies are
  // left out, and so are failed lines, which changed nothing; a line answered
  // with a notice did not fail. Nothing resets it: a `new` or `open` replays.
  std::string script() const;
  // As of the last update().
  const modular::daw::ViewData& view() const { return view_; }
  // The file `save` alone writes to; empty while the project has none.
  const std::string& file() const { return file_; }
  bool unsaved() const { return unsaved_; }
  // Whether `undo` and `redo` have a step to take.
  bool canUndo() const { return canUndo_; }
  bool canRedo() const { return canRedo_; }
  // Whether `quit` has ended the session, so the window closes.
  bool quitting() const { return quitting_; }

private:
  void run(const std::vector<std::string>& lines);
  void work();
  void read();

  modular::daw::Session& session_;
  std::vector<ConsoleEntry> entries_;
  modular::daw::ViewData view_;
  std::string file_;
  bool unsaved_ = false;
  bool canUndo_ = false;
  bool canRedo_ = false;
  bool quitting_ = false;

  // Shared with the worker, under mutex_.
  mutable std::mutex mutex_;
  std::condition_variable wake_;  // a batch is waiting, or the console ends
  std::condition_variable idle_;  // the worker finished a batch
  std::deque<std::vector<std::string>> waiting_;
  std::vector<ConsoleEntry> finished_;
  bool running_ = false;
  bool ending_ = false;
  bool held_ = false;
  std::uint64_t batches_ = 0;  // batches run so far
  std::uint64_t read_ = 0;     // batches run when the session was last read
  std::thread worker_;         // last: it starts once the rest is made
};

} // namespace daw_gui
