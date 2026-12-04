#pragma once

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Console.h"

// The File menu as plain C++: what New, Open, Save, Save As, Bounce and closing
// the window send as command lines, the unsaved-changes question they ask and
// the stop they send first while the song plays. The window draws the menu and
// the question; the program supplies the system's file choosers.
namespace daw_gui {

// The system's file choosers. Each returns the chosen file's path in UTF-8, or
// nothing when the user cancelled. An empty chooser counts as cancelled.
struct FileChoosers {
  std::function<std::optional<std::string>()> openProject;
  std::function<std::optional<std::string>()> saveProject;
  std::function<std::optional<std::string>()> bounceTo;
};

enum class FileAction { New, Open, Save, SaveAs, Bounce, Close };

// The answers to "the project has unsaved changes".
enum class Answer { Save, Discard, Cancel };

class FileMenu {
public:
  FileMenu(Console& console, FileChoosers choosers)
      : console_(console), choosers_(std::move(choosers)) {}

  // A File command, its key, or closing the window. While the song plays, New,
  // Open and Bounce send `stop` first and go on once it has run. New, Open and
  // Close with unsaved changes ask first. Ignored while a line runs or the
  // question waits.
  void request(FileAction action);
  // Goes on with a request that waits for its `stop`; the window calls it once
  // a frame, after the console's update().
  void update();

  // Whether the unsaved-changes question waits for an answer.
  bool asking() const { return asking_.has_value(); }
  // Save saves first, to the project's file or one chosen, and then does what
  // was asked only if the save worked; Discard sends the asked line twice, as
  // the session's notice asks; Cancel sends nothing.
  void answer(Answer answer);

private:
  void proceed(FileAction action);
  void go(FileAction action, std::optional<Answer> answer);

  Console& console_;
  FileChoosers choosers_;
  std::optional<FileAction> stopping_;  // waits for its stop to run
  std::optional<FileAction> asking_;    // waits for the answer
};

// The window's title: the project's file name, or "Untitled", with a `*` while
// there are unsaved changes: "song.modular* - daw_gui".
std::string windowTitle(const std::string& file, bool unsaved);

} // namespace daw_gui
