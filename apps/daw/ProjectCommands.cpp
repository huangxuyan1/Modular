#include <filesystem>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "Project.h"
#include "ProjectFile.h"
#include "Session.h"

// The session's project commands: new, open, save and quit. They are kept
// apart from the other commands because they replace or write the project as
// a whole, and they alone ask about unsaved changes.
namespace modular::daw {

bool Session::unsaved() const { return projectSnapshot(project_) != saved_; }

std::string Session::projectCommand(const std::vector<std::string>& words,
                                    const std::string& armed) {
  const auto& command = words[0];
  const auto expect = [&](std::size_t least, std::size_t most, const char* usage) {
    if (words.size() < least || words.size() > most)
      throw std::invalid_argument(std::string("usage: ") + usage);
  };

  if (command == "save") {
    expect(1, 2, "save [file]");
    if (words.size() == 1 && file_.empty())
      throw std::invalid_argument("save: the project has no file yet: save <file>");
    const auto file = words.size() == 2 ? words[1] : file_;
    saveProject(project_, std::filesystem::u8path(file));
    file_ = file;
    saved_ = projectSnapshot(project_);
    return "saved " + file + '\n';
  }

  if (command == "new") expect(1, 1, "new");
  else if (command == "open") expect(2, 2, "open <file>");
  else if (command == "quit") expect(1, 1, "quit");
  else throw std::logic_error("daw: not a project command: " + command);
  // Unsaved changes: say so once, and act when the same command comes next.
  if (armed != command && projectSnapshot(project_) != saved_) {
    pending_ = command;
    return command == "quit"
               ? "notice: unsaved changes; repeat quit to quit without saving\n"
               : "notice: unsaved changes; repeat " + command + " to discard them\n";
  }

  // The Engine runs the project being replaced: it goes first, and what it rang
  // with it.
  if (command == "new") {
    playback_.halt();
    project_ = newProject();
    file_.clear();
    saved_ = projectSnapshot(project_);
    return "new project\n";
  }
  if (command == "open") {
    // Open builds a separate workspace, so a failure keeps the project, and
    // what rings in it.
    auto opened = openProject(std::filesystem::u8path(words[1]));
    playback_.halt();
    project_ = std::move(opened);
    file_ = words[1];
    saved_ = projectSnapshot(project_);
    report_ = true;
    return "opened " + file_ + '\n';
  }
  quitting_ = true;
  return {};
}

} // namespace modular::daw
