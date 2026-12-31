// Crashes on scan: a bundle whose plugin factory crashes the program that asks for it,
// as a plugin with a fault in its start-up code does. Built as CrashesOnScan.vst3, in a
// bundle's layout, apart from the fixtures a test loads in its own process: only the
// plugin list's scan opens it, in the helper's process, and skips it.

extern "C" __declspec(dllexport) void* __stdcall GetPluginFactory() {
  volatile int* nowhere = nullptr;
  *nowhere = 1; // an access violation
  return nullptr;
}
