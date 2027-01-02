#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <array>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <filesystem>
#include <vector>

#include "NodeLayout.h"
#include "PluginHosting.h"
#include "PrimitivePalette.h"
#include "modular/Workspace.h"
#include "modular/GraphExecution.h"
#include "modular/nodes/PluginNode.h"
#ifdef MODULAR_VST3
#include "PluginPicker.h"
#include "modular/nodes/PluginWindow.h"
#endif

namespace modular::editor {

class EditorWindow {
public:
  int run(HINSTANCE instance, int show);

private:
  struct Endpoint {
    NodeId node;
    PortId port;
    bool input;
  };
  enum class Drag { None, Place, Move, Pan };
  enum class Transition { None, New, Open, Close };

  static LRESULT CALLBACK windowProc(HWND, UINT, WPARAM, LPARAM);
  LRESULT handle(UINT, WPARAM, LPARAM);
  void createControls();
  void resizeControls();
  void refreshInspector();
  void refreshRecorderStatus();
  void updateSelectionLabel();
  void updateSummary();
  void status(const std::wstring& message, bool error = false);
  CreationSettings readSettings() const;
  void applySettings();
  void deleteSelected();
  void paint();
  void paintContent(HDC dc);
  RECT canvasRect() const;
  RECT nodeRect(NodeId node) const;
  POINT portPoint(Endpoint port) const;
  NodePosition worldPoint(POINT point) const;
  std::optional<Endpoint> hitPort(POINT point) const;
  NodeId hitNode(POINT point) const;
  void leftDown(POINT point);
  void leftUp(POINT point);
  void mouseMove(POINT point);
  void cancelGesture();
  void selectPort(Endpoint port);
  void disconnectAt(POINT point);
  void toggleMode();
  void pollExecution();
  void requireEdit() const;
  void importMidi(bool browse);
  void fireSelected();
  void authoredChange();
  void updateTitle();
  std::optional<std::filesystem::path> chooseGraphFile(bool save);
  bool save(bool choosePath = false);
  bool confirmAbandon();
  void transition(Transition);
  void finishTransition();
  // Plugin nodes (docs/graph-editor.md#host-a-plugin).
  const nodes::PluginResolver& plugins() const;
  nodes::PluginNode* pluginAt(NodeId node);
#ifdef MODULAR_VST3
  std::wstring pluginEntryHelp() const;
  void placePlugin();
  void openPluginWindow(nodes::PluginWindow::Kind kind);
  void sweepPluginWindows();
  void closePluginWindows(NodeId node);
  void closeAllPluginWindows();
  void takePluginEdits();
  void showParamChoices(const nodes::PluginNode* node);
  void addParamInput();

  // An edit a plugin window made, which the window's thread takes once its message is
  // handled: a careless plugin may edit from another thread.
  struct PluginEditNote {
    NodeId node;
    nodes::PluginEdit edit;
  };
  // A plugin window on show, and the kind asked for, which a fallback may differ from.
  struct ShownPluginWindow {
    NodeId node;
    nodes::PluginWindow::Kind asked;
    std::unique_ptr<nodes::PluginWindow> window;
  };
  // The params Add param input offers on show, so they are shown again only on a change.
  struct ShownParams {
    NodeId node = kNoNode;
    std::vector<nodes::PluginParamId> ids;
    std::optional<nodes::PluginParamId> touched; // marked last touched
    bool operator==(const ShownParams&) const = default;
  };
#endif

  HWND window_ = nullptr;
  HFONT font_ = nullptr;
  HFONT title_font_ = nullptr;
  HFONT port_font_ = nullptr;
  NoPlugins no_plugins_;
#ifdef MODULAR_VST3
  // Before the graph, so a plugin that reports an edit as it goes still finds them.
  std::mutex plugin_edits_mutex_;
  std::vector<PluginEditNote> plugin_edits_; // guarded by plugin_edits_mutex_
  bool plugin_edits_posted_ = false;         // likewise
#endif
  Workspace workspace_;
  GraphExecution execution_;
  std::optional<GraphExecution::State> shown_state_ = GraphExecution::State::Idle;
  bool dirty_ = false;
  bool dialog_active_ = false;
  std::filesystem::path graph_path_;
  Transition pending_transition_ = Transition::None;
  std::optional<Workspace> replacement_;
  std::filesystem::path replacement_path_;
  NodeId selected_ = kNoNode;
  std::size_t palette_index_ = 0;
  std::array<CreationSettings, kPaletteSize> creation_settings_{};
  std::optional<Endpoint> wire_start_;
  Drag drag_ = Drag::None;
  POINT pointer_{};
  POINT drag_start_{};
  NodePosition drag_origin_{};
  NodePosition pan_{};
  bool error_ = false;
#ifdef MODULAR_VST3
  PluginCatalog catalog_;
  POINT plugin_drop_{};
  UnheardValues unheard_;
  ShownParams shown_params_;
  // Last, so they close before the nodes they show go.
  std::vector<ShownPluginWindow> plugin_windows_;
#endif
};

} // namespace modular::editor
