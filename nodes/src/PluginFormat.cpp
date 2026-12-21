#include "modular/nodes/PluginFormat.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef MODULAR_VST3
#include "Vst3Format.h"
#endif

namespace modular::nodes {

std::string describe(const PluginReference& reference) {
  std::string about = reference.vendor;
  if (!reference.version.empty())
    about += (about.empty() ? "" : " ") + reference.version;
  return about.empty() ? reference.name : reference.name + " (" + about + ")";
}

std::span<const PluginFormat* const> pluginFormats() {
#ifdef MODULAR_VST3
  static const PluginFormat* const formats[] = {&vst3Format()};
  return formats;
#else
  return {};
#endif
}

void pumpPluginMessages() {
#ifdef _WIN32
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
    if (message.message == WM_QUIT) { // the thread's own loop's to see, not ours
      PostQuitMessage(static_cast<int>(message.wParam));
      return;
    }
    TranslateMessage(&message);
    DispatchMessageW(&message);
  }
#endif
}

} // namespace modular::nodes
