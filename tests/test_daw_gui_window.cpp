#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <string>

#include "Console.h"
#include "Pacer.h"
#include "Session.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_impl_null.h"
#include "imgui_internal.h"

// The real window's drawing code, run in process on Dear ImGui's null backend:
// no window, no graphics device and no person. Input goes in through the
// toolkit's own input queue, as a platform backend would put it there, and what
// the window drew is read back as the text the toolkit rendered.
namespace {

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// One toolkit context on the null backend, for one test.
class Toolkit {
public:
  Toolkit() {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().Fonts->AddFontDefault();
    ImGui_ImplNull_Init();
  }
  ~Toolkit() {
    ImGui_ImplNull_Shutdown();
    ImGui::DestroyContext();
  }
  Toolkit(const Toolkit&) = delete;
  Toolkit& operator=(const Toolkit&) = delete;

  // Draws one frame of the window and returns the text it rendered.
  std::string frame(daw_gui::Window& window) {
    ImGui_ImplNull_NewFrame();
    ImGui::NewFrame();
    ImGui::LogToBuffer();
    window.draw();
    std::string drawn = GImGui->LogBuffer.c_str();
    ImGui::LogFinish();
    ImGui::Render();
    ImGui_ImplNullRender_RenderDrawData(ImGui::GetDrawData());
    return drawn;
  }

  // Draws the frames the program would draw now, as its pacer allows, and
  // returns the text of the last.
  std::string settle(daw_gui::Window& window) {
    std::string drawn;
    while (pacer_.shouldDraw()) {
      drawn = frame(window);
      pacer_.drew();
    }
    return drawn;
  }

  // Types a line at whatever has the keyboard, then presses Enter, each event
  // followed by the frames the program would draw for it.
  void type(daw_gui::Window& window, const std::string& line) {
    ImGui::GetIO().AddInputCharactersUTF8(line.c_str());
    pacer_.input();
    settle(window);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
    pacer_.input();
    settle(window);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
    pacer_.input();
    settle(window);
  }

private:
  daw_gui::Pacer pacer_;
};

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("the window opens on the console with its prompt ready") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  daw_gui::Window window(console);
  const std::string drawn = toolkit.settle(window);
  CHECK(contains(drawn, "Transport"));
  CHECK(contains(drawn, "Arrangement"));
  CHECK(contains(drawn, "daw>"));
}

TEST_CASE("a command typed in the console goes to the session and its reply is shown") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  daw_gui::Window window(console);
  toolkit.settle(window);

  toolkit.type(window, "tempo 93");
  toolkit.type(window, "arrangement");
  REQUIRE(console.entries().size() == 2);
  CHECK(console.entries()[0].line == "tempo 93");
  CHECK(console.entries()[1].line == "arrangement");

  modular::daw::Session reference(quietSession());
  reference.run("tempo 93");
  const std::string reply = reference.run("arrangement");
  CHECK(console.entries()[1].reply == reply);
  CHECK(contains(reply, "93"));

  const std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "daw> tempo 93"));
  CHECK(contains(drawn, "daw> arrangement"));
  // Every line of the reply, as the session gave it.
  std::size_t start = 0;
  while (start < reply.size()) {
    const std::size_t end = reply.find('\n', start);
    const std::string line = reply.substr(start, end - start);
    CHECK_MESSAGE(contains(drawn, line), line);
    start = end + 1;
  }
}

TEST_CASE("a failed command's error is shown and the prompt stays ready") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  daw_gui::Console console(session);
  daw_gui::Window window(console);
  toolkit.settle(window);

  toolkit.type(window, "tempo 0");
  toolkit.type(window, "tempo 61");
  REQUIRE(console.entries().size() == 2);
  CHECK(console.entries()[0].failed);
  CHECK_FALSE(console.entries()[1].failed);
  const std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, console.entries()[0].reply.substr(0, 20)));
  CHECK(contains(session.run("tempo"), "61"));
}
