#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#include "Arrangement.h"
#include "Console.h"
#include "FileMenu.h"
#include "Pacer.h"
#include "Session.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_impl_null.h"
#include "imgui_internal.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"

// The real window's drawing code, run in process on Dear ImGui's null backend:
// no window, no graphics device and no person. Input goes in through the
// toolkit's own input queue, as a platform backend would put it there, and what
// the window drew is read back as the text the toolkit rendered. Lines run on
// the console's worker, as in the program, and a test waits for them with
// finish().
namespace {

using Lines = std::vector<std::string>;
using daw_gui::Console;

modular::daw::Session::Options quietSession() {
  modular::daw::Session::Options options;
  options.device = {};
  options.stepByHand = true;
  return options;
}

// A sound device that takes every block and plays nothing.
class SilentDevice : public modular::daw::SoundDevice {
public:
  std::string write(std::span<const float>, std::span<const float>) override {
    return {};
  }
};

// A session whose play loop the test steps by hand, one 512-frame block at a
// time; at 120 beats per minute a beat is 24000 frames.
modular::daw::Session::Options steppedSession() {
  modular::daw::Session::Options options;
  options.device = [](double,
                      std::uint32_t) -> std::unique_ptr<modular::daw::SoundDevice> {
    return std::make_unique<SilentDevice>();
  };
  options.stepByHand = true;
  return options;
}

// A folder of the test's own, removed afterwards.
struct Folder {
  std::filesystem::path path = std::filesystem::temp_directory_path() /
      ("modular-daw-gui-window-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()));
  Folder() {
    if (!std::filesystem::create_directory(path))
      throw std::runtime_error("could not reserve test directory");
  }
  ~Folder() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  std::string file(const std::string& name) const { return (path / name).string(); }
  std::string write(const std::string& name,
                    const std::vector<std::uint8_t>& bytes) const {
    std::ofstream out(path / name, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return file(name);
  }
};

std::string quoted(const std::string& path) { return '"' + path + '"'; }

// A looping square tone on presets 0:0 and 0:33.
std::vector<std::uint8_t> toneFont() {
  sf2test::File file;
  std::vector<std::int16_t> points(400);
  for (std::size_t i = 0; i < points.size(); ++i)
    points[i] = (i / 20) % 2 ? 9000 : -9000;
  sf2test::Sample tone{"tone", points};
  tone.loop = sf2test::Loop{100, 300};
  file.samples = {tone};
  file.instruments.push_back(
      {"tone", {sf2test::Zone{{sf2test::set(sf2test::gen::kSampleModes, 1),
                               sf2test::set(sf2test::gen::kSampleId, 0)}}}});
  const auto instrument = sf2test::set(sf2test::gen::kInstrument, 0);
  file.presets.push_back({"piano", 0, 0, {{{instrument}}}});
  file.presets.push_back({"bass", 33, 0, {{{instrument}}}});
  return sf2test::build(file);
}

// One note per beat for `beats` beats, at 480 ticks to a beat.
std::vector<std::uint8_t> notes(int beats, int key) {
  std::vector<miditest::Event> events;
  for (int beat = 0; beat < beats; ++beat) {
    events.push_back(miditest::noteOn(480 * beat, key, 100));
    events.push_back(miditest::noteOff(480 * beat + 240, key));
  }
  return miditest::midiFile(events, 480 * beats);
}

// A song saved by a script run in a session of its own: two tracks, three clips.
std::string songFile(const Folder& folder) {
  const auto font = quoted(folder.write("tone.sf2", toneFont()));
  const auto riff = quoted(folder.write("riff.mid", notes(16, 48)));
  const auto hook = quoted(folder.write("hook.mid", notes(6, 67)));
  const auto song = folder.file("song.modular");
  modular::daw::Session script(quietSession());
  for (const std::string& line :
       Lines{"tempo 128", "track add Bass " + font + " 33", "track add Keys " + font,
        "clip import Bass " + riff, "clip import Bass " + riff + " 9",
        "clip import Keys " + hook + " 5:3 chorus", "save " + quoted(song)}) {
    const auto reply = script.run(line);
    REQUIRE_MESSAGE(!script.failed(), line << " -> " << reply);
  }
  return song;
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

  // Draws the frames the program would draw now for input, as its pacer
  // allows, and returns the text of the last.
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
    input(window);
    key(window, ImGuiKey_Enter);
  }

  // Presses and lets go of a key, with Ctrl held when asked. Space also types
  // its character, as the Win32 backend would.
  void key(daw_gui::Window& window, ImGuiKey key, bool ctrl = false) {
    ImGuiIO& io = ImGui::GetIO();
    if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, true);
    io.AddKeyEvent(key, true);
    if (key == ImGuiKey_Space) io.AddInputCharacter(' ');
    input(window);
    io.AddKeyEvent(key, false);
    if (ctrl) io.AddKeyEvent(ImGuiMod_Ctrl, false);
    input(window);
  }

