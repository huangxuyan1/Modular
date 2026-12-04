#pragma once

#include <string>

#include "Arrangement.h"
#include "Console.h"
#include "FileMenu.h"
#include "ViewData.h"

// The window's drawing code: the one place that calls the toolkit. It draws the
// transport bar, the arrangement, the bottom pane and the status line where the
// layout puts them, from the console's view data; every change to the project
// it makes is a line handed to the console.
namespace daw_gui {

class Window {
public:
  // The choosers are the system's file choosers in the program and a test's own
  // in a test; an empty one counts as cancelled.
  explicit Window(Console& console, FileChoosers choosers = {});

  // Draws one frame over the whole of the toolkit's display, inside a frame the
  // caller began. It first takes in what the console finished.
  void draw();

  // The window is being closed: asks about unsaved changes, then sends `quit`.
  void close();

  // Whether frames are wanted without input: the song plays, so the playhead
  // moves, or a line runs.
  bool live() const;
  // The project's file and whether it has unsaved changes (windowTitle).
  std::string title() const;

  // The clip the user selected, by its track's id and its own; nothing at all
  // when no clip is selected. Where the user is looking, never in the project.
  struct Selection {
    modular::NodeId track = modular::kNoNode;
    modular::NodeId clip = modular::kNoNode;
  };
  const Selection& selection() const { return selection_; }
  // The arrangement's geometry as last drawn, scroll and zoom included.
  const ArrangementView& arrangement() const { return arrangement_; }

private:
  void keys();
  void drawTransport();
  void drawFileMenu();
  void drawArrangement();
  void pointer(const modular::daw::ViewData& view, std::size_t rows);
  void drawBottomPane();
  void drawConsole();
  void drawStatus();
  void drawQuestion();
  // A gesture's line. While a line runs, a gesture sends nothing, since what
  // it would send was read before that line changed the project.
  void send(const std::string& line);
  void playOrStop();

  Console& console_;
  FileMenu files_;
  // Where the user is looking, never part of the project.
  ArrangementView arrangement_;
  Selection selection_;
  bool firstFrame_ = true;
  bool focusPrompt_ = true;
  bool promptActive_ = false;
  std::size_t linesShown_ = 0;
  std::string prompt_;
  // The tempo as it is being typed, until Enter sends it.
  double tempo_ = 0;
  bool typingTempo_ = false;
};

} // namespace daw_gui
