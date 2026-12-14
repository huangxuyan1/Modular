#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl3.h>
#else
#include <GL/gl.h>
#endif

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "Console.h"
#include "FileMenu.h"
#include "Fonts.h"
#include "Pacer.h"
#include "Session.h"
#include "SystemChoosers.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "imgui_internal.h"

// daw_gui [project file]: the DAW's window, one DAW session on a GLFW window drawn with
// OpenGL 3, for macOS and other systems that are not Windows (docs/macos.md). It is
// the Windows program (main.cpp) on another platform layer: the same session, console,
// window, pacing and file choosers, the system's own.
namespace {

constexpr char kUsage[] = "usage: daw_gui [project file]\n";
constexpr float kFontSize = 16.0f;
// While live, the window waits at most this long for an event between frames.
constexpr double kLiveFrameSeconds = 0.010;

// The drawing code, told when the user closes the window or drops files on it.
daw_gui::Window* drawing = nullptr;
// Whether an event since the last wait was input, which the window draws.
bool inputArrived = false;

void input() { inputArrived = true; }

// Installed before the toolkit's own, which hand each event on to these.
void watchInput(GLFWwindow* window) {
  glfwSetMouseButtonCallback(window, [](GLFWwindow*, int, int, int) { input(); });
  glfwSetScrollCallback(window, [](GLFWwindow*, double, double) { input(); });
  glfwSetKeyCallback(window, [](GLFWwindow*, int, int, int, int) { input(); });
  glfwSetCharCallback(window, [](GLFWwindow*, unsigned int) { input(); });
  glfwSetCursorPosCallback(window, [](GLFWwindow*, double, double) { input(); });
  glfwSetCursorEnterCallback(window, [](GLFWwindow*, int) { input(); });
  glfwSetWindowFocusCallback(window, [](GLFWwindow*, int) { input(); });
  glfwSetWindowRefreshCallback(window, [](GLFWwindow*) { input(); });
  glfwSetFramebufferSizeCallback(window, [](GLFWwindow*, int, int) { input(); });
  glfwSetWindowContentScaleCallback(window, [](GLFWwindow*, float, float) { input(); });
  // Closing asks about unsaved changes first; `quit` ends the program.
  glfwSetWindowCloseCallback(window, [](GLFWwindow* closing) {
    if (!drawing) return;
    glfwSetWindowShouldClose(closing, GLFW_FALSE);
    drawing->close();
    input();
  });
  // Files dropped, at the point they were let go, in the window's coordinates as the
  // toolkit counts them.
  glfwSetDropCallback(window, [](GLFWwindow* target, int count, const char** paths) {
    std::vector<std::string> files(paths, paths + count);
    double x = 0, y = 0;
    glfwGetCursorPos(target, &x, &y);
    if (drawing) drawing->drop(files, static_cast<float>(x), static_cast<float>(y));
    input();
  });
}

std::string utf8(const std::filesystem::path& path) {
  const auto spelled = path.u8string();
  return std::string(spelled.begin(), spelled.end());
}

int run(const std::optional<std::filesystem::path>& project) {
  glfwSetErrorCallback([](int code, const char* text) {
    std::fprintf(stderr, "daw_gui: GLFW error %d: %s\n", code, text);
  });
  if (!glfwInit()) return 1;
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
#ifdef __APPLE__
  // macOS offers OpenGL 3.2 and later only as a forward-compatible core profile. It
  // counts the window in points and draws it at the display's own density, which
  // the toolkit reads from the framebuffer, so nothing is scaled here.
  const char* const shaders = "#version 150";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
  const float scale = 1.0f;
#else
  const char* const shaders = "#version 130";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
  glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
  float scale = 1.0f, unused = 1.0f;
  if (GLFWmonitor* monitor = glfwGetPrimaryMonitor())
    glfwGetMonitorContentScale(monitor, &scale, &unused);
#endif
  GLFWwindow* window = glfwCreateWindow(1280, 800, "daw_gui", nullptr, nullptr);
  if (!window) {
    std::fputs("daw_gui could not open an OpenGL 3 window.\n", stderr);
    glfwTerminate();
    return 1;
  }
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);
  watchInput(window);

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  // As on Windows: no settings file, no keyboard navigation, no blinking caret.
  io.IniFilename = nullptr;
  io.ConfigInputTextCursorBlink = false;
  ImGui::StyleColorsDark();
  ImGui::GetStyle().ScaleAllSizes(scale);
  // The system's own fonts, mapped until the context is gone.
  const daw_gui::FontFiles fonts =
      daw_gui::addWindowFont(*io.Fonts, daw_gui::systemFontFolder(), kFontSize * scale);
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init(shaders);

  {
    modular::daw::Session session;
    // The sound device opens now, in the background, so Play finds it running.
    session.openDevice();
    // Lines run on the console's worker, so a bounce does not freeze the window.
    daw_gui::Console console(session, daw_gui::Console::Running::OnWorker);
    daw_gui::Window gui(console, daw_gui::systemChoosers());
    drawing = &gui;
    if (project) console.open(utf8(*project));
    std::string title;

    daw_gui::Pacer pacer;
    for (;;) {
      // Rest until an event comes when no frame is due; while live, draw again soon
      // whether or not one comes.
      pacer.setLive(gui.live());
      inputArrived = false;
      if (!pacer.shouldDraw()) glfwWaitEvents();
      else if (pacer.live()) glfwWaitEventsTimeout(kLiveFrameSeconds);
      else glfwPollEvents();
      if (inputArrived) pacer.input();
      if (!pacer.shouldDraw()) continue;

      ImGui_ImplOpenGL3_NewFrame();
      ImGui_ImplGlfw_NewFrame();
      ImGui::NewFrame();
      gui.draw();
      ImGui::Render();
      int width = 0, height = 0;
      glfwGetFramebufferSize(window, &width, &height);
      glViewport(0, 0, width, height);
      glClearColor(0.1f, 0.1f, 0.11f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      glfwSwapBuffers(window);
      pacer.drew();
      // The toolkit takes a batch of events one frame at a time, so a press and
      // release that came together, as a trackpad's tap sends them, are each drawn.
      if (!ImGui::GetCurrentContext()->InputEventsQueue.empty()) pacer.input();
      if (gui.title() != title) {
        title = gui.title();
        glfwSetWindowTitle(window, title.c_str());
      }

      // `quit`, typed or sent on closing, ends the program.
      if (console.quitting()) break;
    }
    drawing = nullptr;
  }

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
  return 0;
}

} // namespace

int main(int argc, char** argv) {
  // An older macOS adds a process serial number when Finder opens the program.
  std::vector<const char*> arguments;
  for (int i = 1; i < argc; ++i)
    if (std::strncmp(argv[i], "-psn_", 5) != 0) arguments.push_back(argv[i]);
  if (arguments.size() > 1) {
    std::fputs(kUsage, stderr);
    return 2;
  }
  std::optional<std::filesystem::path> project;
  if (!arguments.empty())
    project = std::filesystem::path(std::u8string(
        reinterpret_cast<const char8_t*>(arguments[0])));
  return run(project);
}