  void move(daw_gui::Window& window, float x, float y) {
    ImGui::GetIO().AddMousePosEvent(x, y);
    input(window);
  }

  // Moves to the point, presses the left button there and lets it go.
  void click(daw_gui::Window& window, float x, float y) {
    move(window, x, y);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    input(window);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    input(window);
  }

  // Turns the mouse wheel over the point, with Ctrl or Shift held when asked.
  void wheel(daw_gui::Window& window, float x, float y, float turns, ImGuiKey held) {
    ImGuiIO& io = ImGui::GetIO();
    move(window, x, y);
    if (held != ImGuiKey_None) io.AddKeyEvent(held, true);
    io.AddMouseWheelEvent(0, turns);
    input(window);
    if (held != ImGuiKey_None) io.AddKeyEvent(held, false);
    input(window);
  }

  // Where the item `label` of the toolkit window `area` is, found as the
  // pointer finds it: by moving over the area until the toolkit says the item
  // with that label's id is hovered.
  ImVec2 find(daw_gui::Window& window, const char* area, const char* label) {
    ImGuiWindow* found = ImGui::FindWindowByName(area);
    REQUIRE_MESSAGE(found, area);
    return find(window, area, found->GetID(label), label);
  }

  // The same, for an item whose id the test works out.
  ImVec2 find(daw_gui::Window& window, const char* area, ImGuiID id, const char* label) {
    ImGuiWindow* found = ImGui::FindWindowByName(area);
    REQUIRE_MESSAGE(found, area);
    const ImRect rect = found->Rect();
    for (float y = rect.Min.y + 2; y < rect.Max.y; y += 5)
      for (float x = rect.Min.x + 2; x < rect.Max.x; x += 5) {
        ImGui::GetIO().AddMousePosEvent(x, y);
        frame(window);
        if (GImGui->HoveredId == id) return {x, y};
      }
    FAIL("no item " << label << " in " << area);
    return {};
  }

  void clickItem(daw_gui::Window& window, const char* area, const char* label) {
    const ImVec2 at = find(window, area, label);
    click(window, at.x, at.y);
  }

private:
  void input(daw_gui::Window& window) {
    pacer_.input();
    settle(window);
  }

  daw_gui::Pacer pacer_;
};

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

Lines linesOf(const Console& console) {
  Lines lines;
  for (const auto& entry : console.entries()) lines.push_back(entry.line);
  return lines;
}

float middle(const daw_gui::Area& area) { return area.y + area.height / 2; }
float centre(const daw_gui::Area& area) { return area.x + area.width / 2; }

// What the window drew for the playhead's position.
std::string barText(const Console& console) {
  return "Bar " + daw_gui::positionText(*console.view().transport.position);
}

} // namespace

TEST_CASE("the window opens on the transport bar, the arrangement and the console") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  const std::string drawn = toolkit.settle(window);
  for (const char* part : {"File", "Play", "Stop", "Bar 1:1", "Tempo", "daw>"})
    CHECK_MESSAGE(contains(drawn, part), part);
  CHECK(window.title() == "Untitled - daw_gui");
  CHECK_FALSE(window.live());
}

