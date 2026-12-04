#pragma once

#include <string>

#include "Console.h"

// The window's drawing code: the one place that calls the toolkit. It draws the
// frame the layout gives and fills the console pane; every change to the
// project it makes is a line handed to the console.
namespace daw_gui {

class Window {
public:
  explicit Window(Console& console) : console_(console) {}

  // Draws one frame over the whole of the toolkit's display, inside a frame the
  // caller began.
  void draw();

private:
  void drawBottomPane();
  void drawConsole();

  Console& console_;
  // Where the user is looking, never part of the project.
  bool firstFrame_ = true;
  bool focusPrompt_ = true;
  std::size_t linesShown_ = 0;
  std::string prompt_;
};

} // namespace daw_gui
