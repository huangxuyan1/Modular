// plugin_scan: the plugin list's scan helper (docs/node-io.md#the-plugin-list). The
// list runs it once per bundle, as
//
//   plugin_scan <format> <bundle> <out>
//
// and reads what it wrote to <out>. Loading a plugin runs the plugin's own code, so
// each bundle is scanned in a process of its own: a plugin that crashes or hangs takes
// this program with it, never the app, and the list skips its bundle.

#include <filesystem>
#include <string>

#include "modular/nodes/PluginList.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <crtdbg.h>
#include <objbase.h>
#include <stdlib.h>

namespace {

// A crash ends this program at once with the exception's code, which the list reads,
// rather than waiting on an error report or a debugger nobody will answer.
LONG WINAPI endOnCrash(EXCEPTION_POINTERS* crash) {
  TerminateProcess(GetCurrentProcess(), crash->ExceptionRecord->ExceptionCode);
  return EXCEPTION_EXECUTE_HANDLER;
}

void neverAsk() {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  SetUnhandledExceptionFilter(endOnCrash);
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
  _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
}

} // namespace

int wmain(int argc, wchar_t** argv) {
  neverAsk();
  if (argc != 4) return modular::nodes::kPluginScanMisused;
  // Plugins may use COM on the thread that makes them, as they may in an app.
  const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
  const auto format = std::filesystem::path(argv[1]).u8string();
  const int code = modular::nodes::scanPluginBundle(
      std::string(format.begin(), format.end()), argv[2], argv[3]);
  if (com) CoUninitialize();
  return code;
}

#else

int main(int argc, char** argv) {
  if (argc != 4) return modular::nodes::kPluginScanMisused;
  return modular::nodes::scanPluginBundle(argv[1], argv[2], argv[3]);
}

#endif