TEST_CASE("a command typed in the console goes to the session and its reply is shown") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);

  toolkit.type(window, "tempo 93");
  console.finish();
  toolkit.type(window, "arrangement");
  console.finish();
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
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);

  toolkit.type(window, "tempo 0");
  console.finish();
  toolkit.type(window, "tempo 61");
  console.finish();
  REQUIRE(console.entries().size() == 2);
  CHECK(console.entries()[0].failed);
  CHECK_FALSE(console.entries()[1].failed);
  const std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, console.entries()[0].reply.substr(0, 20)));
  CHECK(contains(session.run("tempo"), "61"));
}

TEST_CASE("a project built by a script is drawn from its view data") {
  Folder folder;
  const auto song = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  console.open(song);
  console.finish();
  const std::string drawn = toolkit.settle(window);

  const auto& view = console.view();
  REQUIRE(view.tracks.size() == 2);
  for (const auto& track : view.tracks) {
    CHECK_MESSAGE(contains(drawn, track.name), track.name);
    CHECK_MESSAGE(contains(drawn, track.instrument), track.instrument);
    for (const auto& clip : track.clips)
      CHECK_MESSAGE(contains(drawn, clip.name), clip.name);
  }
  CHECK(contains(drawn, "Bar 1:1"));
  CHECK(window.title() == "song.modular - daw_gui");

  // Each clip lies where its start and length put it: clicking inside one
  // selects that clip, and nothing is sent.
  const auto lines = linesOf(console);
  for (std::size_t row = 0; row < view.tracks.size(); ++row)
    for (const auto& clip : view.tracks[row].clips) {
      const auto area = daw_gui::clipArea(window.arrangement(), row, clip);
      CHECK(area.x == doctest::Approx(window.arrangement().timeline.x(clip.start)));
      toolkit.click(window, area.x + 3, middle(area));
      CHECK(window.selection().track == view.tracks[row].id);
      CHECK(window.selection().clip == clip.id);
      toolkit.click(window, area.x + area.width - 3, middle(area));
      CHECK(window.selection().clip == clip.id);
    }
  // Empty lane space selects nothing.
  const auto keys = daw_gui::rowArea(window.arrangement(), 1);
  toolkit.click(window, window.arrangement().timeline.x(40), middle(keys));
  CHECK(window.selection().clip == modular::kNoNode);
  CHECK(linesOf(console) == lines);
}

