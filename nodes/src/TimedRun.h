#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A program run as a process of its own, with no window and its output going nowhere,
// and ended once it runs past a time limit: how the plugin list runs its scan helper
// (PluginList.cpp). Portable: a Windows branch and a POSIX one (TimedRun.cpp).

namespace modular::nodes {

// How a timed run ended.
struct RunEnd {
  enum class Kind : std::uint8_t { kExited, kCrashed, kTimedOut };
  Kind kind = Kind::kExited;
  // The exit code, or what the crash was: Windows' exception code, a POSIX signal.
  std::uint32_t code = 0;
};

// Runs `program` with `arguments`, each as the system spells it, and waits for it to
// end, ending it at `limit`. Nothing when it would not start.
std::optional<RunEnd> runTimed(const std::filesystem::path& program,
                               const std::vector<std::filesystem::path>& arguments,
                               std::chrono::milliseconds limit);

// How a message names a crash's code: "exception 0xC0000005", "signal 11".
std::string crashName(std::uint32_t code);

} // namespace modular::nodes
