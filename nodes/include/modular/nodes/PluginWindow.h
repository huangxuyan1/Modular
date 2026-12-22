#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "PluginNode.h"

// A plugin's window (CONTEXT.md, "Plugin window"; docs/node-io.md#plugin-windows): the
// window code the DAW's window and the graph editor share, plain Win32, built as
// modular_plugin_window on Windows alone (nodes/src/PluginWindowWin32.cpp).

namespace modular::nodes {

// A floating window of its own for one plugin node: the plugin's own interface, or the
// generic window, a slider per automatable param under a box that filters them by
// name. A plugin has at most one of each open, side by side. A window is made, used
// and destroyed on the thread that made the node, whose window messages that thread
// pumps (pumpPluginMessages()), and is destroyed before the node.
//
// Edits. A person's edits reach the node's onEdit() handler, whichever window they are
// made in: a param's begin, its values and its end, and "changed" for a change that is
// no param. In the plugin's own window the plugin makes them; in the generic window a
// slider drag makes them through PluginNode::edit(), so they move the plugin as its
// own window would. Every begin gets its end: a window closed mid-drag ends the edit,
// even for a plugin that leaves its own open. An app turns the edits into what it
// keeps, such as command lines; its handler runs inside the window's message handling,
// so it may queue work but must not close or destroy the window there.
//
// Nothing about a window is the project's: opening or closing one changes neither the
// plugin's state nor its node, and closing it leaves the plugin loaded and as it was.
class PluginWindow {
public:
  enum class Kind : std::uint8_t {
    kOwn,     // the plugin's own interface
    kGeneric, // a slider per automatable param, with a filter box
  };

  // The generic window's controls, as a person finds them: the filter box, an edit
  // control, and the list of sliders, each a child of handle().
  static constexpr int kFilterBox = 101;
  static constexpr int kParamList = 102;

  // Opens a window for the node's plugin and shows it, titled `title`, or the plugin's
  // name when that is empty. Asked for kOwn, a plugin with no window of its own, or
  // whose own will not open, gets the generic window in its place, and notice() says
  // why, naming the plugin. Throws std::invalid_argument on another thread than the
  // node's, while the node is missing, and while the plugin has the kind that would
  // open open already; std::runtime_error when Windows will not make a window.
  PluginWindow(PluginNode& node, Kind kind, std::string title = {});
  // Closes the window if it is open.
  ~PluginWindow();
  PluginWindow(const PluginWindow&) = delete;
  PluginWindow& operator=(const PluginWindow&) = delete;

  // Which window opened: kGeneric in place of an own window that did not.
  Kind kind() const;
  // Why the plugin's own window did not open, "Test Gain has no window of its own" or
  // "Synth's own window would not open: <why>", shown above the generic window's
  // filter box; empty when nothing was refused.
  const std::string& notice() const;
  // False once closed, by close() or by a person at its close box; the plugin stays.
  bool isOpen() const;
  // The window, an HWND; null once closed.
  void* handle() const;
  // Closes it, as its close box does.
  void close();

  // One slider of the generic window as it shows it: the param's name, its value from
  // 0 to 1 and the plugin's own text for that value.
  struct Row {
    PluginParamId id = 0;
    std::string name;
    double value = 0;
    std::string text;
  };
  // The params the generic window lists, in the plugin's order: every automatable one
  // whose name holds each word typed in the filter box, case aside. Empty for an own
  // window, and once closed.
  std::vector<Row> rows() const;

  // Where a param's slider lies, in kParamList's client coordinates: a press or a move
  // at x gives the value (x - left) / (right - 1 - left), clamped to 0 to 1. Nothing
  // when its row is not listed or is scrolled out of view.
  struct Area {
    int left = 0, top = 0, right = 0, bottom = 0;
  };
  std::optional<Area> sliderArea(PluginParamId id) const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace modular::nodes