TEST_CASE("clicking the ruler seeks, stopped or playing, and Space plays and stops") {
  Toolkit toolkit;
  modular::daw::Session session(steppedSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  const auto& arrangement = window.arrangement();
  const float ruler = middle(arrangement.frame.ruler);

  toolkit.click(window, arrangement.timeline.x(9.5), ruler);
  console.finish();
  CHECK(linesOf(console) == Lines{"seek 3:2"});
  CHECK(*console.view().transport.position == 9);
  CHECK(contains(toolkit.frame(window), "Bar 3:2"));

  // The click left the prompt; Space now plays.
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  CHECK(linesOf(console).back() == "play");
  CHECK(console.view().transport.playing);
  CHECK(window.live());
  for (int block = 0; block < 100; ++block) REQUIRE(session.step());
  const std::string playing = toolkit.frame(window);
  CHECK(*console.view().transport.position > 10);
  CHECK(contains(playing, barText(console)));

  toolkit.click(window, arrangement.timeline.x(20.2), ruler);
  console.finish();
  CHECK(linesOf(console).back() == "seek 6:1");
  CHECK(console.view().transport.playing);
  session.step();
  toolkit.frame(window);
  CHECK(*console.view().transport.position >= 20);

  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  toolkit.frame(window);
  CHECK(linesOf(console) == Lines{"seek 3:2", "play", "seek 6:1", "stop"});
  CHECK_FALSE(console.view().transport.playing);
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("play and stop with the buttons and a stepped device; the tempo is typed") {
  Toolkit toolkit;
  modular::daw::Session session(steppedSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);

  // The console's prompt has the keyboard and is empty: Space plays all the same
  // and types nothing.
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  REQUIRE(linesOf(console) == Lines{"play"});
  for (int block = 0; block < 100; ++block) REQUIRE(session.step());
  const std::string playing = toolkit.frame(window);
  CHECK(contains(playing, barText(console)));
  toolkit.clickItem(window, "##transport", "Stop");
  console.finish();
  toolkit.clickItem(window, "##transport", "Play");
  console.finish();
  toolkit.clickItem(window, "##transport", "Stop");
  console.finish();
  CHECK(linesOf(console) == Lines{"play", "stop", "play", "stop"});

  const ImVec2 tempo = toolkit.find(window, "##transport", "##tempo");
  toolkit.click(window, tempo.x, tempo.y);
  toolkit.key(window, ImGuiKey_A, true);
  toolkit.type(window, "140");
  console.finish();
  CHECK(linesOf(console).back() == "tempo 140");
  CHECK(*console.view().tempo == 140);
  // The prompt typed nothing: a line typed now is sent as typed.
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  toolkit.click(window, 600,
                bottom->Rect().Max.y - ImGui::GetStyle().WindowPadding.y -
                    ImGui::GetFrameHeight() / 2);
  toolkit.type(window, "status");
  console.finish();
  CHECK(linesOf(console).back() == "status");
}

TEST_CASE("New with unsaved changes asks Save, Discard or Cancel") {
  Folder folder;
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  const auto saved = folder.file("saved.modular");
  daw_gui::FileChoosers choosers;
  choosers.saveProject = [&] { return std::optional<std::string>(saved); };
  daw_gui::Window window(console, choosers);
  toolkit.settle(window);
  toolkit.type(window, "tempo 90");
  console.finish();
  CHECK(window.title() == "Untitled* - daw_gui");

  toolkit.key(window, ImGuiKey_N, true);
  const std::string asked = toolkit.frame(window);
  CHECK(contains(asked, "The project has unsaved changes."));

  SUBCASE("Cancel") {
    toolkit.clickItem(window, "Unsaved changes", "Cancel");
    console.finish();
    CHECK(linesOf(console) == Lines{"tempo 90"});
    CHECK(console.unsaved());
  }
  SUBCASE("Discard") {
    toolkit.clickItem(window, "Unsaved changes", "Discard");
    console.finish();
    CHECK(linesOf(console) == Lines{"tempo 90", "new", "new"});
    CHECK_FALSE(console.unsaved());
    CHECK(*console.view().tempo != 90);
  }
  SUBCASE("Save") {
    toolkit.clickItem(window, "Unsaved changes", "Save");
    console.finish();
    CHECK(linesOf(console) == Lines{"tempo 90", "save " + quoted(saved), "new"});
    CHECK(std::filesystem::exists(saved));
  }
  toolkit.settle(window);
  CHECK_FALSE(contains(toolkit.frame(window), "The project has unsaved changes."));
}

TEST_CASE("the File menu and Ctrl+S save, and the title follows the file") {
  Folder folder;
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  const auto saved = folder.file("first.modular");
  const auto wav = folder.file("song.wav");
  daw_gui::FileChoosers choosers;
  choosers.saveProject = [&] { return std::optional<std::string>(saved); };
  choosers.bounceTo = [&] { return std::optional<std::string>(wav); };
  daw_gui::Window window(console, choosers);
  toolkit.settle(window);
  toolkit.type(window, "tempo 90");
  console.finish();

  toolkit.key(window, ImGuiKey_S, true);
  console.finish();
  toolkit.settle(window);
  CHECK(window.title() == "first.modular - daw_gui");

  toolkit.clickItem(window, "##transport", "File");
  ImGuiWindow* transport = ImGui::FindWindowByName("##transport");
  char menu[32];
  ImFormatString(menu, sizeof menu, "##Popup_%08x", transport->GetID("##file"));
  // A menu item's id is that of an unnamed item under its label.
  ImGuiWindow* popup = ImGui::FindWindowByName(menu);
  REQUIRE(popup);
  const ImGuiID item = ImHashStr("", 0, popup->GetID("Bounce..."));
  const ImVec2 bounce = toolkit.find(window, menu, item, "Bounce...");
  toolkit.click(window, bounce.x, bounce.y);
  console.finish();
  CHECK(linesOf(console) ==
        Lines{"tempo 90", "save " + quoted(saved), "bounce " + quoted(wav)});
  CHECK(std::filesystem::exists(wav));
}

TEST_CASE("closing the window with unsaved changes asks, then quits") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  window.close();
  console.finish();
  CHECK(linesOf(console) == Lines{"quit"});
  CHECK(console.quitting());

  modular::daw::Session other(quietSession());
  Console second(other, Console::Running::OnWorker);
  daw_gui::Window unsaved(second);
  toolkit.settle(unsaved);
  toolkit.type(unsaved, "tempo 90");
  second.finish();
  unsaved.close();
  toolkit.frame(unsaved);
  toolkit.frame(unsaved);
  toolkit.clickItem(unsaved, "Unsaved changes", "Discard");
  second.finish();
  CHECK(linesOf(second) == Lines{"tempo 90", "quit", "quit"});
  CHECK(second.quitting());
}

TEST_CASE("a slow line runs while the window keeps drawing") {
  Toolkit toolkit;
  // The device opens only when the test says so: `play` waits until then.
  std::promise<void> release;
  std::shared_future<void> released = release.get_future().share();
  modular::daw::Session::Options options = steppedSession();
  options.device = [released](double, std::uint32_t)
      -> std::unique_ptr<modular::daw::SoundDevice> {
    released.wait();
    return std::make_unique<SilentDevice>();
  };
  modular::daw::Session session(options);
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  // Made after the console, so it goes first: a failed check still lets the
  // worker's `play` end before the console joins it.
  struct Releaser {
    std::promise<void>& promise;
    bool done = false;
    void now() {
      if (!done) promise.set_value();
      done = true;
    }
    ~Releaser() { now(); }
  } releaser{release};
  toolkit.settle(window);

  toolkit.key(window, ImGuiKey_Space);
  CHECK(console.busy());
  CHECK(window.live());
  std::string drawn;
  for (int frame = 0; frame < 10; ++frame) drawn = toolkit.frame(window);
  CHECK(contains(drawn, "Working"));
  // A gesture while the line runs sends nothing.
  toolkit.key(window, ImGuiKey_Space);
  toolkit.key(window, ImGuiKey_N, true);
  releaser.now();
  console.finish();
  CHECK(linesOf(console) == Lines{"play"});
  CHECK(console.view().transport.playing);
}

TEST_CASE("selection, scroll and zoom stay in the window and never reach the project") {
  Folder folder;
  const auto song = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  console.open(song);
  console.finish();
  toolkit.settle(window);
  const auto before = session.run("view");
  const auto lines = linesOf(console);
  const auto& arrangement = window.arrangement();
  const float x = centre(arrangement.frame.lanes);
  const float y = middle(daw_gui::rowArea(arrangement, 0));

  const float zoom = arrangement.timeline.pixelsPerBeat;
  toolkit.wheel(window, x, y, 1, ImGuiMod_Ctrl);
  CHECK(arrangement.timeline.pixelsPerBeat > zoom);
  toolkit.wheel(window, x, y, -1, ImGuiMod_Shift);
  CHECK(arrangement.timeline.scroll > 0);
  const auto& clip = console.view().tracks[0].clips[1];
  const auto area = daw_gui::clipArea(arrangement, 0, clip);
  toolkit.click(window, area.x + 2, middle(area));
  CHECK(window.selection().clip == clip.id);

  CHECK(linesOf(console) == lines);
  CHECK_FALSE(session.unsaved());
  CHECK(session.run("view") == before);
}
