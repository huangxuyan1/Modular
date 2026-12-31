#include "TimedRun.h"

#include <cstdio>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
#endif

namespace modular::nodes {

namespace fs = std::filesystem;

#ifdef _WIN32

namespace {

// An argument as the C runtime's reading of a command line takes it back.
std::wstring quoted(const std::wstring& argument) {
  if (!argument.empty() && argument.find_first_of(L" \t\n\v\"") == std::wstring::npos)
    return argument;
  std::wstring out = L"\"";
  for (auto at = argument.begin();; ++at) {
    std::size_t backslashes = 0;
    while (at != argument.end() && *at == L'\\') {
      ++at;
      ++backslashes;
    }
    if (at == argument.end()) {
      out.append(backslashes * 2, L'\\');
      break;
    }
    out.append(*at == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    out += *at;
  }
  return out + L'"';
}

// How long an ended process may take to go before the run gives up waiting on it.
constexpr DWORD kEndingWait = 5000;

} // namespace

std::optional<RunEnd> runTimed(const fs::path& program,
                               const std::vector<fs::path>& arguments,
                               std::chrono::milliseconds limit) {
  std::wstring line = quoted(program.native());
  for (const auto& argument : arguments) line += L' ' + quoted(argument.native());
  STARTUPINFOW startup{};
  startup.cb = sizeof startup;
  PROCESS_INFORMATION process{};
  // A console program of its own console, which no one sees, even from a windowed app.
  if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE,
                      CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
    return std::nullopt;
  CloseHandle(process.hThread);
  RunEnd end;
  if (WaitForSingleObject(process.hProcess, static_cast<DWORD>(limit.count())) !=
      WAIT_OBJECT_0) {
    TerminateProcess(process.hProcess, 1);
    WaitForSingleObject(process.hProcess, kEndingWait);
    end.kind = RunEnd::Kind::kTimedOut;
  } else {
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    end.code = code;
    // An exception's status as the exit code, as Windows ends a process it crashed.
    if ((code & 0xC0000000u) == 0xC0000000u) end.kind = RunEnd::Kind::kCrashed;
  }
  CloseHandle(process.hProcess);
  return end;
}

std::string crashName(std::uint32_t code) {
  char text[32];
  std::snprintf(text, sizeof text, "exception 0x%08X", code);
  return text;
}

#else

std::optional<RunEnd> runTimed(const fs::path& program,
                               const std::vector<fs::path>& arguments,
                               std::chrono::milliseconds limit) {
  posix_spawn_file_actions_t quiet;
  posix_spawn_file_actions_init(&quiet);
  for (int stream = 0; stream <= 2; ++stream)
    posix_spawn_file_actions_addopen(&quiet, stream, "/dev/null",
                                     stream == 0 ? O_RDONLY : O_WRONLY, 0);
  std::vector<std::string> texts = {program.native()};
  for (const auto& argument : arguments) texts.push_back(argument.native());
  std::vector<char*> argv;
  for (auto& text : texts) argv.push_back(text.data());
  argv.push_back(nullptr);
  pid_t child = 0;
  const int started =
      posix_spawn(&child, program.c_str(), &quiet, nullptr, argv.data(), environ);
  posix_spawn_file_actions_destroy(&quiet);
  if (started != 0) return std::nullopt;
  const auto deadline = std::chrono::steady_clock::now() + limit;
  int status = 0;
  for (;;) {
    const pid_t done = waitpid(child, &status, WNOHANG);
    if (done == child) break;
    if ((done < 0 && errno != EINTR) || std::chrono::steady_clock::now() >= deadline) {
      kill(child, SIGKILL);
      while (waitpid(child, &status, 0) < 0 && errno == EINTR) {
      }
      return RunEnd{RunEnd::Kind::kTimedOut, 0};
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  if (WIFSIGNALED(status))
    return RunEnd{RunEnd::Kind::kCrashed, static_cast<std::uint32_t>(WTERMSIG(status))};
  return RunEnd{RunEnd::Kind::kExited, static_cast<std::uint32_t>(WEXITSTATUS(status))};
}

std::string crashName(std::uint32_t signal) { return "signal " + std::to_string(signal); }

#endif

} // namespace modular::nodes
