#pragma once

#include "FileMenu.h"

// The system's file choosers for the window on GLFW (main_glfw.cpp): AppKit's Open and
// Save panels on macOS (SystemChoosersMac.mm), and elsewhere zenity's, where it is
// installed (SystemChoosersLinux.cpp). Each asks for one file of the kind the menu
// needs, a project, a WAV file or a soundfont, and a Save panel asks before replacing
// a file. The Windows program has its own, in main.cpp.
namespace daw_gui {

FileChoosers systemChoosers();

} // namespace daw_gui
