// Hangs on scan: a bundle whose plugin factory never returns, as a plugin waiting on
// something that never comes does. Built as HangsOnScan.vst3, in a bundle's layout,
// apart from the fixtures a test loads in its own process: only the plugin list's scan
// opens it, in the helper's process, which the list ends once its time is up.

#include <chrono>
#include <thread>

extern "C" __declspec(dllexport) void* __stdcall GetPluginFactory() {
  volatile bool forever = true;
  while (forever) std::this_thread::sleep_for(std::chrono::seconds(1));
  return nullptr;
}
