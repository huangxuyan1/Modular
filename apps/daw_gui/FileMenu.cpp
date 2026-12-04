#include "FileMenu.h"

namespace daw_gui {

namespace {

std::optional<std::string> choose(
    const std::function<std::optional<std::string>()>& chooser) {
  if (!chooser) return std::nullopt;
  return chooser();
}

// A path as one word of a command: the session keeps spaces inside quotes and
// escapes nothing, and no Windows path holds a quote.
std::string quoted(const std::string& path) { return '"' + path + '"'; }

// Whether the action replaces the project, or bounces it, which the session
// refuses while playing.
bool stopsFirst(FileAction action) {
  return action == FileAction::New || action == FileAction::Open ||
         action == FileAction::Bounce;
}

// Whether the action drops the project, and so asks about unsaved changes.
bool drops(FileAction action) {
  return action == FileAction::New || action == FileAction::Open ||
         action == FileAction::Close;
}

} // namespace

void FileMenu::request(FileAction action) {
  if (console_.busy() || stopping_ || asking_) return;
  if (stopsFirst(action) && console_.view().transport.playing) {
    stopping_ = action;
    console_.send("stop");
    update();
    return;
  }
  proceed(action);
}

void FileMenu::update() {
  if (!stopping_ || console_.busy()) return;
  const FileAction action = *stopping_;
  stopping_.reset();
  // A stop that failed leaves the song playing; the request ends there.
  if (!console_.view().transport.playing) proceed(action);
}

void FileMenu::proceed(FileAction action) {
  if (drops(action) && console_.unsaved()) {
    asking_ = action;
    return;
  }
  go(action, std::nullopt);
}

void FileMenu::answer(Answer answer) {
  if (!asking_) return;
  const FileAction action = *asking_;
  asking_.reset();
  if (answer != Answer::Cancel) go(action, answer);
}

void FileMenu::go(FileAction action, std::optional<Answer> answer) {
  // Every file is chosen before anything is sent, so a cancelled chooser
  // sends nothing.
  std::vector<std::string> lines;
  const auto save = [&](bool chooseFile) {
    if (!chooseFile && !console_.file().empty()) {
      lines.push_back("save");
      return true;
    }
    const auto file = choose(choosers_.saveProject);
    if (file) lines.push_back("save " + quoted(*file));
    return file.has_value();
  };
  if (answer == Answer::Save && !save(false)) return;
  // Discard repeats the line: the first gets the session's notice about
  // unsaved changes, the second does it.
  const int times = answer == Answer::Discard ? 2 : 1;

  switch (action) {
  case FileAction::New:
    lines.insert(lines.end(), times, "new");
    break;
  case FileAction::Open: {
    const auto file = choose(choosers_.openProject);
    if (!file) return;
    lines.insert(lines.end(), times, "open " + quoted(*file));
    break;
  }
  case FileAction::Close:
    lines.insert(lines.end(), times, "quit");
    break;
  case FileAction::Save:
    if (!save(false)) return;
    break;
  case FileAction::SaveAs:
    if (!save(true)) return;
    break;
  case FileAction::Bounce: {
    const auto file = choose(choosers_.bounceTo);
    if (!file) return;
    lines.push_back("bounce " + quoted(*file));
    break;
  }
  }
  console_.send(lines);
}

std::string windowTitle(const std::string& file, bool unsaved) {
  std::string name = file.substr(file.find_last_of("/\\") + 1);
  if (name.empty()) name = "Untitled";
  return name + (unsaved ? "*" : "") + " - daw_gui";
}

} // namespace daw_gui
