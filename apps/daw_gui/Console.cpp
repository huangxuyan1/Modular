#include "Console.h"

#include <utility>

namespace daw_gui {

namespace {

bool blank(const std::string& line) {
  return line.find_first_not_of(" \t") == std::string::npos;
}

} // namespace

Console::Console(modular::daw::Session& session, Running running) : session_(session) {
  read();
  if (running == Running::OnWorker) worker_ = std::thread([this] { work(); });
}

Console::~Console() {
  if (!worker_.joinable()) return;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    ending_ = true;
  }
  wake_.notify_all();
  // A batch already running ends first; batches still waiting are dropped.
  worker_.join();
}

void Console::send(const std::string& line) { send(std::vector<std::string>{line}); }

void Console::send(const std::vector<std::string>& lines) {
  if (!worker_.joinable()) {
    run(lines);
    update();
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    waiting_.push_back(lines);
  }
  wake_.notify_all();
}

void Console::open(const std::string& file) { send("open \"" + file + '"'); }

std::string Console::script() const {
  std::string text;
  for (const ConsoleEntry& entry : entries_)
    if (!entry.failed) text += entry.line + '\n';
  return text;
}

void Console::run(const std::vector<std::string>& lines) {
  for (const std::string& line : lines) {
    if (blank(line)) continue;
    std::string reply = session_.run(line);
    const bool failed = session_.failed();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      finished_.push_back({line, std::move(reply), failed});
    }
    if (failed) break;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  ++batches_;
}

void Console::work() {
  for (;;) {
    std::vector<std::string> lines;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      wake_.wait(lock, [this] { return ending_ || (!held_ && !waiting_.empty()); });
      if (ending_) return;
      lines = std::move(waiting_.front());
      waiting_.pop_front();
      running_ = true;
    }
    run(lines);
    {
      std::lock_guard<std::mutex> lock(mutex_);
      running_ = false;
    }
    idle_.notify_all();
  }
}

void Console::update() {
  std::lock_guard<std::mutex> lock(mutex_);
  for (ConsoleEntry& entry : finished_) entries_.push_back(std::move(entry));
  finished_.clear();
  // The session is read only between lines, never beside one.
  if (running_ || !waiting_.empty()) return;
  if (read_ != batches_) {
    read();
  } else if (view_.transport.playing) {
    // Only the view moves while the song plays; the file and the unsaved
    // check, a snapshot of the whole project, change only by a line.
    view_ = session_.view();
  }
}

void Console::finish() {
  {
    std::unique_lock<std::mutex> lock(mutex_);
    idle_.wait(lock, [this] { return !running_ && waiting_.empty(); });
  }
  update();
}

void Console::hold(bool held) {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    held_ = held;
  }
  wake_.notify_all();
}

bool Console::busy() const {
  std::lock_guard<std::mutex> lock(mutex_);
  // A line that ran is busy until update() has taken it in and read the
  // session after it, so nothing acts on what was read before it.
  return running_ || !waiting_.empty() || !finished_.empty() || read_ != batches_;
}

void Console::read() {
  view_ = session_.view();
  file_ = session_.file();
  unsaved_ = session_.unsaved();
  canUndo_ = session_.canUndo();
  canRedo_ = session_.canRedo();
  quitting_ = session_.quitting();
  read_ = batches_;
}

} // namespace daw_gui
