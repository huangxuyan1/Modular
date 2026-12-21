#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <future>
#include <initializer_list>
#include <ios>
#include <iterator>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "Arrangement.h"
#include "Bounce.h"
#include "Chain.h"
#include "Console.h"
#include "ControllerLane.h"
#include "Faders.h"
#include "FileMenu.h"
#include "ModulatorEdits.h"
#include "Fonts.h"
#include "Pacer.h"
#include "PianoRoll.h"
#include "Session.h"
#include "TempoEdits.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_impl_null.h"
#include "imgui_internal.h"

#include "MidiTestFiles.h"
#include "SoundFontTestFiles.h"
#include "modular/nodes/TimelineNodes.h"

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

// The window's font size, in pixels, at a scale of one.
constexpr float kFontSize = 16.0f;

// One toolkit context on the null backend, for one test. Its font is Dear ImGui's
// built-in one, whose every digit is 7 pixels wide, or, given a fonts folder, the
// window's own font made from it as the program makes it.
class Toolkit {
public:
  explicit Toolkit(const std::filesystem::path& fonts = {}) {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    if (fonts.empty()) ImGui::GetIO().Fonts->AddFontDefault();
    else fonts_ = daw_gui::addWindowFont(*ImGui::GetIO().Fonts, fonts, kFontSize);
    ImGui_ImplNull_Init();
    // The clipboard is the test's own string, never the system's.
    ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData = &clipboard_;
    platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text) {
      *static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData) =
          text;
    };
    platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char* {
      return static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData)
          ->c_str();
    };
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
    for (const std::string& area : outgrown_) {
      if (ImGui::Begin(area.c_str())) ImGui::Dummy(ImVec2(kOutgrowth, kOutgrowth));
      ImGui::End();
    }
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
    characters(window, line);
    key(window, ImGuiKey_Enter);
  }

  // Types the characters at whatever has the keyboard, and no Enter.
  void characters(daw_gui::Window& window, const std::string& text) {
    ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
    input(window);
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
    press(window, x, y);
    release(window);
  }

  // Two clicks in quick succession, as the toolkit counts a double click.
  void doubleClick(daw_gui::Window& window, float x, float y) {
    click(window, x, y);
    click(window, x, y);
  }

  // Moves to the point and presses the button there, which stays down until
  // release().
  void press(daw_gui::Window& window, float x, float y,
             ImGuiMouseButton button = ImGuiMouseButton_Left) {
    move(window, x, y);
    ImGui::GetIO().AddMouseButtonEvent(button, true);
    input(window);
  }

  void release(daw_gui::Window& window, ImGuiMouseButton button = ImGuiMouseButton_Left) {
    ImGui::GetIO().AddMouseButtonEvent(button, false);
    input(window);
  }

  void rightClick(daw_gui::Window& window, float x, float y) {
    press(window, x, y, ImGuiMouseButton_Right);
    release(window, ImGuiMouseButton_Right);
  }

  // Clicks the item `label` of the menu `menu` that the toolkit window `area`
  // opened.
  void clickMenuItem(daw_gui::Window& window, const char* area, const char* menu,
                     const char* label) {
    ImGuiWindow* owner = ImGui::FindWindowByName(area);
    REQUIRE_MESSAGE(owner, area);
    char name[32];
    ImFormatString(name, sizeof name, "##Popup_%08x", owner->GetID(menu));
    ImGuiWindow* popup = ImGui::FindWindowByName(name);
    REQUIRE_MESSAGE(popup, menu);
    // A menu item's id is that of an unnamed item under its label.
    const ImVec2 at = find(window, name, ImHashStr("", 0, popup->GetID(label)), label);
    click(window, at.x, at.y);
  }

  // Selects all the text in the field that has the keyboard and types a line
  // in its place, then presses Enter.
  void retype(daw_gui::Window& window, const std::string& line) {
    key(window, ImGuiKey_A, true);
    type(window, line);
  }

  // Turns the mouse wheel over the point, with Ctrl, Shift or Alt held when
  // asked, and `sideways` turns across, as a tilted wheel or a touchpad swipes.
  void wheel(daw_gui::Window& window, float x, float y, float turns, ImGuiKey held,
             float sideways = 0) {
    ImGuiIO& io = ImGui::GetIO();
    move(window, x, y);
    if (held != ImGuiKey_None) io.AddKeyEvent(held, true);
    io.AddMouseWheelEvent(sideways, turns);
    input(window);
    if (held != ImGuiKey_None) io.AddKeyEvent(held, false);
    input(window);
  }

  // Turns the wheel sideways alone over the point.
  void swipe(daw_gui::Window& window, float x, float y, float turns) {
    wheel(window, x, y, 0, ImGuiKey_None, turns);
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
      for (float x = rect.Min.x + 2; x < rect.Max.x; x += 5)
        if (hovers(window, id, x, y)) return {x, y};
    FAIL("no item " << label << " in " << area);
    return {};
  }

  // Moves the pointer to the point, draws a frame and says whether the item
  // with the id is under it.
  bool hovers(daw_gui::Window& window, ImGuiID id, float x, float y) {
    ImGui::GetIO().AddMousePosEvent(x, y);
    frame(window);
    return GImGui->HoveredId == id;
  }

  void clickItem(daw_gui::Window& window, const char* area, const char* label) {
    const ImVec2 at = find(window, area, label);
    click(window, at.x, at.y);
  }

  // A point on the left edge of the item `label` of the toolkit window `area`,
  // to a pixel, found as the pointer finds it: from a point over the item, the
  // pointer moves left until it leaves.
  ImVec2 leftEdge(daw_gui::Window& window, const char* area, const char* label) {
    return edge(window, area, label, -1, 0);
  }

  // The last point on the item `label` of the toolkit window `area`, to a
  // pixel, going from a point over it a pixel at a time by (dx, dy), as the
  // pointer finds it.
  ImVec2 edge(daw_gui::Window& window, const char* area, const char* label, float dx,
              float dy) {
    const ImGuiID id = idOf(area, label);
    ImVec2 at = find(window, area, id, label);
    while (hovers(window, id, at.x + dx, at.y + dy)) at = {at.x + dx, at.y + dy};
    return at;
  }

  // Whether the item's left edge is still where leftEdge() found it.
  bool startsAt(daw_gui::Window& window, const char* area, const char* label,
                ImVec2 edge) {
    const ImGuiID id = idOf(area, label);
    return hovers(window, id, edge.x, edge.y) && !hovers(window, id, edge.x - 1, edge.y);
  }

  // Rests the pointer on the point for as long as a tooltip waits, a
  // third of a second of frames, and returns the text of the last.
  std::string rest(daw_gui::Window& window, float x, float y) {
    move(window, x, y);
    std::string drawn;
    for (int frames = 0; frames < 20; ++frames) drawn = frame(window);
    return drawn;
  }

  // What the window last put on the clipboard.
  const std::string& clipboard() const { return clipboard_; }

  // From the next frame on, the toolkit window `area` holds more than it shows
  // on both axes, as a pane does whose content outgrows it: every frame adds an
  // empty item at its end, larger than the screen.
  void outgrow(const char* area) { outgrown_.push_back(area); }

private:
  static constexpr float kOutgrowth = 4000;

  // The id of the item `label` of the toolkit window `area`.
  static ImGuiID idOf(const char* area, const char* label) {
    ImGuiWindow* found = ImGui::FindWindowByName(area);
    REQUIRE_MESSAGE(found, area);
    return found->GetID(label);
  }

  void input(daw_gui::Window& window) {
    pacer_.input();
    settle(window);
  }

  daw_gui::Pacer pacer_;
  std::string clipboard_;
  std::vector<std::string> outgrown_;
  // Kept until the context is gone, which reads them.
  daw_gui::FontFiles fonts_;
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

// What the transport bar's counter reads for the playhead's position.
std::string counterOf(const Console& console) {
  return daw_gui::counterText(*console.view().transport.position,
                              daw_gui::barsOf(console.view()));
}

} // namespace

TEST_CASE("the window opens on the transport bar, the arrangement and the console") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  const std::string drawn = toolkit.settle(window);
  for (const char* part : {"File", "Play", "Stop", "1.1.1", "Tempo", "daw>"})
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
  CHECK(contains(drawn, "1.1.1"));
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
  CHECK(contains(toolkit.frame(window), "3.2.1"));

  // The click left the prompt; Space now plays.
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  CHECK(linesOf(console).back() == "play");
  CHECK(console.view().transport.playing);
  CHECK(window.live());
  for (int block = 0; block < 100; ++block) REQUIRE(session.step());
  const std::string playing = toolkit.frame(window);
  CHECK(*console.view().transport.position > 10);
  CHECK(contains(playing, counterOf(console)));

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
  CHECK(contains(playing, counterOf(console)));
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

TEST_CASE("the counter reads bar.beat.sixteenth in a slot that keeps the Tempo box put") {
  Toolkit toolkit;
  modular::daw::Session session(steppedSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  // Stopped at the start: bar 1, beat 1, sixteenth 1, and no word before it.
  const std::string start = toolkit.frame(window);
  CHECK(contains(start, "1.1.1"));
  CHECK_FALSE(contains(start, "Bar 1"));
  const ImVec2 tempo = toolkit.leftEdge(window, "##transport", "##tempo");

  // The counter's slot lies between the Loop switch and the Tempo label: from
  // the switch's last pixel, a gap, the slot, a gap, "Tempo", a gap, the field.
  // It is as wide as the longest text up to bar 999, "999.4.4", and no wider:
  // every digit of the test's font is as wide as the widest.
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const float counterStart =
      toolkit.edge(window, "##transport", "Loop", 1, 0).x + 1 + gap;
  const float slot = tempo.x - counterStart - 2 * gap - ImGui::CalcTextSize("Tempo").x;
  CHECK(slot == ImGui::CalcTextSize("999.4.4").x);

  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  REQUIRE(console.view().transport.playing);
  // A bar is 96000 frames at 120 beats per minute, 187.5 blocks of 512: the
  // song plays block by block until just past the next bar line.
  Lines counters;
  for (int block = 0; *console.view().transport.position < 4; ++block) {
    REQUIRE(block < 200);
    REQUIRE(session.step());
    const std::string drawn = toolkit.frame(window);
    const std::string counter = counterOf(console);
    CHECK(contains(drawn, counter));
    if (counters.empty() || counters.back() != counter) counters.push_back(counter);
    CHECK(toolkit.startsAt(window, "##transport", "##tempo", tempo));
  }
  CHECK(counters == Lines{"1.1.1", "1.1.2", "1.1.3", "1.1.4", "1.2.1", "1.2.2",
                          "1.2.3", "1.2.4", "1.3.1", "1.3.2", "1.3.3", "1.3.4",
                          "1.4.1", "1.4.2", "1.4.3", "1.4.4", "2.1.1"});

  // Stopped, the counter reads the same way, and the box has not moved.
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  REQUIRE_FALSE(console.view().transport.playing);
  CHECK(*console.view().transport.position > 4);
  CHECK(contains(toolkit.frame(window), counterOf(console)));
  CHECK(toolkit.startsAt(window, "##transport", "##tempo", tempo));

  // Nor at bars of two and three digits, up to the slot's longest text. Past
  // bar 999 the slot widens by the digit the bar gained.
  for (const char* line : {"seek 10:1", "seek 100:3", "seek 999:4.75"}) {
    console.send(line);
    console.finish();
    CHECK_MESSAGE(contains(toolkit.frame(window), counterOf(console)), line);
    CHECK_MESSAGE(toolkit.startsAt(window, "##transport", "##tempo", tempo), line);
  }
  CHECK(counterOf(console) == "999.4.4");
  console.send("seek 1000:1");
  console.finish();
  CHECK(contains(toolkit.frame(window), "1000.1.1"));
  CHECK(toolkit.leftEdge(window, "##transport", "##tempo").x ==
        tempo.x + ImGui::CalcTextSize("0").x);

  // Resting on the counter, halfway down the transport bar's row, a tooltip
  // names its parts.
  const std::string tip = "Bar . Beat . Sixteenth";
  CHECK_FALSE(contains(toolkit.frame(window), tip));
  const float row = toolkit.edge(window, "##transport", "Loop", 0, -1).y +
                    ImGui::GetFrameHeight() / 2;
  CHECK(contains(toolkit.rest(window, counterStart + 2, row), tip));
  CHECK(linesOf(console) == Lines{"play", "stop", "seek 10:1", "seek 100:3",
                                  "seek 999:4.75", "seek 1000:1"});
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

// --- the arrangement's gestures ---------------------------------------------------

namespace {

// A soundfont chooser that answers from the test: its path, or nothing for a
// chooser the user cancelled; it counts how often it was shown.
struct Choosers {
  std::optional<std::string> soundFont;
  int shown = 0;
  daw_gui::FileChoosers make() {
    daw_gui::FileChoosers choosers;
    choosers.soundFont = [this] {
      ++shown;
      return soundFont;
    };
    return choosers;
  }
};

// A window on the song songFile() saves, opened through the console.
struct Song {
  Folder folder;
  std::string file = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session{quietSession()};
  Console console{session, Console::Running::OnWorker};
  Choosers choosers;
  daw_gui::Window window{console, choosers.make()};

  Song() {
    console.open(file);
    console.finish();
    toolkit.settle(window);
  }

  const modular::daw::TrackView& track(std::size_t row) const {
    return console.view().tracks.at(row);
  }
  float rowMiddle(std::size_t row) const {
    return middle(daw_gui::rowArea(window.arrangement(), row));
  }
  float header() const { return window.arrangement().frame.headers.x + 6; }
  float beatX(double beat) const { return window.arrangement().timeline.x(beat); }

  // The lines sent since the song was opened.
  Lines sent() const {
    const Lines all = linesOf(console);
    return Lines(all.begin() + 1, all.end());
  }
  void finish() {
    console.finish();
    toolkit.settle(window);
  }
};

} // namespace

TEST_CASE("Add track asks for a soundfont and a preset and sends track add") {
  Song song;
  const auto font = song.folder.file("tone.sf2");

  SUBCASE("a cancelled chooser sends nothing") {
    song.toolkit.clickItem(song.window, "##arrangement", "Add track");
    CHECK(song.choosers.shown == 1);
    CHECK_FALSE(contains(song.toolkit.frame(song.window), "Preset"));
    CHECK(song.sent().empty());
  }
  SUBCASE("OK sends the file, the name and the preset typed") {
    song.choosers.soundFont = font;
    song.toolkit.clickItem(song.window, "##arrangement", "Add track");
    const std::string asked = song.toolkit.frame(song.window);
    CHECK(contains(asked, "Soundfont: " + font));
    song.toolkit.clickItem(song.window, "Add track", "Preset");
    song.toolkit.retype(song.window, "0:33");
    // Escape in a field leaves the field and keeps the form.
    song.toolkit.clickItem(song.window, "Add track", "Name");
    song.toolkit.key(song.window, ImGuiKey_Escape);
    CHECK(contains(song.toolkit.frame(song.window), "Soundfont: " + font));
    song.toolkit.clickItem(song.window, "Add track", "Name");
    song.toolkit.retype(song.window, "Low end");
    song.toolkit.clickItem(song.window, "Add track", "OK");
    song.finish();
    CHECK(song.sent() == Lines{"track add \"Low end\" " + quoted(font) + " 0:33"});
    REQUIRE(song.console.view().tracks.size() == 3);
    CHECK(song.track(2).name == "Low end");
    CHECK(song.track(2).instrument == "soundfont tone.sf2, preset 0:33");
    CHECK(contains(song.toolkit.frame(song.window), "Low end"));
  }
  SUBCASE("the name is the file's unless typed, and Cancel sends nothing") {
    song.choosers.soundFont = font;
    song.toolkit.clickItem(song.window, "##arrangement", "Add track");
    song.toolkit.clickItem(song.window, "Add track", "Cancel");
    song.finish();
    CHECK(song.sent().empty());
    song.toolkit.clickItem(song.window, "##arrangement", "Add track");
    song.toolkit.clickItem(song.window, "Add track", "OK");
    song.finish();
    CHECK(song.sent() == Lines{"track add \"tone\" " + quoted(font) + " 0:0"});
    CHECK(song.track(2).name == "tone");
  }
}

TEST_CASE("a MIDI file dropped on a track imports a clip at the grid cell there") {
  Song song;
  const auto hook = song.folder.file("hook.mid");
  const auto keys = song.track(1).id;
  song.window.drop({hook}, song.beatX(30.6), song.rowMiddle(1));
  song.finish();
  CHECK(song.sent() ==
        Lines{"clip import " + modular::daw::idText(keys) + ' ' + quoted(hook) + " 8:3"});
  REQUIRE(song.track(1).clips.size() == 2);
  CHECK(song.track(1).clips[1].start == 30);
  CHECK(song.track(1).clips[1].name == "hook");

  // On the ruler, a header or below the tracks: nothing.
  song.window.drop({hook}, song.beatX(3), middle(song.window.arrangement().frame.ruler));
  song.window.drop({hook}, song.header(), song.rowMiddle(0));
  song.window.drop({hook}, song.beatX(3), song.rowMiddle(4));
  song.finish();
  CHECK(song.sent().size() == 1);
}

TEST_CASE("a clip dragged shows its preview and sends one clip move on drop") {
  Song song;
  const auto& bass = song.track(0);
  const auto bassId = bass.id;
  const auto clip = bass.clips.at(1);
  REQUIRE(clip.start == 32);
  const float y = song.rowMiddle(0);
  const auto before = song.session.run("view");

  song.toolkit.press(song.window, song.beatX(33), y);
  for (const double beat : {34.0, 35.5, 37.4})
    song.toolkit.move(song.window, song.beatX(beat), y + 7);
  CHECK(song.window.drag().dragging());
  CHECK(song.window.drag().clip() == clip.id);
  CHECK(song.window.drag().start() == 36);
  // Nothing is sent while dragging.
  CHECK(song.sent().empty());
  CHECK(song.session.run("view") == before);

  song.toolkit.release(song.window);
  song.finish();
  CHECK(song.sent() == Lines{"clip move " + modular::daw::idText(bassId) + ' ' +
                             modular::daw::idText(clip.id) + " 10:1"});
  CHECK(song.track(0).clips.at(1).start == 36);
  CHECK(song.track(0).clips.at(1).id == clip.id);

  SUBCASE("Escape cancels the drag and sends nothing") {
    song.toolkit.press(song.window, song.beatX(37), y);
    song.toolkit.move(song.window, song.beatX(45), y);
    CHECK(song.window.drag().dragging());
    song.toolkit.key(song.window, ImGuiKey_Escape);
    CHECK_FALSE(song.window.drag().dragging());
    song.toolkit.move(song.window, song.beatX(50), y);
    song.toolkit.release(song.window);
    song.finish();
    CHECK(song.sent().size() == 1);
    CHECK(song.track(0).clips.at(1).start == 36);
  }
  SUBCASE("Delete and Space do nothing during a drag") {
    song.toolkit.press(song.window, song.beatX(37), y);
    song.toolkit.move(song.window, song.beatX(41), y);
    song.toolkit.key(song.window, ImGuiKey_Delete);
    song.toolkit.key(song.window, ImGuiKey_Space);
    song.toolkit.release(song.window);
    song.finish();
    CHECK(song.sent().size() == 2);
    CHECK(song.sent().back() == "clip move " + modular::daw::idText(bassId) + ' ' +
                                    modular::daw::idText(clip.id) + " 11:1");
  }
  SUBCASE("a click selects and moves nothing") {
    song.toolkit.click(song.window, song.beatX(37), y);
    song.finish();
    CHECK(song.sent().size() == 1);
    CHECK(song.window.selection().clip == clip.id);
  }
}

TEST_CASE("a header dragged to another row sends one track move") {
  Song song;
  const auto bass = song.track(0).id;
  song.toolkit.press(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.move(song.window, song.header(), song.rowMiddle(0) + 12);
  song.toolkit.move(song.window, song.header(), song.rowMiddle(1));
  CHECK(song.window.drag().place() == 2);
  CHECK(song.sent().empty());
  song.toolkit.release(song.window);
  song.finish();
  CHECK(song.sent() == Lines{"track move " + modular::daw::idText(bass) + " 2"});
  CHECK(song.track(1).id == bass);
  CHECK(song.track(0).name == "Keys");
}

TEST_CASE("names are edited in place; Escape keeps the old one") {
  Song song;
  const auto bass = song.track(0).id;
  const auto clip = song.track(0).clips.at(0);

  song.toolkit.doubleClick(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.retype(song.window, "Low end");
  song.finish();
  const auto rename = "track rename " + modular::daw::idText(bass) + ' ';
  CHECK(song.sent() == Lines{rename + "\"Low end\""});
  CHECK(song.track(0).name == "Low end");
  CHECK(contains(song.toolkit.frame(song.window), "Low end"));

  // Escape: nothing is sent and the name stays.
  song.toolkit.doubleClick(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.key(song.window, ImGuiKey_A, true);
  song.toolkit.characters(song.window, "Sub");
  song.toolkit.key(song.window, ImGuiKey_Escape);
  song.finish();
  CHECK(song.sent().size() == 1);
  CHECK(song.track(0).name == "Low end");
  // A quote cannot be typed into a name.
  song.toolkit.doubleClick(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.retype(song.window, "Sub \"bass\"");
  song.finish();
  CHECK(song.sent().back() == rename + "\"Sub bass\"");
  CHECK(song.track(0).name == "Sub bass");

  // A clip's name, double-clicked in its lane.
  const auto area = daw_gui::clipArea(song.window.arrangement(), 0, clip);
  song.toolkit.doubleClick(song.window, area.x + 5, middle(area));
  song.toolkit.retype(song.window, "verse 1");
  song.finish();
  CHECK(song.sent().back() == "clip rename " + modular::daw::idText(bass) + ' ' +
                                  modular::daw::idText(clip.id) + " \"verse 1\"");
  CHECK_FALSE(song.console.entries().back().failed);
  CHECK(song.track(0).clips.at(0).id == clip.id);
  CHECK(song.track(0).clips.at(0).name == "verse 1");
}

namespace {

// A path spelled in UTF-8, as the window's lines spell file names, and back.
std::filesystem::path utf8Path(const std::string& text) {
  return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
std::string utf8Text(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

} // namespace

TEST_CASE("Chinese names are typed, dropped and drawn, and a Chinese file titles the "
          "window") {
  Folder folder;
  // Every file is made up here: the soundfont is the tests' square tone, and the MIDI
  // file is middle C once a beat for 16 beats, under a made-up name of the shape
  // Chinese MIDI files have: full-width brackets, underscores and Latin letters among
  // the Chinese.
  const auto font = folder.write("tone.sf2", toneFont());
  const std::string piece = "晚风小调（钢琴版）_练习曲_demo_v2";
  const std::string midi = utf8Text(folder.path / utf8Path(piece + ".mid"));
  {
    const auto bytes = notes(16, 60);
    std::ofstream out(utf8Path(midi), std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
  }
  const std::string saved = utf8Text(folder.path / utf8Path("中文.modular"));
  // The system's own fonts, where Windows has them; without them every character the
  // built-in font lacks is drawn as its fallback, which must not fail either.
  Toolkit toolkit(daw_gui::systemFontFolder());
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::FileChoosers choosers;
  choosers.saveProject = [&] { return std::optional<std::string>(saved); };
  daw_gui::Window window(console, choosers);
  toolkit.settle(window);

  // A track named in Chinese at the prompt, its characters typed as an IME gives them.
  toolkit.type(window, "track add 钢琴 " + quoted(font));
  console.finish();
  REQUIRE_FALSE(console.entries().back().failed);
  REQUIRE(console.view().tracks.size() == 1);
  // The MIDI file with that name, dropped on the track's lane.
  const auto lane = daw_gui::rowArea(window.arrangement(), 0);
  window.drop({midi}, window.arrangement().timeline.x(0), middle(lane));
  console.finish();
  toolkit.settle(window);
  REQUIRE(console.view().tracks.at(0).clips.size() == 1);
  CHECK(console.view().tracks.at(0).clips.at(0).name == piece);
  // The track renamed in place.
  toolkit.doubleClick(window, window.arrangement().frame.headers.x + 6, middle(lane));
  toolkit.retype(window, "右手");
  console.finish();
  CHECK(console.view().tracks.at(0).name == "右手");
  // Saved under a Chinese name, which the title shows.
  toolkit.key(window, ImGuiKey_S, true);
  console.finish();
  toolkit.settle(window);
  CHECK(window.title() == "中文.modular - daw_gui");
  CHECK(std::filesystem::is_regular_file(utf8Path(saved)));

  const std::string drawn = toolkit.frame(window);
  for (const std::string& part : {std::string("daw> track add 钢琴"), std::string("右手"),
                                  piece, std::string("中文.modular")})
    CHECK_MESSAGE(contains(drawn, part), part);
  // With the system's Chinese font each character drawn was loaded with a glyph of its
  // own.
  std::error_code error;
  const auto chinese = daw_gui::systemFontFolder() / "msyh.ttc";
  if (!std::filesystem::is_regular_file(chinese, error)) {
    MESSAGE("glyphs not checked: no msyh.ttc in the system's fonts folder");
    return;
  }
  ImFontBaked* baked = ImGui::GetIO().Fonts->Fonts[0]->GetFontBaked(kFontSize);
  const std::string text = "钢琴右手" + piece + "中文";
  for (const char* at = text.c_str(); *at;) {
    unsigned int c = 0;
    at += ImTextCharFromUtf8(&c, at, text.c_str() + text.size());
    CHECK_MESSAGE(baked->IsGlyphLoaded(static_cast<ImWchar>(c)), "U+" << std::hex << c);
  }
}

TEST_CASE("Delete and the menus remove clips and tracks by id") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto first = song.track(0).clips.at(0);
  const auto second = song.track(0).clips.at(1);

  // A clip selected, then Delete.
  const auto area = daw_gui::clipArea(song.window.arrangement(), 0, first);
  song.toolkit.click(song.window, area.x + 5, middle(area));
  song.toolkit.key(song.window, ImGuiKey_Delete);
  song.finish();
  CHECK(song.sent() == Lines{"clip remove " + modular::daw::idText(bass) + ' ' +
                             modular::daw::idText(first.id)});
  REQUIRE(song.track(0).clips.size() == 1);
  CHECK(song.track(0).clips[0].id == second.id);

  // The clip's menu.
  const auto other =
      daw_gui::clipArea(song.window.arrangement(), 0, song.track(0).clips[0]);
  song.toolkit.rightClick(song.window, other.x + 5, middle(other));
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu", "Remove");
  song.finish();
  CHECK(song.sent().back() == "clip remove " + modular::daw::idText(bass) + ' ' +
                                  modular::daw::idText(second.id));
  CHECK(song.track(0).clips.empty());

  // A track's menu, and a header selected, then Delete.
  song.toolkit.rightClick(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##track menu", "Remove");
  song.finish();
  CHECK(song.sent().back() == "track remove " + modular::daw::idText(bass));
  REQUIRE(song.console.view().tracks.size() == 1);
  song.toolkit.click(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.key(song.window, ImGuiKey_Delete);
  song.finish();
  CHECK(song.sent().back() == "track remove " + modular::daw::idText(keys));
  CHECK(song.console.view().tracks.empty());
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("Backspace removes the selected clip or track as Delete does, not while "
          "typing") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto first = song.track(0).clips.at(0);
  const auto area = daw_gui::clipArea(song.window.arrangement(), 0, first);
  song.toolkit.click(song.window, area.x + 5, middle(area));
  REQUIRE(song.window.selection().clip == first.id);

  // A line begun in the console's prompt keeps Backspace for its text.
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  const ImGuiID console = ImHashStr("Console", 0, bottom->GetID("##panes"));
  const ImVec2 prompt = song.toolkit.find(song.window, "##bottom",
                                          ImHashStr("##prompt", 0, console), "##prompt");
  song.toolkit.click(song.window, prompt.x, prompt.y);
  song.toolkit.characters(song.window, "tempo");
  song.toolkit.key(song.window, ImGuiKey_Backspace);
  song.finish();
  CHECK(song.sent().empty());
  CHECK(song.track(0).clips.size() == 2);

  // A click on the clip takes the keyboard from the prompt.
  song.toolkit.click(song.window, area.x + 5, middle(area));
  song.toolkit.key(song.window, ImGuiKey_Backspace);
  song.finish();
  CHECK(song.sent() == Lines{"clip remove " + modular::daw::idText(bass) + ' ' +
                             modular::daw::idText(first.id)});
  REQUIRE(song.track(0).clips.size() == 1);

  // A header selected, then Backspace.
  song.toolkit.click(song.window, song.header(), song.rowMiddle(1));
  song.toolkit.key(song.window, ImGuiKey_Backspace);
  song.finish();
  CHECK(song.sent().back() == "track remove " + modular::daw::idText(keys));
  CHECK(song.console.view().tracks.size() == 1);
  // With nothing selected, nothing is sent.
  song.toolkit.click(song.window, song.beatX(20), song.rowMiddle(0));
  song.toolkit.key(song.window, ImGuiKey_Backspace);
  song.toolkit.key(song.window, ImGuiKey_Delete);
  song.finish();
  CHECK(song.sent().size() == 2);
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("a track's soundfont and preset change from its header") {
  Song song;
  const auto other = song.folder.write("other.sf2", toneFont());
  const auto keys = song.track(1).id;
  song.choosers.soundFont = other;
  song.toolkit.rightClick(song.window, song.header(), song.rowMiddle(1));
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##track menu", "Sound...");
  CHECK(contains(song.toolkit.frame(song.window), "Soundfont: " + other));
  song.toolkit.clickItem(song.window, "Track sound", "Preset");
  song.toolkit.retype(song.window, "33");
  song.toolkit.clickItem(song.window, "Track sound", "OK");
  song.finish();
  CHECK(song.sent() ==
        Lines{"track sound " + modular::daw::idText(keys) + ' ' + quoted(other) + " 33"});
  CHECK(song.track(1).instrument == "soundfont other.sf2, preset 0:33");
}

TEST_CASE("a missing soundfont, a violation and an unknown node are all shown") {
  Folder folder;
  const auto lost = folder.write("lost.sf2", toneFont());
  const auto project = folder.file("lost.modular");
  {
    modular::daw::Session script(quietSession());
    script.run("track add Lead " + quoted(lost));
    script.run("save " + quoted(project));
    REQUIRE_FALSE(script.failed());
  }
  std::filesystem::remove(lost);

  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  console.open(project);
  console.finish();
  // A node the DAW does not know, put in by another tool, and the violation
  // it brings: a clip outside any track.
  auto& graph = session.workspace().graph();
  const auto stray = graph.addNode<modular::nodes::ClipNode>(
      0.0, 4.0, std::vector<modular::nodes::ClipNode::Entry>{});
  session.workspace().setAnnotation(stray, "daw.name", "stray");
  // A line that prints no problems, so the console reads the session again.
  console.send("tempo");
  console.finish();
  const std::string drawn = toolkit.settle(window);

  CHECK(contains(drawn, "! Lead"));
  CHECK(contains(drawn, "Lead: soundfont: cannot find lost.sf2"));
  CHECK(contains(drawn, "other " + modular::daw::idText(stray) + " clip stray"));
  CHECK(contains(drawn, "1 violation, 1 warning"));
  CHECK_FALSE(contains(drawn, "violation: clip stray"));
  const auto times = [](const std::string& text, const std::string& part) {
    std::size_t count = 0;
    for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + 1))
      ++count;
    return count;
  };
  // Open printed the warning in the console.
  const std::string warning = "warning: Lead: soundfont: cannot find lost.sf2";
  const std::size_t warned = times(drawn, warning);

  // Clicking the count lists them.
  toolkit.clickItem(window, "##status", "###problems");
  const std::string listed = toolkit.frame(window);
  CHECK(contains(listed, "violation: clip stray: outside any track"));
  CHECK(times(listed, warning) == warned + 1);
}

TEST_CASE("a refused gesture shows its error and the project stays as it was") {
  Song song;
  const auto before = song.session.run("view");
  song.toolkit.doubleClick(song.window, song.header(), song.rowMiddle(0));
  song.toolkit.retype(song.window, "#5");
  song.finish();
  REQUIRE(song.console.entries().size() == 2);
  const auto& refused = song.console.entries().back();
  CHECK(refused.failed);
  CHECK(refused.reply.rfind("error: ", 0) == 0);
  const std::string drawn = song.toolkit.frame(song.window);
  const std::string error = refused.reply.substr(0, refused.reply.find('\n'));
  // In the console and in the status line.
  std::size_t shown = 0;
  for (std::size_t at = drawn.find(error); at != std::string::npos;
       at = drawn.find(error, at + 1))
    ++shown;
  CHECK(shown == 2);
  CHECK(song.session.run("view") == before);
  CHECK(song.track(0).name == "Bass");
}

TEST_CASE("a ruler drag moves the playhead and never the loop; only Loop switches it") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  const std::string opened = toolkit.settle(window);
  // A new project's loop is off.
  CHECK(contains(opened, "[ ] Loop"));
  const auto& arrangement = window.arrangement();
  const auto& timeline = arrangement.timeline;
  const float ruler = middle(arrangement.frame.ruler);

  // Pressed at beat 4.3: the playhead is there at once. Dragged through 7.2 to
  // 11.6, it follows, and one seek goes on release.
  toolkit.press(window, timeline.x(4.3), ruler);
  CHECK(window.rulerPress().kind() == daw_gui::RulerPress::Kind::Playhead);
  CHECK(window.rulerPress().playhead() == 4);
  toolkit.move(window, timeline.x(7.2), ruler);
  CHECK(window.rulerPress().playhead() == 7);
  toolkit.move(window, timeline.x(11.6), ruler + 2);
  CHECK(window.rulerPress().playhead() == 11);
  CHECK(console.entries().empty());
  toolkit.release(window);
  console.finish();
  CHECK(linesOf(console) == Lines{"seek 3:4"});
  CHECK(*console.view().transport.position == 11);
  // The loop is as a new project has it, bar 1 to bar 5 and off.
  const auto& loop = console.view().transport.loop;
  REQUIRE(loop);
  CHECK(loop->start == 0);
  CHECK(loop->end == 16);
  CHECK_FALSE(loop->on);
  CHECK(contains(toolkit.frame(window), "[ ] Loop"));

  // The same drag in the loop strip, away from its handles, moves the playhead
  // too; a click seeks; Escape sends nothing.
  const float strip = middle(arrangement.frame.loopStrip);
  toolkit.press(window, timeline.x(6.5), strip);
  toolkit.move(window, timeline.x(9.2), strip);
  toolkit.release(window);
  console.finish();
  toolkit.click(window, timeline.x(9.5), ruler);
  console.finish();
  toolkit.press(window, timeline.x(20), ruler);
  toolkit.move(window, timeline.x(30), ruler);
  toolkit.key(window, ImGuiKey_Escape);
  CHECK_FALSE(window.rulerPress().pressed());
  toolkit.release(window);
  console.finish();
  CHECK(linesOf(console) == Lines{"seek 3:4", "seek 3:2", "seek 3:2"});
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("the loop's handles set its range, on or off, and Loop switches it") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  const auto& arrangement = window.arrangement();
  const auto& timeline = arrangement.timeline;
  const float strip = middle(arrangement.frame.loopStrip);

  // A new project's handles stand at bar 1 and bar 5. The end, dragged from
  // beat 16 to 11.6, previews its range and sends it on release, the loop
  // still off.
  toolkit.press(window, timeline.x(16), strip);
  CHECK(window.rulerPress().kind() == daw_gui::RulerPress::Kind::LoopEnd);
  toolkit.move(window, timeline.x(13.2), strip);
  toolkit.move(window, timeline.x(11.6), strip + 2);
  CHECK(window.rulerPress().dragging());
  CHECK(window.rulerPress().start() == 0);
  CHECK(window.rulerPress().end() == 12);
  CHECK(console.entries().empty());
  toolkit.release(window);
  console.finish();
  CHECK(linesOf(console) == Lines{"loop 1:1 4:1"});
  const auto& loop = console.view().transport.loop;
  REQUIRE(loop);
  CHECK(loop->start == 0);
  CHECK(loop->end == 12);
  CHECK_FALSE(loop->on);
  CHECK(contains(toolkit.frame(window), "[ ] Loop"));

  // The start, dragged from bar 1 to beat 4, with the loop off.
  toolkit.press(window, timeline.x(0) + 2, strip);
  CHECK(window.rulerPress().kind() == daw_gui::RulerPress::Kind::LoopStart);
  toolkit.move(window, timeline.x(2.2), strip);
  toolkit.move(window, timeline.x(4.3), strip);
  toolkit.release(window);
  console.finish();
  CHECK(console.view().transport.loop->start == 4);
  CHECK_FALSE(console.view().transport.loop->on);

  // Loop switches it on and off; a handle dragged while on keeps it on.
  toolkit.clickItem(window, "##transport", "Loop");
  console.finish();
  CHECK(console.view().transport.loop->on);
  CHECK(contains(toolkit.frame(window), "[x] Loop"));
  toolkit.press(window, timeline.x(12), strip);
  toolkit.move(window, timeline.x(15), strip);
  toolkit.move(window, timeline.x(16.2), strip);
  toolkit.release(window);
  console.finish();
  CHECK(console.view().transport.loop->on);
  CHECK(console.view().transport.loop->end == 16);
  // The range lies in the loop strip where the view data puts it.
  const auto drawn = daw_gui::loopArea(arrangement, 4, 16);
  CHECK(drawn.x == doctest::Approx(timeline.x(4)));
  CHECK(drawn.y == arrangement.frame.loopStrip.y);
  toolkit.clickItem(window, "##transport", "Loop");
  console.finish();
  CHECK_FALSE(console.view().transport.loop->on);
  CHECK(linesOf(console) ==
        Lines{"loop 1:1 4:1", "loop 2:1 4:1", "loop on", "loop 2:1 5:1", "loop off"});

  // Below the strip, the very handle is the playhead's: a seek, no range.
  toolkit.click(window, timeline.x(16) + 1, middle(arrangement.frame.ruler));
  console.finish();
  CHECK(linesOf(console).back() == "seek 5:1");
  CHECK(console.view().transport.loop->end == 16);
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("the playhead shows the beat heard, so it jumps back at the loop's wrap") {
  Toolkit toolkit;
  modular::daw::Session session(steppedSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  const auto& timeline = window.arrangement().timeline;
  const float ruler = middle(window.arrangement().frame.ruler);

  // Bar 1 looped: beats 0 to 4, 96000 frames at 120 beats per minute. The
  // end handle dragged from bar 5 to bar 2, then Loop.
  const float strip = middle(window.arrangement().frame.loopStrip);
  toolkit.press(window, timeline.x(16), strip);
  toolkit.move(window, timeline.x(8), strip);
  toolkit.move(window, timeline.x(3.8), strip);
  toolkit.release(window);
  console.finish();
  toolkit.clickItem(window, "##transport", "Loop");
  console.finish();
  REQUIRE(linesOf(console) == Lines{"loop 1:1 2:1", "loop on"});
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  REQUIRE(console.view().transport.playing);

  // 150 blocks of 512 frames: 3.2 beats, inside the loop.
  for (int block = 0; block < 150; ++block) REQUIRE(session.step());
  const std::string before = toolkit.frame(window);
  const double inLoop = *console.view().transport.position;
  CHECK(inLoop > 3);
  CHECK(inLoop < 4);
  CHECK(contains(before, counterOf(console)));

  // 50 more: 4.27 beats counted, 0.27 heard after the wrap.
  for (int block = 0; block < 50; ++block) REQUIRE(session.step());
  const std::string after = toolkit.frame(window);
  const double wrapped = *console.view().transport.position;
  CHECK(wrapped > 0);
  CHECK(wrapped < 1);
  CHECK(contains(after, counterOf(console)));
  CHECK(counterOf(console).rfind("1.1.", 0) == 0);

  // While it plays, the end handle drags in to a shorter range, beats 0 to 2:
  // 100 blocks, 2.13 beats, go round it.
  toolkit.press(window, timeline.x(4), strip);
  toolkit.move(window, timeline.x(3), strip);
  toolkit.move(window, timeline.x(2.1), strip);
  toolkit.release(window);
  console.finish();
  REQUIRE(console.view().transport.playing);
  CHECK(console.view().transport.loop->end == 2);
  for (int block = 0; block < 100; ++block) REQUIRE(session.step());
  toolkit.frame(window);
  const double shorter = *console.view().transport.position;
  CHECK(shorter > 0);
  CHECK(shorter < 2);
  CHECK(contains(toolkit.frame(window), counterOf(console)));

  // Loop switched off while playing: the playhead goes on past the range.
  toolkit.clickItem(window, "##transport", "Loop");
  console.finish();
  CHECK_FALSE(console.view().transport.loop->on);
  CHECK(console.view().transport.playing);
  for (int block = 0; block < 100; ++block) REQUIRE(session.step());
  toolkit.frame(window);
  CHECK(*console.view().transport.position > 2);

  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  CHECK(linesOf(console) ==
        Lines{"loop 1:1 2:1", "loop on", "play", "loop 1:1 1:3", "loop off", "stop"});
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

namespace {

// A window on the song songFile() saves, its session's play loop stepped by hand.
struct Mix {
  Folder folder;
  std::string file = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session{steppedSession()};
  Console console{session, Console::Running::OnWorker};
  daw_gui::Window window{console};

  Mix() {
    console.open(file);
    console.finish();
    toolkit.settle(window);
  }

  const modular::daw::TrackView& track(std::size_t row) const {
    return console.view().tracks.at(row);
  }
  // A track's id without its `#`, as a gesture's key names it.
  std::string number(std::size_t row) const {
    return modular::daw::idText(track(row).id).substr(1);
  }
  // The lines sent since the song was opened.
  Lines sent() const {
    const Lines all = linesOf(console);
    return Lines(all.begin() + 1, all.end());
  }
  void finish() {
    console.finish();
    toolkit.settle(window);
  }
  // Sends a line as if typed, waits for it and returns its reply.
  std::string run(const std::string& line) {
    console.send(line);
    finish();
    return console.entries().back().reply;
  }

  daw_gui::MixerControls header(std::size_t row) const {
    return daw_gui::headerControls(window.arrangement(), row, ImGui::GetFrameHeight());
  }
  // The mixer pane's strip, as last drawn; the song's after the tracks'.
  daw_gui::StripAreas strip(std::size_t index) const {
    const daw_gui::Area& pane = window.mixer().pane();
    return daw_gui::stripAt(pane.x, pane.y, pane.height, index, ImGui::GetFrameHeight());
  }
  // Clicks the bottom pane's Mixer tab.
  void openMixer() {
    ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
    REQUIRE(bottom);
    const ImGuiID tab = ImHashStr("Mixer", 0, bottom->GetID("##panes"));
    const ImVec2 at = toolkit.find(window, "##bottom", tab, "Mixer");
    toolkit.click(window, at.x, at.y);
    REQUIRE(window.mixer().pane().height > 0);
  }
  void doubleClick(float x, float y) {
    toolkit.doubleClick(window, x, y);
    finish();
  }
  // Presses at the first point, moves through the others and lets go at the
  // last, letting each line the drag sends run before the next move.
  void drag(const std::vector<ImVec2>& points) {
    toolkit.press(window, points.front().x, points.front().y);
    finish();
    for (std::size_t i = 1; i < points.size(); ++i) {
      toolkit.move(window, points[i].x, points[i].y);
      finish();
    }
    toolkit.release(window);
    finish();
  }
};

// A point across a control, `share` of its width from its left edge.
ImVec2 across(const daw_gui::Area& area, float share) {
  return {area.x + area.width * share, middle(area)};
}
// A point up a standing control, `share` of its height from its foot.
ImVec2 up(const daw_gui::Area& area, float share) {
  return {centre(area), area.y + area.height * (1 - share)};
}

bool startsWith(const std::string& text, const std::string& start) {
  return text.rfind(start, 0) == 0;
}

} // namespace

TEST_CASE("each header and each mixer strip shows its track's volume, pan and buttons") {
  Mix mix;
  const std::string drawn = mix.toolkit.frame(mix.window);
  for (const char* part : {"0.0 dB", "C", "M", "S"})
    CHECK_MESSAGE(contains(drawn, part), part);
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("track volume " + bass + " -6");
  mix.run("track pan " + bass + " -0.5");
  const std::string changed = mix.toolkit.frame(mix.window);
  CHECK(contains(changed, "-6.0 dB"));
  CHECK(contains(changed, "L50"));

  mix.openMixer();
  const std::string pane = mix.toolkit.frame(mix.window);
  for (const char* part : {"Bass", "Keys", "Song", "-6.0", "L50", "-inf"})
    CHECK_MESSAGE(contains(pane, part), part);
  // A strip for each track and the song's beside them, with room for a fader.
  CHECK(mix.window.mixer().pane().width ==
        doctest::Approx(3 * daw_gui::stripStride(ImGui::GetFrameHeight())));
  CHECK(mix.strip(0).controls.volume.height > 50);
  CHECK(mix.sent() ==
        Lines{"track volume " + bass + " -6", "track pan " + bass + " -0.5"});
}

TEST_CASE("a header's volume fader dragged sends lines under one key, undone as one") {
  Mix mix;
  const auto id = mix.track(0).id;
  const auto box = mix.header(0).volume;
  mix.drag({across(box, 0.5f), across(box, 0.6f), across(box, 0.75f), across(box, 0.9f)});

  const Lines lines = mix.sent();
  REQUIRE(lines.size() >= 2);
  const std::string key = "volume-" + mix.number(0) + "-1";
  for (const std::string& line : lines)
    CHECK_MESSAGE(startsWith(line, "gesture " + key + " track volume #"), line);
  // It ends at the value let go, which the view data and the header show.
  const double volume = mix.track(0).volume;
  CHECK(volume > -27);
  CHECK(volume < 6);
  CHECK(lines.back() == daw_gui::gestureLine(key, daw_gui::volumeLine(id, volume)));
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
  CHECK(contains(mix.toolkit.frame(mix.window), daw_gui::volumeText(volume)));
  CHECK_FALSE(mix.window.live());

  // One undo takes the whole drag back; Ctrl+Z does too (below).
  CHECK(startsWith(mix.run("undo"), "undid track volume"));
  CHECK(mix.track(0).volume == 0);
  CHECK(contains(mix.toolkit.frame(mix.window), "0.0 dB"));
}

TEST_CASE("a strip's pan and volume faders dragged are a step of undo each") {
  Mix mix;
  mix.openMixer();
  const auto id = mix.track(1).id;
  const auto strip = mix.strip(1);
  mix.drag({across(strip.controls.pan, 0.5f), across(strip.controls.pan, 0.35f),
            across(strip.controls.pan, 0.2f)});
  const Lines pans = mix.sent();
  REQUIRE(pans.size() >= 2);
  const std::string panKey = "pan-" + mix.number(1) + "-1";
  for (const std::string& line : pans)
    CHECK_MESSAGE(startsWith(line, "gesture " + panKey + " track pan #"), line);
  const double pan = mix.track(1).pan;
  CHECK(pan < -0.3);
  CHECK(pans.back() == daw_gui::gestureLine(panKey, daw_gui::panLine(id, pan)));

  const auto volume = strip.controls.volume;
  mix.drag({up(volume, 0.5f), up(volume, 0.3f), up(volume, 0.1f), up(volume, 0.0f)});
  const Lines all = mix.sent();
  REQUIRE(all.size() >= pans.size() + 2);
  const std::string volumeKey = "volume-" + mix.number(1) + "-2";
  for (std::size_t i = pans.size(); i < all.size(); ++i)
    CHECK_MESSAGE(startsWith(all[i], "gesture " + volumeKey + " track volume #"), all[i]);
  // Down to the fader's foot: silence.
  CHECK(all.back() == daw_gui::gestureLine(volumeKey, daw_gui::volumeLine(id, -100)));
  CHECK(mix.track(1).volume < -1000);
  CHECK(contains(mix.toolkit.frame(mix.window), "-inf"));
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);

  mix.run("undo");
  CHECK(mix.track(1).volume == 0);
  CHECK(mix.track(1).pan == pan);
  mix.run("undo");
  CHECK(mix.track(1).pan == 0);
}

TEST_CASE("mute and solo buttons in a header and a strip send their lines") {
  Mix mix;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto keys = modular::daw::idText(mix.track(1).id);
  const auto mute = mix.header(0).mute;
  mix.toolkit.click(mix.window, centre(mute), middle(mute));
  mix.finish();
  CHECK(mix.track(0).mute);
  CHECK_FALSE(daw_gui::heard(mix.console.view(), mix.track(0)));

  mix.openMixer();
  const auto solo = mix.strip(1).controls.solo;
  mix.toolkit.click(mix.window, centre(solo), middle(solo));
  mix.finish();
  CHECK(mix.track(1).solo);
  CHECK(daw_gui::heard(mix.console.view(), mix.track(1)));
  // Solo leaves Bass's mute as it was.
  CHECK(mix.track(0).mute);

  const auto unmute = mix.strip(0).controls.mute;
  mix.toolkit.click(mix.window, centre(unmute), middle(unmute));
  mix.finish();
  CHECK_FALSE(mix.track(0).mute);
  // Not muted, but another track is soloed.
  CHECK_FALSE(daw_gui::heard(mix.console.view(), mix.track(0)));
  const auto unsolo = mix.header(1).solo;
  mix.toolkit.click(mix.window, centre(unsolo), middle(unsolo));
  mix.finish();
  CHECK_FALSE(mix.track(1).solo);
  CHECK(daw_gui::heard(mix.console.view(), mix.track(0)));
  CHECK(mix.sent() == Lines{"track mute " + bass + " on", "track solo " + keys + " on",
                            "track mute " + bass + " off",
                            "track solo " + keys + " off"});
}

TEST_CASE("meters show the levels while playing and rest once stopped") {
  Mix mix;
  mix.openMixer();
  CHECK_FALSE(mix.console.view().transport.level);
  mix.run("play");
  REQUIRE(mix.console.view().transport.playing);
  // Bass plays from beat 0; Keys only from bar 5.
  for (int block = 0; block < 20; ++block) REQUIRE(mix.session.step());
  std::string drawn = mix.toolkit.frame(mix.window);
  const auto& view = mix.console.view();
  const auto bass = daw_gui::trackLevel(view, mix.track(0).id);
  REQUIRE(bass);
  CHECK(*bass > 0);
  CHECK(contains(drawn, daw_gui::levelText(bass)));
  REQUIRE(view.transport.level);
  CHECK(*view.transport.level > 0);
  CHECK(contains(drawn, daw_gui::levelText(view.transport.level)));
  const auto keys = daw_gui::trackLevel(view, mix.track(1).id);
  REQUIRE(keys);
  CHECK(*keys == 0);
  const std::string heard = daw_gui::levelText(bass);

  // The meters move with the music: Bass's first note ends at half a beat
  // (11250 frames at 128 beats per minute), before its second at a beat.
  for (int block = 0; block < 10; ++block) REQUIRE(mix.session.step());
  drawn = mix.toolkit.frame(mix.window);
  const auto later = daw_gui::trackLevel(mix.console.view(), mix.track(0).id);
  REQUIRE(later);
  CHECK(*later != *bass);
  CHECK(contains(drawn, daw_gui::levelText(later)));

  // A fader dragged while playing is heard as it moves: each line is taken.
  const std::size_t before = mix.sent().size();
  const auto box = mix.strip(0).controls.volume;
  mix.drag({up(box, 0.5f), up(box, 0.4f), up(box, 0.3f)});
  REQUIRE(mix.sent().size() >= before + 2);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
  CHECK(mix.track(0).volume < -10);
  CHECK(mix.console.view().transport.playing);

  mix.run("stop");
  drawn = mix.toolkit.frame(mix.window);
  CHECK_FALSE(mix.console.view().transport.level);
  CHECK_FALSE(daw_gui::trackLevel(mix.console.view(), mix.track(0).id));
  CHECK_FALSE(contains(drawn, heard));
}

// --- clip editing and undo --------------------------------------------------------

namespace {

std::string idOf(modular::NodeId node) { return modular::daw::idText(node); }

// Holds Ctrl down until it goes, as a modified drag needs, with the frames
// the program would draw for each.
struct HeldCtrl {
  Song& song;
  explicit HeldCtrl(Song& held) : song(held) { press(true); }
  ~HeldCtrl() { press(false); }
  HeldCtrl(const HeldCtrl&) = delete;
  HeldCtrl& operator=(const HeldCtrl&) = delete;
  void press(bool down) {
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, down);
    const ImVec2 at = ImGui::GetIO().MousePos;
    song.toolkit.move(song.window, at.x, at.y);
  }
};

// Ctrl+Z, run to its end.
void undo(Song& song) {
  song.toolkit.key(song.window, ImGuiKey_Z, true);
  song.finish();
  REQUIRE_FALSE(song.sent().empty());
  CHECK(song.sent().back() == "undo");
}

} // namespace

TEST_CASE("a double click on an empty lane makes a clip there; Ctrl+Z takes it back") {
  Song song;
  const auto bass = song.track(0).id;
  const auto before = song.session.run("view");
  // Bass is empty from beat 16 to 32.
  song.toolkit.doubleClick(song.window, song.beatX(20.4), song.rowMiddle(0));
  song.finish();
  CHECK(song.sent() == Lines{"clip new " + idOf(bass) + " 6:1"});
  REQUIRE(song.track(0).clips.size() == 3);
  CHECK(song.track(0).clips[1].start == 20);
  CHECK(song.track(0).clips[1].length == 16);

  undo(song);
  CHECK(song.session.run("view") == before);
  CHECK_FALSE(song.session.unsaved());
}

TEST_CASE("a clip's edge dragged previews the trim and sends one clip trim on drop") {
  Song song;
  const auto bass = song.track(0).id;
  const auto clip = song.track(0).clips.at(1);
  REQUIRE(clip.start == 32);
  REQUIRE(clip.length == 16);
  const float y = song.rowMiddle(0);
  const auto before = song.session.run("view");

  // The right edge, from beat 48 to 44.3: the end snaps to 44.
  song.toolkit.press(song.window, song.beatX(48) - 2, y);
  for (const double beat : {47.0, 45.2, 44.3})
    song.toolkit.move(song.window, song.beatX(beat) - 2, y + 3);
  const auto& edit = song.window.clipEdit();
  CHECK(edit.kind() == daw_gui::ClipEdit::Kind::Trim);
  CHECK(edit.dragging());
  CHECK(edit.preview().length == 12);
  CHECK(song.sent().empty());
  CHECK(song.session.run("view") == before);
  song.toolkit.release(song.window);
  song.finish();
  const auto trim = "clip trim " + idOf(bass) + ' ' + idOf(clip.id);
  CHECK(song.sent() == Lines{trim + " end 12:1"});
  CHECK(song.track(0).clips.at(1).length == 12);
  CHECK(song.track(0).clips.at(1).id == clip.id);
  const auto trimmed = song.session.run("view");

  // A clip is drawn at its window: past its new end is the lane.
  const auto& arrangement = song.window.arrangement();
  CHECK(daw_gui::hitTest(arrangement, song.console.view(), song.beatX(46), y).kind ==
        daw_gui::Hit::Kind::Lane);
  const auto box = daw_gui::clipArea(arrangement, 0, song.track(0).clips.at(1));
  CHECK(box.x + box.width == doctest::Approx(song.beatX(44)));

  // The left edge, from 32 to 34: the window starts later into the content.
  song.toolkit.press(song.window, song.beatX(32) + 1, y);
  song.toolkit.move(song.window, song.beatX(34.2) + 1, y);
  song.toolkit.release(song.window);
  song.finish();
  CHECK(song.sent().back() == trim + " start 9:3");
  CHECK(song.track(0).clips.at(1).start == 34);
  CHECK(song.track(0).clips.at(1).length == 10);
  CHECK(song.track(0).clips.at(1).offset == 2);
  CHECK(daw_gui::hitTest(arrangement, song.console.view(), song.beatX(33), y).kind ==
        daw_gui::Hit::Kind::Lane);

  // Escape during a trim sends nothing.
  song.toolkit.press(song.window, song.beatX(44) - 2, y);
  song.toolkit.move(song.window, song.beatX(40), y);
  song.toolkit.key(song.window, ImGuiKey_Escape);
  song.toolkit.release(song.window);
  song.finish();
  CHECK(song.sent().size() == 2);

  // Each Ctrl+Z gives back the view data from before its trim.
  undo(song);
  CHECK(song.session.run("view") == trimmed);
  undo(song);
  CHECK(song.session.run("view") == before);
}

TEST_CASE("a clip dragged with Ctrl sends one clip copy, to its track or another") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto clip = song.track(0).clips.at(0);
  const auto before = song.session.run("view");

  {
    HeldCtrl ctrl(song);
    song.toolkit.press(song.window, song.beatX(4), song.rowMiddle(0));
    song.toolkit.move(song.window, song.beatX(20), song.rowMiddle(1));
    song.toolkit.move(song.window, song.beatX(36.3), song.rowMiddle(1) + 4);
    const auto& edit = song.window.clipEdit();
    CHECK(edit.kind() == daw_gui::ClipEdit::Kind::Copy);
    CHECK(edit.to() == keys);
    CHECK(edit.preview().start == 32);
    CHECK(song.sent().empty());
    song.toolkit.release(song.window);
  }
  song.finish();
  CHECK(song.sent() ==
        Lines{"clip copy " + idOf(bass) + ' ' + idOf(clip.id) + " 9:1 " + idOf(keys)});
  REQUIRE(song.track(1).clips.size() == 2);
  CHECK(song.track(1).clips[1].start == 32);
  CHECK(song.track(1).clips[1].length == 16);
  // The source stays where it was.
  CHECK(song.track(0).clips.at(0).start == 0);
  const auto copied = song.session.run("view");

  // On its own track.
  {
    HeldCtrl ctrl(song);
    song.toolkit.press(song.window, song.beatX(4), song.rowMiddle(0));
    song.toolkit.move(song.window, song.beatX(20), song.rowMiddle(0));
    song.toolkit.release(song.window);
  }
  song.finish();
  CHECK(song.sent().back() == "clip copy " + idOf(bass) + ' ' + idOf(clip.id) + " 5:1");
  CHECK(song.track(0).clips.size() == 3);

  undo(song);
  CHECK(song.session.run("view") == copied);
  undo(song);
  CHECK(song.session.run("view") == before);
}

TEST_CASE("split and duplicate from the clip's menu, the Edit menu and the keys") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto clip = song.track(0).clips.at(1);
  const auto chorus = song.track(1).clips.at(0);
  const float y = song.rowMiddle(0);
  const auto before = song.session.run("view");
  const auto split = "clip split " + idOf(bass) + ' ' + idOf(clip.id);

  // Split here, at the grid line nearest the right click.
  song.toolkit.rightClick(song.window, song.beatX(40.2), y);
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu", "Split here");
  song.finish();
  CHECK(song.sent() == Lines{split + " 11:1"});
  REQUIRE(song.track(0).clips.size() == 3);
  CHECK(song.track(0).clips[1].length == 8);
  CHECK(song.track(0).clips[2].start == 40);
  undo(song);
  CHECK(song.session.run("view") == before);

  // Ctrl+E splits the selected clip at the playhead.
  song.toolkit.click(song.window, song.beatX(34.5),
                     middle(song.window.arrangement().frame.ruler));
  song.toolkit.click(song.window, song.beatX(37), y);
  song.finish();
  const auto seeked = song.session.run("view");
  song.toolkit.key(song.window, ImGuiKey_E, true);
  song.finish();
  CHECK(song.sent().back() == split + " 9:3");
  CHECK(song.track(0).clips.size() == 3);
  undo(song);
  CHECK(song.session.run("view") == seeked);

  // Split at playhead in the clip's menu. With the playhead outside the
  // selected clip, Ctrl+E sends nothing.
  song.toolkit.rightClick(song.window, song.beatX(37), y);
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu",
                             "Split at playhead");
  song.finish();
  CHECK(song.sent().back() == split + " 9:3");
  undo(song);
  const auto sent = song.sent().size();
  song.toolkit.click(song.window, song.beatX(20), song.rowMiddle(1));
  song.toolkit.key(song.window, ImGuiKey_E, true);
  song.finish();
  CHECK(song.sent().size() == sent);

  // Duplicate puts a copy where the clip ends: from its menu, the Edit menu
  // and Ctrl+D.
  const auto duplicate = "clip copy " + idOf(keys) + ' ' + idOf(chorus.id) + " 7:1";
  song.toolkit.rightClick(song.window, song.beatX(20), song.rowMiddle(1));
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu", "Duplicate");
  song.finish();
  CHECK(song.sent().back() == duplicate);
  REQUIRE(song.track(1).clips.size() == 2);
  CHECK(song.track(1).clips[1].start == 24);
  undo(song);
  song.toolkit.clickItem(song.window, "##transport", "Edit");
  song.toolkit.clickMenuItem(song.window, "##transport", "##edit", "Duplicate");
  song.finish();
  CHECK(song.sent().back() == duplicate);
  undo(song);
  song.toolkit.key(song.window, ImGuiKey_D, true);
  song.finish();
  CHECK(song.sent().back() == duplicate);
  undo(song);
  CHECK(song.session.run("view") == seeked);
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("Undo and Redo are greyed with nothing to take, and send undo and redo") {
  Song song;
  // A project just opened has nothing to undo or redo.
  song.toolkit.clickItem(song.window, "##transport", "Undo");
  song.toolkit.clickItem(song.window, "##transport", "Redo");
  song.toolkit.key(song.window, ImGuiKey_Z, true);
  song.toolkit.key(song.window, ImGuiKey_Y, true);
  song.finish();
  CHECK(song.sent().empty());

  song.console.send("tempo 90");
  song.finish();
  song.toolkit.clickItem(song.window, "##transport", "Undo");
  song.finish();
  CHECK(*song.console.view().tempo == 128);
  song.toolkit.clickItem(song.window, "##transport", "Redo");
  song.finish();
  CHECK(*song.console.view().tempo == 90);
  CHECK(song.sent() == Lines{"tempo 90", "undo", "redo"});

  // The Edit menu.
  song.toolkit.clickItem(song.window, "##transport", "Edit");
  song.toolkit.clickMenuItem(song.window, "##transport", "##edit", "Undo");
  song.finish();
  CHECK(song.sent().back() == "undo");
  song.toolkit.clickItem(song.window, "##transport", "Edit");
  song.toolkit.clickMenuItem(song.window, "##transport", "##edit", "Redo");
  song.finish();
  CHECK(song.sent().back() == "redo");
  CHECK(*song.console.view().tempo == 90);
}

TEST_CASE("Ctrl+Z and Ctrl+Y work from an empty prompt, not from a line being typed") {
  Song song;
  // The prompt has the keyboard as the window opens.
  song.toolkit.type(song.window, "tempo 90");
  song.finish();
  // It keeps the keyboard, empty: the keys undo and redo.
  song.toolkit.key(song.window, ImGuiKey_Z, true);
  song.finish();
  CHECK(*song.console.view().tempo == 128);
  song.toolkit.key(song.window, ImGuiKey_Y, true);
  song.finish();
  CHECK(*song.console.view().tempo == 90);
  CHECK(song.sent() == Lines{"tempo 90", "undo", "redo"});
  // Enter in the prompt sends nothing: the keys put no text back into it.
  song.toolkit.key(song.window, ImGuiKey_Enter);
  song.finish();
  CHECK(song.sent().size() == 3);

  // A line begun keeps Ctrl+Z for its text.
  song.toolkit.characters(song.window, "tempo");
  song.toolkit.key(song.window, ImGuiKey_Z, true);
  song.finish();
  CHECK(song.sent().size() == 3);
  CHECK(*song.console.view().tempo == 90);
}

// --- several clips selected -------------------------------------------------------

namespace {

using daw_gui::Pick;
using Picks = std::vector<Pick>;

// A click with Ctrl held, as a modified drag's press and release.
void ctrlClick(Song& song, float x, float y) {
  HeldCtrl ctrl(song);
  song.toolkit.click(song.window, x, y);
}

} // namespace

TEST_CASE("Ctrl with a click and a box select several clips; Delete removes them as "
          "one step") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto first = song.track(0).clips.at(0).id;
  const auto second = song.track(0).clips.at(1).id;
  const auto chorus = song.track(1).clips.at(0).id;
  const float low = song.rowMiddle(0);
  const float high = song.rowMiddle(1);
  const auto before = song.session.run("view");

  // A click, then Ctrl with clicks: each clip added, and the chorus taken out
  // again. The piano roll's clip is the one selected last.
  song.toolkit.click(song.window, song.beatX(4), low);
  ctrlClick(song, song.beatX(36), low);
  ctrlClick(song, song.beatX(20), high);
  CHECK(song.window.selectedClips() ==
        Picks{{bass, first}, {bass, second}, {keys, chorus}});
  CHECK(song.window.selection().clip == chorus);
  // Away from the last click, or the toolkit counts a double click, which
  // renames.
  ctrlClick(song, song.beatX(22), high);
  CHECK(song.window.selectedClips() == Picks{{bass, first}, {bass, second}});
  CHECK(song.window.selection().clip == second);
  // A click with Ctrl copies nothing.
  CHECK(song.sent().empty());

  // Delete removes both in one line; one Ctrl+Z brings both back.
  song.toolkit.key(song.window, ImGuiKey_Delete);
  song.finish();
  CHECK(song.sent() == Lines{"clip remove " + idOf(bass) + ' ' + idOf(first) + ' ' +
                             idOf(bass) + ' ' + idOf(second)});
  CHECK(song.track(0).clips.empty());
  // The next frame draws the view without them, and they are not selected.
  song.toolkit.frame(song.window);
  CHECK(song.window.selectedClips().empty());
  undo(song);
  CHECK(song.session.run("view") == before);

  // A box from empty space on Bass at beat 20 to beat 40 on Keys touches
  // Bass's second clip and the chorus, shown selected until the release
  // selects them.
  song.toolkit.press(song.window, song.beatX(20), low);
  song.toolkit.move(song.window, song.beatX(30), low + 10);
  song.toolkit.move(song.window, song.beatX(40), high);
  CHECK(song.window.clipBox().dragging());
  CHECK(song.window.clipBox().touched() == Picks{{bass, second}, {keys, chorus}});
  CHECK(song.window.selectedClips().empty());
  song.toolkit.release(song.window);
  CHECK_FALSE(song.window.clipBox().pressed());
  CHECK(song.window.selectedClips() == Picks{{bass, second}, {keys, chorus}});
  // Backspace removes them in one line, and Ctrl+Z brings them back.
  song.toolkit.key(song.window, ImGuiKey_Backspace);
  song.finish();
  CHECK(song.sent().back() == "clip remove " + idOf(bass) + ' ' + idOf(second) + ' ' +
                                  idOf(keys) + ' ' + idOf(chorus));
  CHECK(song.track(0).clips.size() == 1);
  CHECK(song.track(1).clips.empty());
  undo(song);
  CHECK(song.session.run("view") == before);

  // Escape cancels a box, which selects nothing; a box with Ctrl adds.
  song.toolkit.click(song.window, song.beatX(4), low);
  song.toolkit.press(song.window, song.beatX(20), low);
  song.toolkit.move(song.window, song.beatX(40), high);
  song.toolkit.key(song.window, ImGuiKey_Escape);
  CHECK_FALSE(song.window.clipBox().pressed());
  song.toolkit.release(song.window);
  CHECK(song.window.selectedClips().empty());
  song.toolkit.click(song.window, song.beatX(4), low);
  {
    HeldCtrl ctrl(song);
    song.toolkit.press(song.window, song.beatX(26), high);
    song.toolkit.move(song.window, song.beatX(19), high);
    song.toolkit.release(song.window);
  }
  CHECK(song.window.selectedClips() == Picks{{bass, first}, {keys, chorus}});

  // A double click on empty lane space still makes a clip, and selects none.
  const auto sent = song.sent().size();
  song.toolkit.doubleClick(song.window, song.beatX(20.4), low);
  song.finish();
  CHECK(song.sent().size() == sent + 1);
  CHECK(song.sent().back() == "clip new " + idOf(bass) + " 6:1");
  CHECK(song.window.selectedClips().empty());
  undo(song);
  CHECK(song.session.run("view") == before);
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("a clip's Remove takes the selection it is in, or else the clip alone") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto first = song.track(0).clips.at(0).id;
  const auto second = song.track(0).clips.at(1).id;
  const auto chorus = song.track(1).clips.at(0).id;
  const float low = song.rowMiddle(0);
  const float high = song.rowMiddle(1);
  const auto before = song.session.run("view");

  // Right-clicked, a selected clip keeps the selection: Remove takes both.
  song.toolkit.click(song.window, song.beatX(4), low);
  ctrlClick(song, song.beatX(20), high);
  song.toolkit.rightClick(song.window, song.beatX(20), high);
  CHECK(song.window.selectedClips() == Picks{{bass, first}, {keys, chorus}});
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu", "Remove");
  song.finish();
  CHECK(song.sent() == Lines{"clip remove " + idOf(bass) + ' ' + idOf(first) + ' ' +
                             idOf(keys) + ' ' + idOf(chorus)});
  undo(song);
  CHECK(song.session.run("view") == before);

  // Right-clicked, a clip outside the selection is selected alone, and Remove
  // takes it alone.
  song.toolkit.click(song.window, song.beatX(4), low);
  ctrlClick(song, song.beatX(20), high);
  song.toolkit.rightClick(song.window, song.beatX(36), low);
  CHECK(song.window.selectedClips() == Picks{{bass, second}});
  song.toolkit.clickMenuItem(song.window, "##arrangement", "##clip menu", "Remove");
  song.finish();
  CHECK(song.sent().back() == "clip remove " + idOf(bass) + ' ' + idOf(second));
  CHECK(song.track(0).clips.size() == 1);
  CHECK(song.track(1).clips.size() == 1);
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("the Edit menu's Delete is greyed with nothing selected, and removes the "
          "selection") {
  Song song;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const auto first = song.track(0).clips.at(0).id;
  const auto chorus = song.track(1).clips.at(0).id;
  const float low = song.rowMiddle(0);
  const auto deleteItem = [&] {
    song.toolkit.clickItem(song.window, "##transport", "Edit");
    song.toolkit.clickMenuItem(song.window, "##transport", "##edit", "Delete");
    song.finish();
  };

  // Nothing selected: greyed, it sends nothing, and the menu stays open
  // until a click elsewhere.
  song.toolkit.click(song.window, song.beatX(20), low);
  deleteItem();
  CHECK(song.sent().empty());
  song.toolkit.click(song.window, song.beatX(20), low);

  song.toolkit.click(song.window, song.beatX(4), low);
  ctrlClick(song, song.beatX(20), song.rowMiddle(1));
  deleteItem();
  CHECK(song.sent() == Lines{"clip remove " + idOf(bass) + ' ' + idOf(first) + ' ' +
                             idOf(keys) + ' ' + idOf(chorus)});
  song.toolkit.click(song.window, song.header(), song.rowMiddle(1));
  deleteItem();
  CHECK(song.sent().back() == "track remove " + idOf(keys));
  CHECK(song.console.view().tracks.size() == 1);
  for (const auto& entry : song.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("Ctrl+Z takes back a whole fader drag in one step") {
  Mix mix;
  const auto box = mix.header(0).volume;
  mix.drag({across(box, 0.5f), across(box, 0.6f), across(box, 0.75f), across(box, 0.9f)});
  const std::size_t sent = mix.sent().size();
  REQUIRE(sent >= 2);
  REQUIRE(mix.track(0).volume != 0);

  mix.toolkit.key(mix.window, ImGuiKey_Z, true);
  mix.finish();
  CHECK(mix.sent().size() == sent + 1);
  CHECK(mix.sent().back() == "undo");
  CHECK(startsWith(mix.console.entries().back().reply, "undid track volume"));
  CHECK(mix.track(0).volume == 0);
  CHECK(contains(mix.toolkit.frame(mix.window), "0.0 dB"));
  CHECK_FALSE(mix.console.canUndo());
  // Ctrl+Y brings the whole drag back.
  mix.toolkit.key(mix.window, ImGuiKey_Y, true);
  mix.finish();
  CHECK(mix.sent().back() == "redo");
  CHECK(mix.track(0).volume != 0);
}

namespace {

// A window on the song songFile() saves, its play loop stepped by hand, with
// the piano roll to open on a clip.
struct Roll {
  Folder folder;
  std::string file = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session;
  Console console{session, Console::Running::OnWorker};
  daw_gui::Window window{console};

  explicit Roll(modular::daw::Session::Options options = steppedSession())
      : session(options) {
    console.open(file);
    console.finish();
    toolkit.settle(window);
  }

  const modular::daw::TrackView& track(std::size_t row) const {
    return console.view().tracks.at(row);
  }
  std::string trackId(std::size_t row) const {
    return modular::daw::idText(track(row).id);
  }
  // The clip of the track in that row with that name.
  const modular::daw::ClipView& clip(std::size_t row, const std::string& name) const {
    for (const auto& each : track(row).clips)
      if (each.name == name) return each;
    FAIL("no clip " << name);
    return track(row).clips.front();
  }
  Lines sent() const {
    const Lines all = linesOf(console);
    return Lines(all.begin() + 1, all.end());
  }
  void finish() {
    console.finish();
    toolkit.settle(window);
  }
  std::string run(const std::string& line) {
    console.send(line);
    finish();
    return console.entries().back().reply;
  }

  // Clicks the bottom pane's Piano roll tab.
  void openPianoRoll() {
    ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
    REQUIRE(bottom);
    const ImGuiID tab = ImHashStr("Piano roll", 0, bottom->GetID("##panes"));
    const ImVec2 at = toolkit.find(window, "##bottom", tab, "Piano roll");
    toolkit.click(window, at.x, at.y);
  }
  // Clicks the clip in the arrangement, then opens the piano roll.
  void open(std::size_t row, const std::string& name) {
    const auto& shown = clip(row, name);
    const auto& view = window.arrangement();
    toolkit.click(window, view.timeline.x(shown.start + shown.length / 2),
                  middle(daw_gui::rowArea(view, row)));
    REQUIRE(window.selection().clip == shown.id);
    openPianoRoll();
    REQUIRE(window.pianoRoll().roll().frame.grid.height > 100);
  }

  // Where a beat and a key lie on the piano roll's grid: the middle of the
  // key's row.
  float x(double beat) const { return window.pianoRoll().roll().timeline.x(beat); }
  float y(int key) const {
    const auto& keys = window.pianoRoll().roll().keys;
    return keys.y(key) + keys.pixelsPerKey / 2;
  }
  // Presses at the first point, moves through the others and lets go at the
  // last, with Ctrl held when asked.
  void drag(const std::vector<ImVec2>& points, bool ctrl = false) {
    if (ctrl) ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    toolkit.press(window, points.front().x, points.front().y);
    for (std::size_t i = 1; i < points.size(); ++i)
      toolkit.move(window, points[i].x, points[i].y);
    toolkit.release(window);
    if (ctrl) ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    finish();
  }
  void click(float atX, float atY, bool ctrl = false) { drag({{atX, atY}}, ctrl); }
  void doubleClick(float atX, float atY) {
    toolkit.doubleClick(window, atX, atY);
    finish();
  }
};

// The notes view's line for a note of a clip, as `notes` prints it.
std::string noteText(int number, const std::string& at, const std::string& length,
                     int key, int velocity = 100) {
  return std::to_string(number) + ". bar " + at + ", " + length + ", key " +
         std::to_string(key) + ", velocity " + std::to_string(velocity) +
         ", channel 1\n";
}

} // namespace

TEST_CASE("a four-note phrase drawn in an empty clip reads back as the phrase") {
  Roll roll;
  const auto keys = roll.trackId(1);
  roll.run("clip new " + keys + " 2 2 phrase");
  roll.open(1, "phrase");
  const auto clipId = modular::daw::idText(roll.clip(1, "phrase").id);
  const std::string shown = roll.toolkit.frame(roll.window);
  CHECK(contains(shown, "phrase on Keys"));
  CHECK(contains(shown, "0 other messages"));
  CHECK_FALSE(contains(shown, "not editable here"));
  CHECK(roll.window.pianoRoll().snap() == daw_gui::kStartSnap);

  // A click draws a grid step; a drag stretches the note along the grid.
  roll.click(roll.x(4.1), roll.y(60));
  roll.drag(
      {{roll.x(5.1), roll.y(62)}, {roll.x(5.5), roll.y(62)}, {roll.x(5.9), roll.y(62)}});
  roll.drag({{roll.x(6.1), roll.y(64)}, {roll.x(6.45), roll.y(64)}});
  roll.drag({{roll.x(7.05), roll.y(65)}, {roll.x(7.95), roll.y(65)}});
  const std::string add = "note add " + keys + ' ' + clipId + ' ';
  CHECK(roll.sent() == Lines{"clip new " + keys + " 2 2 phrase", add + "2:1 0.25 60",
                             add + "2:2 1 62", add + "2:3 0.5 64", add + "2:4 1 65"});
  CHECK(roll.run("notes " + keys + ' ' + clipId) ==
        noteText(1, "2:1", "0.25 beats", 60) + noteText(2, "2:2", "1 beat", 62) +
            noteText(3, "2:3", "0.5 beats", 64) + noteText(4, "2:4", "1 beat", 65) +
            "no other messages\n");
  // The last note drawn is selected.
  CHECK(roll.window.pianoRoll().selection().numbers(roll.clip(1, "phrase")) ==
        std::vector<std::size_t>{4});
  for (const auto& entry : roll.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.reply);

  // Each is a step of undo.
  for (int i = 0; i < 4; ++i) roll.run("undo");
  CHECK(roll.clip(1, "phrase").notes.empty());
}

namespace {

// The phrase of the test above, typed into a new clip, and the piano roll open
// on it.
struct Phrase : Roll {
  std::string keys = trackId(1);
  std::string clipId;
  std::string before;

  Phrase() {
    run("clip new " + keys + " 2 2 phrase");
    clipId = modular::daw::idText(clip(1, "phrase").id);
    for (const char* note : {"2:1 0.25 60", "2:2 1 62", "2:3 0.5 64", "2:4 1 65"})
      run("note add " + keys + ' ' + clipId + ' ' + note);
    open(1, "phrase");
    before = notes();
  }
  std::string notes() { return run("notes " + keys + ' ' + clipId); }
  std::string line(const std::string& command, const std::string& rest) const {
    return "note " + command + ' ' + keys + ' ' + clipId + ' ' + rest;
  }
  // The last line the window sent before `notes`, which must have run, then
  // Ctrl+Z, which sends `undo` and gives the phrase back.
  void undoLast(const std::string& expected) {
    const auto& entries = console.entries();
    REQUIRE(entries.size() >= 2);
    const auto& last = entries[entries.size() - 2];
    CHECK(last.line == expected);
    CHECK_MESSAGE(!last.failed, last.reply);
    toolkit.key(window, ImGuiKey_Z, true);
    finish();
    CHECK(console.entries().back().line == "undo");
    CHECK(notes() == before);
  }
};

} // namespace

TEST_CASE("notes are moved, resized, given a velocity and deleted, each undone") {
  Phrase phrase;
  const auto sentBefore = phrase.sent().size();

  SUBCASE("a note dragged previews, then sends one move on drop") {
    phrase.toolkit.press(phrase.window, phrase.x(5.3), phrase.y(62));
    phrase.toolkit.move(phrase.window, phrase.x(5.8), phrase.y(63));
    phrase.toolkit.move(phrase.window, phrase.x(6.3), phrase.y(63));
    CHECK(phrase.window.pianoRoll().drag().dragging());
    CHECK(phrase.window.pianoRoll().drag().beats() == 1);
    CHECK(phrase.window.pianoRoll().drag().keys() == 1);
    // Space and Delete do nothing during the drag, and nothing is sent.
    phrase.toolkit.key(phrase.window, ImGuiKey_Space);
    phrase.toolkit.key(phrase.window, ImGuiKey_Delete);
    CHECK(phrase.sent().size() == sentBefore);
    phrase.toolkit.release(phrase.window);
    phrase.finish();
    CHECK(phrase.sent().size() == sentBefore + 1);
    CHECK(contains(phrase.notes(), noteText(2, "2:3", "1 beat", 63)));
    phrase.undoLast(phrase.line("move", "2 2:3 63"));
  }
  SUBCASE("Escape cancels a drag") {
    phrase.toolkit.press(phrase.window, phrase.x(5.3), phrase.y(62));
    phrase.toolkit.move(phrase.window, phrase.x(6.3), phrase.y(63));
    phrase.toolkit.key(phrase.window, ImGuiKey_Escape);
    phrase.toolkit.release(phrase.window);
    phrase.finish();
    CHECK(phrase.sent().size() == sentBefore);
  }
  SUBCASE("a note's end dragged resizes it") {
    phrase.drag({{phrase.x(8) - 2, phrase.y(65)}, {phrase.x(8.2), phrase.y(65)},
                 {phrase.x(8.55), phrase.y(66)}});
    CHECK(contains(phrase.notes(), noteText(4, "2:4", "1.5 beats", 65)));
    phrase.undoLast(phrase.line("resize", "4 1.5"));
  }
  SUBCASE("a velocity typed in the bar is set on the selected notes") {
    phrase.click(phrase.x(4.1), phrase.y(60));
    phrase.click(phrase.x(6.1), phrase.y(64), true);
    CHECK(phrase.sent().size() == sentBefore);
    const auto field = phrase.window.pianoRoll().velocityField();
    phrase.toolkit.click(phrase.window, centre(field), middle(field));
    phrase.toolkit.retype(phrase.window, "64");
    phrase.finish();
    const std::string notes = phrase.notes();
    CHECK(contains(notes, noteText(1, "2:1", "0.25 beats", 60, 64)));
    CHECK(contains(notes, noteText(2, "2:2", "1 beat", 62, 100)));
    CHECK(contains(notes, noteText(3, "2:3", "0.5 beats", 64, 64)));
    phrase.undoLast(phrase.line("velocity", "1,3 64"));
  }
  SUBCASE("a box with Ctrl selects notes, and Delete removes them") {
    phrase.drag({{phrase.x(6.2), phrase.y(66)}, {phrase.x(7.2), phrase.y(64)},
                 {phrase.x(7.6), phrase.y(63)}},
                true);
    CHECK(phrase.sent().size() == sentBefore);
    phrase.toolkit.key(phrase.window, ImGuiKey_Delete);
    phrase.finish();
    CHECK(phrase.notes() == noteText(1, "2:1", "0.25 beats", 60) +
                                noteText(2, "2:2", "1 beat", 62) + "no other messages\n");
    // The clip itself stays.
    CHECK(phrase.window.selection().clip == phrase.clip(1, "phrase").id);
    phrase.undoLast(phrase.line("remove", "3-4"));
  }
  SUBCASE("several notes dragged together send one move naming them all") {
    phrase.click(phrase.x(5.1), phrase.y(62));
    phrase.click(phrase.x(7.1), phrase.y(65), true);
    phrase.drag({{phrase.x(7.2), phrase.y(65)}, {phrase.x(7.5), phrase.y(66)},
                 {phrase.x(8.2), phrase.y(66)}});
    // Note 2 a beat later and a key up, and note 4 with it.
    const std::string notes = phrase.notes();
    CHECK(contains(notes, noteText(2, "2:3", "1 beat", 63)));
    CHECK(contains(notes, noteText(4, "3:1", "1 beat", 66)));
    phrase.undoLast(phrase.line("move", "2,4 2:3 63"));
  }
  SUBCASE("a click in the arrangement leaves no note selected for Delete") {
    phrase.click(phrase.x(4.1), phrase.y(60));
    const auto& arrangement = phrase.window.arrangement();
    const auto& shown = phrase.clip(1, "phrase");
    phrase.toolkit.click(phrase.window, arrangement.timeline.x(shown.start + 1),
                         middle(daw_gui::rowArea(arrangement, 1)));
    CHECK(phrase.window.pianoRoll().selection().empty());
    phrase.toolkit.key(phrase.window, ImGuiKey_Delete);
    phrase.finish();
    CHECK(phrase.sent().back() == "clip remove " + phrase.keys + ' ' + phrase.clipId);
  }
}

TEST_CASE("Backspace, a right-click and a right-drag remove notes, each one step of "
          "undo") {
  Phrase phrase;
  const auto count = [&] { return phrase.console.entries().size(); };

  SUBCASE("Backspace removes the selected notes, and so does the Edit menu's Delete") {
    phrase.click(phrase.x(5.1), phrase.y(62));
    phrase.toolkit.key(phrase.window, ImGuiKey_Backspace);
    phrase.finish();
    CHECK(phrase.notes() == noteText(1, "2:1", "0.25 beats", 60) +
                                noteText(2, "2:3", "0.5 beats", 64) +
                                noteText(3, "2:4", "1 beat", 65) + "no other messages\n");
    phrase.undoLast(phrase.line("remove", "2"));
    phrase.click(phrase.x(4.1), phrase.y(60));
    phrase.toolkit.clickItem(phrase.window, "##transport", "Edit");
    phrase.toolkit.clickMenuItem(phrase.window, "##transport", "##edit", "Delete");
    phrase.finish();
    CHECK_FALSE(contains(phrase.notes(), "key 60"));
    phrase.undoLast(phrase.line("remove", "1"));
  }
  SUBCASE("a right-click on a note removes it at once, and on empty grid nothing") {
    phrase.toolkit.rightClick(phrase.window, phrase.x(6.1), phrase.y(64));
    phrase.finish();
    CHECK(phrase.notes() == noteText(1, "2:1", "0.25 beats", 60) +
                                noteText(2, "2:2", "1 beat", 62) +
                                noteText(3, "2:4", "1 beat", 65) + "no other messages\n");
    phrase.undoLast(phrase.line("remove", "3"));
    const auto sent = count();
    phrase.toolkit.rightClick(phrase.window, phrase.x(6.1), phrase.y(67));
    phrase.toolkit.rightClick(phrase.window, phrase.x(4.6), phrase.y(60));
    phrase.finish();
    CHECK(count() == sent);
  }
  SUBCASE("a right-drag removes every note it passes over, previewed, in one line") {
    const auto sent = count();
    // From empty grid down across note 1, along under the notes, then up
    // across note 3: notes 2 and 4 are not passed over.
    phrase.toolkit.press(phrase.window, phrase.x(4.1), phrase.y(66),
                         ImGuiMouseButton_Right);
    phrase.toolkit.move(phrase.window, phrase.x(4.1), phrase.y(58));
    phrase.toolkit.move(phrase.window, phrase.x(6.2), phrase.y(58));
    phrase.toolkit.move(phrase.window, phrase.x(6.2), phrase.y(66));
    const auto& erase = phrase.window.pianoRoll().erase();
    CHECK(erase.active());
    CHECK(erase.numbers() == std::vector<std::size_t>{1, 3});
    // Nothing is sent meanwhile, and Space and Delete do nothing.
    phrase.toolkit.key(phrase.window, ImGuiKey_Space);
    phrase.toolkit.key(phrase.window, ImGuiKey_Delete);
    CHECK(count() == sent);
    phrase.toolkit.release(phrase.window, ImGuiMouseButton_Right);
    phrase.finish();
    CHECK(count() == sent + 1);
    CHECK(phrase.notes() == noteText(1, "2:2", "1 beat", 62) +
                                noteText(2, "2:4", "1 beat", 65) + "no other messages\n");
    phrase.undoLast(phrase.line("remove", "1,3"));
  }
  SUBCASE("Escape cancels a right-drag") {
    const auto sent = count();
    phrase.toolkit.press(phrase.window, phrase.x(5.5), phrase.y(62),
                         ImGuiMouseButton_Right);
    phrase.toolkit.move(phrase.window, phrase.x(7.5), phrase.y(62));
    phrase.toolkit.move(phrase.window, phrase.x(7.5), phrase.y(65));
    CHECK(phrase.window.pianoRoll().erase().numbers() == std::vector<std::size_t>{2, 4});
    phrase.toolkit.key(phrase.window, ImGuiKey_Escape);
    CHECK_FALSE(phrase.window.pianoRoll().erase().active());
    phrase.toolkit.release(phrase.window, ImGuiMouseButton_Right);
    phrase.finish();
    CHECK(count() == sent);
    CHECK(phrase.notes() == phrase.before);
  }
}

TEST_CASE("the keyboard sounds a key on the selected track and changes nothing") {
  Phrase phrase;
  const std::string view = phrase.session.run("view");
  const auto& keyboard = phrase.window.pianoRoll().roll().frame.keyboard;
  // Held and moved over other keys, a press sounds once.
  phrase.toolkit.press(phrase.window, keyboard.x + 4, phrase.y(62));
  phrase.toolkit.move(phrase.window, keyboard.x + 4, phrase.y(64));
  phrase.toolkit.move(phrase.window, keyboard.x + 4, phrase.y(65));
  phrase.toolkit.release(phrase.window);
  phrase.finish();
  CHECK(phrase.sent().back() == "audition " + phrase.keys + " 62");
  CHECK(phrase.console.entries().back().reply == "sounded key 62 on Keys\n");
  CHECK(phrase.session.run("view") == view);
  // Undo still takes back the last note added, not the audition.
  CHECK(phrase.run("undo") ==
        "undid note add " + phrase.keys + ' ' + phrase.clipId + " 2:4 1 65\n");
}

TEST_CASE("the snap is chosen in the bar; with it off, notes go where the pointer is") {
  Phrase phrase;
  const auto sentBefore = phrase.sent().size();
  const auto field = phrase.window.pianoRoll().snapField();
  phrase.toolkit.click(phrase.window, centre(field), middle(field));
  phrase.toolkit.clickItem(phrase.window, "##Combo_00", "Off");
  CHECK(phrase.window.pianoRoll().snap().kind == daw_gui::Grid::Kind::Off);
  // The snap is the window's: nothing was sent to choose it.
  CHECK(phrase.sent().size() == sentBefore);
  // The pointer at a whole pixel near beat 10.37, as the toolkit reads it: the
  // note starts at the beat under it, to a thousandth, off the old grid.
  const float x = std::round(phrase.x(10.37));
  const auto& timeline = phrase.window.pianoRoll().roll().timeline;
  const double beat = daw_gui::Grid::off(daw_gui::Bars()).nearest(timeline.beat(x));
  CHECK(std::abs(beat - 10.37) < 0.01);
  CHECK(std::fmod(beat, 0.25) != 0);
  phrase.click(x, phrase.y(60));
  CHECK(phrase.sent().back() ==
        phrase.line("add", daw_gui::positionText(beat, daw_gui::Bars()) + " 0.125 60"));
  CHECK_FALSE(phrase.console.entries().back().failed);
}

TEST_CASE("a clip's other messages are counted, and a note is edited while playing") {
  Roll roll;
  // A part with a pedal down and up: two messages that are not notes.
  const std::vector<miditest::Event> events{miditest::noteOn(0, 60, 100),
                                            {0, {0xb0, 64, 127}},
                                            miditest::noteOff(480, 60),
                                            {960, {0xb0, 64, 0}}};
  const auto pedal =
      quoted(roll.folder.write("pedal.mid", miditest::midiFile(events, 1920)));
  roll.run("clip import " + roll.trackId(1) + ' ' + pedal + " 2");
  roll.open(1, "pedal");
  // Both are the pedal's, drawn in the controller lane, so none is hidden.
  const std::string shown = roll.toolkit.frame(roll.window);
  CHECK(contains(shown, "2 other messages"));
  CHECK_FALSE(contains(shown, "not editable here"));

  roll.run("play");
  REQUIRE(roll.console.view().transport.playing);
  for (int block = 0; block < 4; ++block) REQUIRE(roll.session.step());
  roll.drag(
      {{roll.x(4.2), roll.y(60)}, {roll.x(4.6), roll.y(61)}, {roll.x(5.2), roll.y(62)}});
  const auto& entry = roll.console.entries().back();
  CHECK_MESSAGE(!entry.failed, entry.reply);
  CHECK(roll.console.view().transport.playing);
  const auto& clip = roll.clip(1, "pedal");
  REQUIRE(clip.notes.size() == 1);
  CHECK(clip.notes[0].start == 1);
  CHECK(clip.notes[0].key == 62);
  CHECK(clip.others == 2);
  roll.run("stop");
}

namespace {

// A clip of two bars from bar 2 on Keys holding one note, and the piano roll
// open on it: its content begins at beat 4. The controller lane under the grid
// starts folded to its bar.
struct Pedal : Roll {
  std::string keys = trackId(1);
  std::string clipId;

  Pedal() {
    run("clip new " + keys + " 2 2 pedal");
    clipId = modular::daw::idText(clip(1, "pedal").id);
    run("note add " + keys + ' ' + clipId + " 2:1 1 60");
    open(1, "pedal");
  }
  const daw_gui::ControllerLaneView& lane() const {
    return window.pianoRoll().controllerLane();
  }
  // Opens the lane by its arrow.
  void unfold() {
    const auto& fold = lane().fold();
    toolkit.click(window, centre(fold), middle(fold));
    finish();
    REQUIRE_FALSE(lane().state().folded);
  }
  // Chooses the controller's entry from the lane's list.
  void choose(const char* entry) {
    const auto& chooser = lane().chooser();
    toolkit.click(window, centre(chooser), middle(chooser));
    toolkit.clickItem(window, "##Combo_00", entry);
    finish();
  }
  float stripMiddle() const { return middle(lane().state().frame.strip); }
  // The whole pixel at or above a value on the strip, as the pointer reads it,
  // and the value the lane reads there.
  float valueY(double value) const { return std::floor(lane().state().y(value)); }
  int valueAt(float y) const { return lane().state().value(y); }
  std::string line(const std::string& command, const std::string& controller,
                   const std::string& rest) const {
    return "controller " + command + ' ' + keys + ' ' + clipId + ' ' + controller + ' ' +
           rest;
  }
  // The controller's messages in the clip's view data: content beat and value.
  std::vector<std::pair<double, int>> messages(const std::string& controller) const {
    std::vector<std::pair<double, int>> found;
    for (const auto& each : clip(1, "pedal").controllers)
      if (each.controller == controller) found.push_back({each.beat, each.value});
    return found;
  }
  // The last line sent, which must have run.
  std::string last() const {
    const auto& entry = console.entries().back();
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    return entry.line;
  }
  void undo() {
    toolkit.key(window, ImGuiKey_Z, true);
    finish();
    CHECK(console.entries().back().line == "undo");
  }
};

using Messages = std::vector<std::pair<double, int>>;

} // namespace

TEST_CASE("the controller lane starts folded under the piano roll and opens by its "
          "arrow, sending nothing") {
  Pedal pedal;
  const auto sent = pedal.sent().size();
  const float gridFoot = [&] {
    const auto& grid = pedal.window.pianoRoll().roll().frame.grid;
    return grid.y + grid.height;
  }();
  CHECK(pedal.lane().state().folded);
  CHECK(pedal.lane().state().controller == "cc64");
  const std::string shown = pedal.toolkit.frame(pedal.window);
  CHECK(contains(shown, "Controller"));
  CHECK(contains(shown, "cc64 sustain"));
  CHECK(contains(shown, "no messages"));

  // Open, it takes room from the grid.
  pedal.unfold();
  const auto& grid = pedal.window.pianoRoll().roll().frame.grid;
  CHECK(grid.y + grid.height < gridFoot);
  CHECK(pedal.lane().state().frame.strip.height > 50);
  // Folded again, the grid has its height back.
  const auto& fold = pedal.lane().fold();
  pedal.toolkit.click(pedal.window, centre(fold), middle(fold));
  pedal.finish();
  CHECK(pedal.lane().state().folded);
  CHECK(grid.y + grid.height == gridFoot);
  CHECK(pedal.sent().size() == sent);
}

TEST_CASE("a pedal press is drawn, moved, stretched and removed in the lane, each one "
          "line that Ctrl+Z takes back") {
  Pedal pedal;
  pedal.unfold();
  const float at = pedal.stripMiddle();

  // Drawn from beat 5 to beat 7: nothing is sent until the release, then one
  // controller add of its press and its release.
  const auto sent = pedal.sent().size();
  pedal.toolkit.press(pedal.window, pedal.x(5.1), at);
  pedal.toolkit.move(pedal.window, pedal.x(6), at);
  pedal.toolkit.move(pedal.window, pedal.x(6.9), at);
  CHECK(pedal.sent().size() == sent);
  CHECK(pedal.lane().drag().kind() == daw_gui::ControllerDrag::Kind::Draw);
  pedal.toolkit.release(pedal.window);
  pedal.finish();
  CHECK(pedal.last() == pedal.line("add", "cc64", "2:2 127 2:4 0"));
  CHECK(pedal.messages("cc64") == Messages{{1, 127}, {3, 0}});
  CHECK(contains(pedal.toolkit.frame(pedal.window), "2 messages"));
  // Taken back and brought back as one step.
  pedal.undo();
  CHECK(pedal.messages("cc64").empty());
  pedal.toolkit.key(pedal.window, ImGuiKey_Y, true);
  pedal.finish();
  CHECK(pedal.messages("cc64") == Messages{{1, 127}, {3, 0}});

  // The block dragged a beat later: one controller move of both messages.
  pedal.drag({{pedal.x(6), at}, {pedal.x(6.5), at}, {pedal.x(7.1), at}});
  CHECK(pedal.last() == pedal.line("move", "cc64", "1-2 2:3"));
  CHECK(pedal.messages("cc64") == Messages{{2, 127}, {4, 0}});
  // Its end dragged to beat 10: the release alone.
  pedal.drag({{pedal.x(8) - 2, at}, {pedal.x(9), at}, {pedal.x(10.1), at}});
  CHECK(pedal.last() == pedal.line("move", "cc64", "2 3:3"));
  CHECK(pedal.messages("cc64") == Messages{{2, 127}, {6, 0}});
  // Escape cancels a drag: nothing is sent.
  const auto before = pedal.sent().size();
  pedal.toolkit.press(pedal.window, pedal.x(7), at);
  pedal.toolkit.move(pedal.window, pedal.x(8.5), at);
  pedal.toolkit.key(pedal.window, ImGuiKey_Escape);
  pedal.toolkit.release(pedal.window);
  pedal.finish();
  CHECK(pedal.sent().size() == before);
  // A right-click removes it: one controller remove.
  pedal.toolkit.rightClick(pedal.window, pedal.x(7), at);
  pedal.finish();
  CHECK(pedal.last() == pedal.line("remove", "cc64", "1-2"));
  CHECK(pedal.messages("cc64").empty());

  // Each undone in turn, one gesture at a time.
  pedal.undo();
  CHECK(pedal.messages("cc64") == Messages{{2, 127}, {6, 0}});
  pedal.undo();
  CHECK(pedal.messages("cc64") == Messages{{2, 127}, {4, 0}});
  pedal.undo();
  CHECK(pedal.messages("cc64") == Messages{{1, 127}, {3, 0}});
  for (const auto& entry : pedal.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("a click in the lane takes the selection from the notes, and Delete removes "
          "what the lane selected") {
  Pedal pedal;
  pedal.unfold();
  const float at = pedal.stripMiddle();
  pedal.run(pedal.line("add", "cc64", "2:2 127 2:4 0"));
  const auto& roll = pedal.window.pianoRoll();

  // The note selected, then the block clicked: the block is selected and the
  // note is not. A click sends nothing.
  pedal.click(pedal.x(4.5), pedal.y(60));
  REQUIRE(roll.selection().numbers(pedal.clip(1, "pedal")) ==
          std::vector<std::size_t>{1});
  const auto sent = pedal.sent().size();
  pedal.click(pedal.x(6), at);
  CHECK(pedal.sent().size() == sent);
  CHECK(roll.selection().empty());
  CHECK_FALSE(pedal.lane().selection().empty());
  // Delete takes the block, not the note; Ctrl+Z gives it back.
  pedal.toolkit.key(pedal.window, ImGuiKey_Delete);
  pedal.finish();
  CHECK(pedal.last() == pedal.line("remove", "cc64", "1-2"));
  CHECK(pedal.messages("cc64").empty());
  CHECK(pedal.clip(1, "pedal").notes.size() == 1);
  pedal.undo();
  CHECK(pedal.messages("cc64") == Messages{{1, 127}, {3, 0}});

  // The note clicked again: the lane's selection gives way, and Delete takes
  // the note.
  pedal.click(pedal.x(6), at);
  pedal.click(pedal.x(4.5), pedal.y(60));
  CHECK(pedal.lane().selection().empty());
  pedal.toolkit.key(pedal.window, ImGuiKey_Delete);
  pedal.finish();
  CHECK(pedal.last() == "note remove " + pedal.keys + ' ' + pedal.clipId + " 1");
  CHECK(pedal.messages("cc64").size() == 2);
}

TEST_CASE("pitch bend chosen from the list is drawn as values: added by double clicks, "
          "dragged, deleted, each undone") {
  Pedal pedal;
  const auto sent = pedal.sent().size();
  // The list opens the lane on the controller chosen, sending nothing.
  pedal.choose("pitch-bend");
  CHECK(pedal.lane().state().controller == "pitch-bend");
  CHECK_FALSE(pedal.lane().state().folded);
  CHECK(pedal.sent().size() == sent);
  CHECK(contains(pedal.toolkit.frame(pedal.window), "8191"));

  // One click adds nothing. Two values added by double clicks, at beats 5 and 7:
  // one controller add each.
  const float high = pedal.valueY(2000);
  const float low = pedal.valueY(-3000);
  pedal.click(pedal.x(5), high);
  CHECK(pedal.sent().size() == sent);
  pedal.doubleClick(pedal.x(5), high);
  CHECK(pedal.last() == pedal.line("add", "pitch-bend",
                                   "2:2 " + std::to_string(pedal.valueAt(high))));
  pedal.doubleClick(pedal.x(7), low);
  CHECK(pedal.last() == pedal.line("add", "pitch-bend",
                                   "2:4 " + std::to_string(pedal.valueAt(low))));
  CHECK(pedal.messages("pitch-bend") ==
        Messages{{1, pedal.valueAt(high)}, {3, pedal.valueAt(low)}});
  CHECK(std::abs(pedal.valueAt(high) - 2000) < 400);

  // The first dragged to beat 6 and up: one controller move, on the release.
  const float higher = pedal.valueY(6000);
  pedal.drag({{pedal.x(5), high}, {pedal.x(5.5), higher}, {pedal.x(6), higher}});
  CHECK(pedal.last() == pedal.line("move", "pitch-bend",
                                   "1 2:3 " + std::to_string(pedal.valueAt(higher))));
  CHECK(pedal.messages("pitch-bend") ==
        Messages{{2, pedal.valueAt(higher)}, {3, pedal.valueAt(low)}});

  // The second clicked, which selects it and sends nothing, then deleted.
  const auto before = pedal.sent().size();
  pedal.click(pedal.x(7), low);
  CHECK(pedal.sent().size() == before);
  pedal.toolkit.key(pedal.window, ImGuiKey_Backspace);
  pedal.finish();
  CHECK(pedal.last() == pedal.line("remove", "pitch-bend", "2"));
  CHECK(pedal.messages("pitch-bend") == Messages{{2, pedal.valueAt(higher)}});

  for (int i = 0; i < 4; ++i) pedal.undo();
  CHECK(pedal.messages("pitch-bend").empty());
  // The pedal's list shows the bends it held, by count.
  pedal.run(pedal.line("add", "pitch-bend", "2:2 100 2:3 200"));
  const auto& chooser = pedal.lane().chooser();
  pedal.toolkit.click(pedal.window, centre(chooser), middle(chooser));
  CHECK(contains(pedal.toolkit.frame(pedal.window), "pitch-bend (2)"));
  pedal.toolkit.key(pedal.window, ImGuiKey_Escape);
}

TEST_CASE("an imported clip's pedal shows in the lane, and a right drag removes it in "
          "one line") {
  Roll roll;
  // A part with a pedal down and up, and a note between.
  const std::vector<miditest::Event> events{miditest::noteOn(0, 60, 100),
                                            {0, {0xb0, 64, 127}},
                                            miditest::noteOff(480, 60),
                                            {960, {0xb0, 64, 0}}};
  const auto file =
      quoted(roll.folder.write("held.mid", miditest::midiFile(events, 1920)));
  const auto keys = roll.trackId(1);
  roll.run("clip import " + keys + ' ' + file + " 2");
  roll.open(1, "held");
  const auto clipId = modular::daw::idText(roll.clip(1, "held").id);
  // A clip that holds controllers opens the lane on them.
  const auto& lane = roll.window.pianoRoll().controllerLane();
  CHECK_FALSE(lane.state().folded);
  CHECK(lane.state().controller == "cc64");
  CHECK(contains(roll.toolkit.frame(roll.window), "2 messages"));

  // Its block lies from beat 4 to beat 6, heard.
  const auto items = daw_gui::controllerItems(roll.clip(1, "held"), "cc64");
  REQUIRE(items.size() == 1);
  CHECK(items[0].from == 4);
  CHECK(items[0].to == 6);
  CHECK(items[0].heard);

  // The right button held from before it to past it: one controller remove.
  const float at = middle(lane.state().frame.strip);
  roll.toolkit.press(roll.window, roll.x(6.5), at, ImGuiMouseButton_Right);
  roll.toolkit.move(roll.window, roll.x(3.9), at);
  CHECK(lane.erase().active());
  roll.toolkit.release(roll.window, ImGuiMouseButton_Right);
  roll.finish();
  const auto& entry = roll.console.entries().back();
  CHECK(entry.line == "controller remove " + keys + ' ' + clipId + " cc64 1-2");
  CHECK_MESSAGE(!entry.failed, entry.reply);
  CHECK(roll.clip(1, "held").controllers.empty());
  CHECK(roll.clip(1, "held").notes.size() == 1);
  roll.run("undo");

  // Folded by its arrow, it stays folded for the next clip that holds
  // controllers, until the user opens it again.
  const auto& fold = lane.fold();
  roll.toolkit.click(roll.window, centre(fold), middle(fold));
  roll.finish();
  REQUIRE(lane.state().folded);
  roll.open(1, "chorus");
  roll.open(1, "held");
  CHECK(lane.state().folded);
  roll.toolkit.click(roll.window, centre(fold), middle(fold));
  roll.finish();
  CHECK_FALSE(lane.state().folded);
}

TEST_CASE("the wheel scrolls and zooms the piano roll on both axes, sending nothing") {
  Phrase phrase;
  const auto sentBefore = phrase.sent().size();
  const auto& roll = phrase.window.pianoRoll().roll();
  const float x = phrase.x(6), y = phrase.y(62);
  const double keys = roll.keys.scroll;
  phrase.toolkit.wheel(phrase.window, x, y, -1, ImGuiKey_None);
  CHECK(roll.keys.scroll > keys);
  const double time = roll.timeline.scroll;
  phrase.toolkit.wheel(phrase.window, x, y, -1, ImGuiMod_Shift);
  CHECK(roll.timeline.scroll > time);
  const float beatWidth = roll.timeline.pixelsPerBeat;
  phrase.toolkit.wheel(phrase.window, x, y, -1, ImGuiMod_Ctrl);
  CHECK(roll.timeline.pixelsPerBeat < beatWidth);
  const float keyHeight = roll.keys.pixelsPerKey;
  phrase.toolkit.wheel(phrase.window, x, y, 1, ImGuiMod_Alt);
  CHECK(roll.keys.pixelsPerKey > keyHeight);
  phrase.finish();
  CHECK(phrase.sent().size() == sentBefore);
}

TEST_CASE("the zoom buttons zoom the piano roll, Fit shows the clip, nothing is sent") {
  Phrase phrase;
  const auto sentBefore = phrase.sent().size();
  const auto& roll = phrase.window.pianoRoll().roll();
  const float beatWidth = roll.timeline.pixelsPerBeat;
  const float keyHeight = roll.keys.pixelsPerKey;
  auto& toolkit = phrase.toolkit;
  // The bar's buttons are items of the Piano roll tab.
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  const ImGuiID tab = ImHashStr("Piano roll", 0, bottom->GetID("##panes"));
  const auto click = [&](const char* label) {
    const ImVec2 at =
        toolkit.find(phrase.window, "##bottom", ImHashStr(label, 0, tab), label);
    toolkit.click(phrase.window, at.x, at.y);
  };
  click("+##time");
  CHECK(roll.timeline.pixelsPerBeat ==
        doctest::Approx(beatWidth * daw_gui::kZoomButtonFactor));
  click("+##keys");
  CHECK(roll.keys.pixelsPerKey ==
        doctest::Approx(keyHeight * daw_gui::kZoomButtonFactor));
  click("-##keys");
  click("-##keys");
  CHECK(roll.keys.pixelsPerKey < keyHeight);
  // Fit: the clip's window across the grid again.
  click("Fit");
  CHECK(roll.timeline.pixelsPerBeat == doctest::Approx(beatWidth));
  // Each octave's C is named on the keyboard, at the smallest keys too.
  for (int i = 0; i < 10; ++i) click("-##keys");
  CHECK(roll.keys.pixelsPerKey == daw_gui::kFewestPixelsPerKey);
  const std::string drawn = toolkit.frame(phrase.window);
  const auto labels = daw_gui::octaveLabels(roll, ImGui::GetFontSize());
  CHECK(labels.size() >= 2);
  for (const auto& label : labels) CHECK(contains(drawn, label.text));
  phrase.finish();
  CHECK(phrase.sent().size() == sentBefore);
}

TEST_CASE("the bottom pane is dragged taller and shorter, folded and opened, sending "
          "nothing") {
  Toolkit toolkit;
  modular::daw::Session session(quietSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  const auto& layout = window.layout();
  const float start = layout.bottom.y;
  const float arrangement = window.arrangement().frame.lanes.height;

  // Dragged up 120 pixels: the pane is taller, the arrangement shorter.
  const float grip = middle(layout.splitter);
  toolkit.press(window, 300, grip);
  toolkit.move(window, 300, grip - 60);
  toolkit.move(window, 300, grip - 120);
  toolkit.release(window);
  CHECK(layout.bottom.y == doctest::Approx(start - 120));
  CHECK(window.arrangement().frame.lanes.height == doctest::Approx(arrangement - 120));
  // And down again, past where it began.
  const float raised = middle(layout.splitter);
  toolkit.press(window, 300, raised);
  toolkit.move(window, 300, raised + 100);
  toolkit.move(window, 300, raised + 200);
  toolkit.release(window);
  CHECK(layout.bottom.y == doctest::Approx(start + 80));

  // Folded, it is its row of tabs and the console's prompt is gone; opened, it
  // has its height back.
  CHECK(contains(toolkit.frame(window), "daw>"));
  toolkit.clickItem(window, "##bottom", "##fold");
  CHECK(window.bottomPane().folded);
  CHECK(layout.bottom.height < 3 * ImGui::GetFrameHeight());
  CHECK_FALSE(contains(toolkit.frame(window), "daw>"));
  CHECK(window.arrangement().frame.lanes.height > arrangement);
  toolkit.clickItem(window, "##bottom", "##fold");
  CHECK_FALSE(window.bottomPane().folded);
  CHECK(layout.bottom.y == doctest::Approx(start + 80));
  CHECK(contains(toolkit.frame(window), "daw>"));

  // The splitter of a folded pane, dragged, opens it where it is let go.
  toolkit.clickItem(window, "##bottom", "##fold");
  REQUIRE(window.bottomPane().folded);
  const float top = layout.splitter.y;
  const float folded = middle(layout.splitter);
  toolkit.press(window, 300, folded);
  toolkit.move(window, 300, folded - 100);
  toolkit.move(window, 300, folded - 200);
  toolkit.release(window);
  CHECK_FALSE(window.bottomPane().folded);
  CHECK(layout.bottom.y == doctest::Approx(top - 200));

  // A tab clicked opens a folded pane.
  toolkit.clickItem(window, "##bottom", "##fold");
  REQUIRE(window.bottomPane().folded);
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  const ImGuiID tab = ImHashStr("Mixer", 0, bottom->GetID("##panes"));
  const ImVec2 at = toolkit.find(window, "##bottom", tab, "Mixer");
  toolkit.click(window, at.x, at.y);
  CHECK_FALSE(window.bottomPane().folded);
  CHECK(console.entries().empty());
}

TEST_CASE("the piano roll asks for a clip while none is selected") {
  Roll roll;
  roll.openPianoRoll();
  CHECK(contains(roll.toolkit.frame(roll.window), "Select a clip"));
  CHECK(roll.sent().empty());
}

// --- the wheel moves only what it is over -------------------------------------------

namespace {

// A turn of the wheel, down, up or sideways, with Shift, Ctrl, Alt or no key
// held. A sideways turn is a tilted wheel's, or a touchpad's swipe.
struct Turn {
  std::string name;
  ImGuiKey held;
  float turns;
  float sideways;
};

// Every turn of the wheel: down, up, sideways and back, with each key held and
// with none. Each is followed by its opposite, so that a view one turn moves
// has room to move back on the next.
const std::vector<Turn>& everyTurn() {
  static const std::vector<Turn> turns = [] {
    const std::pair<ImGuiKey, std::string> keys[] = {{ImGuiKey_None, ""},
                                                     {ImGuiMod_Shift, "Shift and "},
                                                     {ImGuiMod_Ctrl, "Ctrl and "},
                                                     {ImGuiMod_Alt, "Alt and "}};
    std::vector<Turn> all;
    for (const auto& [held, with] : keys) {
      all.push_back({with + "the wheel down", held, -1, 0});
      all.push_back({with + "the wheel up", held, 1, 0});
      all.push_back({with + "a sideways turn", held, 0, -1});
      all.push_back({with + "a sideways turn back", held, 0, 1});
    }
    return all;
  }();
  return turns;
}

bool scrolled(const ImGuiWindow& window) {
  return window.Scroll.x != 0 || window.Scroll.y != 0;
}

// The toolkit windows the point is in, as the pointer finds them: the one it is
// over and each that holds it, out to the frame's area.
std::vector<ImGuiWindow*> windowsAt(Toolkit& toolkit, daw_gui::Window& window, float x,
                                    float y) {
  toolkit.move(window, x, y);
  std::vector<ImGuiWindow*> windows;
  for (ImGuiWindow* each = GImGui->HoveredWindow; each; each = each->ParentWindow)
    windows.push_back(each);
  return windows;
}

// Gives every turn of the wheel at the point. Each moves the view's value that
// `moved` reads for it, or, when `moves` is false, leaves it; and none scrolls a
// toolkit window the point is in.
template <class Moved>
void turnEveryWay(Toolkit& toolkit, daw_gui::Window& window, float x, float y,
                  Moved moved, bool moves = true) {
  const auto windows = windowsAt(toolkit, window, x, y);
  REQUIRE_FALSE(windows.empty());
  for (const Turn& turn : everyTurn()) {
    const double before = moved(turn);
    toolkit.wheel(window, x, y, turn.turns, turn.held, turn.sideways);
    CHECK_MESSAGE((moved(turn) != before) == moves,
                  turn.name << (moves ? " moved nothing" : " moved the view"));
    for (const ImGuiWindow* each : windows)
      CHECK_MESSAGE(!scrolled(*each), turn.name << " scrolled " << std::string(each->Name)
                                                << " to " << each->Scroll.x << ", "
                                                << each->Scroll.y);
  }
}

// The toolkit window of the bottom pane that the point is over, whose name has
// `name` in it.
ImGuiWindow* paneChildAt(Toolkit& toolkit, daw_gui::Window& window, float x, float y,
                         const char* name) {
  const auto windows = windowsAt(toolkit, window, x, y);
  REQUIRE(windows.size() == 2);
  REQUIRE(std::string(windows.back()->Name) == "##bottom");
  REQUIRE(contains(windows.front()->Name, name));
  return windows.front();
}

// Clicks the bottom pane's tab with that name.
void clickTab(Toolkit& toolkit, daw_gui::Window& window, const char* name) {
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  const ImGuiID tab = ImHashStr(name, 0, bottom->GetID("##panes"));
  const ImVec2 at = toolkit.find(window, "##bottom", tab, name);
  toolkit.click(window, at.x, at.y);
}

// What of the toolkit window `area` is out of sight, for the wheel to scroll
// to: empty when it holds no more than it shows, else how much more it holds.
std::string unseen(const char* area) {
  const ImGuiWindow* found = ImGui::FindWindowByName(area);
  REQUIRE_MESSAGE(found, area);
  if (found->ScrollMax.x == 0 && found->ScrollMax.y == 0) return {};
  return std::to_string(found->ScrollMax.x) + " across and " +
         std::to_string(found->ScrollMax.y) + " down";
}

// Adds tracks named Extra1 and on, playing the song's soundfont.
void addTracks(Console& console, const Folder& folder, int count) {
  Lines lines;
  for (int i = 1; i <= count; ++i)
    lines.push_back("track add Extra" + std::to_string(i) + ' ' +
                    quoted(folder.file("tone.sf2")));
  console.send(lines);
  console.finish();
}

} // namespace

TEST_CASE("every turn of the wheel over the piano roll moves the roll and no pane, even "
          "one it outgrows") {
  Phrase phrase;
  auto& toolkit = phrase.toolkit;
  const auto sentBefore = phrase.sent().size();
  const auto& roll = phrase.window.pianoRoll().roll();
  // What a turn moves: time sideways or with Shift, the zoom of time with Ctrl
  // and of the keys with Alt, else the keys.
  const auto moved = [&roll](const Turn& turn) -> double {
    if (turn.sideways != 0 || turn.held == ImGuiMod_Shift) return roll.timeline.scroll;
    if (turn.held == ImGuiMod_Ctrl) return roll.timeline.pixelsPerBeat;
    if (turn.held == ImGuiMod_Alt) return roll.keys.pixelsPerKey;
    return roll.keys.scroll;
  };
  const auto overGrid = [&] {
    turnEveryWay(toolkit, phrase.window, phrase.x(6), phrase.y(62), moved);
  };
  const auto overKeyboard = [&] {
    const auto& keyboard = roll.frame.keyboard;
    turnEveryWay(toolkit, phrase.window, centre(keyboard), middle(keyboard), moved);
  };
  overGrid();
  overKeyboard();

  // A pane whose content is wider and taller than it could scroll, as a narrow
  // window's can: the roll still keeps every turn.
  toolkit.outgrow("##bottom");
  toolkit.frame(phrase.window);
  toolkit.frame(phrase.window);
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);
  REQUIRE(bottom->ScrollMax.x > 0);
  REQUIRE(bottom->ScrollMax.y > 0);
  overGrid();
  overKeyboard();
  // The ruler keeps the wheel too, though it does nothing with it.
  const auto& ruler = roll.frame.ruler;
  turnEveryWay(toolkit, phrase.window, centre(ruler), middle(ruler), moved, false);
  // And so does the grid while a drag is held on it, let go with Escape.
  toolkit.press(phrase.window, phrase.x(6), phrase.y(62));
  REQUIRE(phrase.window.pianoRoll().dragging());
  overGrid();
  toolkit.key(phrase.window, ImGuiKey_Escape);
  toolkit.release(phrase.window);
  // The outgrown pane does scroll where nothing keeps the wheel: beside the
  // roll's bar.
  toolkit.wheel(phrase.window, bottom->InnerRect.Max.x - 20,
                middle(phrase.window.pianoRoll().snapField()), -1, ImGuiKey_None);
  CHECK(bottom->Scroll.y > 0);

  phrase.finish();
  CHECK(phrase.sent().size() == sentBefore);
}

TEST_CASE("every turn of the wheel over the arrangement moves the arrangement alone") {
  Song song;
  // Rows enough to scroll.
  addTracks(song.console, song.folder, 10);
  song.toolkit.settle(song.window);
  const auto& arrangement = song.window.arrangement();
  // What a turn moves: time sideways or with Shift, its zoom with Ctrl, else the
  // rows, with Alt too.
  const auto moved = [&arrangement](const Turn& turn) -> double {
    if (turn.sideways != 0 || turn.held == ImGuiMod_Shift)
      return arrangement.timeline.scroll;
    if (turn.held == ImGuiMod_Ctrl) return arrangement.timeline.pixelsPerBeat;
    return arrangement.rowScroll;
  };
  const auto& lanes = arrangement.frame.lanes;
  // Even when its area holds more than it shows.
  for (const bool outgrown : {false, true}) {
    CAPTURE(outgrown);
    if (outgrown) {
      song.toolkit.outgrow("##arrangement");
      song.toolkit.frame(song.window);
      song.toolkit.frame(song.window);
      REQUIRE(unseen("##arrangement") != "");
    }
    turnEveryWay(song.toolkit, song.window, centre(lanes), middle(lanes), moved);
  }
  CHECK(song.sent().size() == 10);
}

TEST_CASE("the bottom pane holds no more than it shows, on every tab and folded") {
  Phrase phrase;
  auto& toolkit = phrase.toolkit;
  CHECK(unseen("##bottom") == "");
  clickTab(toolkit, phrase.window, "Device");
  REQUIRE_FALSE(phrase.window.chain().areas().links.empty());
  CHECK(unseen("##bottom") == "");
  clickTab(toolkit, phrase.window, "Mixer");
  CHECK(unseen("##bottom") == "");
  clickTab(toolkit, phrase.window, "Console");
  CHECK(unseen("##bottom") == "");
  toolkit.clickItem(phrase.window, "##bottom", "##fold");
  REQUIRE(phrase.window.bottomPane().folded);
  CHECK(unseen("##bottom") == "");
}

TEST_CASE("the wheel still scrolls the console's log, and the mixer sideways") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  // Strips enough to pass the pane's right edge, and lines enough to fill the log.
  addTracks(mix.console, mix.folder, 20);
  toolkit.settle(mix.window);
  ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
  REQUIRE(bottom);

  // The log, scrolled to its end by its last line, goes back up a turn at a time.
  const auto& pane = mix.window.layout().bottom;
  ImGuiWindow* log =
      paneChildAt(toolkit, mix.window, pane.width / 2, middle(pane), "##log");
  REQUIRE(log->ScrollMax.y > 0);
  CHECK(log->Scroll.y == log->ScrollMax.y);
  toolkit.wheel(mix.window, pane.width / 2, middle(pane), 1, ImGuiKey_None);
  const float up = log->Scroll.y;
  CHECK(up < log->ScrollMax.y);
  toolkit.wheel(mix.window, pane.width / 2, middle(pane), 1, ImGuiKey_None);
  CHECK(log->Scroll.y < up);
  toolkit.wheel(mix.window, pane.width / 2, middle(pane), -1, ImGuiKey_None);
  CHECK(log->Scroll.y == up);
  CHECK_FALSE(scrolled(*bottom));

  // The mixer's strips scroll sideways with Shift and the wheel, and with a
  // sideways turn.
  mix.openMixer();
  const auto& name = mix.strip(1).name;
  ImGuiWindow* mixer =
      paneChildAt(toolkit, mix.window, centre(name), middle(name), "##mixer");
  REQUIRE(mixer->ScrollMax.x > 0);
  toolkit.wheel(mix.window, centre(name), middle(name), -1, ImGuiMod_Shift);
  const float across = mixer->Scroll.x;
  CHECK(across > 0);
  toolkit.swipe(mix.window, centre(name), middle(name), -1);
  CHECK(mixer->Scroll.x > across);
  toolkit.swipe(mix.window, centre(name), middle(name), 1);
  CHECK(mixer->Scroll.x == across);
  CHECK_FALSE(scrolled(*bottom));
}

// --- the claim: the window's console log replays ------------------------------------

namespace {

// Runs the real daw_cli with these arguments, its output going to `out`.
// Returns the exit status: zero or not. DAW_CLI is the program's path, set by
// the build.
int runCli(const std::string& arguments, const std::string& out) {
  auto command =
      std::string("\"") + DAW_CLI + "\" " + arguments + " > " + quoted(out) + " 2>&1";
  // cmd.exe drops the first and last quote of a line that starts with one.
  command = '"' + command + '"';
  return std::system(command.c_str());
}

std::string textOf(const std::string& file) {
  std::ifstream in(file, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(in), {}};
  std::erase(text, '\r');
  return text;
}

std::vector<std::uint8_t> bytesOf(const std::string& file) {
  std::ifstream in(file, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}

std::vector<std::uint8_t> bytesOfText(const std::string& text) {
  return {text.begin(), text.end()};
}

// The serialized view data with the stopped playhead, which must be at `at`,
// taken out.
std::string withoutPlayhead(std::string view, const std::string& at) {
  const std::string playhead = "transport stopped position " + at + ' ';
  const auto found = view.find(playhead);
  REQUIRE_MESSAGE(found != std::string::npos, playhead);
  return view.replace(found, playhead.size(), "transport stopped ");
}

// A window on a new project, as daw_gui starts, whose file choosers answer
// from the test: the soundfont, the project to save and the WAV to bounce.
struct Studio {
  Folder folder;
  // Const, so that quoted() is this file's and not std::quoted's reading form.
  const std::string font = folder.write("tone.sf2", toneFont());
  const std::string riff = folder.write("riff.mid", notes(8, 48));
  const std::string project = folder.file("song.modular");
  const std::string wav = folder.file("song.wav");
  Toolkit toolkit;
  modular::daw::Session session;
  Console console{session, Console::Running::OnWorker};
  daw_gui::Window window;

  explicit Studio(modular::daw::Session::Options options = quietSession())
      : session(std::move(options)), window(console, choosers()) {
    toolkit.settle(window);
  }

  daw_gui::FileChoosers choosers() {
    daw_gui::FileChoosers made;
    made.soundFont = [this] { return std::optional<std::string>(font); };
    made.saveProject = [this] { return std::optional<std::string>(project); };
    made.bounceTo = [this] { return std::optional<std::string>(wav); };
    return made;
  }

  const modular::daw::TrackView& track(std::size_t row) const {
    return console.view().tracks.at(row);
  }
  std::string trackId(std::size_t row) const {
    return modular::daw::idText(track(row).id);
  }
  const modular::daw::ClipView& clip(std::size_t row, std::size_t index) const {
    return track(row).clips.at(index);
  }
  std::string clipId(std::size_t row, std::size_t index) const {
    return modular::daw::idText(clip(row, index).id);
  }
  // The last line sent, which must have run.
  std::string last() const {
    REQUIRE_FALSE(console.entries().empty());
    const auto& entry = console.entries().back();
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    return entry.line;
  }
  void finish() {
    console.finish();
    toolkit.settle(window);
  }

  float rowMiddle(std::size_t row) const {
    return middle(daw_gui::rowArea(window.arrangement(), row));
  }
  float beatX(double beat) const { return window.arrangement().timeline.x(beat); }
  float ruler() const { return middle(window.arrangement().frame.ruler); }
  daw_gui::MixerControls header(std::size_t row) const {
    return daw_gui::headerControls(window.arrangement(), row, ImGui::GetFrameHeight());
  }
  daw_gui::StripAreas strip(std::size_t index) const {
    const daw_gui::Area& pane = window.mixer().pane();
    return daw_gui::stripAt(pane.x, pane.y, pane.height, index, ImGui::GetFrameHeight());
  }
  // The piano roll's grid: where a beat and the middle of a key's row lie.
  float rollX(double beat) const { return window.pianoRoll().roll().timeline.x(beat); }
  float rollY(int key) const {
    const auto& keys = window.pianoRoll().roll().keys;
    return keys.y(key) + keys.pixelsPerKey / 2;
  }
  // Points to drag through: a beat in a track's lane, on the ruler, and a beat
  // and key on the piano roll's grid.
  ImVec2 lane(double beat, std::size_t row) const {
    return {beatX(beat), rowMiddle(row)};
  }
  ImVec2 onRuler(double beat) const { return {beatX(beat), ruler()}; }
  ImVec2 onLoopStrip(double beat) const {
    return {beatX(beat), middle(window.arrangement().frame.loopStrip)};
  }
  ImVec2 grid(double beat, int key) const { return {rollX(beat), rollY(key)}; }

  // Clicks the bottom pane's tab.
  void openTab(const char* name) {
    ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
    REQUIRE(bottom);
    const ImGuiID tab = ImHashStr(name, 0, bottom->GetID("##panes"));
    const ImVec2 at = toolkit.find(window, "##bottom", tab, name);
    toolkit.click(window, at.x, at.y);
  }
  // Presses at the first point, moves through the others and lets go at the
  // last, letting each line the drag sends run before the next move, with Ctrl
  // held when asked.
  void drag(const std::vector<ImVec2>& points, bool ctrl = false) {
    if (ctrl) ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    toolkit.press(window, points.front().x, points.front().y);
    finish();
    for (std::size_t i = 1; i < points.size(); ++i) {
      toolkit.move(window, points[i].x, points[i].y);
      finish();
    }
    toolkit.release(window);
    if (ctrl) ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    finish();
  }
  void click(float x, float y) { drag({{x, y}}); }
  void doubleClick(float x, float y) {
    toolkit.doubleClick(window, x, y);
    finish();
  }
};

} // namespace

TEST_CASE("Copy lines puts the console's lines on the clipboard, a script daw_cli "
          "replays to the same project file and bounce") {
  Studio studio;
  auto& toolkit = studio.toolkit;
  auto& window = studio.window;
  // Clicks an item of the console's tab of the bottom pane.
  const auto clickConsole = [&](const char* label) {
    ImGuiWindow* bottom = ImGui::FindWindowByName("##bottom");
    REQUIRE(bottom);
    const ImGuiID tab = ImHashStr("Console", 0, bottom->GetID("##panes"));
    const ImVec2 at = toolkit.find(window, "##bottom", ImHashStr(label, 0, tab), label);
    toolkit.click(window, at.x, at.y);
  };

  // With no line sent, the button is disabled and copies nothing.
  clickConsole("Copy lines");
  CHECK(toolkit.clipboard().empty());

  // Typed lines, one of which fails, then gestures: a track, a dropped MIDI
  // file, a save and a bounce.
  clickConsole("##prompt");
  toolkit.type(window, "tempo 0");
  studio.finish();
  REQUIRE(studio.console.entries().size() == 1);
  REQUIRE(studio.console.entries().back().failed);
  toolkit.type(window, "tempo 100");
  studio.finish();
  CHECK(studio.last() == "tempo 100");
  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  REQUIRE(studio.console.view().tracks.size() == 1);
  const auto track = studio.trackId(0);
  window.drop({studio.riff}, studio.beatX(0.3), studio.rowMiddle(0));
  studio.finish();
  CHECK(studio.last() == "clip import " + track + ' ' + quoted(studio.riff) + " 1:1");
  toolkit.key(window, ImGuiKey_S, true);
  studio.finish();
  CHECK(studio.last() == "save " + quoted(studio.project));
  toolkit.clickItem(window, "##transport", "File");
  toolkit.clickMenuItem(window, "##transport", "##file", "Bounce...");
  studio.finish();
  CHECK(studio.last() == "bounce " + quoted(studio.wav));

  clickConsole("Copy lines");
  const std::string script = toolkit.clipboard();
  CHECK(script == studio.console.script());
  CHECK(startsWith(script, "tempo 100\ntrack add "));
  CHECK_FALSE(contains(script, "tempo 0"));
  CHECK_FALSE(contains(script, "error:"));
  CHECK(script.back() == '\n');
  const auto savedBytes = bytesOf(studio.project);
  const auto bouncedBytes = bytesOf(studio.wav);
  REQUIRE(savedBytes.size() > 100);
  REQUIRE(bouncedBytes.size() > 44 + 4 * 48000);

  // Pasted into a file and replayed on a new project: no command fails, and
  // the saved project and the bounce are the same bytes.
  std::filesystem::remove(studio.project);
  std::filesystem::remove(studio.wav);
  const auto scriptFile = studio.folder.write("copied.txt", bytesOfText(script));
  const auto out = studio.folder.file("out.txt");
  CHECK(runCli("--script " + quoted(scriptFile), out) == 0);
  CAPTURE(textOf(out));
  CHECK(bytesOf(studio.project) == savedBytes);
  CHECK(bytesOf(studio.wav) == bouncedBytes);
}

namespace {

// What a sound device was given, block after block: what a person would hear.
struct Heard {
  std::vector<float> left;
};

class HeardDevice : public modular::daw::SoundDevice {
public:
  explicit HeardDevice(std::shared_ptr<Heard> heard) : heard_(std::move(heard)) {}
  std::string write(std::span<const float> left, std::span<const float>) override {
    heard_->left.insert(heard_->left.end(), left.begin(), left.end());
    return {};
  }

private:
  std::shared_ptr<Heard> heard_;
};

// A session whose play loop the test steps by hand into a device it reads.
modular::daw::Session::Options heardSession(const std::shared_ptr<Heard>& heard) {
  modular::daw::Session::Options options;
  options.device = [heard](double,
                           std::uint32_t) -> std::unique_ptr<modular::daw::SoundDevice> {
    return std::make_unique<HeardDevice>(heard);
  };
  options.stepByHand = true;
  return options;
}

// The left channel of the bounce of the session's song as it stands.
std::vector<float> bouncedLeft(modular::daw::Session& session) {
  const auto rendering = modular::daw::renderSong(session.workspace());
  std::vector<float> samples;
  for (std::uint64_t i = 0; i < rendering.frames; ++i)
    samples.push_back(rendering.interleaved[2 * i]);
  return samples;
}

bool sameFrames(const std::vector<float>& heard, const std::vector<float>& bounced,
                std::size_t from, std::size_t to) {
  REQUIRE(to <= heard.size());
  REQUIRE(to <= bounced.size());
  return std::equal(heard.begin() + from, heard.begin() + to, bounced.begin() + from);
}

bool silentFrames(const std::vector<float>& samples, std::size_t from, std::size_t to) {
  return std::all_of(samples.begin() + from, samples.begin() + to,
                     [](float sample) { return sample == 0.0f; });
}

} // namespace

TEST_CASE("a note drawn and a fader pulled while playing are heard from the next block "
          "as the edited song's bounce, and the window sends no stop") {
  const auto heard = std::make_shared<Heard>();
  Studio studio(heardSession(heard));
  auto& window = studio.window;
  auto run = [&](const std::string& line) {
    studio.console.send(line);
    studio.finish();
    return studio.last();
  };
  // A tune of two notes in a clip of two bars: key 60 on beat 0 and key 64 on
  // beat 4, a beat each.
  run("track add Lead " + quoted(studio.font));
  const auto lead = studio.trackId(0);
  run("clip new " + lead + " 1 2 tune");
  const auto tune = studio.clipId(0, 0);
  run("note add " + lead + ' ' + tune + " 1:1 1 60");
  run("note add " + lead + ' ' + tune + " 2:1 1 64");
  studio.click(studio.beatX(6), studio.rowMiddle(0));
  REQUIRE(window.selection().clip == studio.clip(0, 0).id);
  studio.openTab("Piano roll");
  REQUIRE(window.pianoRoll().roll().frame.grid.height > 100);
  const auto before = bouncedLeft(studio.session);
  const std::size_t sentBefore = studio.console.entries().size();

  // Played from bar 1 with Space; at 120 beats per minute a beat is 24000
  // frames, and 94 blocks of 512 reach beat 2, where no note sounds.
  studio.toolkit.key(window, ImGuiKey_Space);
  studio.finish();
  REQUIRE(studio.last() == "play");
  for (int block = 0; block < 94; ++block) REQUIRE(studio.session.step());

  // Between two blocks: a note drawn at beat 3, then the track's fader pulled
  // down from its header.
  studio.drag({studio.grid(3.05, 67), studio.grid(3.45, 67)});
  CHECK(studio.last() == "note add " + lead + ' ' + tune + " 1:4 0.5 67");
  const auto volume = studio.header(0).volume;
  studio.drag({across(volume, 0.5f), across(volume, 0.4f), across(volume, 0.3f)});
  CHECK(startsWith(studio.last(), "gesture volume-"));
  CHECK(studio.track(0).volume < -6);
  CHECK(studio.console.view().transport.playing);
  const std::size_t edited = heard->left.size();
  REQUIRE(edited == 94 * 512);

  // To beat 6.3: from the block after the edit, once the fader's few
  // milliseconds of smoothing are past, what is heard is the edited song's
  // bounce from the same place, sample for sample.
  for (int block = 0; block < 200; ++block) REQUIRE(studio.session.step());
  const auto after = bouncedLeft(studio.session);
  const auto& played = heard->left;
  CHECK(sameFrames(played, before, 0, edited));
  CHECK(sameFrames(played, after, edited + 1024, played.size()));
  CHECK_FALSE(sameFrames(played, before, edited, played.size()));
  // The drawn note sounds at beat 3, where the song had silence before.
  CHECK(silentFrames(before, 72000, 84000));
  CHECK_FALSE(silentFrames(played, 72000, 84000));

  // Nothing the window sent stopped the song: Space stops it at the end.
  for (std::size_t i = sentBefore; i < studio.console.entries().size(); ++i) {
    const auto& entry = studio.console.entries()[i];
    CHECK(entry.line != "stop");
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  }
  studio.toolkit.key(window, ImGuiKey_Space);
  studio.finish();
  CHECK(studio.last() == "stop");
}

// --- a drag let go keeps its preview while its line is pending --------------------

namespace {

// The window's colours, as Window.cpp and PianoRollView.cpp draw them.
constexpr ImU32 kPlayheadColour = IM_COL32(240, 90, 80, 255);
constexpr ImU32 kClipColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedClipColour = IM_COL32(110, 160, 225, 255);
constexpr ImU32 kLoopOffColour = IM_COL32(150, 150, 150, 45);
constexpr ImU32 kLoopOnColour = IM_COL32(230, 160, 60, 120);
constexpr ImU32 kNoteColour = IM_COL32(64, 104, 160, 255);
constexpr ImU32 kSelectedNoteColour = IM_COL32(235, 160, 70, 255);
constexpr ImU32 kUnheardNoteColour = IM_COL32(64, 104, 160, 110);

// What the toolkit window `name` drew in the last frame. A child window is
// named by its parent's name, a slash and its own, and an id after it.
const ImDrawList& drawnBy(const std::string& name) {
  ImGuiWindow* found = nullptr;
  for (ImGuiWindow* window : GImGui->Windows) {
    const std::string_view own = window->Name;
    if (window->Active && (own == name || own.starts_with(name + '_'))) found = window;
  }
  REQUIRE_MESSAGE(found, name);
  return *found->DrawList;
}

// The rectangles drawn filled in exactly that colour, each as its left, top,
// right and bottom, in order. A filled rectangle lies in the draw list as its
// four corners from the top left, clockwise; one with a fractional edge is
// anti-aliased, its solid part half a pixel inside each side, and found so.
using Rects = std::vector<std::array<float, 4>>;
Rects filledIn(const ImDrawList& drawn, ImU32 colour) {
  Rects rects;
  const ImVector<ImDrawVert>& points = drawn.VtxBuffer;
  for (int i = 0; i + 3 < points.Size; ++i) {
    const ImDrawVert* corner = &points[i];
    if (corner[0].col != colour || corner[1].col != colour || corner[2].col != colour ||
        corner[3].col != colour || corner[0].pos.y != corner[1].pos.y ||
        corner[1].pos.x != corner[2].pos.x || corner[2].pos.y != corner[3].pos.y ||
        corner[3].pos.x != corner[0].pos.x)
      continue;
    rects.push_back({corner[0].pos.x, corner[0].pos.y, corner[2].pos.x, corner[2].pos.y});
    i += 3;
  }
  std::sort(rects.begin(), rects.end());
  return rects;
}

// The rectangles in any of the colours, in order; the colours apart when
// `apart`, one list after another with a mark between them.
Rects filledIn(const ImDrawList& drawn, std::initializer_list<ImU32> colours,
               bool apart = true) {
  Rects rects;
  for (const ImU32 colour : colours) {
    const Rects some = filledIn(drawn, colour);
    rects.insert(rects.end(), some.begin(), some.end());
    if (apart) rects.push_back({-1, -1, -1, -1});
  }
  if (!apart) std::sort(rects.begin(), rects.end());
  return rects;
}

std::string textOf(const Rects& rects) {
  std::string text;
  for (const auto& rect : rects) {
    text += '(';
    for (const float side : rect) text += std::to_string(side) + ' ';
    text += ") ";
  }
  return text;
}

// Whether the playhead was drawn at x: the points drawn in its colour lie
// either side of it, a line half a pixel off, so their mean is within a pixel.
bool playheadAt(const ImDrawList& drawn, float x) {
  double sum = 0;
  int count = 0;
  for (const ImDrawVert& point : drawn.VtxBuffer) {
    if (point.col != kPlayheadColour) continue;
    sum += point.pos.x;
    ++count;
  }
  return count > 0 && std::abs(sum / count - x) <= 1.0;
}

// Draws frames while the console holds a line the window sent, then lets the
// line run and draws on until the window has read the project after it, and a
// few frames more. `check` sees the text of every frame.
template <class Check>
void watch(Toolkit& toolkit, daw_gui::Window& window, Console& console, Check check) {
  for (int frame = 0; frame < 5; ++frame) check(toolkit.frame(window));
  REQUIRE(console.busy());
  console.hold(false);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (console.busy()) {
    REQUIRE(std::chrono::steady_clock::now() < deadline);
    check(toolkit.frame(window));
  }
  for (int frame = 0; frame < 3; ++frame) check(toolkit.frame(window));
}

// Lets go of the button while the console holds the line that sends, and
// watches: the first frame checked is the one that takes the release in.
template <class Check>
void letGoAndWatch(Toolkit& toolkit, daw_gui::Window& window, Console& console,
                   Check check, ImGuiMouseButton button = ImGuiMouseButton_Left) {
  ImGui::GetIO().AddMouseButtonEvent(button, false);
  watch(toolkit, window, console, check);
}

// Presses Enter while the console holds the line that sends, and watches: the
// first frame checked is the one that takes the key in.
template <class Check>
void enterAndWatch(Toolkit& toolkit, daw_gui::Window& window, Console& console,
                   Check check) {
  ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
  check(toolkit.frame(window));
  ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
  watch(toolkit, window, console, check);
}

// What a frame drew, with whether the console was still busy with the line
// after it: running it, or not yet having read the project after it.
struct Drawn {
  bool busy;
  Rects rects;
};

// A sound device that queues up to eight of the blocks it takes, as the Windows
// device does, so the beat heard is that many blocks behind the beat made, and
// drops them when asked, counting the drops.
class QueuingDevice : public SilentDevice {
public:
  explicit QueuingDevice(std::shared_ptr<int> drops) : drops_(std::move(drops)) {}
  std::string write(std::span<const float> left, std::span<const float> right) override {
    ++held_;
    return SilentDevice::write(left, right);
  }
  std::size_t queued() const override { return std::min<std::size_t>(held_, 8); }
  void drop() override {
    held_ = 0;
    ++*drops_;
  }

private:
  std::shared_ptr<int> drops_;
  std::size_t held_ = 0;
};

// A session whose play loop the test steps by hand into a device that queues,
// and that counts its drops in `drops`.
modular::daw::Session::Options queuingSession(const std::shared_ptr<int>& drops) {
  modular::daw::Session::Options options;
  options.device = [drops](double,
                           std::uint32_t) -> std::unique_ptr<modular::daw::SoundDevice> {
    return std::make_unique<QueuingDevice>(drops);
  };
  options.stepByHand = true;
  return options;
}

} // namespace

TEST_CASE("the playhead let go on the ruler stays there while its seek runs, and the "
          "counter and the piano roll follow it") {
  Roll roll;
  roll.open(0, "riff");
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  auto& console = roll.console;
  const auto& arrangement = window.arrangement();
  const float ruler = middle(arrangement.frame.ruler);
  // Everywhere the playhead shows: on the arrangement, in the piano roll and
  // on the counter.
  const auto shows = [&](const std::string& drawn, double beat) {
    CHECK(contains(drawn, daw_gui::counterText(beat, daw_gui::Bars())));
    CHECK(playheadAt(drawnBy("##arrangement"), arrangement.timeline.x(beat)));
    CHECK(playheadAt(drawnBy("##bottom/##roll"),
                     window.pianoRoll().roll().timeline.x(beat)));
  };
  shows(toolkit.frame(window), 0);

  // Stopped: pressed at beat 3.4 and dragged to 6.5, it follows the pointer,
  // and let go it stays at beat 6 while its seek waits and once it has run.
  console.hold(true);
  toolkit.press(window, arrangement.timeline.x(3.4), ruler);
  shows(toolkit.frame(window), 3);
  toolkit.move(window, arrangement.timeline.x(6.5), ruler);
  shows(toolkit.frame(window), 6);
  letGoAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    shows(drawn, 6);
  });
  CHECK(roll.sent().back() == "seek 2:3");
  CHECK(*console.view().transport.position == 6);
}

TEST_CASE("the playhead let go on the ruler while playing stays there, and the "
          "device drops what it queued before the seek") {
  const auto drops = std::make_shared<int>(0);
  Roll roll(queuingSession(drops));
  roll.open(0, "riff");
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  auto& console = roll.console;
  const auto& arrangement = window.arrangement();
  const float ruler = middle(arrangement.frame.ruler);
  const auto shows = [&](const std::string& drawn, double beat) {
    CHECK(contains(drawn, daw_gui::counterText(beat, daw_gui::Bars())));
    CHECK(playheadAt(drawnBy("##arrangement"), arrangement.timeline.x(beat)));
    CHECK(playheadAt(drawnBy("##bottom/##roll"),
                     window.pianoRoll().roll().timeline.x(beat)));
  };

  // Playing, 60 blocks in: about a beat made, eight blocks of it still queued.
  toolkit.key(window, ImGuiKey_Space);
  roll.finish();
  REQUIRE(console.view().transport.playing);
  for (int block = 0; block < 60; ++block) REQUIRE(roll.session.step());
  toolkit.frame(window);
  const double before = *console.view().transport.position;
  CHECK(before > 1);
  CHECK(before < 1.5);

  // Dragged from beat 9.2 to 11.7 and let go: the playhead stays at beat 11
  // while the seek waits, the song playing on, and once it has run.
  console.hold(true);
  toolkit.press(window, arrangement.timeline.x(9.2), ruler);
  toolkit.move(window, arrangement.timeline.x(11.7), ruler);
  shows(toolkit.frame(window), 11);
  ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
  for (int frame = 0; frame < 5; ++frame) {
    shows(toolkit.frame(window), 11);
    // Between frames, with the line waiting, the song plays a block.
    REQUIRE(roll.session.step());
  }
  REQUIRE(console.busy());
  console.hold(false);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (console.busy()) {
    REQUIRE(std::chrono::steady_clock::now() < deadline);
    shows(toolkit.frame(window), 11);
  }
  for (int frame = 0; frame < 3; ++frame) shows(toolkit.frame(window), 11);
  CHECK(roll.sent().back() == "seek 3:4");
  CHECK(*drops == 1);
  CHECK(console.view().transport.playing);
  // The device dropped the blocks it queued from before the seek and fills
  // again from the beat sought: the playhead stays there until the first block
  // after the seek is heard, then goes on from there.
  for (int block = 0; block < 8; ++block) {
    REQUIRE(roll.session.step());
    shows(toolkit.frame(window), 11);
  }
  for (int block = 0; block < 4; ++block) REQUIRE(roll.session.step());
  toolkit.frame(window);
  CHECK(*console.view().transport.position > 11);
  CHECK(*console.view().transport.position < 11.5);
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("a loop handle let go keeps the range there while its line runs, stopped or "
          "playing") {
  Toolkit toolkit;
  modular::daw::Session session(steppedSession());
  Console console(session, Console::Running::OnWorker);
  daw_gui::Window window(console);
  toolkit.settle(window);
  const auto& arrangement = window.arrangement();
  const auto& timeline = arrangement.timeline;
  const float strip = middle(arrangement.frame.loopStrip);
  // The loop's band, where the view data or a handle let go puts it, in the
  // colour of the loop's switch: each side within the half pixel the toolkit's
  // anti-aliasing takes off a rectangle with fractional edges (filledIn()). A
  // beat is 24 pixels.
  const auto band = [&](double start, double end, bool on) {
    const Rects drawn =
        filledIn(drawnBy("##arrangement"), on ? kLoopOnColour : kLoopOffColour);
    REQUIRE_MESSAGE(drawn.size() == 1, textOf(drawn));
    const auto& strip = arrangement.frame.loopStrip;
    const std::array<float, 4> expected{timeline.x(start), strip.y, timeline.x(end),
                                        strip.y + strip.height};
    for (std::size_t side = 0; side < 4; ++side)
      CHECK_MESSAGE(std::abs(drawn[0][side] - expected[side]) <= 0.5f,
                    textOf(drawn) << "side " << side << " expected " << expected[side]);
  };
  toolkit.frame(window);
  band(0, 16, false);

  // The end, from bar 5 dragged to beat 11.6 and let go: the band ends at beat
  // 12 while the range waits, and once it is set.
  console.hold(true);
  toolkit.press(window, timeline.x(16), strip);
  toolkit.move(window, timeline.x(13.2), strip);
  toolkit.move(window, timeline.x(11.6), strip);
  letGoAndWatch(toolkit, window, console,
                [&](const std::string&) { band(0, 12, false); });
  CHECK(linesOf(console) == Lines{"loop 1:1 4:1"});

  // Playing, with the loop on: the start, from bar 1 to beat 4.3.
  toolkit.clickItem(window, "##transport", "Loop");
  console.finish();
  toolkit.key(window, ImGuiKey_Space);
  console.finish();
  REQUIRE(console.view().transport.playing);
  for (int block = 0; block < 30; ++block) REQUIRE(session.step());
  toolkit.frame(window);
  band(0, 12, true);
  console.hold(true);
  toolkit.press(window, timeline.x(0) + 2, strip);
  toolkit.move(window, timeline.x(2.2), strip);
  toolkit.move(window, timeline.x(4.3), strip);
  letGoAndWatch(toolkit, window, console, [&](const std::string&) { band(4, 12, true); });
  CHECK(console.view().transport.playing);
  CHECK(linesOf(console) == Lines{"loop 1:1 4:1", "loop on", "play", "loop 2:1 4:1"});
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("a clip moved, trimmed or copied stays where it was let go while its line "
          "runs") {
  Song song;
  auto& toolkit = song.toolkit;
  auto& window = song.window;
  auto& console = song.console;
  const auto bass = song.track(0).id;
  const auto keys = song.track(1).id;
  const float y = song.rowMiddle(0);
  // The clips as drawn, plain and selected.
  const auto clips = [] {
    return filledIn(drawnBy("##arrangement"), {kClipColour, kSelectedClipColour});
  };
  toolkit.frame(window);
  const Rects before = clips();
  std::vector<Drawn> seen;
  const auto record = [&](const std::string&) {
    seen.push_back({console.busy(), clips()});
  };
  // Every frame from the release on drew the clips as the last one, drawn from
  // the view data after the line, does; and the line moved something.
  const auto steady = [&] {
    REQUIRE_FALSE(seen.empty());
    const Rects& last = seen.back().rects;
    CHECK_FALSE(seen.back().busy);
    for (const Drawn& frame : seen)
      CHECK_MESSAGE(frame.rects == last,
                    "drawn: " << textOf(frame.rects) << "\nlast:  " << textOf(last));
    CHECK(last != before);
    for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
  };
  console.hold(true);

  SUBCASE("moved") {
    // Bass's second clip, from beat 32 to 36.
    const auto clip = song.track(0).clips.at(1);
    toolkit.press(window, song.beatX(33), y);
    toolkit.move(window, song.beatX(35.5), y);
    toolkit.move(window, song.beatX(37.4), y);
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(song.sent() ==
          Lines{"clip move " + idOf(bass) + ' ' + idOf(clip.id) + " 10:1"});
  }
  SUBCASE("trimmed") {
    // Bass's second clip's end, from beat 48 to 44.
    const auto clip = song.track(0).clips.at(1);
    toolkit.press(window, song.beatX(48) - 2, y);
    toolkit.move(window, song.beatX(45.2) - 2, y);
    toolkit.move(window, song.beatX(44.3) - 2, y);
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(song.sent() ==
          Lines{"clip trim " + idOf(bass) + ' ' + idOf(clip.id) + " end 12:1"});
  }
  SUBCASE("copied") {
    // Bass's first clip, copied to Keys at beat 32.
    const auto clip = song.track(0).clips.at(0);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    toolkit.press(window, song.beatX(4), y);
    toolkit.move(window, song.beatX(20), song.rowMiddle(1));
    toolkit.move(window, song.beatX(36.3), song.rowMiddle(1));
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
    toolkit.frame(window);
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(song.sent() == Lines{"clip copy " + idOf(bass) + ' ' + idOf(clip.id) + " 9:1 " +
                               idOf(keys)});
  }
  SUBCASE("a header dragged keeps its landing line until the rows change") {
    toolkit.press(window, song.header(), song.rowMiddle(0));
    toolkit.move(window, song.header(), song.rowMiddle(1));
    toolkit.move(window, song.header(), song.rowMiddle(1) + 3);
    letGoAndWatch(toolkit, window, console, [&](const std::string&) {
      // The rows change only once the line has been read back.
      CHECK(window.drag().pending() == console.busy());
      CHECK(song.track(0).id == (console.busy() ? bass : keys));
    });
    CHECK(song.sent() == Lines{"track move " + idOf(bass) + " 2"});
  }
}

TEST_CASE("a note drawn, moved, resized or erased stays as it was let go while its "
          "line runs, and a move the session refuses goes back, stopped or playing") {
  Phrase phrase;
  auto& toolkit = phrase.toolkit;
  auto& window = phrase.window;
  auto& console = phrase.console;
  // The notes as drawn: plain, selected and outside the clip's window.
  const auto notes = [] {
    return filledIn(drawnBy("##bottom/##roll"),
                    {kNoteColour, kSelectedNoteColour, kUnheardNoteColour});
  };
  toolkit.frame(window);
  const Rects before = notes();
  std::vector<Drawn> seen;
  const auto record = [&](const std::string&) {
    seen.push_back({console.busy(), notes()});
  };
  const auto steady = [&] {
    REQUIRE_FALSE(seen.empty());
    const Rects& last = seen.back().rects;
    CHECK_FALSE(seen.back().busy);
    for (const Drawn& frame : seen)
      CHECK_MESSAGE(frame.rects == last,
                    "drawn: " << textOf(frame.rects) << "\nlast:  " << textOf(last));
    CHECK(last != before);
    for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
  };
  // Note 2 a beat later and a key up.
  const auto moveNote = [&] {
    toolkit.press(window, phrase.x(5.3), phrase.y(62));
    toolkit.move(window, phrase.x(5.8), phrase.y(63));
    toolkit.move(window, phrase.x(6.3), phrase.y(63));
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(phrase.sent().back() == phrase.line("move", "2 2:3 63"));
  };
  // Note 2 a beat later and two keys up overlaps note 3, key 64 at beat 6, and
  // is refused. The notes' places alone are compared: what is selected after a
  // refusal is not this ticket's.
  const auto refusedMove = [&] {
    const auto places = [] {
      return filledIn(drawnBy("##bottom/##roll"),
                      {kNoteColour, kSelectedNoteColour, kUnheardNoteColour}, false);
    };
    const Rects placed = places();
    toolkit.press(window, phrase.x(5.3), phrase.y(62));
    toolkit.move(window, phrase.x(5.8), phrase.y(63));
    toolkit.move(window, phrase.x(6.3), phrase.y(64));
    letGoAndWatch(toolkit, window, console, [&](const std::string&) {
      seen.push_back({console.busy(), places()});
    });
    REQUIRE(seen.front().busy);
    const Rects& moved = seen.front().rects;
    CHECK(moved != placed);
    for (const Drawn& frame : seen)
      CHECK_MESSAGE(frame.rects == (frame.busy ? moved : placed), textOf(frame.rects));
    CHECK_FALSE(seen.back().busy);
    REQUIRE(phrase.console.entries().back().line == phrase.line("move", "2 2:3 64"));
    CHECK(phrase.console.entries().back().failed);
    CHECK(phrase.notes() == phrase.before);
  };
  // Playing, 20 blocks in, the console then holding lines again.
  const auto play = [&] {
    console.hold(false);
    REQUIRE(phrase.run("play").rfind("playing from", 0) == 0);
    for (int block = 0; block < 20; ++block) REQUIRE(phrase.session.step());
    toolkit.frame(window);
    REQUIRE(console.view().transport.playing);
    console.hold(true);
  };
  const auto sentBefore = phrase.sent().size();
  console.hold(true);

  SUBCASE("drawn") {
    toolkit.press(window, phrase.x(6.6), phrase.y(67));
    toolkit.move(window, phrase.x(7.2), phrase.y(67));
    toolkit.move(window, phrase.x(7.45), phrase.y(67));
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(phrase.sent().back() == phrase.line("add", "2:3.5 1 67"));
  }
  SUBCASE("moved") { moveNote(); }
  SUBCASE("moved while playing") {
    play();
    moveNote();
    CHECK(console.view().transport.playing);
  }
  SUBCASE("resized") {
    toolkit.press(window, phrase.x(8) - 2, phrase.y(65));
    toolkit.move(window, phrase.x(8.2), phrase.y(65));
    toolkit.move(window, phrase.x(8.55), phrase.y(66));
    letGoAndWatch(toolkit, window, console, record);
    steady();
    CHECK(phrase.sent().back() == phrase.line("resize", "4 1.5"));
  }
  SUBCASE("erased with the right button") {
    // Down across note 1, along under the notes, then up across note 3.
    toolkit.press(window, phrase.x(4.1), phrase.y(66), ImGuiMouseButton_Right);
    toolkit.move(window, phrase.x(4.1), phrase.y(58));
    toolkit.move(window, phrase.x(6.2), phrase.y(58));
    toolkit.move(window, phrase.x(6.2), phrase.y(66));
    letGoAndWatch(toolkit, window, console, record, ImGuiMouseButton_Right);
    steady();
    CHECK(phrase.sent().back() == phrase.line("remove", "1,3"));
  }
  SUBCASE("a move onto another note of its key is refused, and the note goes back") {
    refusedMove();
  }
  SUBCASE("the same refusal while playing") {
    play();
    refusedMove();
    CHECK(console.view().transport.playing);
  }
  CHECK(phrase.sent().size() >= sentBefore + 1);
}

TEST_CASE("a fader let go shows the value sent while its line runs") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  auto& console = mix.console;
  const auto box = mix.header(0).volume;
  const auto shows = [&](const std::string& drawn, double decibels) {
    CHECK_MESSAGE(contains(drawn, daw_gui::volumeText(decibels)),
                  daw_gui::volumeText(decibels));
  };

  // Dragged once, a line that waits; let go, the fader stays where the pointer
  // left it while it waits and once it has run.
  console.hold(true);
  const ImVec2 low = across(box, 0.3f);
  toolkit.press(window, low.x + 10, low.y);
  toolkit.move(window, low.x, low.y);
  const double first = window.mixer().drag().value();
  REQUIRE(first < -6);
  letGoAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    shows(drawn, first);
  });
  CHECK(daw_gui::volumeText(mix.track(0).volume) == daw_gui::volumeText(first));

  // Dragged, a line that waits, and dragged on while it does: let go, the last
  // value is sent once the first has run, and the fader stays at it while it
  // waits and once it has run.
  console.hold(true);
  const ImVec2 half = across(box, 0.5f);
  const ImVec2 high = across(box, 0.8f);
  toolkit.press(window, low.x, low.y);
  toolkit.move(window, half.x, half.y);
  toolkit.move(window, high.x, high.y);
  const double last = window.mixer().drag().value();
  REQUIRE(last > first);
  ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, false);
  shows(toolkit.frame(window), last);
  console.hold(false);
  console.finish();
  console.hold(true);
  watch(toolkit, window, console, [&](const std::string& drawn) { shows(drawn, last); });
  CHECK(daw_gui::volumeText(mix.track(0).volume) == daw_gui::volumeText(last));
  const Lines sent = mix.sent();
  REQUIRE(sent.size() == 3);
  CHECK(sent.back() ==
        daw_gui::gestureLine("volume-" + mix.number(0) + "-2",
                             daw_gui::volumeLine(mix.track(0).id, last)));
  for (const auto& entry : console.entries()) CHECK_MESSAGE(!entry.failed, entry.reply);
}

TEST_CASE("the Loop box, a tempo, a velocity and a name show what was sent while its "
          "line runs, stopped or playing") {
  Phrase phrase;
  auto& toolkit = phrase.toolkit;
  auto& window = phrase.window;
  auto& console = phrase.console;
  SUBCASE("stopped") {}
  SUBCASE("playing") {
    REQUIRE(phrase.run("play").rfind("playing from", 0) == 0);
    for (int block = 0; block < 20; ++block) REQUIRE(phrase.session.step());
    toolkit.frame(window);
  }
  const bool playing = console.view().transport.playing;
  const auto sent = [&](const std::string& line) {
    REQUIRE_FALSE(console.entries().empty());
    CHECK(console.entries().back().line == line);
    CHECK_MESSAGE(!console.entries().back().failed, console.entries().back().reply);
  };

  // Loop, switched on: the box is ticked and the band amber from the click,
  // while its line waits and after.
  console.hold(true);
  const ImVec2 loop = toolkit.find(window, "##transport", "Loop");
  toolkit.press(window, loop.x, loop.y);
  letGoAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    CHECK(contains(drawn, "[x] Loop"));
    CHECK(filledIn(drawnBy("##arrangement"), kLoopOnColour).size() == 1);
  });
  sent("loop on");

  // A tempo typed and ended with Enter: the field reads it from the key on.
  console.hold(true);
  const ImVec2 tempo = toolkit.find(window, "##transport", "##tempo");
  toolkit.click(window, tempo.x, tempo.y);
  toolkit.key(window, ImGuiKey_A, true);
  toolkit.characters(window, "93");
  enterAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    CHECK(contains(drawn, "{ 93 }"));
  });
  sent("tempo 93");

  // A velocity typed for note 2, selected: the field reads it from the key on.
  phrase.click(phrase.x(5.1), phrase.y(62));
  console.hold(true);
  const auto field = window.pianoRoll().velocityField();
  toolkit.click(window, centre(field), middle(field));
  toolkit.key(window, ImGuiKey_A, true);
  toolkit.characters(window, "64");
  enterAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    CHECK(contains(drawn, "{ 64 }"));
  });
  sent(phrase.line("velocity", "2 64"));

  // Note 2 moved: the field still reads its velocity while the move waits,
  // though the selection already names the note where it goes.
  console.hold(true);
  toolkit.press(window, phrase.x(5.3), phrase.y(62));
  toolkit.move(window, phrase.x(5.8), phrase.y(63));
  toolkit.move(window, phrase.x(6.3), phrase.y(63));
  letGoAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    CHECK(contains(drawn, "{ 64 }"));
  });
  sent(phrase.line("move", "2 2:3 63"));

  // The clip renamed in place: its new name shows from Enter on.
  console.hold(true);
  const auto& arrangement = window.arrangement();
  toolkit.doubleClick(window, arrangement.timeline.x(10),
                      middle(daw_gui::rowArea(arrangement, 1)));
  toolkit.key(window, ImGuiKey_A, true);
  toolkit.characters(window, "verse");
  enterAndWatch(toolkit, window, console, [&](const std::string& drawn) {
    CHECK(contains(drawn, "verse"));
  });
  sent("clip rename " + phrase.keys + ' ' + phrase.clipId + " \"verse\"");
  CHECK(console.view().transport.playing == playing);
}

// --- time signatures in the window --------------------------------------------------

namespace {

// Whether a line was drawn down through x in exactly that colour: its points
// lie within a pixel and a half of x and reach at least ten pixels down.
bool lineDownAt(const ImDrawList& drawn, ImU32 colour, float x) {
  float top = 1e9f, foot = -1e9f;
  for (const ImDrawVert& point : drawn.VtxBuffer) {
    if (point.col != colour || std::abs(point.pos.x - x) > 1.5f) continue;
    top = std::min(top, point.pos.y);
    foot = std::max(foot, point.pos.y);
  }
  return foot - top >= 10;
}

// Where everything on the timeline lies, in beats: each clip's window and its
// notes, the loop's range and the playhead.
std::string placesOf(const modular::daw::ViewData& view) {
  std::string text;
  for (const auto& track : view.tracks)
    for (const auto& clip : track.clips) {
      text += "clip " + std::to_string(clip.start) + ' ' + std::to_string(clip.length) +
              ' ' + std::to_string(clip.offset);
      for (const auto& note : clip.notes) text += ' ' + std::to_string(note.start);
      text += '\n';
    }
  if (view.transport.loop)
    text += "loop " + std::to_string(view.transport.loop->start) + ' ' +
            std::to_string(view.transport.loop->end) + '\n';
  if (view.transport.position)
    text += "playhead " + std::to_string(*view.transport.position) + '\n';
  return text;
}

// The view data's time signatures: beat, numerator and denominator.
std::vector<std::array<double, 3>> signaturesOf(const Console& console) {
  std::vector<std::array<double, 3>> list;
  for (const auto& each : console.view().transport.signatures)
    list.push_back({each.beat, static_cast<double>(each.numerator),
                    static_cast<double>(each.denominator)});
  return list;
}
using Signatures = std::vector<std::array<double, 3>>;

} // namespace

TEST_CASE("a signature set from the lane's menu is one line; nothing on the timeline "
          "moves, and undo takes it back") {
  Roll roll;
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  roll.run("loop 3 6");
  roll.run("seek 2:3");
  const std::string before = placesOf(roll.console.view());
  const float lane = middle(window.arrangement().frame.signatureLane);
  const auto x = [&](double beat) { return window.arrangement().timeline.x(beat); };
  CHECK(contains(toolkit.frame(window), "Signature"));

  // Anywhere in bar 9: its menu sets the bar's signature.
  toolkit.rightClick(window, x(34.5), lane);
  CHECK(contains(toolkit.frame(window), "Bar 9"));
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "3/4");
  roll.finish();
  CHECK(roll.sent().back() == "signature 9 3/4");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}});
  CHECK(placesOf(roll.console.view()) == before);
  CHECK(contains(toolkit.frame(window), "3/4"));

  // On the change, its menu changes it; the ticked signature sends nothing.
  const auto sent = roll.sent().size();
  toolkit.rightClick(window, x(32) + 4, lane);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "3/4");
  roll.finish();
  CHECK(roll.sent().size() == sent);
  toolkit.rightClick(window, x(32) + 4, lane);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "7/8");
  roll.finish();
  CHECK(roll.sent().back() == "signature 9 7/8");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 7, 8}});

  // Undo takes back one gesture at a time.
  toolkit.key(window, ImGuiKey_Z, true);
  roll.finish();
  CHECK(roll.sent().back() == "undo");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}});
  toolkit.key(window, ImGuiKey_Z, true);
  roll.finish();
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}});
  CHECK(placesOf(roll.console.view()) == before);
  for (const auto& entry : roll.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("Remove in the lane's menu removes a change; the first stays") {
  Roll roll;
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  roll.run("signature 9 3/4");
  const std::string before = placesOf(roll.console.view());
  const float lane = middle(window.arrangement().frame.signatureLane);
  const auto x = [&](double beat) { return window.arrangement().timeline.x(beat); };
  toolkit.rightClick(window, x(32) + 4, lane);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "Remove");
  roll.finish();
  CHECK(roll.sent().back() == "signature remove 9");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}});
  CHECK(placesOf(roll.console.view()) == before);
  roll.run("undo");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}});
}

TEST_CASE("a change dragged along the lane lands on a bar line and sends one move") {
  Roll roll;
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  roll.run("signature 9 3/4");
  roll.run("signature 13 6/8");
  REQUIRE(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}, {44, 6, 8}});
  const std::string before = placesOf(roll.console.view());
  const float lane = middle(window.arrangement().frame.signatureLane);
  const auto x = [&](double beat) { return window.arrangement().timeline.x(beat); };

  // Held, it shows where it would land: the bar line nearest, of the 3/4's.
  toolkit.press(window, x(44) + 5, lane);
  toolkit.move(window, x(41) + 5, lane);
  toolkit.move(window, x(38.4) + 5, lane);
  CHECK(window.signatureDrag().dragging());
  CHECK(window.signatureDrag().to() == 38);
  // Space and Delete do nothing meanwhile.
  const auto sent = roll.sent().size();
  toolkit.key(window, ImGuiKey_Space);
  CHECK(roll.sent().size() == sent);
  // Let go, it stays where it landed while its line waits.
  roll.console.hold(true);
  toolkit.release(window);
  toolkit.frame(window);
  CHECK(window.signatureDrag().pending());
  CHECK(window.signatureDrag().to() == 38);
  roll.console.hold(false);
  roll.finish();
  CHECK(roll.sent().back() == "signature move 13 11");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}, {38, 6, 8}});
  CHECK(placesOf(roll.console.view()) == before);
  // Read back, the next frame draws the view data's.
  toolkit.frame(window);
  CHECK_FALSE(window.signatureDrag().pending());

  // Escape cancels a drag; the first change does not move; a click is no drag.
  toolkit.press(window, x(38) + 5, lane);
  toolkit.move(window, x(47) + 5, lane);
  toolkit.key(window, ImGuiKey_Escape);
  toolkit.release(window);
  roll.drag({{x(0) + 3, lane}, {x(4) + 3, lane}, {x(8) + 3, lane}});
  roll.click(x(38) + 5, lane);
  CHECK(roll.sent().back() == "signature move 13 11");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}, {38, 6, 8}});

  toolkit.key(window, ImGuiKey_Z, true);
  roll.finish();
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {32, 3, 4}, {44, 6, 8}});
}

TEST_CASE("a double click on the lane opens the bar's signature for typing") {
  Roll roll;
  auto& toolkit = roll.toolkit;
  auto& window = roll.window;
  const float lane = middle(window.arrangement().frame.signatureLane);
  const auto x = [&](double beat) { return window.arrangement().timeline.x(beat); };

  // Typed and entered, at bar 6; what is not a digit or a slash is not typed.
  toolkit.doubleClick(window, x(21), lane);
  toolkit.retype(window, "7/8 ok");
  roll.finish();
  CHECK(roll.sent().back() == "signature 6 7/8");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {20, 7, 8}});

  // Other... in the lane's menu opens the same field, at the bar right-clicked:
  // bar 9, from beat 30.5 in the 7/8.
  toolkit.rightClick(window, x(33), lane);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "Other...");
  toolkit.retype(window, "5/4");
  roll.finish();
  CHECK(roll.sent().back() == "signature 9 5/4");
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {20, 7, 8}, {30.5, 5, 4}});
  roll.run("undo");

  // Escape, or nothing typed, sends nothing.
  const auto sent = roll.sent().size();
  toolkit.doubleClick(window, x(9), lane);
  toolkit.characters(window, "5/4");
  toolkit.key(window, ImGuiKey_Escape);
  toolkit.doubleClick(window, x(9), lane);
  toolkit.key(window, ImGuiKey_Enter);
  roll.finish();
  CHECK(roll.sent().size() == sent);

  // A signature the session refuses is its error, and changes nothing.
  toolkit.doubleClick(window, x(20) + 4, lane);
  toolkit.retype(window, "3/5");
  roll.finish();
  CHECK(roll.sent().back() == "signature 6 3/5");
  CHECK(roll.console.entries().back().failed);
  CHECK(signaturesOf(roll.console) == Signatures{{0, 4, 4}, {20, 7, 8}});
}

TEST_CASE("the ruler, the counter and the piano roll's ruler count bars through the "
          "signatures") {
  Roll roll;
  roll.open(0, "riff");
  roll.run("signature 3 3/4");
  roll.run("seek 4:2");
  REQUIRE(*roll.console.view().transport.position == 12);
  const std::string drawn = roll.toolkit.frame(roll.window);
  CHECK(contains(drawn, "4.2.1"));
  const ImU32 barLine = ImGui::GetColorU32(ImGuiCol_Separator);
  const auto& arrangement = roll.window.arrangement().timeline;
  const auto& piano = roll.window.pianoRoll().roll().timeline;
  // Bars 3, 4 and 5 start at beats 8, 11 and 14; beat 12 is no bar line.
  for (const double beat : {8.0, 11.0, 14.0}) {
    CHECK_MESSAGE(lineDownAt(drawnBy("##arrangement"), barLine, arrangement.x(beat)),
                  beat);
    CHECK_MESSAGE(lineDownAt(drawnBy("##bottom/##roll"), barLine, piano.x(beat)), beat);
  }
  CHECK_FALSE(lineDownAt(drawnBy("##arrangement"), barLine, arrangement.x(12)));
  CHECK_FALSE(lineDownAt(drawnBy("##bottom/##roll"), barLine, piano.x(12)));

  // A click on the ruler seeks to the beat under it, counted in the bar.
  const auto& view = roll.window.arrangement();
  roll.click(view.timeline.x(15.6), middle(view.frame.ruler));
  CHECK(roll.sent().back() == "seek 5:2");
  CHECK(*roll.console.view().transport.position == 15);
  CHECK(contains(roll.toolkit.frame(roll.window), "5.2.1"));
}

TEST_CASE("in 6/8 the counter, the ruler's seek and a note's place count eighths") {
  Roll roll;
  roll.open(0, "riff");
  roll.run("signature 2 6/8");
  // Bar 2 starts at beat 4 and holds six eighths: its fourth starts at 5.5.
  roll.run("seek 2:4");
  REQUIRE(*roll.console.view().transport.position == 5.5);
  CHECK(contains(roll.toolkit.frame(roll.window), "2.4.1"));
  const auto& view = roll.window.arrangement();
  // Bar lines at 4, 7 and 10; 8 is none.
  const ImU32 barLine = ImGui::GetColorU32(ImGuiCol_Separator);
  for (const double beat : {4.0, 7.0, 10.0})
    CHECK_MESSAGE(lineDownAt(drawnBy("##arrangement"), barLine, view.timeline.x(beat)),
                  beat);
  CHECK_FALSE(lineDownAt(drawnBy("##arrangement"), barLine, view.timeline.x(8)));
  // A click a third of the way into the fifth eighth of bar 2 seeks to its start.
  roll.click(view.timeline.x(6.15), middle(view.frame.ruler));
  CHECK(roll.sent().back() == "seek 2:5");
  CHECK(*roll.console.view().transport.position == 6);
  CHECK(contains(roll.toolkit.frame(roll.window), "2.5.1"));
  for (const auto& entry : roll.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

// --- lanes: a control's lane in a row under its track --------------------------------

namespace {

// The lane in the `lane`th row under the track in `row`, as the window shows it
// in a frame drawn now, after any line that ran.
daw_gui::ShownLane laneShown(Toolkit& toolkit, daw_gui::Window& window,
                             const Console& console, std::size_t row, std::size_t lane) {
  toolkit.frame(window);
  const auto& arrangement = window.arrangement();
  const auto& track = console.view().tracks.at(row);
  const auto& control = track.controls.at(arrangement.laneRows.at(row).at(lane));
  REQUIRE(control.lane);
  daw_gui::ShownLane shown;
  shown.key = {track.id, control.name};
  shown.lane = *control.lane;
  shown.scale = daw_gui::laneScale(control);
  shown.row = daw_gui::laneRowArea(arrangement, row, lane);
  shown.timeline = arrangement.timeline;
  shown.grid = daw_gui::gridOf(arrangement.timeline, daw_gui::barsOf(console.view()));
  return shown;
}

const modular::daw::ControlView& controlOf(const Console& console, std::size_t row,
                                           const std::string& name) {
  for (const auto& control : console.view().tracks.at(row).controls)
    if (control.name == name) return control;
  FAIL("no control " << name);
  static const modular::daw::ControlView none;
  return none;
}

// Where a value lies in a lane at a beat.
ImVec2 inLane(const daw_gui::ShownLane& lane, double beat, double value) {
  return {lane.timeline.x(beat), daw_gui::valueY(lane.scale, lane.row, value)};
}

// The value a lane gives where the pointer stands, as a line writes it: the
// toolkit puts the pointer on a whole pixel.
std::string wordAt(const daw_gui::ShownLane& lane, float y) {
  return daw_gui::valueWord(lane.scale,
                            daw_gui::valueAtY(lane.scale, lane.row, std::floor(y)));
}

// The value a point takes when dragged from `from` to `to`: it moves as far as
// the pointer does, from pixel to pixel.
std::string movedWord(const daw_gui::ShownLane& lane,
                      const modular::daw::LanePointView& point, float from, float to) {
  const float y = daw_gui::valueY(lane.scale, lane.row, point.value) +
                  (std::floor(to) - std::floor(from));
  return daw_gui::valueWord(lane.scale, daw_gui::valueAtY(lane.scale, lane.row, y));
}

ImVec2 spotOf(const daw_gui::ShownLane& lane, std::size_t number) {
  const auto spot = daw_gui::pointSpot(lane, lane.lane.points.at(number - 1));
  return {spot.x, spot.y};
}

// A point in a track's header away from its controls: on its name.
ImVec2 headerName(const daw_gui::Window& window, std::size_t row) {
  const auto strip = daw_gui::rowArea(window.arrangement(), row);
  return {window.arrangement().frame.headers.x + 12, strip.y + 8};
}

// The id of a lane's button in the arrangement: an overridden lane's
// Re-enable, or with no control a track's fold button.
ImGuiID laneButton(modular::NodeId track, const std::string& control, const char* label) {
  ImGuiWindow* arrangement = ImGui::FindWindowByName("##arrangement");
  REQUIRE(arrangement);
  ImGuiID id = arrangement->GetID("##lanes");
  const int number = static_cast<int>(track);
  id = ImHashData(&number, sizeof number, id);
  if (!control.empty()) id = ImHashStr(control.c_str(), 0, id);
  return ImHashStr(label, 0, id);
}

void clickLaneButton(Toolkit& toolkit, daw_gui::Window& window, modular::NodeId track,
                     const std::string& control, const char* label) {
  const ImVec2 at =
      toolkit.find(window, "##arrangement", laneButton(track, control, label), label);
  toolkit.click(window, at.x, at.y);
}

// Clicks the item `item` of the submenu `menu` of the popup `popup` that the
// toolkit window `area` opened: the submenu is opened by a click on its name.
void clickSubmenuItem(Toolkit& toolkit, daw_gui::Window& window, const char* area,
                      const char* popup, const char* menu, const char* item) {
  ImGuiWindow* owner = ImGui::FindWindowByName(area);
  REQUIRE_MESSAGE(owner, area);
  char name[32];
  ImFormatString(name, sizeof name, "##Popup_%08x", owner->GetID(popup));
  ImGuiWindow* parent = ImGui::FindWindowByName(name);
  REQUIRE_MESSAGE(parent, popup);
  const ImVec2 at = toolkit.find(window, name, parent->GetID(menu), menu);
  toolkit.click(window, at.x, at.y);
  // A submenu's window is named after its label, "volume###Menu_00".
  ImGuiWindow* submenu = nullptr;
  for (ImGuiWindow* each : GImGui->Windows)
    if (each->Active && std::string(each->Name).find("##Menu_") != std::string::npos)
      submenu = each;
  REQUIRE_MESSAGE(submenu, menu);
  // Found down the submenu's middle: on its left edge, where it meets the menu
  // that opened it, the pointer would be over that menu, which closes it.
  const ImRect rect = submenu->Rect();
  const ImGuiID id = ImHashStr("", 0, submenu->GetID(item));
  const float x = (rect.Min.x + rect.Max.x) / 2;
  std::optional<ImVec2> itemAt;
  for (float y = rect.Min.y + 2; y < rect.Max.y && !itemAt; y += 3)
    if (toolkit.hovers(window, id, x, y)) itemAt = ImVec2(x, y);
  REQUIRE_MESSAGE(itemAt, item);
  toolkit.click(window, itemAt->x, itemAt->y);
}

bool samePoints(const modular::daw::LaneView& a, const modular::daw::LaneView& b) {
  if (a.points.size() != b.points.size()) return false;
  for (std::size_t i = 0; i < a.points.size(); ++i) {
    const auto& p = a.points[i];
    const auto& q = b.points[i];
    if (p.beat != q.beat || p.value != q.value || p.shape != q.shape ||
        p.tension != q.tension)
      return false;
  }
  return true;
}

} // namespace

TEST_CASE("a control's menu, on a fader or a button in a header or a strip, adds a lane "
          "under its track") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto keys = modular::daw::idText(mix.track(1).id);
  const float rowHeight = window.arrangement().frame.rowHeight;
  const float keysTop = daw_gui::rowArea(window.arrangement(), 1).y;
  CHECK(window.arrangement().laneRows == std::vector<std::vector<std::size_t>>{{}, {}});

  // The header's volume fader, right-clicked: its menu adds a lane.
  const auto volume = mix.header(0).volume;
  toolkit.rightClick(window, centre(volume), middle(volume));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent() == Lines{"lane add " + bass + " volume"});
  const auto& lane = controlOf(mix.console, 0, "volume").lane;
  REQUIRE(lane);
  CHECK(lane->points.size() == 1);
  // It is drawn in a row under Bass, its control named in its header, and
  // Keys is a row lower.
  CHECK(contains(toolkit.frame(window), "volume"));
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0) == std::vector<std::size_t>{0});
  CHECK(daw_gui::rowArea(window.arrangement(), 1).y ==
        doctest::Approx(keysTop + rowHeight));

  // The mute button's menu, the same.
  const auto mute = mix.header(0).mute;
  toolkit.rightClick(window, centre(mute), middle(mute));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane add " + bass + " mute");
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0) == std::vector<std::size_t>{0, 2});

  // A control with a lane: its menu removes it.
  toolkit.rightClick(window, centre(volume), middle(volume));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Remove lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane remove " + bass + " volume");
  CHECK_FALSE(controlOf(mix.console, 0, "volume").lane);
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0) == std::vector<std::size_t>{2});

  // In the mixer pane: Keys's pan fader.
  mix.openMixer();
  const auto pan = mix.strip(1).controls.pan;
  toolkit.rightClick(window, centre(pan), middle(pan));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane add " + keys + " pan");
  CHECK(controlOf(mix.console, 1, "pan").lane);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("a header's menu lists every control of its track, each with its control's "
          "menu, so a control with no widget gets a lane the same way") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("mod add " + bass + " pan lfo");
  const auto at = headerName(window, 0);
  toolkit.rightClick(window, at.x, at.y);
  const std::string drawn = toolkit.frame(window);
  for (const auto& control : mix.track(0).controls)
    CHECK_MESSAGE(contains(drawn, control.name), control.name);
  CHECK(contains(drawn, "pan.mod1.rate"));

  // The LFO's rate has no fader in the window: the header's menu gives it a lane.
  clickSubmenuItem(toolkit, window, "##arrangement", "##track menu", "pan.mod1.rate",
                   "Add lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane add " + bass + " pan.mod1.rate");
  CHECK(controlOf(mix.console, 0, "pan.mod1.rate").lane);
  CHECK(contains(toolkit.frame(window), "pan.mod1.rate"));
}

TEST_CASE("points are added, moved, shaped and removed on a lane, each by one line and "
          "taken back by Ctrl+Z one gesture at a time") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("track volume " + bass + " -6");
  mix.run("lane add " + bass + " volume");
  std::vector<modular::daw::LaneView> states{*controlOf(mix.console, 0, "volume").lane};
  const auto record = [&] {
    for (const auto& entry : mix.console.entries())
      REQUIRE_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    states.push_back(*controlOf(mix.console, 0, "volume").lane);
  };

  // One click on the lane adds nothing; a double click adds a point there: at
  // the nearest beat, at the value of its height.
  auto lane = laneShown(toolkit, window, mix.console, 0, 0);
  auto at = inLane(lane, 8.2, -12);
  const std::size_t ran = mix.sent().size();
  mix.drag({inLane(lane, 5, -20)});
  CHECK(mix.sent().size() == ran);
  // The second press held and dragged carries the point; Ctrl+Z takes it back.
  const auto held = inLane(lane, 20, -30);
  const auto there = inLane(lane, 24, -6);
  toolkit.click(window, held.x, held.y);
  toolkit.press(window, held.x, held.y);
  toolkit.move(window, there.x, there.y);
  CHECK(mix.sent().size() == ran);
  CHECK(window.lanes().drag().preview().points.back().beat == 24);
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().back() ==
        "point add " + bass + " volume 7:1 " + wordAt(lane, there.y));
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  REQUIRE(samePoints(*controlOf(mix.console, 0, "volume").lane, states.front()));
  mix.doubleClick(at.x, at.y);
  CHECK(mix.sent().back() == "point add " + bass + " volume 3:1 " + wordAt(lane, at.y));
  CHECK(controlOf(mix.console, 0, "volume").lane->points.at(1).value ==
        doctest::Approx(-12).epsilon(0.1));
  record();

  // A point dragged: previewed, nothing sent until it is let go.
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  const auto from = spotOf(lane, 2);
  const auto to = inLane(lane, 12, -3);
  const std::size_t before = mix.sent().size();
  toolkit.press(window, from.x, from.y);
  toolkit.move(window, (from.x + to.x) / 2, from.y);
  toolkit.move(window, to.x, to.y);
  CHECK(window.lanes().drag().shows());
  CHECK(mix.sent().size() == before);
  CHECK(window.lanes().drag().preview().points.at(1).beat == 12);
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().back() == "point move " + bass + " volume 2 4:1 " +
                                 movedWord(lane, lane.lane.points.at(1), from.y, to.y));
  CHECK(controlOf(mix.console, 0, "volume").lane->points.at(1).value ==
        doctest::Approx(-3).epsilon(0.5));
  record();

  // The segment leaving point 1 made a curve from its point's menu.
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  at = inLane(lane, 4, -6);
  toolkit.rightClick(window, at.x, at.y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  mix.finish();
  CHECK(mix.sent().back() == "point shape " + bass + " volume 1 curve");
  record();

  // Its tension dragged: a rising curve's handle dragged up rises faster.
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  const auto handle = daw_gui::curveHandle(lane, 0);
  REQUIRE(handle);
  mix.drag({{handle->x, handle->y}, {handle->x, handle->y - 6},
            {handle->x, handle->y - 9}});
  const std::string bent = mix.sent().back();
  CHECK(startsWith(bent, "point shape " + bass + " volume 1 curve "));
  CHECK(controlOf(mix.console, 0, "volume").lane->points.at(0).tension > 0.5);
  record();

  // A point clicked, then Delete.
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  at = spotOf(lane, 2);
  mix.drag({at});
  CHECK(mix.sent().back() == bent);
  CHECK_FALSE(window.lanes().selection().empty());
  toolkit.key(window, ImGuiKey_Delete);
  mix.finish();
  CHECK(mix.sent().back() == "point remove " + bass + " volume 2");
  CHECK(window.lanes().selection().empty());
  record();

  // A point added, then right-clicked: removed.
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  at = inLane(lane, 16, -20);
  mix.doubleClick(at.x, at.y);
  CHECK(mix.sent().back() == "point add " + bass + " volume 5:1 " + wordAt(lane, at.y));
  record();
  lane = laneShown(toolkit, window, mix.console, 0, 0);
  at = spotOf(lane, 2);
  toolkit.rightClick(window, at.x, at.y);
  mix.finish();
  CHECK(mix.sent().back() == "point remove " + bass + " volume 2");
  record();

  // Ctrl+Z takes each gesture back in turn.
  for (std::size_t step = states.size() - 1; step > 0; --step) {
    toolkit.key(window, ImGuiKey_Z, true);
    mix.finish();
    CHECK(mix.sent().back() == "undo");
    CHECK_MESSAGE(samePoints(*controlOf(mix.console, 0, "volume").lane, states[step - 1]),
                  "undoing step " << step);
  }
}

TEST_CASE("a lane overridden by its fader is dimmed with Re-enable, and Re-enable all "
          "enables every lane") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bassId = mix.track(0).id;
  const auto bass = modular::daw::idText(bassId);
  const auto keys = modular::daw::idText(mix.track(1).id);
  mix.run("lane add " + bass + " volume");
  mix.run("lane add " + keys + " pan");
  CHECK_FALSE(contains(toolkit.frame(window), "overridden"));

  // Re-enable all is greyed with no lane overridden: a click sends nothing.
  std::size_t before = mix.sent().size();
  toolkit.clickItem(window, "##transport", "Re-enable all");
  mix.finish();
  CHECK(mix.sent().size() == before);

  // Bass's volume fader dragged: the hand overrides its lane, which is drawn
  // dimmed and marked, with its Re-enable.
  auto volume = mix.header(0).volume;
  mix.drag({across(volume, 0.5f), across(volume, 0.7f)});
  CHECK(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK(contains(toolkit.frame(window), "overridden"));
  clickLaneButton(toolkit, window, bassId, "volume", "Re-enable");
  mix.finish();
  CHECK(mix.sent().back() == "lane enable " + bass + " volume");
  CHECK_FALSE(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK_FALSE(contains(toolkit.frame(window), "overridden"));

  // Both lanes overridden, by Bass's volume and Keys's pan: Re-enable all.
  volume = mix.header(0).volume;
  mix.drag({across(volume, 0.5f), across(volume, 0.3f)});
  const auto pan = mix.header(1).pan;
  mix.drag({across(pan, 0.5f), across(pan, 0.8f)});
  CHECK(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK(controlOf(mix.console, 1, "pan").lane->overridden);
  toolkit.clickItem(window, "##transport", "Re-enable all");
  mix.finish();
  CHECK(mix.sent().back() == "lane enable all");
  CHECK_FALSE(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK_FALSE(controlOf(mix.console, 1, "pan").lane->overridden);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  // One undo takes Re-enable all back: both overridden again.
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  CHECK(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK(controlOf(mix.console, 1, "pan").lane->overridden);
}

TEST_CASE("a track's lanes fold away and come back, sending nothing") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bassId = mix.track(0).id;
  const auto bass = modular::daw::idText(bassId);
  mix.run("lane add " + bass + " volume");
  mix.run("lane add " + bass + " mute");
  mix.run("mod add " + bass + " pan lfo");
  toolkit.frame(window);
  const float rowHeight = window.arrangement().frame.rowHeight;
  const float keysTop = daw_gui::rowArea(window.arrangement(), 1).y;
  // The volume's and the mute's lanes, and the pan's row, which its LFO gives it.
  CHECK(window.arrangement().laneRows.at(0).size() == 3);
  // Its modulators' rows fold with its lanes.
  const float modulatorRows =
      static_cast<float>(window.arrangement().modulatorRows.at(0).size()) *
      window.arrangement().frame.modulatorHeight;
  CHECK(window.arrangement().modulatorRows.at(0).size() == 1);
  const std::size_t before = mix.sent().size();
  const bool unsaved = mix.console.unsaved();

  clickLaneButton(toolkit, window, bassId, "", "##fold");
  mix.finish();
  toolkit.frame(window);
  CHECK(window.lanes().folded().contains(bassId));
  CHECK(window.arrangement().laneRows.at(0).empty());
  CHECK(window.arrangement().modulatorRows.at(0).empty());
  CHECK(daw_gui::rowArea(window.arrangement(), 1).y ==
        doctest::Approx(keysTop - 3 * rowHeight - modulatorRows));
  CHECK(controlOf(mix.console, 0, "volume").lane);

  clickLaneButton(toolkit, window, bassId, "", "##fold");
  mix.finish();
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0).size() == 3);
  CHECK(daw_gui::rowArea(window.arrangement(), 1).y == doctest::Approx(keysTop));
  CHECK(mix.sent().size() == before);
  CHECK(mix.console.unsaved() == unsaved);
}

TEST_CASE("a new track has nothing to fold, and a fold goes with the last row, so a lane "
          "added after it shows") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bassId = mix.track(0).id;
  const auto bass = modular::daw::idText(bassId);
  mix.run("lane add " + bass + " volume");
  toolkit.frame(window);
  const ImVec2 arrow = toolkit.find(window, "##arrangement",
                                    laneButton(bassId, "", "##fold"), "##fold");
  mix.run("lane remove " + bass + " volume");
  // Its controllers alone, which came with its instrument, give it no arrow.
  toolkit.click(window, arrow.x, arrow.y);
  mix.finish();
  CHECK(window.lanes().folded().empty());

  // Folded, then its one lane removed; the next lane shows.
  mix.run("lane add " + bass + " volume");
  toolkit.frame(window);
  toolkit.click(window, arrow.x, arrow.y);
  mix.finish();
  toolkit.frame(window);
  REQUIRE(window.lanes().folded().contains(bassId));
  CHECK(window.arrangement().laneRows.at(0).empty());
  mix.run("lane remove " + bass + " volume");
  toolkit.frame(window);
  mix.run("lane add " + bass + " pan");
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0).size() == 1);
}

TEST_CASE("lanes drawn by gestures, replayed from the console by daw_cli --script, give "
          "the same project file and bounce") {
  Studio studio;
  auto& toolkit = studio.toolkit;
  auto& window = studio.window;

  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  REQUIRE(studio.console.view().tracks.size() == 1);
  const auto toneId = studio.track(0).id;
  const auto tone = studio.trackId(0);
  window.drop({studio.riff}, studio.beatX(0.3), studio.rowMiddle(0));
  studio.finish();
  CHECK(studio.last() == "clip import " + tone + ' ' + quoted(studio.riff) + " 1:1");

  // A volume lane from its fader's menu, a fade drawn and bent on it.
  const auto volume = studio.header(0).volume;
  toolkit.rightClick(window, centre(volume), middle(volume));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add " + tone + " volume");
  auto lane = laneShown(toolkit, window, studio.console, 0, 0);
  auto at = inLane(lane, 4, -12);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add " + tone + " volume 2:1 " + wordAt(lane, at.y));
  lane = laneShown(toolkit, window, studio.console, 0, 0);
  const auto from = spotOf(lane, 2);
  const auto to = inLane(lane, 6, -20);
  studio.drag({from, inLane(lane, 5, -16), to});
  CHECK(studio.last() == "point move " + tone + " volume 2 2:3 " +
                             movedWord(lane, lane.lane.points.at(1), from.y, to.y));
  lane = laneShown(toolkit, window, studio.console, 0, 0);
  toolkit.rightClick(window, inLane(lane, 2, -10).x, inLane(lane, 2, -10).y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  studio.finish();
  CHECK(studio.last() == "point shape " + tone + " volume 1 curve");
  lane = laneShown(toolkit, window, studio.console, 0, 0);
  const auto handle = daw_gui::curveHandle(lane, 0);
  REQUIRE(handle);
  studio.drag({{handle->x, handle->y}, {handle->x, handle->y + 8}});
  CHECK(startsWith(studio.last(), "point shape " + tone + " volume 1 curve "));
  lane = laneShown(toolkit, window, studio.console, 0, 0);
  at = inLane(lane, 7, 0);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add " + tone + " volume 2:4 " + wordAt(lane, at.y));
  lane = laneShown(toolkit, window, studio.console, 0, 0);
  at = spotOf(lane, 3);
  studio.click(at.x, at.y);
  toolkit.key(window, ImGuiKey_Delete);
  studio.finish();
  CHECK(studio.last() == "point remove " + tone + " volume 3");

  // A mute lane from the header's menu, on for a beat from beat 2.
  const auto name = headerName(window, 0);
  toolkit.rightClick(window, name.x, name.y);
  clickSubmenuItem(toolkit, window, "##arrangement", "##track menu", "mute", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add " + tone + " mute");
  lane = laneShown(toolkit, window, studio.console, 0, 1);
  studio.doubleClick(inLane(lane, 2, 1).x, inLane(lane, 2, 1).y);
  CHECK(studio.last() == "point add " + tone + " mute 1:3 on");
  studio.doubleClick(inLane(lane, 3, 0).x, inLane(lane, 3, 0).y);
  CHECK(studio.last() == "point add " + tone + " mute 1:4 off");

  // The volume overridden by its fader, re-enabled; overridden, then all
  // re-enabled.
  studio.drag({across(volume, 0.5f), across(volume, 0.6f)});
  CHECK(controlOf(studio.console, 0, "volume").lane->overridden);
  clickLaneButton(toolkit, window, toneId, "volume", "Re-enable");
  studio.finish();
  CHECK(studio.last() == "lane enable " + tone + " volume");
  studio.drag({across(volume, 0.5f), across(volume, 0.4f)});
  toolkit.clickItem(window, "##transport", "Re-enable all");
  studio.finish();
  CHECK(studio.last() == "lane enable all");

  toolkit.key(window, ImGuiKey_S, true);
  studio.finish();
  CHECK(studio.last() == "save " + quoted(studio.project));
  toolkit.clickItem(window, "##transport", "File");
  toolkit.clickMenuItem(window, "##transport", "##file", "Bounce...");
  studio.finish();
  CHECK(studio.last() == "bounce " + quoted(studio.wav));

  const Lines lines = linesOf(studio.console);
  for (const auto& entry : studio.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  const std::string view = studio.session.run("view");
  const auto savedBytes = bytesOf(studio.project);
  const auto bouncedBytes = bytesOf(studio.wav);
  REQUIRE(savedBytes.size() > 100);
  REQUIRE(bouncedBytes.size() > 44 + 4 * 48000);

  std::filesystem::remove(studio.project);
  std::filesystem::remove(studio.wav);
  std::string script;
  for (const std::string& line : lines) script += line + '\n';
  const auto scriptFile = studio.folder.write("lanes.txt", bytesOfText(script));
  const auto out = studio.folder.file("out.txt");
  CHECK(runCli("--script " + quoted(scriptFile), out) == 0);
  const std::string replayed = textOf(out);
  CAPTURE(replayed);
  CHECK(replayed.find("error:") == std::string::npos);
  CHECK(bytesOf(studio.project) == savedBytes);
  CHECK(bytesOf(studio.wav) == bouncedBytes);

  const auto viewFile = studio.folder.write("view.txt", bytesOfText("view\n"));
  const std::string opening =
      "--script " + quoted(viewFile) + ' ' + quoted(studio.project);
  REQUIRE(runCli(opening, out) == 0);
  CHECK(withoutPlayhead(textOf(out), "0") ==
        "opened " + studio.project + '\n' + withoutPlayhead(view, "0"));
}

// --- modulators: a control's modulators in rows under its track ------------------------

namespace {

// A modulator's range across its control's fader or slider, as MixerView.cpp and
// ModulatorsView.cpp draw it.
constexpr ImU32 kRangeColour = IM_COL32(235, 115, 90, 80);

// How far in from its ends a fader's or slider's run starts, as the toolkit
// draws it: its grab's padding and half its grab.
float runInset() { return 2 + ImGui::GetStyle().GrabMinSize / 2; }

// Where a value lies across a slider on a straight scale.
float grabX(const daw_gui::Area& slider, const daw_gui::SliderScale& scale,
            double value) {
  const double share = (value - scale.low) / (scale.high - scale.low);
  return slider.x + runInset() +
         (slider.width - 2 * runInset()) * static_cast<float>(share);
}

// The track's control named so, or none.
const modular::daw::ControlView* findControl(const Console& console, std::size_t row,
                                             const std::string& name) {
  for (const auto& control : console.view().tracks.at(row).controls)
    if (control.name == name) return &control;
  return nullptr;
}

// The index among the modulators' rows under the track in `row` of the control's
// modulator `number`, as the window shows them in a frame drawn now.
std::size_t modulatorRowOf(Toolkit& toolkit, daw_gui::Window& window,
                           const Console& console, std::size_t row,
                           const std::string& control, std::size_t number) {
  toolkit.frame(window);
  const auto& track = console.view().tracks.at(row);
  const auto& rows = window.arrangement().modulatorRows.at(row);
  for (std::size_t i = 0; i < rows.size(); ++i)
    if (track.controls.at(rows[i].control).name == control &&
        rows[i].modulator + 1 == number)
      return i;
  FAIL("no row for " << control << " modulator " << number);
  return 0;
}

// Where that modulator's row's controls lie, as last drawn.
daw_gui::ModulatorControls modulatorAt(Toolkit& toolkit, daw_gui::Window& window,
                                       const Console& console, std::size_t row,
                                       const std::string& control, std::size_t number) {
  const std::size_t index =
      modulatorRowOf(toolkit, window, console, row, control, number);
  return daw_gui::modulatorControls(
      daw_gui::modulatorRowArea(window.arrangement(), row, index),
      ImGui::GetFrameHeight());
}

// A point on that modulator's row's header, where its menu opens.
ImVec2 modulatorHeader(Toolkit& toolkit, daw_gui::Window& window, const Console& console,
                       std::size_t row, const std::string& control, std::size_t number) {
  const std::size_t index =
      modulatorRowOf(toolkit, window, console, row, control, number);
  const auto strip = daw_gui::modulatorRowArea(window.arrangement(), row, index);
  return {window.arrangement().frame.headers.x + 12, middle(strip)};
}

// The number the last word of a line holds.
double lastNumber(const std::string& line) {
  return std::stod(line.substr(line.rfind(' ') + 1));
}

// How many sliders or fields of a frame's text read so: the toolkit's log puts
// their text in braces, which tells it from the console's replies, which name
// depths too.
std::size_t inBraces(const std::string& drawn, const std::string& words) {
  const std::string text = "{ " + words + " }";
  std::size_t count = 0;
  for (auto at = drawn.find(text); at != std::string::npos;
       at = drawn.find(text, at + text.size()))
    ++count;
  return count;
}

// Draws frames until a press is no longer a double click with the last.
void pause(Toolkit& toolkit, daw_gui::Window& window) {
  const ImGuiIO& io = ImGui::GetIO();
  for (float waited = 0; waited <= io.MouseDoubleClickTime; waited += io.DeltaTime)
    toolkit.frame(window);
  toolkit.frame(window);
}

} // namespace

TEST_CASE("a control's menu adds an LFO, an envelope follower or a controller chosen "
          "from a list, each in a row of its own under its track") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  std::string drawn = toolkit.frame(window);
  // A soundfont track's clips reach its instrument through a controller
  // modulation on each of its seven controls, which came with the instrument:
  // none has a row.
  REQUIRE(controlOf(mix.console, 0, "instrument.sustain").modulators.size() == 1);
  CHECK(window.arrangement().modulatorRows.at(0).empty());
  CHECK_FALSE(contains(drawn, "instrument."));
  const float keysTop = daw_gui::rowArea(window.arrangement(), 1).y;
  const float step = window.arrangement().frame.modulatorHeight;
  const float tall = window.arrangement().frame.rowHeight;

  // The pan fader's menu adds an LFO: a row with its depth, rate and wave.
  const auto pan = mix.header(0).pan;
  toolkit.rightClick(window, centre(pan), middle(pan));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add LFO");
  mix.finish();
  CHECK(mix.sent() == Lines{"mod add " + bass + " pan lfo"});
  REQUIRE(controlOf(mix.console, 0, "pan").modulators.size() == 1);
  drawn = toolkit.frame(window);
  for (const char* part : {"pan.mod1", "LFO", "depth 0", "rate 1 per length", "Sine",
                           "Beats", "length 1", "phase 0 degrees", "no lane"})
    CHECK_MESSAGE(contains(drawn, part), part);
  CHECK(window.arrangement().modulatorRows.at(0).size() == 1);
  // The pan's own row, where the LFO's curve is drawn, and the LFO's under it.
  CHECK(window.arrangement().laneRows.at(0).size() == 1);
  CHECK(daw_gui::rowArea(window.arrangement(), 1).y ==
        doctest::Approx(keysTop + tall + step));

  // The volume fader's menu adds an envelope follower.
  const auto volume = mix.header(0).volume;
  toolkit.rightClick(window, centre(volume), middle(volume));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu",
                        "Add envelope follower");
  mix.finish();
  CHECK(mix.sent().back() == "mod add " + bass + " volume follower");
  drawn = toolkit.frame(window);
  for (const char* part : {"volume.mod1", "follower", "depth 0 dB", "attack 10 ms",
                           "release 150 ms"})
    CHECK_MESSAGE(contains(drawn, part), part);

  // A controller, chosen from the list under Add controller.
  toolkit.rightClick(window, centre(pan), middle(pan));
  clickSubmenuItem(toolkit, window, "##arrangement", "##control menu", "Add controller",
                   "cc1 mod wheel");
  mix.finish();
  CHECK(mix.sent().back() == "mod add " + bass + " pan controller cc1");
  REQUIRE(controlOf(mix.console, 0, "pan").modulators.size() == 2);
  CHECK(controlOf(mix.console, 0, "pan").modulators[1].controller == "cc1");
  CHECK(contains(toolkit.frame(window), "pan.mod2"));
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);

  // A follower on what feeds the instrument would hear itself: the session
  // refuses it, the console shows why, and nothing changes. The depth of the
  // sustain's own controller, which has no row, is in the header's menu.
  const auto name = headerName(window, 0);
  toolkit.rightClick(window, name.x, name.y);
  clickSubmenuItem(toolkit, window, "##arrangement", "##track menu",
                   "instrument.sustain.mod1.depth", "Add envelope follower");
  mix.finish();
  const auto& refused = mix.console.entries().back();
  CHECK(refused.line == "mod add " + bass + " instrument.sustain.mod1.depth follower");
  CHECK(refused.failed);
  CHECK(contains(toolkit.frame(window), "a follower hears"));
  CHECK(controlOf(mix.console, 0, "instrument.sustain.mod1.depth").modulators.empty());
  CHECK(window.arrangement().modulatorRows.at(0).size() == 3);
}

TEST_CASE("a modulator's depth, rate, wave, attack and release are set in its row, each "
          "drag one step of undo; its menu removes it; Ctrl+Z takes each gesture back") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto number = mix.number(0);
  mix.run("mod add " + bass + " pan lfo");
  mix.run("mod add " + bass + " volume follower");
  // What the gestures change, to compare each undo with.
  struct State {
    std::size_t lfos = 0;
    double depth = 0, rate = 0;
    std::string wave;
    bool depthLane = false;
    double attack = 0, release = 0;
    bool operator==(const State&) const = default;
  };
  const auto state = [&] {
    for (const auto& entry : mix.console.entries())
      REQUIRE_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    State now;
    now.lfos = controlOf(mix.console, 0, "pan").modulators.size();
    if (now.lfos) {
      now.wave = controlOf(mix.console, 0, "pan").modulators[0].wave;
      now.depth = *controlOf(mix.console, 0, "pan.mod1.depth").value;
      now.rate = *controlOf(mix.console, 0, "pan.mod1.rate").value;
      now.depthLane = controlOf(mix.console, 0, "pan.mod1.depth").lane.has_value();
    }
    const auto& follower = controlOf(mix.console, 0, "volume").modulators.at(0);
    now.attack = follower.attack;
    now.release = follower.release;
    return now;
  };
  std::vector<State> states{state()};
  // The lines a gesture sent since `from`.
  const auto since = [&](std::size_t from) {
    const Lines all = mix.sent();
    return Lines(all.begin() + static_cast<std::ptrdiff_t>(from), all.end());
  };

  // The depth dragged: a line each time it moves, all under one key, the last
  // the value it holds.
  auto at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1);
  std::size_t from = mix.sent().size();
  mix.drag({across(at.depth, 0.55f), across(at.depth, 0.65f), across(at.depth, 0.8f)});
  Lines lines = since(from);
  REQUIRE(lines.size() >= 2);
  const std::string depthKey =
      "gesture mod-" + number + "-1 set " + bass + " pan.mod1.depth ";
  for (const auto& line : lines) CHECK_MESSAGE(startsWith(line, depthKey), line);
  // A depth is held as a float.
  CHECK(*controlOf(mix.console, 0, "pan.mod1.depth").value ==
        doctest::Approx(lastNumber(lines.back())).epsilon(1e-6));
  CHECK(lastNumber(lines.back()) > 0.5);
  CHECK(contains(toolkit.frame(window), "depth " + lines.back().substr(depthKey.size())));
  states.push_back(state());

  // The rate dragged down, a drag of its own.
  at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1);
  from = mix.sent().size();
  mix.drag({across(at.rate, 0.5f), across(at.rate, 0.4f), across(at.rate, 0.3f)});
  lines = since(from);
  REQUIRE_FALSE(lines.empty());
  for (const auto& line : lines)
    CHECK_MESSAGE(startsWith(line, "gesture mod-" + number + "-2 set " + bass +
                                       " pan.mod1.rate "),
                  line);
  CHECK(*controlOf(mix.console, 0, "pan.mod1.rate").value < 1);
  states.push_back(state());

  // The wave chosen from its list.
  at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1);
  toolkit.click(window, centre(at.wave), middle(at.wave));
  toolkit.clickItem(window, "##Combo_00", "Square");
  mix.finish();
  CHECK(mix.sent().back() == "mod wave " + bass + " pan 1 square");
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).wave == "square");
  CHECK(contains(toolkit.frame(window), "Square"));
  states.push_back(state());

  // The follower's attack and release, each a drag of its own.
  at = modulatorAt(toolkit, window, mix.console, 0, "volume", 1);
  from = mix.sent().size();
  mix.drag({across(at.attack, 0.5f), across(at.attack, 0.6f)});
  lines = since(from);
  REQUIRE_FALSE(lines.empty());
  for (const auto& line : lines)
    CHECK_MESSAGE(startsWith(line, "gesture mod-" + number + "-3 mod attack " + bass +
                                       " volume 1 "),
                  line);
  CHECK(controlOf(mix.console, 0, "volume").modulators[0].attack ==
        doctest::Approx(lastNumber(lines.back())));
  states.push_back(state());
  at = modulatorAt(toolkit, window, mix.console, 0, "volume", 1);
  from = mix.sent().size();
  mix.drag({across(at.release, 0.3f), across(at.release, 0.2f)});
  lines = since(from);
  REQUIRE_FALSE(lines.empty());
  for (const auto& line : lines)
    CHECK_MESSAGE(startsWith(line, "gesture mod-" + number + "-4 mod release " + bass +
                                       " volume 1 "),
                  line);
  CHECK(controlOf(mix.console, 0, "volume").modulators[0].release ==
        doctest::Approx(lastNumber(lines.back())));
  states.push_back(state());

  // The depth is a control: its slider's menu gives it a lane.
  at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1);
  toolkit.rightClick(window, centre(at.depth), middle(at.depth));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane add " + bass + " pan.mod1.depth");
  states.push_back(state());
  CHECK(states.back().depthLane);

  // The LFO's menu, on its row's header, removes it, its depth's lane with it.
  const auto header = modulatorHeader(toolkit, window, mix.console, 0, "pan", 1);
  toolkit.rightClick(window, header.x, header.y);
  CHECK(contains(toolkit.frame(window), "pan.mod1 LFO"));
  toolkit.clickMenuItem(window, "##arrangement", "##modulator menu", "Remove");
  mix.finish();
  CHECK(mix.sent().back() == "mod remove " + bass + " pan 1");
  states.push_back(state());
  CHECK(states.back().lfos == 0);
  CHECK_FALSE(findControl(mix.console, 0, "pan.mod1.depth"));

  // Ctrl+Z takes each gesture back in turn.
  for (std::size_t step = states.size() - 1; step > 0; --step) {
    toolkit.key(window, ImGuiKey_Z, true);
    mix.finish();
    CHECK(mix.sent().back() == "undo");
    CHECK_MESSAGE(state() == states[step - 1], "undoing step " << step);
  }
}

TEST_CASE("a modulator's slider reads the value the project holds, and the value it "
          "sends while it is dragged") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto reading = [&](const std::string& words) {
    return inBraces(toolkit.frame(window), words);
  };
  const std::string bend = "instrument.pitch-bend";
  const std::string depth = bend + ".mod2.depth";
  const std::string line =
      "gesture mod-" + mix.number(0) + "-2 set " + bass + ' ' + depth + ' ';
  // A modulator added to a pitch bend, at a depth its slider's steps of 100 pass
  // by, and no other slider's: the soundfont track's own stands at 8192.
  mix.run("mod add " + bass + ' ' + bend + " controller cc1");
  mix.run("set " + bass + ' ' + depth + " 8190");
  REQUIRE(*controlOf(mix.console, 0, depth).value == 8190);
  CHECK(reading("depth 8190") == 1);
  CHECK(reading("depth 8200") == 0);

  // Pressed where it stands and let go, it reads 8190 throughout and sends
  // nothing.
  const std::size_t before = mix.sent().size();
  const auto at = modulatorAt(toolkit, window, mix.console, 0, bend, 2).depth;
  const auto scale = daw_gui::depthScale(controlOf(mix.console, 0, bend),
                                         controlOf(mix.console, 0, depth));
  const float grab = grabX(at, scale, 8190);
  toolkit.press(window, grab, middle(at));
  REQUIRE(window.modulators().drag().busy());
  CHECK(reading("depth 8190") == 1);
  CHECK(reading("depth 8200") == 0);
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().size() == before);
  pause(toolkit, window);

  // Dragged, it reads the value of the last line it sent, held and let go.
  toolkit.press(window, grab, middle(at));
  toolkit.move(window, grab - 30, middle(at));
  mix.finish();
  REQUIRE(mix.sent().size() > before);
  REQUIRE_MESSAGE(startsWith(mix.sent().back(), line), mix.sent().back());
  const std::string word = mix.sent().back().substr(line.size());
  CHECK(std::fmod(lastNumber(mix.sent().back()), 100) == 0);
  CHECK(reading("depth " + word) == 1);
  CHECK(reading("depth 8190") == 0);
  toolkit.release(window);
  mix.finish();
  CHECK(reading("depth " + word) == 1);
  mix.run("undo");
  CHECK(reading("depth 8190") == 1);

  // A depth typed between two of its slider's tenths, and a depth lane's value
  // at the playhead, each read to the tenths it is dragged in.
  mix.run("mod add " + bass + " volume lfo");
  mix.run("set " + bass + " volume.mod1.depth -6.04");
  CHECK(reading("depth -6 dB") == 1);
  CHECK(reading("depth -6.04 dB") == 0);
  mix.run("lane add " + bass + " volume.mod1.depth");
  mix.run("point move " + bass + " volume.mod1.depth 1 1:1 -4.73958");
  CHECK(reading("depth -4.7 dB") == 1);
  CHECK(reading("depth -4.73958 dB") == 0);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("a press on a modulator's slider moves nothing until the pointer is dragged") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("mod add " + bass + " pan lfo");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  const auto at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1).depth;
  // Where the slider's grab is drawn while it is held: the middle of its box.
  const auto grab = [&]() -> float {
    toolkit.frame(window);
    const auto held = filledIn(drawnBy("##arrangement"),
                               ImGui::GetColorU32(ImGuiCol_SliderGrabActive));
    REQUIRE(held.size() == 1);
    return (held[0][0] + held[0][2]) / 2;
  };
  const auto scale = daw_gui::depthScale(controlOf(mix.console, 0, "pan"),
                                         controlOf(mix.console, 0, "pan.mod1.depth"));
  const auto place = [&](double depth) { return grabX(at, scale, depth); };

  // Pressed far from its grab, and moved no further than a double click's two
  // clicks may lie apart: it stays.
  const std::size_t before = mix.sent().size();
  const float away = place(-1);
  toolkit.press(window, away, middle(at));
  mix.finish();
  CHECK(std::abs(grab() - place(0.5)) <= 1.5f);
  CHECK(inBraces(toolkit.frame(window), "depth 0.5") == 1);
  toolkit.move(window, away + 5, middle(at));
  mix.finish();
  CHECK(std::abs(grab() - place(0.5)) <= 1.5f);
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().size() == before);
  CHECK(inBraces(toolkit.frame(window), "depth 0.5") == 1);

  // Dragged, it goes to the pointer.
  pause(toolkit, window);
  toolkit.press(window, away, middle(at));
  toolkit.move(window, away + 8, middle(at));
  mix.finish();
  CHECK(std::abs(grab() - (away + 8)) <= 1.5f);
  // Back where it was pressed, it still follows.
  toolkit.move(window, away, middle(at));
  mix.finish();
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().size() > before);
  CHECK(std::abs(*controlOf(mix.console, 0, "pan.mod1.depth").value + 1) < 0.05);
  mix.run("undo");
  CHECK(*controlOf(mix.console, 0, "pan.mod1.depth").value == 0.5);
}

TEST_CASE("a double click on a modulator's slider opens it for typing: the number goes "
          "out as typed, in one line") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const std::string bend = "instrument.pitch-bend";
  mix.run("mod add " + bass + ' ' + bend + " controller cc1");
  mix.run("set " + bass + ' ' + bend + ".mod2.depth 8300");
  mix.run("mod add " + bass + " pan lfo");
  mix.run("mod add " + bass + " volume follower");
  // Double-clicks a slider away from its grab, which sends nothing.
  const auto open = [&](const daw_gui::Area& slider) {
    const std::size_t before = mix.sent().size();
    toolkit.doubleClick(window, across(slider, 0.1f).x, middle(slider));
    mix.finish();
    CHECK(mix.sent().size() == before);
  };
  // Types over what the field holds, then Enter: one line.
  const auto type = [&](const std::string& number) {
    const std::size_t before = mix.sent().size();
    toolkit.retype(window, number);
    mix.finish();
    REQUIRE(mix.sent().size() == before + 1);
    return mix.sent().back();
  };
  const auto at = [&](const std::string& control, std::size_t number) {
    return modulatorAt(toolkit, window, mix.console, 0, control, number);
  };

  // A pitch bend's depth, off its slider's steps of 100: exactly 8192 again.
  open(at(bend, 2).depth);
  CHECK(inBraces(toolkit.frame(window), "8300") == 1);
  CHECK(inBraces(toolkit.frame(window), "depth 8300") == 0);
  CHECK(type("8192") == "set " + bass + ' ' + bend + ".mod2.depth 8192");
  CHECK(*controlOf(mix.console, 0, bend + ".mod2.depth").value == 8192);
  CHECK(inBraces(toolkit.frame(window), "8192") == 0);
  // One step of undo.
  mix.run("undo");
  CHECK(*controlOf(mix.console, 0, bend + ".mod2.depth").value == 8300);

  // A rate and a follower's times, each as typed, finer than a drag sends.
  open(at("pan", 1).rate);
  CHECK(type("0.33333") == "set " + bass + " pan.mod1.rate 0.33333");
  open(at("volume", 1).attack);
  CHECK(type("12.345") == "mod attack " + bass + " volume 1 12.345");
  open(at("volume", 1).release);
  CHECK(type("1234.5") == "mod release " + bass + " volume 1 1234.5");
  CHECK(controlOf(mix.console, 0, "volume").modulators[0].release == 1234.5);
  // The unit it reads with may follow the number, and the line holds the number alone.
  open(at("volume", 1).depth);
  CHECK(type("-6 dB") == "set " + bass + " volume.mod1.depth -6");
  open(at("volume", 1).depth);
  CHECK(type("-4.5DB") == "set " + bass + " volume.mod1.depth -4.5");
  open(at("volume", 1).attack);
  CHECK(type("20 ms") == "mod attack " + bass + " volume 1 20");
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  // It reads to the tenths it is dragged in, and opens with the value it holds.
  mix.run("set " + bass + " volume.mod1.depth -6.04");
  CHECK(inBraces(toolkit.frame(window), "depth -6 dB") == 1);
  open(at("volume", 1).depth);
  CHECK(inBraces(toolkit.frame(window), "-6.04") == 1);
  toolkit.key(window, ImGuiKey_Escape);
  // A pan's depth has no unit: one typed is the session's to refuse.
  open(at("pan", 1).depth);
  CHECK(type("0.5 dB") == "set " + bass + " pan.mod1.depth 0.5 dB");
  CHECK(mix.console.entries().back().failed);

  // The number it reads, typed again, is exactly that, though the project holds one
  // that only reads so; blanks around it are left out.
  mix.run("set " + bass + " pan.mod1.depth 1.2000004");
  CHECK(inBraces(toolkit.frame(window), "depth 1.2") == 1);
  open(at("pan", 1).depth);
  CHECK(type(" 1.2 ") == "set " + bass + " pan.mod1.depth 1.2");
  CHECK(*controlOf(mix.console, 0, "pan.mod1.depth").value == 1.2f);
  // The largest numbers a depth takes leave its slider standing.
  open(at("pan", 1).depth);
  CHECK(type("2e38") == "set " + bass + " pan.mod1.depth 2e38");
  CHECK_FALSE(mix.console.entries().back().failed);
  toolkit.frame(window);
  mix.run("set " + bass + " pan.mod1.depth 0");

  // Escape, nothing typed and a field entered as it opened send nothing, and the
  // slider is back.
  const std::size_t before = mix.sent().size();
  open(at("pan", 1).depth);
  toolkit.characters(window, "1.5");
  toolkit.key(window, ImGuiKey_Escape);
  CHECK(inBraces(toolkit.frame(window), "depth 0") == 1);
  open(at("pan", 1).depth);
  toolkit.key(window, ImGuiKey_Enter);
  open(at("pan", 1).depth);
  toolkit.key(window, ImGuiKey_Delete);
  toolkit.key(window, ImGuiKey_Enter);
  mix.finish();
  CHECK(mix.sent().size() == before);
  CHECK(inBraces(toolkit.frame(window), "depth 0") == 1);

  // A click elsewhere sends what was typed, as the window's other fields do.
  open(at("pan", 1).depth);
  toolkit.characters(window, "1.5");
  const auto header = modulatorHeader(toolkit, window, mix.console, 0, "pan", 1);
  toolkit.click(window, header.x, header.y);
  mix.finish();
  CHECK(mix.sent().size() == before + 1);
  CHECK(mix.sent().back() == "set " + bass + " pan.mod1.depth 1.5");
  // So does a press that lands on a fader, which waits for that line as any press
  // does.
  open(at("pan", 1).depth);
  toolkit.characters(window, "1.25");
  mix.console.hold(true);
  toolkit.press(window, across(mix.header(0).volume, 0.2f).x,
                middle(mix.header(0).volume));
  mix.console.hold(false);
  mix.finish();
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().size() == before + 2);
  CHECK(mix.sent().back() == "set " + bass + " pan.mod1.depth 1.25");
  mix.run("undo");

  // What is no number, or out of range, is the session's refusal, whole as it
  // was typed, and changes nothing.
  open(at("pan", 1).depth);
  CHECK(type("0,5") == "set " + bass + " pan.mod1.depth 0,5");
  CHECK(mix.console.entries().back().failed);
  open(at("pan", 1).depth);
  CHECK(type("%s%s") == "set " + bass + " pan.mod1.depth %s%s");
  CHECK(mix.console.entries().back().failed);
  open(at("pan", 1).rate);
  CHECK(type("40") == "set " + bass + " pan.mod1.rate 40");
  CHECK(mix.console.entries().back().failed);
  CHECK(*controlOf(mix.console, 0, "pan.mod1.depth").value == 1.5);
  CHECK(inBraces(toolkit.frame(window), "depth 1.5") == 1);

  // Typed and entered, the slider reads the number from the key on, while its
  // line waits and after.
  open(at("pan", 1).depth);
  toolkit.key(window, ImGuiKey_A, true);
  toolkit.characters(window, "-0.75");
  mix.console.hold(true);
  enterAndWatch(toolkit, window, mix.console, [&](const std::string& drawn) {
    CHECK(inBraces(drawn, "depth -0.75") + inBraces(drawn, "-0.75") == 1);
    CHECK(inBraces(drawn, "depth 1.5") == 0);
  });
  CHECK(inBraces(toolkit.frame(window), "depth -0.75") == 1);

  // Silence is a volume's alone: a depth keeps reading what it did until it is refused.
  open(at("pan", 1).depth);
  toolkit.characters(window, "-inf");
  mix.console.hold(true);
  toolkit.key(window, ImGuiKey_Enter);
  CHECK(inBraces(toolkit.frame(window), "depth -0.75") == 1);
  mix.console.hold(false);
  mix.finish();
  CHECK(mix.console.entries().back().failed);

  // Typed over a lane that plays, it is a hand's: the lane is overridden.
  mix.run("lane add " + bass + " pan.mod1.depth");
  open(at("pan", 1).depth);
  type("0.25");
  CHECK(controlOf(mix.console, 0, "pan.mod1.depth").lane->overridden);
  CHECK(inBraces(toolkit.frame(window), "depth 0.25") == 1);

  // A modulator gone while its slider is open takes the field with it, and what
  // was typed.
  open(at("pan", 1).depth);
  toolkit.characters(window, "1");
  CHECK(inBraces(toolkit.frame(window), "1") == 1);
  mix.run("mod remove " + bass + " pan 1");
  CHECK(inBraces(toolkit.frame(window), "1") == 0);
  mix.run("undo");
  CHECK(inBraces(toolkit.frame(window), "depth 0.25") == 1);
  CHECK(mix.sent().back() == "undo");
}

namespace {

// One of a track's faders as the window draws it: its volume or its pan, in the
// track's header or in its strip in the mixer pane, where the volume's stands.
struct FaderAt {
  std::string name;
  bool volume;
  daw_gui::Area area;
  bool standing;
  // The toolkit window that draws it.
  const char* drawnIn;

  // The middle of its grab when it stands at `value`, `further` pixels on along
  // it, towards its higher end.
  ImVec2 at(double value, float further = 0) const {
    const daw_gui::SliderScale scale{volume ? -60.0 : -1.0, volume ? 6.0 : 1.0};
    if (!standing) return {grabX(area, scale, value) + further, middle(area)};
    const daw_gui::Area lying{0, 0, area.height, area.width};
    return {centre(area), area.y + area.height - grabX(lying, scale, value) - further};
  }
  // Where along it a point lies.
  float along(ImVec2 point) const { return standing ? point.y : point.x; }
};

// The four faders of the track in `row`, with the mixer pane open.
std::vector<FaderAt> fadersOf(const Mix& mix, std::size_t row) {
  const auto header = mix.header(row);
  const auto strip = mix.strip(row).controls;
  return {{"the header's volume", true, header.volume, false, "##arrangement"},
          {"the header's pan", false, header.pan, false, "##arrangement"},
          {"the strip's volume", true, strip.volume, true, "##bottom/##mixer"},
          {"the strip's pan", false, strip.pan, false, "##bottom/##mixer"}};
}

} // namespace

TEST_CASE("a press on a fader moves nothing until the pointer is dragged") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.openMixer();
  const auto bass = modular::daw::idText(mix.track(0).id);
  // Between the steps a drag sends.
  mix.run("track volume " + bass + " -6.04");
  mix.run("track pan " + bass + " -0.504");
  for (const FaderAt& fader : fadersOf(mix, 0)) {
    CAPTURE(fader.name);
    const double held = fader.volume ? -6.04 : -0.504;
    const double there = fader.volume ? -50 : 0.5;
    const double within = fader.volume ? 3 : 0.08;
    const auto value = [&] {
      return fader.volume ? mix.track(0).volume : mix.track(0).pan;
    };
    // Where its grab is drawn while it is held.
    const auto grab = [&]() -> float {
      toolkit.frame(window);
      const auto drawn = filledIn(drawnBy(fader.drawnIn),
                                  ImGui::GetColorU32(ImGuiCol_SliderGrabActive));
      REQUIRE(drawn.size() == 1);
      return fader.along({(drawn[0][0] + drawn[0][2]) / 2,
                          (drawn[0][1] + drawn[0][3]) / 2});
    };
    const auto move = [&](ImVec2 to) {
      toolkit.move(window, to.x, to.y);
      mix.finish();
    };

    // Pressed far from its grab, and moved no further than a double click's two
    // clicks may lie apart: it stays, and reads what it did.
    const std::size_t before = mix.sent().size();
    const ImVec2 away = fader.at(there);
    pause(toolkit, window);
    toolkit.press(window, away.x, away.y);
    mix.finish();
    CHECK(std::abs(grab() - fader.along(fader.at(held))) <= 1.5f);
    move(fader.at(there, 5));
    CHECK(std::abs(grab() - fader.along(fader.at(held))) <= 1.5f);
    CHECK(inBraces(toolkit.frame(window), "-6.0 dB") == 1);
    CHECK(inBraces(toolkit.frame(window), "L50") == 2);
    toolkit.release(window);
    mix.finish();
    CHECK(mix.sent().size() == before);
    CHECK(value() == doctest::Approx(held));

    // Dragged, it goes to the pointer, and follows it back to where it was
    // pressed.
    pause(toolkit, window);
    toolkit.press(window, away.x, away.y);
    move(fader.at(there, 8));
    CHECK(std::abs(grab() - fader.along(fader.at(there, 8))) <= 1.5f);
    move(away);
    toolkit.release(window);
    mix.finish();
    CHECK(mix.sent().size() > before);
    CHECK(std::abs(value() - there) < within);
    mix.run("undo");
    CHECK(value() == doctest::Approx(held));
  }
}

TEST_CASE("a double click on a fader opens it for typing: the value typed goes out in "
          "one line") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.openMixer();
  const auto bass = modular::daw::idText(mix.track(0).id);
  const std::string volumeIs = "track volume " + bass + ' ';
  const std::string panIs = "track pan " + bass + ' ';
  const auto faders = fadersOf(mix, 0);
  const FaderAt& volume = faders[0];
  const FaderAt& pan = faders[1];
  // Double-clicks a fader away from its grab, which sends nothing.
  const auto open = [&](const FaderAt& fader) {
    const std::size_t before = mix.sent().size();
    const ImVec2 at = fader.at(fader.volume ? -50 : 0.5);
    pause(toolkit, window);
    toolkit.doubleClick(window, at.x, at.y);
    mix.finish();
    CHECK(mix.sent().size() == before);
  };
  // Types over what the field holds, then Enter: one line.
  const auto type = [&](const std::string& words) {
    const std::size_t before = mix.sent().size();
    toolkit.retype(window, words);
    mix.finish();
    REQUIRE(mix.sent().size() == before + 1);
    return mix.sent().back();
  };
  const auto refused = [&] { return mix.console.entries().back().failed; };

  // Each of the four opens, alone, with the value the project holds, off the
  // steps a drag sends; what is typed goes out as it was typed, and the project
  // holds it. One step of undo.
  mix.run(volumeIs + "-6.04");
  mix.run(panIs + "-0.504");
  for (const FaderAt& fader : faders) {
    CAPTURE(fader.name);
    const std::string opened = fader.volume ? "-6.04" : "L50.4";
    const std::string typed = fader.volume ? "-7.26" : "-0.123";
    const auto value = [&] {
      return fader.volume ? mix.track(0).volume : mix.track(0).pan;
    };
    CHECK(inBraces(toolkit.frame(window), opened) == 0);
    open(fader);
    CHECK(inBraces(toolkit.frame(window), opened) == 1);
    CHECK(type(typed) == (fader.volume ? volumeIs : panIs) + typed);
    CHECK_FALSE(refused());
    CHECK(value() == doctest::Approx(std::stod(typed)));
    CHECK(inBraces(toolkit.frame(window), typed) == 0);
    mix.run("undo");
    CHECK(value() == doctest::Approx(std::stod(opened[0] == 'L' ? "-0.504" : opened)));
  }
  // At rest a fader reads as it did, to a tenth and a hundredth.
  CHECK(inBraces(toolkit.frame(window), "-6.0 dB") == 1);
  CHECK(inBraces(toolkit.frame(window), "L50") == 2);

  // Silence, typed, read and left alone.
  open(volume);
  CHECK(type("-inf") == volumeIs + "-inf");
  CHECK(mix.track(0).volume < -1000);
  CHECK(inBraces(toolkit.frame(window), "-inf dB") == 1);
  std::size_t before = mix.sent().size();
  open(volume);
  CHECK(inBraces(toolkit.frame(window), "-inf") == 1);
  toolkit.key(window, ImGuiKey_Enter);
  mix.finish();
  CHECK(mix.sent().size() == before);
  // With its unit, as a header reads it, a volume goes out as its number.
  const std::pair<std::string, std::string> withUnit[] = {
      {"-4.5 dB", "-4.5"}, {"-INF db", "-inf"}, {"-3dB", "-3"}};
  for (const auto& [typed, word] : withUnit) {
    CAPTURE(typed);
    open(volume);
    CHECK(type(typed) == volumeIs + word);
    CHECK_FALSE(refused());
  }
  CHECK(mix.track(0).volume == doctest::Approx(-3));

  // A pan takes back what it reads, a side and how far, and the centre; the line
  // holds the number the command takes.
  open(pan);
  CHECK(type("R25") == panIs + "0.25");
  CHECK(mix.track(0).pan == 0.25);
  CHECK(inBraces(toolkit.frame(window), "R25") == 2);
  open(pan);
  CHECK(type("l 33.3") == panIs + "-0.333");
  open(pan);
  CHECK(inBraces(toolkit.frame(window), "L33.3") == 1);
  CHECK(type("C") == panIs + "0");
  CHECK(mix.track(0).pan == 0);
  // The field in the header, the strip's fader, and the other track's two.
  open(pan);
  CHECK(inBraces(toolkit.frame(window), "C") == 4);
  toolkit.key(window, ImGuiKey_Escape);
  CHECK(inBraces(toolkit.frame(window), "C") == 4);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);

  // Escape, nothing typed and a field entered as it opened send nothing, and the
  // fader is back.
  before = mix.sent().size();
  open(volume);
  toolkit.characters(window, "-9");
  toolkit.key(window, ImGuiKey_Escape);
  CHECK(inBraces(toolkit.frame(window), "-3.0 dB") == 1);
  open(volume);
  toolkit.key(window, ImGuiKey_Enter);
  open(volume);
  toolkit.key(window, ImGuiKey_Delete);
  toolkit.key(window, ImGuiKey_Enter);
  mix.finish();
  CHECK(mix.sent().size() == before);
  CHECK(inBraces(toolkit.frame(window), "-3.0 dB") == 1);

  // A click elsewhere sends what was typed.
  open(faders[2]);
  toolkit.characters(window, "-4.5");
  const auto lane = daw_gui::rowArea(window.arrangement(), 1);
  toolkit.click(window, lane.x + lane.width - 20, middle(lane));
  mix.finish();
  CHECK(mix.sent().size() == before + 1);
  CHECK(mix.sent().back() == volumeIs + "-4.5");

  // What is no value, or out of range, is the session's refusal and changes
  // nothing.
  for (const char* words : {"7", "0,5", "%s%s", "loud"}) {
    open(volume);
    CHECK(type(words) == volumeIs + words);
    CHECK_MESSAGE(refused(), words);
  }
  for (const char* words : {"50", "L-5", "Left", "R"}) {
    open(pan);
    CHECK(type(words) == panIs + words);
    CHECK_MESSAGE(refused(), words);
  }
  open(pan);
  CHECK(type("L150") == panIs + "-1.5");
  CHECK(refused());
  CHECK(mix.track(0).volume == -4.5);
  CHECK(mix.track(0).pan == 0);

  // Typed and entered, the fader reads the value from the key on, in the header
  // and in the strip, while its line waits and after.
  open(volume);
  toolkit.characters(window, "-12.34");
  mix.console.hold(true);
  enterAndWatch(toolkit, window, mix.console, [&](const std::string& drawn) {
    CHECK(inBraces(drawn, "-12.3 dB") + inBraces(drawn, "-12.34") == 1);
    CHECK_FALSE(contains(drawn, "-4.5"));
  });
  CHECK(inBraces(toolkit.frame(window), "-12.3 dB") == 1);

  // Typed over a lane that plays, it is a hand's: the lane is overridden. The
  // fader opens with the lane's value, which it shows.
  mix.run("lane add " + bass + " volume");
  mix.run("point move " + bass + " volume 1 1:1 -20.25");
  open(volume);
  CHECK(inBraces(toolkit.frame(window), "-20.25") == 1);
  CHECK(type("-9.5") == volumeIs + "-9.5");
  CHECK(controlOf(mix.console, 0, "volume").lane->overridden);
  CHECK(inBraces(toolkit.frame(window), "-9.5 dB") == 1);

  // A track gone while its fader is open takes the field with it, and what was
  // typed.
  open(volume);
  toolkit.characters(window, "-1.25");
  CHECK(inBraces(toolkit.frame(window), "-1.25") == 1);
  mix.run("track remove " + bass);
  CHECK(inBraces(toolkit.frame(window), "-1.25") == 0);
  toolkit.key(window, ImGuiKey_Enter);
  mix.finish();
  CHECK(mix.sent().back() == "track remove " + bass);
}

TEST_CASE("a press that ends the typing in a fader or a slider sends what was typed and "
          "moves nothing, wherever it lands") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.openMixer();
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto keys = modular::daw::idText(mix.track(1).id);
  mix.run("mod add " + bass + " pan lfo");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  // Where each is double-clicked and pressed, and its line up to the value.
  struct Place {
    std::string name;
    ImVec2 at;
    ImVec2 further;
    std::string line;
  };
  std::vector<Place> places;
  // The modulator's row has moved the next header down.
  toolkit.frame(window);
  for (const std::size_t row : {0u, 1u})
    for (const FaderAt& fader : fadersOf(mix, row)) {
      const double value = fader.volume ? -30 : 0.2;
      places.push_back({fader.name + (row ? " of Keys" : " of Bass"),
                        fader.at(value), fader.at(value, 20),
                        (fader.volume ? "track volume " : "track pan ") +
                            (row ? keys : bass) + ' '});
    }
  const auto depth = modulatorAt(toolkit, window, mix.console, 0, "pan", 1).depth;
  places.push_back({"the depth", across(depth, 0.3f), across(depth, 0.5f),
                    "set " + bass + " pan.mod1.depth "});
  const auto open = [&](const Place& place) {
    pause(toolkit, window);
    toolkit.doubleClick(window, place.at.x, place.at.y);
    mix.finish();
  };
  const auto pressAndDrag = [&](const Place& place) {
    toolkit.press(window, place.at.x, place.at.y);
    mix.finish();
    toolkit.move(window, place.further.x, place.further.y);
    mix.finish();
    toolkit.release(window);
    mix.finish();
  };
  for (const Place& typed : places)
    for (const Place& pressed : places) {
      if (&typed == &pressed) continue;
      CAPTURE(typed.name);
      CAPTURE(pressed.name);
      const std::size_t before = mix.sent().size();
      open(typed);
      toolkit.characters(window, "0.25");
      pressAndDrag(pressed);
      REQUIRE(mix.sent().size() == before + 1);
      CHECK(mix.sent().back() == typed.line + "0.25");
      CHECK_FALSE(mix.console.entries().back().failed);
      mix.run("undo");
    }
  // With nothing typed there is nothing to send, and the press is the fader's or
  // the slider's own.
  for (const Place& opened : places)
    for (const Place& pressed : places) {
      if (&opened == &pressed) continue;
      CAPTURE(opened.name);
      CAPTURE(pressed.name);
      const std::size_t before = mix.sent().size();
      open(opened);
      pressAndDrag(pressed);
      REQUIRE(mix.sent().size() > before);
      CHECK(startsWith(mix.sent().back(), "gesture "));
      CHECK(contains(mix.sent().back(), ' ' + pressed.line));
      mix.run("undo");
    }
}

TEST_CASE("a click on Play that ends the typing in a fader or a slider sends what was "
          "typed and plays") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.openMixer();
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("mod add " + bass + " pan lfo");
  const ImVec2 play = toolkit.find(window, "##transport", "Play");
  const auto depth = modulatorAt(toolkit, window, mix.console, 0, "pan", 1).depth;
  const auto faders = fadersOf(mix, 0);
  const std::vector<std::pair<ImVec2, std::string>> places{
      {faders[0].at(-50), "track volume " + bass + ' '},
      {faders[2].at(-50), "track volume " + bass + ' '},
      {across(depth, 0.1f), "set " + bass + " pan.mod1.depth "}};
  for (const auto& [at, head] : places) {
    CAPTURE(head);
    pause(toolkit, window);
    toolkit.doubleClick(window, at.x, at.y);
    mix.finish();
    toolkit.characters(window, "0.25");
    const std::size_t before = mix.sent().size();
    // A person's click outlasts the line: it has run by the frame after the press.
    toolkit.move(window, play.x, play.y);
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    toolkit.frame(window);
    mix.console.finish();
    toolkit.release(window);
    mix.finish();
    REQUIRE(mix.sent().size() == before + 2);
    CHECK(mix.sent()[before] == head + "0.25");
    CHECK(mix.sent().back() == "play");
    mix.run("stop");
    mix.run("undo");
  }
}

TEST_CASE("a strip scrolled out of sight takes what was being typed in its fader along") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  addTracks(mix.console, mix.folder, 20);
  toolkit.settle(window);
  mix.openMixer();
  const FaderAt fader = fadersOf(mix, 0)[3];
  const ImVec2 at = fader.at(0.5);
  toolkit.doubleClick(window, at.x, at.y);
  mix.finish();
  toolkit.characters(window, "L25");
  REQUIRE(inBraces(toolkit.frame(window), "L25") == 1);
  const std::size_t before = mix.sent().size();
  const auto& name = mix.strip(2).name;
  for (int turn = 0; turn < 10; ++turn)
    toolkit.swipe(window, centre(name), middle(name), -1);
  toolkit.key(window, ImGuiKey_Enter);
  for (int turn = 0; turn < 10; ++turn)
    toolkit.swipe(window, centre(name), middle(name), 1);
  mix.finish();
  CHECK(mix.sent().size() == before);
  CHECK(inBraces(toolkit.frame(window), "L25") == 0);
}

TEST_CASE("faders and the mute button move with their lanes while the song plays, with "
          "their modulation range drawn around them, and a hand overrides them") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("track volume " + bass + " -1");
  // A volume lane holding -12 dB for bar 1, then -3 dB.
  mix.run("lane add " + bass + " volume");
  mix.run("point move " + bass + " volume 1 1:1 -12");
  mix.run("point shape " + bass + " volume 1 hold");
  mix.run("point add " + bass + " volume 2:1 -3 hold");
  // Stopped at the song's start, the fader shows the lane there, not the
  // hand-set -1 dB.
  std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "-12.0 dB"));
  CHECK_FALSE(contains(drawn, "-1.0 dB"));

  // Played past bar 2, with a device stepped by hand: the lane's next point.
  mix.run("play");
  REQUIRE(mix.console.view().transport.playing);
  for (int block = 0; block < 200; ++block) REQUIRE(mix.session.step());
  drawn = toolkit.frame(window);
  REQUIRE(*mix.console.view().transport.position > 4);
  CHECK(contains(drawn, "-3.0 dB"));
  CHECK_FALSE(contains(drawn, "-12.0 dB"));

  // An LFO on the volume at 6 dB: its range is drawn across the fader around
  // the lane's -3 dB, from -9 to 3 dB.
  mix.run("mod add " + bass + " volume lfo");
  mix.run("set " + bass + " volume.mod1.depth 6");
  toolkit.frame(window);
  const auto fader = mix.header(0).volume;
  const auto band = daw_gui::rangeBand(fader, runInset(), -60, 6, {-9, 3}, false);
  bool banded = false;
  // Within a pixel and a half: an edge off the pixel grid is found half a pixel
  // inside, and the toolkit places the fader on whole pixels.
  for (const auto& rect : filledIn(drawnBy("##arrangement"), kRangeColour))
    if (std::abs(rect[0] - band.x) <= 1.5f &&
        std::abs(rect[2] - (band.x + band.width)) <= 1.5f)
      banded = true;
  CHECK(banded);

  // The fader dragged: a hand overrides the lane, and the fader shows its
  // hand-set value while the song plays on past the lane's points.
  mix.drag({across(fader, 0.5f), across(fader, 0.6f)});
  REQUIRE(controlOf(mix.console, 0, "volume").lane->overridden);
  const double hand = mix.track(0).volume;
  for (int block = 0; block < 50; ++block) REQUIRE(mix.session.step());
  drawn = toolkit.frame(window);
  CHECK(contains(drawn, daw_gui::volumeText(hand)));
  CHECK_FALSE(contains(drawn, "-3.0 dB"));

  // A mute lane switched on from bar 1: the M shows it lit, so its click sends
  // the opposite, off, which overrides the lane.
  mix.run("lane add " + bass + " mute");
  mix.run("point move " + bass + " mute 1 1:1 on");
  REQUIRE_FALSE(mix.track(0).mute);
  const auto mute = mix.header(0).mute;
  toolkit.click(window, centre(mute), middle(mute));
  mix.finish();
  CHECK(mix.sent().back() == "track mute " + bass + " off");
  CHECK(controlOf(mix.console, 0, "mute").lane->overridden);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

// --- an LFO's curve and settings on its control's row (automation ticket 22) ---------

namespace {

// An LFO's curve, and the band a wave too fast for the pixels sweeps, as
// ModulatorsView.cpp draws them.
constexpr ImU32 kCurveColour = IM_COL32(110, 200, 240, 255);
constexpr ImU32 kSweepColour = IM_COL32(110, 200, 240, 90);

// A control's row under its track, as a frame drawn now shows it, and the scale
// its values lie on.
struct ControlRow {
  daw_gui::Area area;
  daw_gui::LaneScale scale;
};
ControlRow controlRow(Toolkit& toolkit, daw_gui::Window& window, const Console& console,
                      std::size_t row, const std::string& name) {
  toolkit.frame(window);
  const auto& track = console.view().tracks.at(row);
  const auto& rows = window.arrangement().laneRows.at(row);
  for (std::size_t i = 0; i < rows.size(); ++i)
    if (track.controls.at(rows[i]).name == name)
      return {daw_gui::laneRowArea(window.arrangement(), row, i),
              daw_gui::laneScale(track.controls.at(rows[i]))};
  FAIL("no row for " << name);
  return {};
}

// The height the curve was drawn at in the column of pixels at x of the row: the
// mean of the points drawn in its colour there, a line's two edges; none where
// none was drawn.
std::optional<float> curveAt(const daw_gui::Area& row, float x) {
  double sum = 0;
  int count = 0;
  for (const ImDrawVert& point : drawnBy("##arrangement").VtxBuffer) {
    if (point.col != kCurveColour || std::abs(point.pos.x - x) > 0.5f ||
        point.pos.y < row.y || point.pos.y > row.y + row.height)
      continue;
    sum += point.pos.y;
    ++count;
  }
  if (count == 0) return std::nullopt;
  return static_cast<float>(sum / count);
}

// Whether the last frame drew the control's hand-set value across the row: points
// in the lanes' colour at its height, a line's edges, to within a pixel and a half.
bool baseDrawnAt(const ControlRow& row, double value) {
  const float y = daw_gui::valueY(row.scale, row.area, value);
  for (const ImDrawVert& point : drawnBy("##arrangement").VtxBuffer)
    if (point.col == IM_COL32(235, 115, 90, 255) && point.pos.x > row.area.x + 50 &&
        point.pos.y >= row.area.y && point.pos.y <= row.area.y + row.area.height &&
        std::abs(point.pos.y - y) <= 1.5f)
      return true;
  return false;
}

// Checks that the last frame drew the curve in the row at the value expected at a
// beat, to within a pixel and a half.
void checkCurveAt(const daw_gui::Window& window, const ControlRow& row, double beat,
                  double value) {
  const float x = std::round(window.arrangement().timeline.x(beat));
  const auto y = curveAt(row.area, x);
  REQUIRE_MESSAGE(y, "no curve at beat " << beat);
  CHECK_MESSAGE(std::abs(*y - daw_gui::valueY(row.scale, row.area, value)) <= 1.5f,
                "beat " << beat << ": drawn at " << *y << ", " << value << " lies at "
                        << daw_gui::valueY(row.scale, row.area, value));
}

} // namespace

TEST_CASE("a control with an LFO has a row, with a lane or without, and the curve its "
          "LFO makes of it is drawn there over the line it would follow without") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  CHECK(window.arrangement().laneRows.at(0).empty());
  mix.run("mod add " + bass + " pan lfo");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  const std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "no lane"));
  auto row = controlRow(toolkit, window, mix.console, 0, "pan");
  CHECK(row.area.height == window.arrangement().frame.rowHeight);
  // A sine one beat long around the pan's hand-set 0: half right a quarter beat
  // into each beat and half left at three quarters, whatever bar.
  for (const double beat : {0.0, 1.0, 5.0, 20.0}) {
    checkCurveAt(window, row, beat + 0.25, 0.5);
    checkCurveAt(window, row, beat + 0.75, -0.5);
  }
  CHECK(baseDrawnAt(row, 0));
  // A press or a double click on it sends nothing: it has no points.
  const std::size_t sent = mix.sent().size();
  mix.doubleClick(window.arrangement().timeline.x(6), middle(row.area) - 5);
  CHECK(mix.sent().size() == sent);

  // The row's menu is the pan's: it adds a lane, and the curve swings around the
  // lane's line, here moved to 0.25.
  toolkit.rightClick(window, centre(row.area), middle(row.area));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane add " + bass + " pan");
  mix.run("point move " + bass + " pan 1 1:1 0.25");
  CHECK_FALSE(contains(toolkit.frame(window), "no lane"));
  row = controlRow(toolkit, window, mix.console, 0, "pan");
  toolkit.frame(window);
  checkCurveAt(window, row, 2.25, 0.75);
  checkCurveAt(window, row, 2.75, -0.25);
  CHECK_FALSE(baseDrawnAt(row, 0));
  // A hand overrides the lane: around the hand-set value, drawn under the curve.
  mix.run("set " + bass + " pan -0.25");
  toolkit.frame(window);
  checkCurveAt(window, row, 2.25, 0.25);
  checkCurveAt(window, row, 2.75, -0.75);
  CHECK(baseDrawnAt(row, -0.25));
  // Removing the LFO leaves the lane and no curve.
  mix.run("mod remove " + bass + " pan 1");
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0).size() == 1);
  CHECK_FALSE(curveAt(row.area, std::round(window.arrangement().timeline.x(2.25))));
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("an LFO's unit, length and phase are set in its row, a drag one gesture and a "
          "number typed one line, and Ctrl+Z takes each back") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  const auto number = mix.number(0);
  mix.run("mod add " + bass + " pan lfo");
  const auto lfo = [&] { return controlOf(mix.console, 0, "pan").modulators.at(0); };
  struct State {
    std::string length;
    double phase = 0;
    bool operator==(const State&) const = default;
  };
  const auto state = [&] {
    for (const auto& entry : mix.console.entries())
      REQUIRE_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    return State{lfo().lengthWord, lfo().phase};
  };
  std::vector<State> states{state()};
  const auto since = [&](std::size_t from) {
    const Lines all = mix.sent();
    return Lines(all.begin() + static_cast<std::ptrdiff_t>(from), all.end());
  };
  const auto at = [&] { return modulatorAt(toolkit, window, mix.console, 0, "pan", 1); };
  // Double-clicks a slider away from its grab, which sends nothing, then types over
  // what it holds and presses Enter: one line.
  const auto type = [&](const daw_gui::Area& slider, const std::string& text) {
    const std::size_t before = mix.sent().size();
    toolkit.doubleClick(window, across(slider, 0.05f).x, middle(slider));
    mix.finish();
    CHECK(mix.sent().size() == before);
    toolkit.retype(window, text);
    mix.finish();
    REQUIRE(mix.sent().size() == before + 1);
    return mix.sent().back();
  };
  std::string drawn = toolkit.frame(window);
  CHECK(inBraces(drawn, "length 1") == 1);
  CHECK(inBraces(drawn, "phase 0 degrees") == 1);

  // The length dragged longer: a line each time it moves to another listed length,
  // all under one key, the last the length it holds.
  auto slider = at().length;
  std::size_t from = mix.sent().size();
  mix.drag({across(slider, 0.5f), across(slider, 0.7f), across(slider, 0.85f)});
  Lines lines = since(from);
  REQUIRE_FALSE(lines.empty());
  const std::string lengthKey =
      "gesture mod-" + number + "-1 mod length " + bass + " pan 1 ";
  for (const auto& line : lines) CHECK_MESSAGE(startsWith(line, lengthKey), line);
  CHECK(lfo().lengthWord == lines.back().substr(lengthKey.size()));
  CHECK(lfo().lengthUnit == "beats");
  CHECK(lfo().length > 1);
  CHECK(inBraces(toolkit.frame(window), "length " + lfo().lengthWord) == 1);
  states.push_back(state());

  // The phase dragged, by whole degrees.
  slider = at().phase;
  from = mix.sent().size();
  mix.drag({across(slider, 0.3f), across(slider, 0.5f), across(slider, 0.6f)});
  lines = since(from);
  REQUIRE_FALSE(lines.empty());
  const std::string phaseKey =
      "gesture mod-" + number + "-2 mod phase " + bass + " pan 1 ";
  for (const auto& line : lines) CHECK_MESSAGE(startsWith(line, phaseKey), line);
  CHECK(lfo().phase == lastNumber(lines.back()));
  CHECK(lfo().phase == std::round(lfo().phase));
  CHECK(lfo().phase > 0);
  states.push_back(state());

  // Time chosen from the unit's list: a beat, at the song's 128 beats a minute, is
  // 468.75 milliseconds, sent to three figures.
  mix.run("mod length " + bass + " pan 1 1");
  states.push_back(state());
  auto unit = at().unit;
  toolkit.click(window, centre(unit), middle(unit));
  toolkit.clickItem(window, "##Combo_00", "Time");
  mix.finish();
  CHECK(mix.sent().back() == "mod length " + bass + " pan 1 469ms");
  CHECK(lfo().lengthUnit == "ms");
  drawn = toolkit.frame(window);
  CHECK(inBraces(drawn, "length 469ms") == 1);
  CHECK(contains(drawn, "Time"));
  states.push_back(state());

  // A length typed in time: a plain number is milliseconds, and its unit may follow
  // it, as it reads.
  CHECK(type(at().length, "250 ms") == "mod length " + bass + " pan 1 250ms");
  CHECK(inBraces(toolkit.frame(window), "length 250ms") == 1);
  states.push_back(state());
  CHECK(type(at().length, "350") == "mod length " + bass + " pan 1 350ms");
  CHECK(lfo().length == 350);
  states.push_back(state());

  // Beats again: the listed length nearest as long, 0.75 of a beat.
  unit = at().unit;
  toolkit.click(window, centre(unit), middle(unit));
  toolkit.clickItem(window, "##Combo_00", "Beats");
  mix.finish();
  CHECK(mix.sent().back() == "mod length " + bass + " pan 1 1/2.");
  CHECK(lfo().lengthUnit == "beats");
  states.push_back(state());

  // A listed length typed in beats, and a phase typed.
  CHECK(type(at().length, "2t") == "mod length " + bass + " pan 1 2t");
  CHECK(lfo().length == doctest::Approx(4.0 / 3.0));
  states.push_back(state());
  CHECK(type(at().phase, "90") == "mod phase " + bass + " pan 1 90");
  CHECK(lfo().phase == 90);
  states.push_back(state());
  // A phase off its whole degrees reads in them, opens as it is, and takes its unit.
  CHECK(type(at().phase, "45.7") == "mod phase " + bass + " pan 1 45.7");
  CHECK(inBraces(toolkit.frame(window), "phase 46 degrees") == 1);
  CHECK(inBraces(toolkit.frame(window), "phase 45.7 degrees") == 0);
  states.push_back(state());
  slider = at().phase;
  toolkit.doubleClick(window, across(slider, 0.05f).x, middle(slider));
  mix.finish();
  CHECK(inBraces(toolkit.frame(window), "45.7") == 1);
  toolkit.key(window, ImGuiKey_Escape);
  mix.finish();
  pause(toolkit, window);
  CHECK(type(at().phase, "90 degrees") == "mod phase " + bass + " pan 1 90");
  CHECK(lfo().phase == 90);
  states.push_back(state());
  // A length the session refuses is its error and changes nothing.
  type(at().length, "1/3");
  CHECK(mix.console.entries().back().failed);
  CHECK(lfo().lengthWord == "2t");

  // Ctrl+Z takes each gesture back in turn.
  for (std::size_t step = states.size() - 1; step > 0; --step) {
    toolkit.key(window, ImGuiKey_Z, true);
    mix.finish();
    CHECK(mix.sent().back() == "undo");
    CHECK_MESSAGE(lfo().lengthWord == states[step - 1].length, "undoing step " << step);
    CHECK_MESSAGE(lfo().phase == states[step - 1].phase, "undoing step " << step);
  }

  // Its length's, its phase's and its unit's right button open the LFO's menu.
  for (const auto& setting : {at().length, at().phase, at().unit}) {
    toolkit.rightClick(window, centre(setting), middle(setting));
    CHECK(contains(toolkit.frame(window), "pan.mod1 LFO"));
    toolkit.key(window, ImGuiKey_Escape);
  }
}

TEST_CASE("the curve follows a setting dragged or chosen at once, before its line has "
          "run, and a lane's point dragged") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("mod add " + bass + " pan lfo");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  const auto row = controlRow(toolkit, window, mix.console, 0, "pan");
  const auto at = modulatorAt(toolkit, window, mix.console, 0, "pan", 1);

  // A square chosen while the console holds the line: a tenth of a beat into a
  // beat the sine is near 0.29 and the square at 0.5.
  const auto& timeline = window.arrangement().timeline;
  const double drawnAt = timeline.beat(std::round(timeline.x(4.1)));
  checkCurveAt(window, row, 4.1, 0.5 * std::sin(2 * std::numbers::pi * drawnAt));
  mix.console.hold(true);
  toolkit.click(window, centre(at.wave), middle(at.wave));
  toolkit.clickItem(window, "##Combo_00", "Square");
  toolkit.frame(window);
  REQUIRE(mix.console.busy());
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).wave == "sine");
  checkCurveAt(window, row, 4.1, 0.5);
  checkCurveAt(window, row, 4.6, -0.5);
  mix.console.hold(false);
  mix.finish();

  // The phase dragged while the console holds its lines: the square turned by it.
  mix.console.hold(true);
  toolkit.press(window, across(at.phase, 0.02f).x, middle(at.phase));
  toolkit.move(window, across(at.phase, 0.15f).x, middle(at.phase));
  toolkit.move(window, across(at.phase, 0.3f).x, middle(at.phase));
  const auto& drag = window.modulators().drag();
  const daw_gui::SliderTarget phase{daw_gui::SliderTarget::Kind::Phase,
                                    mix.track(0).id, "pan", 1};
  REQUIRE(drag.shows(phase));
  const double degrees = drag.value();
  REQUIRE(degrees > 20);
  REQUIRE(degrees < 160);
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).phase == 0);
  toolkit.frame(window);
  // The square's fall comes `degrees` earlier in each beat.
  const double fall = 0.5 - degrees / 360;
  checkCurveAt(window, row, 4 + fall - 0.05, 0.5);
  checkCurveAt(window, row, 4 + fall + 0.05, -0.5);
  toolkit.release(window);
  mix.console.hold(false);
  // The held line, then a frame that sends the drag's last, and that line.
  mix.finish();
  toolkit.frame(window);
  mix.finish();
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).phase == degrees);
  toolkit.frame(window);
  checkCurveAt(window, row, 4 + fall + 0.05, -0.5);

  // A depth typed while the console holds its line: the swing at once.
  mix.console.hold(true);
  toolkit.doubleClick(window, across(at.depth, 0.05f).x, middle(at.depth));
  toolkit.retype(window, "0.25");
  toolkit.frame(window);
  REQUIRE(mix.console.busy());
  CHECK(*controlOf(mix.console, 0, "pan.mod1.depth").value == 0.5);
  checkCurveAt(window, row, 4 + fall - 0.05, 0.25);
  checkCurveAt(window, row, 4 + fall + 0.05, -0.25);
  mix.console.hold(false);
  mix.finish();

  // The length dragged while the console holds its lines: the square's fall comes
  // half a length after its rise.
  mix.run("mod phase " + bass + " pan 1 0");
  mix.console.hold(true);
  toolkit.press(window, across(at.length, 0.44f).x, middle(at.length));
  toolkit.move(window, across(at.length, 0.6f).x, middle(at.length));
  toolkit.move(window, across(at.length, 0.7f).x, middle(at.length));
  const daw_gui::SliderTarget length{daw_gui::SliderTarget::Kind::Length,
                                     mix.track(0).id, "pan", 1};
  REQUIRE(drag.shows(length));
  const double beats = drag.value();
  REQUIRE(beats > 1.5);
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).length == 1);
  toolkit.frame(window);
  checkCurveAt(window, row, beats * 0.4, 0.25);
  checkCurveAt(window, row, beats * 0.6, -0.25);
  toolkit.release(window);
  mix.console.hold(false);
  mix.finish();
  toolkit.frame(window);
  mix.finish();
  CHECK(controlOf(mix.console, 0, "pan").modulators.at(0).length == beats);

  // A lane's point dragged up: the curve swings around where it is dragged before
  // it is let go.
  mix.run("mod phase " + bass + " pan 1 0");
  mix.run("lane add " + bass + " pan");
  mix.run("mod length " + bass + " pan 1 1");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  const auto lane = laneShown(toolkit, window, mix.console, 0, 0);
  const auto from = spotOf(lane, 1);
  const auto to = inLane(lane, 0, 0.25);
  toolkit.press(window, from.x, from.y);
  toolkit.move(window, from.x, (from.y + to.y) / 2);
  toolkit.move(window, from.x, to.y);
  REQUIRE(window.lanes().drag().shows());
  const double held = window.lanes().drag().preview().points.at(0).value;
  CHECK(held == doctest::Approx(0.25).epsilon(0.05));
  toolkit.frame(window);
  checkCurveAt(window, row, 4.1, held + 0.5);
  checkCurveAt(window, row, 4.6, held - 0.5);
  toolkit.release(window);
  mix.finish();
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("a wave faster than the pixels can show is drawn as the band it sweeps in each "
          "column, and a slower one as a line") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  const auto bass = modular::daw::idText(mix.track(0).id);
  mix.run("mod add " + bass + " pan lfo");
  mix.run("set " + bass + " pan.mod1.depth 0.5");
  // 16 cycles in each triplet eighth: 192 cycles a beat, 8 in each pixel.
  mix.run("set " + bass + " pan.mod1.rate 16");
  mix.run("mod length " + bass + " pan 1 1/8t");
  const auto row = controlRow(toolkit, window, mix.console, 0, "pan");
  toolkit.frame(window);
  std::size_t bands = 0;
  const float top = daw_gui::valueY(row.scale, row.area, 0.5);
  const float foot = daw_gui::valueY(row.scale, row.area, -0.5);
  for (const auto& band : filledIn(drawnBy("##arrangement"), kSweepColour)) {
    if (band[0] < row.area.x || band[0] >= row.area.x + row.area.width ||
        band[1] < row.area.y || band[3] > row.area.y + row.area.height)
      continue;
    // A column a pixel wide, its solid part half a pixel inside each edge.
    ++bands;
    CHECK(band[2] - band[0] <= 1);
    CHECK(std::abs(band[1] - top) <= 1);
    CHECK(std::abs(band[3] - foot) <= 1);
  }
  CHECK(static_cast<float>(bands) >= row.area.width - 2);
  CHECK_FALSE(curveAt(row.area, std::round(centre(row.area))));

  // One cycle in each sixteen beats: a line, and no band.
  mix.run("set " + bass + " pan.mod1.rate 1");
  mix.run("mod length " + bass + " pan 1 16");
  toolkit.frame(window);
  checkCurveAt(window, row, 4, 0.5);
  checkCurveAt(window, row, 12, -0.5);
  for (const auto& band : filledIn(drawnBy("##arrangement"), kSweepColour))
    CHECK_FALSE((band[1] >= row.area.y && band[3] <= row.area.y + row.area.height));
}

TEST_CASE("modulators added and shaped by gestures, replayed from the console by daw_cli "
          "--script, give the same project file and bounce") {
  Studio studio;
  auto& toolkit = studio.toolkit;
  auto& window = studio.window;

  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  REQUIRE(studio.console.view().tracks.size() == 1);
  const auto tone = studio.trackId(0);
  window.drop({studio.riff}, studio.beatX(0.3), studio.rowMiddle(0));
  studio.finish();
  CHECK(studio.last() == "clip import " + tone + ' ' + quoted(studio.riff) + " 1:1");

  // An LFO on the pan from its fader's menu: its depth and rate dragged, its
  // wave chosen.
  const auto pan = studio.header(0).pan;
  toolkit.rightClick(window, centre(pan), middle(pan));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add LFO");
  studio.finish();
  CHECK(studio.last() == "mod add " + tone + " pan lfo");
  auto at = modulatorAt(toolkit, window, studio.console, 0, "pan", 1);
  studio.drag({across(at.depth, 0.5f), across(at.depth, 0.7f), across(at.depth, 0.8f)});
  CHECK(startsWith(studio.last(), "gesture mod-"));
  at = modulatorAt(toolkit, window, studio.console, 0, "pan", 1);
  studio.drag({across(at.rate, 0.5f), across(at.rate, 0.75f)});
  CHECK(startsWith(studio.last(), "gesture mod-"));
  at = modulatorAt(toolkit, window, studio.console, 0, "pan", 1);
  toolkit.click(window, centre(at.wave), middle(at.wave));
  toolkit.clickItem(window, "##Combo_00", "Triangle");
  studio.finish();
  CHECK(studio.last() == "mod wave " + tone + " pan 1 triangle");

  // An envelope follower on the volume, its depth, attack and release dragged.
  const auto volume = studio.header(0).volume;
  toolkit.rightClick(window, centre(volume), middle(volume));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu",
                        "Add envelope follower");
  studio.finish();
  CHECK(studio.last() == "mod add " + tone + " volume follower");
  at = modulatorAt(toolkit, window, studio.console, 0, "volume", 1);
  studio.drag({across(at.depth, 0.5f), across(at.depth, 0.4f)});
  at = modulatorAt(toolkit, window, studio.console, 0, "volume", 1);
  studio.drag({across(at.attack, 0.5f), across(at.attack, 0.3f)});
  at = modulatorAt(toolkit, window, studio.console, 0, "volume", 1);
  studio.drag({across(at.release, 0.5f), across(at.release, 0.7f)});
  CHECK(startsWith(studio.last(), "gesture mod-"));

  // A controller from the list, and removed again by its menu.
  toolkit.rightClick(window, centre(pan), middle(pan));
  clickSubmenuItem(toolkit, window, "##arrangement", "##control menu", "Add controller",
                   "cc11 expression");
  studio.finish();
  CHECK(studio.last() == "mod add " + tone + " pan controller cc11");
  const auto header = modulatorHeader(toolkit, window, studio.console, 0, "pan", 2);
  toolkit.rightClick(window, header.x, header.y);
  toolkit.clickMenuItem(window, "##arrangement", "##modulator menu", "Remove");
  studio.finish();
  CHECK(studio.last() == "mod remove " + tone + " pan 2");

  // The LFO's depth given a lane from its slider's menu, and a point on it.
  at = modulatorAt(toolkit, window, studio.console, 0, "pan", 1);
  toolkit.rightClick(window, centre(at.depth), middle(at.depth));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add " + tone + " pan.mod1.depth");
  const auto& depthControl = controlOf(studio.console, 0, "pan.mod1.depth");
  REQUIRE(depthControl.lane);
  std::size_t lane = 0;
  toolkit.frame(window);
  const auto& laneRows = window.arrangement().laneRows.at(0);
  const auto& controls = studio.track(0).controls;
  while (lane < laneRows.size() && controls.at(laneRows[lane]).name != "pan.mod1.depth")
    ++lane;
  REQUIRE(lane < laneRows.size());
  const auto shown = laneShown(toolkit, window, studio.console, 0, lane);
  const auto point = inLane(shown, 4, 0);
  studio.doubleClick(point.x, point.y);
  CHECK(startsWith(studio.last(), "point add " + tone + " pan.mod1.depth 2:1 "));

  toolkit.key(window, ImGuiKey_S, true);
  studio.finish();
  CHECK(studio.last() == "save " + quoted(studio.project));
  toolkit.clickItem(window, "##transport", "File");
  toolkit.clickMenuItem(window, "##transport", "##file", "Bounce...");
  studio.finish();
  CHECK(studio.last() == "bounce " + quoted(studio.wav));

  const Lines lines = linesOf(studio.console);
  for (const auto& entry : studio.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  const std::string view = studio.session.run("view");
  const auto savedBytes = bytesOf(studio.project);
  const auto bouncedBytes = bytesOf(studio.wav);
  REQUIRE(savedBytes.size() > 100);
  REQUIRE(bouncedBytes.size() > 44 + 4 * 48000);

  std::filesystem::remove(studio.project);
  std::filesystem::remove(studio.wav);
  std::string script;
  for (const std::string& line : lines) script += line + '\n';
  const auto scriptFile = studio.folder.write("modulators.txt", bytesOfText(script));
  const auto out = studio.folder.file("out.txt");
  CHECK(runCli("--script " + quoted(scriptFile), out) == 0);
  const std::string replayed = textOf(out);
  CAPTURE(replayed);
  CHECK(replayed.find("error:") == std::string::npos);
  CHECK(bytesOf(studio.project) == savedBytes);
  CHECK(bytesOf(studio.wav) == bouncedBytes);

  const auto viewFile = studio.folder.write("view.txt", bytesOfText("view\n"));
  const std::string opening =
      "--script " + quoted(viewFile) + ' ' + quoted(studio.project);
  REQUIRE(runCli(opening, out) == 0);
  CHECK(withoutPlayhead(textOf(out), "0") ==
        "opened " + studio.project + '\n' + withoutPlayhead(view, "0"));
}

// --- the tempo lane in the window ---------------------------------------------------

namespace {

// The lanes' colours, as LanesView.cpp draws a lane's points: playing, and
// dimmed while a hand overrides the lane.
constexpr ImU32 kLanePointColour = IM_COL32(235, 115, 90, 255);
constexpr ImU32 kOverriddenPointColour = IM_COL32(150, 150, 150, 120);

// The tempo lane as the window shows it in a frame drawn now, after any line
// that ran.
daw_gui::ShownLane tempoShown(Toolkit& toolkit, daw_gui::Window& window,
                              const Console& console) {
  toolkit.frame(window);
  const auto shown = daw_gui::shownTempoLane(window.arrangement(), console.view());
  REQUIRE(shown);
  return *shown;
}

modular::daw::LaneView tempoLaneOf(const Console& console) {
  const auto& lane = console.view().transport.tempoLane;
  REQUIRE(lane);
  return *lane;
}

// Right-clicks the Tempo field in the transport bar, which opens the tempo's
// menu.
void rightClickTempo(Toolkit& toolkit, daw_gui::Window& window) {
  const ImVec2 at = toolkit.find(window, "##transport", "##tempo");
  toolkit.rightClick(window, at.x, at.y);
}

// Types a tempo into the Tempo field and ends it with Enter.
void typeTempo(Toolkit& toolkit, daw_gui::Window& window, const std::string& tempo) {
  const ImVec2 at = toolkit.find(window, "##transport", "##tempo");
  toolkit.click(window, at.x, at.y);
  toolkit.retype(window, tempo);
}

// Clicks the tempo lane's Re-enable, beside it while a typed tempo overrides it:
// a lane's, with no track.
void clickTempoReenable(Toolkit& toolkit, daw_gui::Window& window) {
  clickLaneButton(toolkit, window, modular::kNoNode, "tempo", "Re-enable");
}

// How many of the lane's points were drawn in the colour inside the tempo lane.
std::size_t pointsDrawnIn(const daw_gui::Window& window, ImU32 colour) {
  const daw_gui::Area& lane = window.arrangement().frame.tempoLane;
  std::size_t count = 0;
  for (const auto& rect : filledIn(drawnBy("##arrangement"), colour)) {
    const float x = (rect[0] + rect[2]) / 2;
    const float y = (rect[1] + rect[3]) / 2;
    if (x >= lane.x && x < lane.x + lane.width && y >= lane.y && y < lane.y + lane.height)
      ++count;
  }
  return count;
}

} // namespace

TEST_CASE("the Tempo field's menu adds the tempo lane under the signature lane, its "
          "name's menu removes it, and Ctrl+Z takes each back") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  toolkit.frame(window);
  const float tracksTop = window.arrangement().frame.lanes.y;
  const float rowHeight = window.arrangement().frame.rowHeight;
  CHECK(window.arrangement().frame.tempoLane.height == 0);

  rightClickTempo(toolkit, window);
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  mix.finish();
  CHECK(mix.sent() == Lines{"lane add tempo"});
  auto lane = tempoLaneOf(mix.console);
  REQUIRE(lane.points.size() == 1);
  CHECK(lane.points[0].value == 128);
  // A lane's row tall under the signature lane, its tempos' span beside it,
  // and the tracks a row lower.
  const std::string drawn = toolkit.frame(window);
  const auto& frame = window.arrangement().frame;
  CHECK(frame.tempoLane.y == frame.signatureLane.y + frame.signatureLane.height);
  CHECK(frame.tempoLane.height == rowHeight);
  CHECK(frame.lanes.y == doctest::Approx(tracksTop + rowHeight));
  CHECK(contains(drawn, "170 bpm"));
  CHECK(contains(drawn, "80 bpm"));
  CHECK(pointsDrawnIn(window, kLanePointColour) == 1);

  // The lane's name opens the tempo's menu too, which has the lane now.
  const auto name = window.arrangement().frame.tempoName;
  toolkit.rightClick(window, name.x + 10, name.y + 6);
  const std::string menu = toolkit.frame(window);
  CHECK(contains(menu, "Re-enable lane"));
  CHECK(contains(menu, "Remove lane"));
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Remove lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane remove tempo");
  CHECK_FALSE(mix.console.view().transport.tempoLane);
  toolkit.frame(window);
  CHECK(window.arrangement().frame.tempoLane.height == 0);
  CHECK(window.arrangement().frame.lanes.y == doctest::Approx(tracksTop));

  // Ctrl+Z puts the lane back, and again takes it away.
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  CHECK(mix.sent().back() == "undo");
  CHECK(mix.console.view().transport.tempoLane);
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  CHECK_FALSE(mix.console.view().transport.tempoLane);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
}

TEST_CASE("tempo points are added, dragged, shaped and removed under the ruler, each by "
          "one line and taken back by Ctrl+Z one gesture at a time") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.run("lane add tempo");
  std::vector<modular::daw::LaneView> states{tempoLaneOf(mix.console)};
  const auto record = [&] {
    for (const auto& entry : mix.console.entries())
      REQUIRE_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    states.push_back(tempoLaneOf(mix.console));
  };

  // One click adds nothing. A double click at bar 8 adds a point there, at the
  // tempo of its height.
  auto lane = tempoShown(toolkit, window, mix.console);
  const std::size_t ran = mix.sent().size();
  mix.drag({inLane(lane, 12, 140)});
  CHECK(mix.sent().size() == ran);
  auto at = inLane(lane, 28.2, 112);
  mix.doubleClick(at.x, at.y);
  CHECK(mix.sent().back() == "point add tempo 8:1 " + wordAt(lane, at.y));
  CHECK(tempoLaneOf(mix.console).points.at(1).value ==
        doctest::Approx(112).epsilon(0.02));
  CHECK(window.lanes().selection().lane() == daw_gui::tempoLaneKey());
  record();

  // Another at bar 9, then dragged half a bar on and slower: previewed, and
  // nothing sent until it is let go.
  lane = tempoShown(toolkit, window, mix.console);
  at = inLane(lane, 32, 100);
  mix.doubleClick(at.x, at.y);
  CHECK(mix.sent().back() == "point add tempo 9:1 " + wordAt(lane, at.y));
  record();
  lane = tempoShown(toolkit, window, mix.console);
  const auto from = spotOf(lane, 3);
  const auto to = inLane(lane, 34, 80);
  const std::size_t before = mix.sent().size();
  toolkit.press(window, from.x, from.y);
  toolkit.move(window, (from.x + to.x) / 2, from.y);
  toolkit.move(window, to.x, to.y);
  CHECK(window.lanes().drag().shows());
  CHECK(window.lanes().drag().lane() == daw_gui::tempoLaneKey());
  CHECK(window.lanes().drag().preview().points.at(2).beat == 34);
  CHECK(mix.sent().size() == before);
  toolkit.release(window);
  mix.finish();
  CHECK(mix.sent().back() == "point move tempo 3 9:3 " +
                                 movedWord(lane, lane.lane.points.at(2), from.y, to.y));
  CHECK(tempoLaneOf(mix.console).points.at(2).beat == 34);
  CHECK(tempoLaneOf(mix.console).points.at(2).value == doctest::Approx(80).epsilon(0.03));
  record();

  // The segment leaving point 2 made a curve from its point's menu, then bent.
  lane = tempoShown(toolkit, window, mix.console);
  at = inLane(lane, 31, 100);
  toolkit.rightClick(window, at.x, at.y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  mix.finish();
  CHECK(mix.sent().back() == "point shape tempo 2 curve");
  CHECK(tempoLaneOf(mix.console).points.at(1).shape ==
        modular::daw::LanePointView::Shape::Curve);
  record();
  lane = tempoShown(toolkit, window, mix.console);
  const auto handle = daw_gui::curveHandle(lane, 1);
  REQUIRE(handle);
  mix.drag({{handle->x, handle->y}, {handle->x, handle->y + 6},
            {handle->x, handle->y + 9}});
  CHECK(startsWith(mix.sent().back(), "point shape tempo 2 curve "));
  CHECK(tempoLaneOf(mix.console).points.at(1).tension != 0);
  record();

  // Point 2 clicked, then Delete.
  lane = tempoShown(toolkit, window, mix.console);
  at = spotOf(lane, 2);
  mix.drag({at});
  CHECK(window.lanes().selection().lane() == daw_gui::tempoLaneKey());
  CHECK_FALSE(window.lanes().selection().empty());
  toolkit.key(window, ImGuiKey_Delete);
  mix.finish();
  CHECK(mix.sent().back() == "point remove tempo 2");
  CHECK(window.lanes().selection().empty());
  record();

  // A right-click on a point removes it.
  lane = tempoShown(toolkit, window, mix.console);
  at = spotOf(lane, 2);
  toolkit.rightClick(window, at.x, at.y);
  mix.finish();
  CHECK(mix.sent().back() == "point remove tempo 2");
  CHECK(tempoLaneOf(mix.console).points.size() == 1);
  record();

  // Ctrl+Z takes each gesture back in turn.
  for (std::size_t step = states.size() - 1; step > 0; --step) {
    toolkit.key(window, ImGuiKey_Z, true);
    mix.finish();
    CHECK(mix.sent().back() == "undo");
    CHECK_MESSAGE(samePoints(tempoLaneOf(mix.console), states[step - 1]),
                  "undoing step " << step);
  }
}

TEST_CASE("a tempo typed while the tempo lane plays overrides it: the lane dims with its "
          "Re-enable, and Re-enable all and the tempo's menu play it again") {
  Mix mix;
  auto& toolkit = mix.toolkit;
  auto& window = mix.window;
  mix.run("lane add tempo");
  mix.run("point add tempo 9:1 96");
  mix.run("seek 5:1");
  // The Tempo field shows the lane's tempo where the playhead is: halfway down
  // the slowing from 128 to 96.
  std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "{ 112 }"));
  CHECK_FALSE(contains(drawn, "overridden"));
  CHECK(pointsDrawnIn(window, kLanePointColour) == 2);

  // A tempo typed: `tempo`, which overrides the lane. The lane is dimmed and
  // marked, and the field shows the tempo typed.
  typeTempo(toolkit, window, "100");
  mix.finish();
  CHECK(mix.sent().back() == "tempo 100");
  CHECK(tempoLaneOf(mix.console).overridden);
  drawn = toolkit.frame(window);
  CHECK(contains(drawn, "overridden"));
  CHECK(contains(drawn, "{ 100 }"));
  CHECK(pointsDrawnIn(window, kOverriddenPointColour) == 2);
  CHECK(pointsDrawnIn(window, kLanePointColour) == 0);

  // Its Re-enable plays the lane again.
  clickTempoReenable(toolkit, window);
  mix.finish();
  CHECK(mix.sent().back() == "lane enable tempo");
  CHECK_FALSE(tempoLaneOf(mix.console).overridden);
  drawn = toolkit.frame(window);
  CHECK_FALSE(contains(drawn, "overridden"));
  CHECK(contains(drawn, "{ 112 }"));

  // Typed again, then Re-enable all, which counts the tempo lane.
  typeTempo(toolkit, window, "90");
  mix.finish();
  CHECK(tempoLaneOf(mix.console).overridden);
  toolkit.clickItem(window, "##transport", "Re-enable all");
  mix.finish();
  CHECK(mix.sent().back() == "lane enable all");
  CHECK_FALSE(tempoLaneOf(mix.console).overridden);

  // Typed again, then the tempo's menu: Re-enable lane.
  typeTempo(toolkit, window, "140");
  mix.finish();
  CHECK(tempoLaneOf(mix.console).overridden);
  rightClickTempo(toolkit, window);
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Re-enable lane");
  mix.finish();
  CHECK(mix.sent().back() == "lane enable tempo");
  CHECK_FALSE(tempoLaneOf(mix.console).overridden);
  for (const auto& entry : mix.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);

  // Ctrl+Z takes the re-enable back, then the tempo typed.
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  CHECK(tempoLaneOf(mix.console).overridden);
  CHECK(*mix.console.view().tempo == 140);
  toolkit.key(window, ImGuiKey_Z, true);
  mix.finish();
  CHECK_FALSE(tempoLaneOf(mix.console).overridden);
  CHECK(*mix.console.view().tempo == 90);
}

TEST_CASE("a tempo lane drawn by gestures, replayed from the console by "
          "daw_cli --script, gives the same project file and bounce") {
  Studio studio;
  auto& toolkit = studio.toolkit;
  auto& window = studio.window;

  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  REQUIRE(studio.console.view().tracks.size() == 1);
  const auto tone = studio.trackId(0);
  window.drop({studio.riff}, studio.beatX(0.3), studio.rowMiddle(0));
  studio.finish();
  CHECK(studio.last() == "clip import " + tone + ' ' + quoted(studio.riff) + " 1:1");

  // The tempo lane from the Tempo field's menu, and a slowing drawn on it.
  rightClickTempo(toolkit, window);
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add tempo");
  auto lane = tempoShown(toolkit, window, studio.console);
  auto at = inLane(lane, 4, 120);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add tempo 2:1 " + wordAt(lane, at.y));
  lane = tempoShown(toolkit, window, studio.console);
  at = inLane(lane, 7, 100);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add tempo 2:4 " + wordAt(lane, at.y));
  lane = tempoShown(toolkit, window, studio.console);
  const auto from = spotOf(lane, 3);
  const auto to = inLane(lane, 8, 90);
  studio.drag({from, inLane(lane, 7.5, 95), to});
  CHECK(studio.last() == "point move tempo 3 3:1 " +
                             movedWord(lane, lane.lane.points.at(2), from.y, to.y));
  lane = tempoShown(toolkit, window, studio.console);
  at = inLane(lane, 6, 110);
  toolkit.rightClick(window, at.x, at.y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  studio.finish();
  CHECK(studio.last() == "point shape tempo 2 curve");
  lane = tempoShown(toolkit, window, studio.console);
  const auto handle = daw_gui::curveHandle(lane, 1);
  REQUIRE(handle);
  studio.drag({{handle->x, handle->y}, {handle->x, handle->y - 8}});
  CHECK(startsWith(studio.last(), "point shape tempo 2 curve "));
  // A point added at beat 1, then right-clicked away.
  lane = tempoShown(toolkit, window, studio.console);
  at = inLane(lane, 1, 140);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add tempo 1:2 " + wordAt(lane, at.y));
  lane = tempoShown(toolkit, window, studio.console);
  at = spotOf(lane, 2);
  toolkit.rightClick(window, at.x, at.y);
  studio.finish();
  CHECK(studio.last() == "point remove tempo 2");

  // A tempo typed overrides the lane; its Re-enable plays it again. Typed
  // again, Re-enable all.
  typeTempo(toolkit, window, "132");
  studio.finish();
  CHECK(studio.last() == "tempo 132");
  clickTempoReenable(toolkit, window);
  studio.finish();
  CHECK(studio.last() == "lane enable tempo");
  typeTempo(toolkit, window, "126");
  studio.finish();
  CHECK(studio.last() == "tempo 126");
  toolkit.clickItem(window, "##transport", "Re-enable all");
  studio.finish();
  CHECK(studio.last() == "lane enable all");

  toolkit.key(window, ImGuiKey_S, true);
  studio.finish();
  CHECK(studio.last() == "save " + quoted(studio.project));
  toolkit.clickItem(window, "##transport", "File");
  toolkit.clickMenuItem(window, "##transport", "##file", "Bounce...");
  studio.finish();
  CHECK(studio.last() == "bounce " + quoted(studio.wav));

  const Lines lines = linesOf(studio.console);
  for (const auto& entry : studio.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  const std::string view = studio.session.run("view");
  CHECK(contains(view, "tempo-lane state on"));
  const auto savedBytes = bytesOf(studio.project);
  const auto bouncedBytes = bytesOf(studio.wav);
  REQUIRE(savedBytes.size() > 100);
  REQUIRE(bouncedBytes.size() > 44 + 4 * 48000);

  std::filesystem::remove(studio.project);
  std::filesystem::remove(studio.wav);
  std::string script;
  for (const std::string& line : lines) script += line + '\n';
  const auto scriptFile = studio.folder.write("tempo.txt", bytesOfText(script));
  const auto out = studio.folder.file("out.txt");
  CHECK(runCli("--script " + quoted(scriptFile), out) == 0);
  const std::string replayed = textOf(out);
  CAPTURE(replayed);
  CHECK(replayed.find("error:") == std::string::npos);
  CHECK(bytesOf(studio.project) == savedBytes);
  CHECK(bytesOf(studio.wav) == bouncedBytes);

  const auto viewFile = studio.folder.write("view.txt", bytesOfText("view\n"));
  const std::string opening =
      "--script " + quoted(viewFile) + ' ' + quoted(studio.project);
  REQUIRE(runCli(opening, out) == 0);
  CHECK(withoutPlayhead(textOf(out), "0") ==
        "opened " + studio.project + '\n' + withoutPlayhead(view, "0"));
}

// --- the Device tab: the selected track's chain ----------------------------------------

namespace {

// The window on the song songFile() saves, Bass then Keys, its Device tab open.
struct ChainTab {
  Folder folder;
  std::string file = songFile(folder);
  Toolkit toolkit;
  modular::daw::Session session{steppedSession()};
  Console console{session, Console::Running::OnWorker};
  Choosers choosers;
  daw_gui::Window window{console, choosers.make()};

  ChainTab() {
    console.open(file);
    console.finish();
    toolkit.settle(window);
    clickTab(toolkit, window, "Device");
  }

  const modular::daw::TrackView& track(std::size_t row) const {
    return console.view().tracks.at(row);
  }
  std::string id(std::size_t row) const { return modular::daw::idText(track(row).id); }
  // A track's id without its `#`, as a gesture's key names it.
  std::string number(std::size_t row) const { return id(row).substr(1); }
  // The lines sent since the song was opened.
  Lines sent() const {
    const Lines all = linesOf(console);
    return Lines(all.begin() + 1, all.end());
  }
  void finish() {
    console.finish();
    toolkit.settle(window);
  }
  std::string run(const std::string& line) {
    console.send(line);
    finish();
    return console.entries().back().reply;
  }
  // The last line sent, which must have run.
  std::string last() const {
    REQUIRE_FALSE(console.entries().empty());
    const auto& entry = console.entries().back();
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
    return entry.line;
  }

  // Selects the track alone by a click on its header's name.
  void select(std::size_t row) {
    const ImVec2 at = headerName(window, row);
    toolkit.click(window, at.x, at.y);
    finish();
    REQUIRE(window.chain().track() == track(row).id);
  }
  const daw_gui::ChainAreas& areas() const { return window.chain().areas(); }
  // Where the soundfont's control shown so lies, as last drawn.
  daw_gui::ChainRow row(const std::string& label) const {
    const auto* shown = &console.view().tracks.front();
    for (const auto& each : console.view().tracks)
      if (each.id == window.chain().track()) shown = &each;
    const auto chain = daw_gui::chainOf(*shown);
    for (std::size_t i = 0; i < chain.at(0).controls.size(); ++i)
      if (chain[0].controls[i].label == label) return areas().links.at(0).rows.at(i);
    FAIL("no control " << label);
    return {};
  }
  // The mixer strip's controls, as last drawn: a copy, since every frame lays the
  // tab out again.
  daw_gui::MixerControls strip() const { return areas().links.at(1).strip; }

  // Presses at the first point, moves through the others and lets go at the last,
  // letting each line the drag sends run before the next move.
  void drag(const std::vector<ImVec2>& points) {
    toolkit.press(window, points.front().x, points.front().y);
    finish();
    for (std::size_t i = 1; i < points.size(); ++i) {
      toolkit.move(window, points[i].x, points[i].y);
      finish();
    }
    toolkit.release(window);
    finish();
  }
  void click(daw_gui::Area at) {
    toolkit.click(window, centre(at), middle(at));
    finish();
  }
  // The right button on a control, then an item of the menu it opens.
  void menu(daw_gui::Area at, const char* item) {
    toolkit.rightClick(window, centre(at), middle(at));
    toolkit.clickMenuItem(window, "##arrangement", "##control menu", item);
    finish();
  }
  // Double-clicks a slider away from its grab, then types over what it holds
  // and presses Enter: one line.
  std::string type(daw_gui::Area slider, const std::string& number) {
    const std::size_t before = sent().size();
    pause(toolkit, window);
    toolkit.doubleClick(window, across(slider, 0.1f).x, middle(slider));
    finish();
    CHECK(sent().size() == before);
    toolkit.retype(window, number);
    finish();
    REQUIRE(sent().size() == before + 1);
    return sent().back();
  }
};

// What the tab's slider of the control reads, and where a value lies across it.
daw_gui::SliderScale chainScaleOf(const Console& console, std::size_t row,
                                  const std::string& name) {
  return daw_gui::chainScale(controlOf(console, row, name));
}

} // namespace

TEST_CASE("the Device tab asks for a track until one is selected, then keeps showing the "
          "one selected last") {
  ChainTab tab;
  auto& toolkit = tab.toolkit;
  auto& window = tab.window;
  std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "Select a track in the arrangement to see its chain."));
  CHECK(window.chain().track() == modular::kNoNode);
  CHECK(window.chain().areas().links.empty());

  // Keys's header: its soundfont, with its seven controls and their built-in
  // depths, then its mixer strip.
  tab.select(1);
  drawn = toolkit.frame(window);
  CHECK_FALSE(contains(drawn, "Select a track"));
  CHECK(contains(drawn, "Soundfont"));
  CHECK(contains(drawn, "Mixer strip"));
  CHECK(contains(drawn, "Sound..."));
  CHECK(contains(drawn, "sustain"));
  for (const char* reads :
       {"mod wheel 0", "volume 100", "pan 64", "expression 127", "pitch bend 0",
        "pressure 0", "cc64 depth 1", "cc1 depth 127", "cc7 depth 127", "cc10 depth 127",
        "cc11 depth 127", "pitch-bend depth 8192", "pressure depth 127"})
    CHECK_MESSAGE(inBraces(drawn, reads) == 1, reads);
  REQUIRE(tab.areas().links.size() == 2);
  CHECK(tab.areas().links[0].rows.size() == 7);
  REQUIRE(tab.areas().arrows.size() == 1);
  // Left to right, inside the bottom pane.
  const auto& pane = window.layout().bottom;
  CHECK(tab.areas().links[0].box.x < tab.areas().links[1].box.x);
  CHECK(tab.areas().name.y > pane.y);
  CHECK(tab.areas().links[0].box.y + tab.areas().links[0].box.height <=
        pane.y + pane.height + 1);

  // A clip of Bass shows Bass's chain; a press on an empty lane leaves nothing
  // selected and the tab where it was.
  const auto& arrangement = window.arrangement();
  const float bassRow = middle(daw_gui::rowArea(arrangement, 0));
  toolkit.click(window, arrangement.timeline.x(2), bassRow);
  tab.finish();
  CHECK(window.selection().clip == tab.track(0).clips.at(0).id);
  CHECK(window.chain().track() == tab.track(0).id);
  pause(toolkit, window);
  toolkit.click(window, arrangement.timeline.x(24), bassRow);
  tab.finish();
  CHECK(window.selection().track == modular::kNoNode);
  CHECK(window.chain().track() == tab.track(0).id);
  CHECK_FALSE(window.chain().areas().links.empty());
  // Nothing of it reaches the project.
  CHECK(tab.sent().empty());

  // Selected while another tab shows, a track is the one the tab opens on, though a
  // press since has left nothing selected.
  clickTab(toolkit, window, "Console");
  tab.select(1);
  pause(toolkit, window);
  toolkit.click(window, arrangement.timeline.x(24), bassRow);
  tab.finish();
  REQUIRE(window.selection().track == modular::kNoNode);
  clickTab(toolkit, window, "Device");
  CHECK(window.chain().track() == tab.track(1).id);
  CHECK_FALSE(window.chain().areas().links.empty());
  CHECK(tab.sent().empty());

  // The track shown removed, the tab asks again.
  tab.run("track remove " + tab.id(1));
  drawn = toolkit.frame(window);
  CHECK(window.chain().track() == modular::kNoNode);
  CHECK(contains(drawn, "Select a track in the arrangement to see its chain."));
}

TEST_CASE("a control in the Device tab dragged sends set lines under one key, undone as "
          "one; a press alone sends nothing") {
  ChainTab tab;
  auto& toolkit = tab.toolkit;
  auto& window = tab.window;
  tab.select(0);
  const std::string expression = "instrument.expression";
  const auto at = tab.row("expression").value;
  const auto scale = chainScaleOf(tab.console, 0, expression);
  const auto place = [&](double value) { return grabX(at, scale, value); };

  // Pressed away from its grab and let go: it stays, and sends nothing.
  toolkit.press(window, place(30), middle(at));
  tab.finish();
  toolkit.move(window, place(30) + 4, middle(at));
  tab.finish();
  toolkit.release(window);
  tab.finish();
  CHECK(tab.sent().empty());
  CHECK(*controlOf(tab.console, 0, expression).value == 127);

  // Dragged: a line each time it moves, each under one key, the value let go last.
  pause(toolkit, window);
  tab.drag({{place(100), middle(at)}, {place(80), middle(at)}, {place(60), middle(at)}});
  const Lines lines = tab.sent();
  REQUIRE(lines.size() >= 2);
  const std::string key = "gesture chain-" + tab.number(0) + '-';
  const auto keyOf = [](const std::string& line) {
    return line.substr(0, line.find(" set "));
  };
  for (const std::string& line : lines) {
    CHECK(startsWith(line, key));
    CHECK(contains(line, " set " + tab.id(0) + ' ' + expression + ' '));
    CHECK(keyOf(line) == keyOf(lines.front()));
  }
  const double let = lastNumber(lines.back());
  CHECK(let == std::round(let));
  CHECK(std::abs(let - 60) <= 1);
  CHECK(*controlOf(tab.console, 0, expression).value == let);
  CHECK(inBraces(toolkit.frame(window), "expression " + daw_gui::numberText(let)) == 1);
  // One step of undo takes the drag back.
  tab.run("undo");
  CHECK(*controlOf(tab.console, 0, expression).value == 127);

  // The depth beside it drags the same way, setting the depth of the controller the
  // expression was built with.
  const std::string depthName = expression + ".mod1.depth";
  const auto depth = tab.row("expression").depth;
  const auto depthScale = daw_gui::depthScale(controlOf(tab.console, 0, expression),
                                              controlOf(tab.console, 0, depthName));
  const auto onDepth = [&](double value) {
    return ImVec2(grabX(depth, depthScale, value), middle(depth));
  };
  const std::size_t before = tab.sent().size();
  pause(toolkit, window);
  tab.drag({onDepth(0), onDepth(60), onDepth(40)});
  const Lines all = tab.sent();
  const Lines dragged(all.begin() + static_cast<std::ptrdiff_t>(before), all.end());
  REQUIRE_FALSE(dragged.empty());
  for (const std::string& line : dragged) {
    CHECK(startsWith(line, key));
    CHECK(contains(line, " set " + tab.id(0) + ' ' + depthName + ' '));
  }
  CHECK(std::abs(*controlOf(tab.console, 0, depthName).value - 40) <= 1);
}

TEST_CASE("a double click on a control or its depth in the Device tab opens it for "
          "typing: the number goes out in one set line") {
  ChainTab tab;
  tab.select(0);
  const auto bass = tab.id(0);
  CHECK(tab.type(tab.row("volume").value, "90") ==
        "set " + bass + " instrument.volume 90");
  CHECK(*controlOf(tab.console, 0, "instrument.volume").value == 90);
  CHECK(tab.type(tab.row("pitch bend").depth, "4096.5") ==
        "set " + bass + " instrument.pitch-bend.mod1.depth 4096.5");
  CHECK(*controlOf(tab.console, 0, "instrument.pitch-bend.mod1.depth").value == 4096.5);
  // Each reads as precisely as its drag sends, in whole numbers here, and opens for
  // typing with the value it holds.
  CHECK(inBraces(tab.toolkit.frame(tab.window), "pitch-bend depth 4096.5") == 0);
  CHECK(inBraces(tab.toolkit.frame(tab.window), "pitch-bend depth 4096") +
            inBraces(tab.toolkit.frame(tab.window), "pitch-bend depth 4097") ==
        1);
  const auto bendDepth = tab.row("pitch bend").depth;
  pause(tab.toolkit, tab.window);
  tab.toolkit.doubleClick(tab.window, across(bendDepth, 0.1f).x, middle(bendDepth));
  tab.finish();
  CHECK(inBraces(tab.toolkit.frame(tab.window), "4096.5") == 1);
  tab.toolkit.key(tab.window, ImGuiKey_Escape);
  tab.finish();
  CHECK(tab.type(tab.row("volume").value, "63.7") ==
        "set " + bass + " instrument.volume 63.7");
  CHECK(inBraces(tab.toolkit.frame(tab.window), "volume 64") == 1);
  CHECK(inBraces(tab.toolkit.frame(tab.window), "volume 63.7") == 0);
  // A number out of range is the session's error, and changes nothing.
  tab.type(tab.row("pan").value, "200");
  CHECK(tab.console.entries().back().failed);
  CHECK(*controlOf(tab.console, 0, "instrument.pan").value == 64);
}

TEST_CASE("the sustain button in the Device tab switches the pedal on and off") {
  ChainTab tab;
  tab.select(1);
  const auto keys = tab.id(1);
  const auto pedal = tab.row("sustain").value;
  tab.click(pedal);
  CHECK(tab.last() == "set " + keys + " instrument.sustain on");
  CHECK(*controlOf(tab.console, 1, "instrument.sustain").value == 1);
  // Lit while on.
  tab.toolkit.frame(tab.window);
  const auto lit = filledIn(drawnBy("##bottom/##chain"), IM_COL32(70, 140, 200, 255));
  CHECK(lit.size() == 1);
  tab.click(pedal);
  CHECK(tab.last() == "set " + keys + " instrument.sustain off");
  CHECK(*controlOf(tab.console, 1, "instrument.sustain").value == 0);
}

TEST_CASE("a right-click on a control in the Device tab opens the control's menu, which "
          "adds its lane; the control then moves with its lane") {
  ChainTab tab;
  auto& toolkit = tab.toolkit;
  auto& window = tab.window;
  tab.select(0);
  const auto bass = tab.id(0);
  tab.menu(tab.row("volume").value, "Add lane");
  CHECK(tab.last() == "lane add " + bass + " instrument.volume");
  REQUIRE(controlOf(tab.console, 0, "instrument.volume").lane);
  // The lane's row under the track.
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0).size() == 1);
  // The depth and the pedal have the menu of their own control.
  tab.menu(tab.row("volume").depth, "Add lane");
  CHECK(tab.last() == "lane add " + bass + " instrument.volume.mod1.depth");
  tab.menu(tab.row("sustain").value, "Add lane");
  CHECK(tab.last() == "lane add " + bass + " instrument.sustain");
  toolkit.frame(window);
  CHECK(window.arrangement().laneRows.at(0).size() == 3);

  // With a point at 40 on bar 2, the slider reads the lane's value where the
  // playhead stands, and its lane is marked in its corner.
  tab.run("point add " + bass + " instrument.volume 2:1 40");
  tab.run("seek 2:1");
  std::string drawn = toolkit.frame(window);
  CHECK(inBraces(drawn, "volume 40") == 1);
  // Each mark is a triangle of three corners in its colour: one on each control and
  // depth with a lane, the sustain button's included.
  const auto marks = [&](ImU32 colour) {
    toolkit.frame(window);
    std::size_t count = 0;
    for (const ImDrawVert& vertex : drawnBy("##bottom/##chain").VtxBuffer)
      if (vertex.col == colour) ++count;
    return count / 3;
  };
  const ImU32 overriddenMark = IM_COL32(150, 150, 150, 200);
  CHECK(marks(kLanePointColour) == 3);
  CHECK(marks(overriddenMark) == 0);
  // Moved by hand there, it overrides the lane, as a fader does.
  CHECK(tab.type(tab.row("volume").value, "70") ==
        "set " + bass + " instrument.volume 70");
  CHECK(controlOf(tab.console, 0, "instrument.volume").lane->overridden);
  CHECK(inBraces(toolkit.frame(window), "volume 70") == 1);
  // Its mark turns grey.
  CHECK(marks(kLanePointColour) == 2);
  CHECK(marks(overriddenMark) == 1);
  // And its menu enables the lane again.
  tab.menu(tab.row("volume").value, "Re-enable lane");
  CHECK(tab.last() == "lane enable " + bass + " instrument.volume");
  CHECK(inBraces(toolkit.frame(window), "volume 40") == 1);
}

TEST_CASE("a modulator added from a control's menu in the Device tab shows its band "
          "there; the one a soundfont is built with shows none") {
  ChainTab tab;
  tab.select(0);
  const auto bass = tab.id(0);
  const auto bands = [&] {
    tab.toolkit.frame(tab.window);
    return filledIn(drawnBy("##bottom/##chain"), kRangeColour);
  };
  CHECK(bands().empty());
  tab.menu(tab.row("pan").value, "Add LFO");
  CHECK(tab.last() == "mod add " + bass + " instrument.pan lfo");
  // Its row under the track, as any modulator added.
  tab.toolkit.frame(tab.window);
  CHECK(tab.window.arrangement().modulatorRows.at(0).size() == 1);
  tab.run("set " + bass + " instrument.pan.mod2.depth 20");
  const auto drawn = bands();
  REQUIRE(drawn.size() == 1);
  // From 44 to 84 across the pan's slider.
  const auto at = tab.row("pan").value;
  const auto scale = chainScaleOf(tab.console, 0, "instrument.pan");
  CHECK(std::abs(drawn[0][0] - grabX(at, scale, 44)) <= 1.5f);
  CHECK(std::abs(drawn[0][2] - grabX(at, scale, 84)) <= 1.5f);
}

TEST_CASE("the Device tab's mixer strip is the mixer's: its faders and buttons send the "
          "mixer's lines") {
  ChainTab tab;
  tab.select(1);
  const auto keys = tab.id(1);
  const auto volume = tab.strip().volume;
  tab.drag({across(volume, 0.5f), across(volume, 0.6f), across(volume, 0.7f)});
  CHECK(startsWith(tab.last(), "gesture volume-" + tab.number(1) + '-'));
  CHECK(contains(tab.last(), " track volume " + keys + ' '));
  tab.click(tab.strip().mute);
  CHECK(tab.last() == "track mute " + keys + " on");
  tab.click(tab.strip().solo);
  CHECK(tab.last() == "track solo " + keys + " on");
  tab.menu(tab.strip().pan, "Add lane");
  CHECK(tab.last() == "lane add " + keys + " pan");
  CHECK(tab.type(tab.strip().pan, "L25") == "track pan " + keys + " -0.25");
}

TEST_CASE("a soundfont track saved before instruments had controls says so in the Device "
          "tab, and its Sound... sets it again with them") {
  Folder folder;
  for (const char* name : {"project.modular", "tone.sf2"}) {
    std::ifstream in(std::filesystem::path(MODULAR_TEST_FIXTURES) / "before-automation" /
                         name,
                     std::ios::binary);
    REQUIRE(in);
    folder.write(name, std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in),
                                                 std::istreambuf_iterator<char>()));
  }
  Toolkit toolkit;
  modular::daw::Session session{quietSession()};
  Console console{session, Console::Running::OnWorker};
  Choosers choosers;
  choosers.soundFont = folder.file("tone.sf2");
  daw_gui::Window window{console, choosers.make()};
  console.open(folder.file("project.modular"));
  console.finish();
  toolkit.settle(window);
  clickTab(toolkit, window, "Device");
  const ImVec2 header = headerName(window, 0);
  toolkit.click(window, header.x, header.y);
  console.finish();
  toolkit.settle(window);

  const auto& areas = window.chain().areas();
  REQUIRE(areas.links.size() == 2);
  CHECK(areas.links[0].rows.empty());
  const std::string drawn = toolkit.frame(window);
  CHECK(contains(drawn, "Set before instruments had controls"));
  // Its Sound... asks for the sound as the track's own does.
  const auto button = areas.links[0].button;
  toolkit.click(window, centre(button), middle(button));
  console.finish();
  toolkit.settle(window);
  CHECK(choosers.shown == 1);
  toolkit.clickItem(window, "Track sound", "OK");
  console.finish();
  toolkit.settle(window);
  const auto& entry = console.entries().back();
  CHECK_MESSAGE(!entry.failed, entry.reply);
  CHECK(entry.line == "track sound " +
                          modular::daw::idText(console.view().tracks.at(0).id) + ' ' +
                          quoted(folder.file("tone.sf2")));
  toolkit.frame(window);
  CHECK(window.chain().areas().links.at(0).rows.size() == 7);
  CHECK_FALSE(contains(toolkit.frame(window), "Set before instruments had controls"));
}

// --- the claim: one session of gestures of every kind -------------------------------

TEST_CASE("a session of gestures, replayed from the console by daw_cli --script, gives "
          "the same project file and bounce") {
  Studio studio;
  auto& toolkit = studio.toolkit;
  auto& window = studio.window;
  const std::string font = quoted(studio.font);

  // Two tracks: one with the defaults, one named and given a preset.
  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  CHECK(studio.last() == "track add \"tone\" " + font + " 0:0");
  toolkit.clickItem(window, "##arrangement", "Add track");
  toolkit.clickItem(window, "Add track", "Preset");
  toolkit.retype(window, "0:33");
  toolkit.clickItem(window, "Add track", "Name");
  toolkit.retype(window, "Bass");
  toolkit.clickItem(window, "Add track", "OK");
  studio.finish();
  CHECK(studio.last() == "track add \"Bass\" " + font + " 0:33");
  REQUIRE(studio.console.view().tracks.size() == 2);
  const auto tone = studio.trackId(0);
  const auto bass = studio.trackId(1);

  // A MIDI file dropped on Bass's lane: eight beats from bar 1.
  window.drop({studio.riff}, studio.beatX(0.3), studio.rowMiddle(1));
  studio.finish();
  CHECK(studio.last() == "clip import " + bass + ' ' + quoted(studio.riff) + " 1:1");
  REQUIRE(studio.track(1).clips.size() == 1);
  const auto riff = studio.clipId(1, 0);

  // An empty clip made on tone's lane, and a phrase drawn in it.
  toolkit.doubleClick(window, studio.beatX(4.4), studio.rowMiddle(0));
  studio.finish();
  CHECK(studio.last() == "clip new " + tone + " 2:1");
  REQUIRE(studio.track(0).clips.size() == 1);
  const auto empty = studio.clipId(0, 0);
  REQUIRE(studio.clip(0, 0).start == 4);
  studio.click(studio.beatX(5), studio.rowMiddle(0));
  REQUIRE(window.selection().clip == studio.clip(0, 0).id);
  studio.openTab("Piano roll");
  REQUIRE(window.pianoRoll().roll().frame.grid.height > 100);
  studio.click(studio.rollX(4.1), studio.rollY(60));
  studio.drag({studio.grid(5.1, 64), studio.grid(5.5, 64), studio.grid(5.9, 64)});
  studio.drag({studio.grid(6.1, 67), studio.grid(6.45, 67)});
  CHECK(studio.last() == "note add " + tone + ' ' + empty + " 2:3 0.5 67");
  REQUIRE(studio.clip(0, 0).notes.size() == 3);

  // The controller lane opened under the phrase by its arrow: a pedal block drawn
  // over its second note, moved half a beat on and its release dragged out, and
  // another drawn and right-clicked away.
  const auto& pedals = window.pianoRoll().controllerLane();
  const std::string phrase = ' ' + tone + ' ' + empty + ' ';
  studio.click(centre(pedals.fold()), middle(pedals.fold()));
  REQUIRE_FALSE(pedals.state().folded);
  const float strip = middle(pedals.state().frame.strip);
  const auto onStrip = [&](double beat) { return ImVec2(studio.rollX(beat), strip); };
  studio.drag({onStrip(5.1), onStrip(6), onStrip(6.9)});
  CHECK(studio.last() == "controller add" + phrase + "cc64 2:2 127 2:4 0");
  studio.drag({onStrip(6), onStrip(6.3), onStrip(6.5)});
  CHECK(studio.last() == "controller move" + phrase + "cc64 1-2 2:2.5");
  studio.drag({{studio.rollX(7.5) - 2, strip}, onStrip(8), onStrip(8.5)});
  CHECK(studio.last() == "controller move" + phrase + "cc64 2 3:1.5");
  studio.drag({onStrip(12.1), onStrip(13), onStrip(13.9)});
  CHECK(studio.last() == "controller add" + phrase + "cc64 4:1 127 4:3 0");
  toolkit.rightClick(window, onStrip(13).x, strip);
  studio.finish();
  CHECK(studio.last() == "controller remove" + phrase + "cc64 3-4");

  // The pitch bend chosen from the lane's list: a value added by a click and
  // dragged, and another added, selected and deleted.
  toolkit.click(window, centre(pedals.chooser()), middle(pedals.chooser()));
  toolkit.clickItem(window, "##Combo_00", "pitch-bend");
  studio.finish();
  REQUIRE(pedals.state().controller == "pitch-bend");
  // A whole pixel, as the pointer reads it, and the value the lane reads there.
  const auto bendY = [&](double value) { return std::floor(pedals.state().y(value)); };
  const auto bendAt = [&](float y) { return std::to_string(pedals.state().value(y)); };
  const float low = bendY(-2000), high = bendY(5000);
  studio.doubleClick(studio.rollX(5), low);
  CHECK(studio.last() == "controller add" + phrase + "pitch-bend 2:2 " + bendAt(low));
  studio.drag({{studio.rollX(5), low},
               {studio.rollX(5.2), high},
               {studio.rollX(5.5), high}});
  CHECK(studio.last() ==
        "controller move" + phrase + "pitch-bend 1 2:2.5 " + bendAt(high));
  studio.doubleClick(studio.rollX(9), low);
  CHECK(studio.last() == "controller add" + phrase + "pitch-bend 3:2 " + bendAt(low));
  studio.click(studio.rollX(9), low);
  toolkit.key(window, ImGuiKey_Delete);
  studio.finish();
  CHECK(studio.last() == "controller remove" + phrase + "pitch-bend 2");
  REQUIRE(studio.clip(0, 0).controllers.size() == 3);

  // The riff moved from bar 1 to bar 3, its end trimmed back to beat 14, and
  // split at beat 11.
  studio.drag({studio.lane(2, 1), studio.lane(6, 1), studio.lane(10.2, 1)});
  CHECK(studio.last() == "clip move " + bass + ' ' + riff + " 3:1");
  studio.drag({{studio.beatX(16) - 2, studio.rowMiddle(1)},
               {studio.beatX(15) - 2, studio.rowMiddle(1)},
               {studio.beatX(14.3) - 2, studio.rowMiddle(1)}});
  CHECK(studio.last() == "clip trim " + bass + ' ' + riff + " end 4:3");
  toolkit.rightClick(window, studio.beatX(11.2), studio.rowMiddle(1));
  toolkit.clickMenuItem(window, "##arrangement", "##clip menu", "Split here");
  studio.finish();
  CHECK(studio.last() == "clip split " + bass + ' ' + riff + " 3:4");
  REQUIRE(studio.track(1).clips.size() == 2);

  // The phrase copied with Ctrl to bar 9 of Bass, and the riff's second part
  // duplicated with Ctrl+D.
  studio.drag({studio.lane(6, 0), studio.lane(20, 1), studio.lane(34.2, 1)}, true);
  CHECK(studio.last() == "clip copy " + tone + ' ' + empty + " 9:1 " + bass);
  studio.click(studio.beatX(12), studio.rowMiddle(1));
  toolkit.key(window, ImGuiKey_D, true);
  studio.finish();
  CHECK(startsWith(studio.last(), "clip copy " + bass + " #"));
  REQUIRE(studio.track(1).clips.size() == 4);

  // The mixer: Bass's volume from its header, tone's pan from its strip, a
  // mute taken back by Ctrl+Z and a solo on and off.
  const auto volume = studio.header(1).volume;
  studio.drag({across(volume, 0.5f), across(volume, 0.6f), across(volume, 0.7f)});
  CHECK(startsWith(studio.last(),
                   "gesture volume-" + bass.substr(1) + "-1 track volume "));
  CHECK(studio.track(1).volume < 0);
  studio.openTab("Mixer");
  REQUIRE(window.mixer().pane().height > 0);
  const auto pan = studio.strip(0).controls.pan;
  studio.drag({across(pan, 0.5f), across(pan, 0.7f), across(pan, 0.8f)});
  CHECK(startsWith(studio.last(), "gesture pan-" + tone.substr(1) + "-2 track pan "));
  CHECK(studio.track(0).pan > 0.3);
  const auto mute = studio.header(0).mute;
  studio.click(centre(mute), middle(mute));
  CHECK(studio.last() == "track mute " + tone + " on");
  toolkit.key(window, ImGuiKey_Z, true);
  studio.finish();
  CHECK(studio.last() == "undo");
  CHECK_FALSE(studio.track(0).mute);
  const auto solo = studio.strip(1).controls.solo;
  studio.click(centre(solo), middle(solo));
  CHECK(studio.last() == "track solo " + bass + " on");
  studio.click(centre(solo), middle(solo));
  CHECK(studio.last() == "track solo " + bass + " off");

  // The loop's handles dragged, its end from bar 5 to bar 4 and its start from
  // bar 1 to bar 2, then switched on and off by Loop; the switch undone, redone
  // with Ctrl+Y and undone again with the Undo button.
  studio.drag(
      {studio.onLoopStrip(16), studio.onLoopStrip(13.2), studio.onLoopStrip(11.6)});
  CHECK(studio.last() == "loop 1:1 4:1");
  studio.drag({studio.onLoopStrip(0), studio.onLoopStrip(2.2), studio.onLoopStrip(4.3)});
  CHECK(studio.last() == "loop 2:1 4:1");
  toolkit.clickItem(window, "##transport", "Loop");
  studio.finish();
  CHECK(studio.last() == "loop on");
  toolkit.clickItem(window, "##transport", "Loop");
  studio.finish();
  CHECK(studio.last() == "loop off");
  toolkit.key(window, ImGuiKey_Z, true);
  studio.finish();
  CHECK(studio.last() == "undo");
  toolkit.key(window, ImGuiKey_Y, true);
  studio.finish();
  CHECK(studio.last() == "redo");
  toolkit.clickItem(window, "##transport", "Undo");
  studio.finish();
  CHECK(studio.last() == "undo");
  REQUIRE(studio.console.view().transport.loop);
  CHECK(studio.console.view().transport.loop->on);

  // A waltz from bar 9, set from the signature lane's menu, then dragged to
  // bar 11; a 6/8 typed at bar 5 after a double click and removed from its menu.
  const float signatures = middle(window.arrangement().frame.signatureLane);
  toolkit.rightClick(window, studio.beatX(33.5), signatures);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "3/4");
  studio.finish();
  CHECK(studio.last() == "signature 9 3/4");
  studio.drag({{studio.beatX(32) + 5, signatures},
               {studio.beatX(36) + 5, signatures},
               {studio.beatX(40.2) + 5, signatures}});
  CHECK(studio.last() == "signature move 9 11");
  toolkit.doubleClick(window, studio.beatX(17), signatures);
  toolkit.retype(window, "6/8");
  studio.finish();
  CHECK(studio.last() == "signature 5 6/8");
  toolkit.rightClick(window, studio.beatX(16) + 4, signatures);
  toolkit.clickMenuItem(window, "##arrangement", "##signature menu", "Remove");
  studio.finish();
  CHECK(studio.last() == "signature remove 5");

  // A volume lane on tone from its fader's menu: points clicked in, one of them
  // in the waltz, one dragged, its segment made a curve and bent, and two more
  // added and taken away, by Delete and by a right-click.
  const auto volumeLane = [&] {
    return laneShown(toolkit, window, studio.console, 0, 0);
  };
  const auto controlMenu = [&](const daw_gui::Area& fader, const char* item) {
    toolkit.rightClick(window, centre(fader), middle(fader));
    toolkit.clickMenuItem(window, "##arrangement", "##control menu", item);
    studio.finish();
  };
  const auto level = studio.header(0).volume;
  controlMenu(level, "Add lane");
  CHECK(studio.last() == "lane add " + tone + " volume");
  auto lane = volumeLane();
  auto at = inLane(lane, 8, -12);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add " + tone + " volume 3:1 " + wordAt(lane, at.y));
  lane = volumeLane();
  at = inLane(lane, 43.2, -3);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add " + tone + " volume 12:1 " + wordAt(lane, at.y));
  lane = volumeLane();
  ImVec2 from = spotOf(lane, 2);
  ImVec2 to = inLane(lane, 6, -20);
  studio.drag({from, inLane(lane, 7, -16), to});
  CHECK(studio.last() == "point move " + tone + " volume 2 2:3 " +
                             movedWord(lane, lane.lane.points.at(1), from.y, to.y));
  lane = volumeLane();
  at = inLane(lane, 3, -10);
  toolkit.rightClick(window, at.x, at.y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  studio.finish();
  CHECK(studio.last() == "point shape " + tone + " volume 1 curve");
  lane = volumeLane();
  auto bend = daw_gui::curveHandle(lane, 0);
  REQUIRE(bend);
  studio.drag({{bend->x, bend->y}, {bend->x, bend->y + 8}});
  CHECK(startsWith(studio.last(), "point shape " + tone + " volume 1 curve "));
  for (const bool byKey : {true, false}) {
    lane = volumeLane();
    // A beat apart, so the toolkit does not count the clicks as one run.
    at = inLane(lane, byKey ? 10 : 11, 0);
    studio.doubleClick(at.x, at.y);
    CHECK(studio.last() == "point add " + tone + " volume " + (byKey ? "3:3 " : "3:4 ") +
                               wordAt(lane, at.y));
    lane = volumeLane();
    at = spotOf(lane, 3);
    if (byKey) {
      studio.click(at.x, at.y);
      toolkit.key(window, ImGuiKey_Delete);
    } else {
      toolkit.rightClick(window, at.x, at.y);
    }
    studio.finish();
    CHECK(studio.last() == "point remove " + tone + " volume 3");
  }

  // The fader overrides the lane, and the lane's Re-enable plays it again. A
  // mute lane from the header's list of controls, removed from the M's menu.
  studio.drag({across(level, 0.5f), across(level, 0.6f)});
  REQUIRE(controlOf(studio.console, 0, "volume").lane->overridden);
  clickLaneButton(toolkit, window, studio.track(0).id, "volume", "Re-enable");
  studio.finish();
  CHECK(studio.last() == "lane enable " + tone + " volume");
  const auto name = headerName(window, 0);
  toolkit.rightClick(window, name.x, name.y);
  clickSubmenuItem(toolkit, window, "##arrangement", "##track menu", "mute", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add " + tone + " mute");
  controlMenu(studio.header(0).mute, "Remove lane");
  CHECK(studio.last() == "lane remove " + tone + " mute");

  // An LFO on tone's pan from its fader's menu, its depth and rate dragged, its
  // wave chosen and its depth given a lane; a follower on its volume, its depth,
  // attack and release dragged; and a controller on the pan, removed again.
  const auto modulatorOn = [&](const char* control) {
    return modulatorAt(toolkit, window, studio.console, 0, control, 1);
  };
  const auto balance = studio.header(0).pan;
  controlMenu(balance, "Add LFO");
  CHECK(studio.last() == "mod add " + tone + " pan lfo");
  const std::string set = " set " + tone + ' ';
  auto slider = modulatorOn("pan").depth;
  studio.drag({across(slider, 0.5f), across(slider, 0.7f), across(slider, 0.8f)});
  CHECK(contains(studio.last(), set + "pan.mod1.depth "));
  slider = modulatorOn("pan").rate;
  studio.drag({across(slider, 0.5f), across(slider, 0.4f)});
  CHECK(contains(studio.last(), set + "pan.mod1.rate "));
  const auto wave = modulatorOn("pan").wave;
  toolkit.click(window, centre(wave), middle(wave));
  toolkit.clickItem(window, "##Combo_00", "Triangle");
  studio.finish();
  CHECK(studio.last() == "mod wave " + tone + " pan 1 triangle");
  controlMenu(modulatorOn("pan").depth, "Add lane");
  CHECK(studio.last() == "lane add " + tone + " pan.mod1.depth");
  // Its length dragged in beats and its phase dragged; Time chosen from its unit's
  // list, and its length dragged in milliseconds.
  slider = modulatorOn("pan").length;
  studio.drag({across(slider, 0.5f), across(slider, 0.6f)});
  CHECK(contains(studio.last(), " mod length " + tone + " pan 1 "));
  slider = modulatorOn("pan").phase;
  studio.drag({across(slider, 0.5f), across(slider, 0.75f)});
  CHECK(contains(studio.last(), " mod phase " + tone + " pan 1 "));
  const auto unit = modulatorOn("pan").unit;
  toolkit.click(window, centre(unit), middle(unit));
  toolkit.clickItem(window, "##Combo_00", "Time");
  studio.finish();
  CHECK(startsWith(studio.last(), "mod length " + tone + " pan 1 "));
  CHECK(studio.last().ends_with("ms"));
  slider = modulatorOn("pan").length;
  studio.drag({across(slider, 0.5f), across(slider, 0.4f)});
  CHECK(contains(studio.last(), " mod length " + tone + " pan 1 "));
  CHECK(studio.last().ends_with("ms"));
  controlMenu(level, "Add envelope follower");
  CHECK(studio.last() == "mod add " + tone + " volume follower");
  slider = modulatorOn("volume").depth;
  studio.drag({across(slider, 0.5f), across(slider, 0.4f)});
  CHECK(contains(studio.last(), set + "volume.mod1.depth "));
  slider = modulatorOn("volume").attack;
  studio.drag({across(slider, 0.5f), across(slider, 0.3f)});
  CHECK(contains(studio.last(), " mod attack " + tone + " volume 1 "));
  slider = modulatorOn("volume").release;
  studio.drag({across(slider, 0.5f), across(slider, 0.4f)});
  CHECK(contains(studio.last(), " mod release " + tone + " volume 1 "));
  toolkit.rightClick(window, centre(balance), middle(balance));
  clickSubmenuItem(toolkit, window, "##arrangement", "##control menu", "Add controller",
                   "cc1 mod wheel");
  studio.finish();
  CHECK(studio.last() == "mod add " + tone + " pan controller cc1");
  const auto wheel = modulatorHeader(toolkit, window, studio.console, 0, "pan", 2);
  toolkit.rightClick(window, wheel.x, wheel.y);
  toolkit.clickMenuItem(window, "##arrangement", "##modulator menu", "Remove");
  studio.finish();
  CHECK(studio.last() == "mod remove " + tone + " pan 2");

  // The Device tab on tone, chosen by its header: the expression dragged, the pedal
  // switched on, the depth of the pitch bend's controller typed, and a lane added to
  // the instrument's volume from its menu there.
  const auto toneName = headerName(window, 0);
  studio.click(toneName.x, toneName.y);
  studio.openTab("Device");
  REQUIRE(window.chain().track() == studio.track(0).id);
  const auto chainRow = [&](const std::string& label) -> daw_gui::ChainRow {
    const auto chain = daw_gui::chainOf(studio.track(0));
    for (std::size_t i = 0; i < chain.at(0).controls.size(); ++i)
      if (chain[0].controls[i].label == label)
        return window.chain().areas().links.at(0).rows.at(i);
    FAIL("no control " << label);
    return {};
  };
  auto onChain = chainRow("expression").value;
  studio.drag({across(onChain, 0.5f), across(onChain, 0.7f), across(onChain, 0.6f)});
  CHECK(startsWith(studio.last(), "gesture chain-" + tone.substr(1) + '-'));
  CHECK(contains(studio.last(), " set " + tone + " instrument.expression "));
  onChain = chainRow("sustain").value;
  studio.click(centre(onChain), middle(onChain));
  CHECK(studio.last() == "set " + tone + " instrument.sustain on");
  onChain = chainRow("pitch bend").depth;
  pause(toolkit, window);
  toolkit.doubleClick(window, across(onChain, 0.1f).x, middle(onChain));
  toolkit.retype(window, "4096");
  studio.finish();
  CHECK(studio.last() == "set " + tone + " instrument.pitch-bend.mod1.depth 4096");
  controlMenu(chainRow("volume").value, "Add lane");
  CHECK(studio.last() == "lane add " + tone + " instrument.volume");
  studio.openTab("Mixer");
  REQUIRE(window.mixer().pane().height > 0);

  // The tempo lane from the Tempo field's menu, removed from its name's and
  // brought back by Ctrl+Z: points clicked in, one dragged, and the slowing
  // between them made a curve and bent.
  rightClickTempo(toolkit, window);
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Add lane");
  studio.finish();
  CHECK(studio.last() == "lane add tempo");
  const auto tempoLane = [&] { return tempoShown(toolkit, window, studio.console); };
  lane = tempoLane();
  const auto tempoName = window.arrangement().frame.tempoName;
  toolkit.rightClick(window, tempoName.x + 10, tempoName.y + 6);
  toolkit.clickMenuItem(window, "##arrangement", "##control menu", "Remove lane");
  studio.finish();
  CHECK(studio.last() == "lane remove tempo");
  toolkit.key(window, ImGuiKey_Z, true);
  studio.finish();
  CHECK(studio.last() == "undo");
  lane = tempoLane();
  at = inLane(lane, 4, 130);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add tempo 2:1 " + wordAt(lane, at.y));
  lane = tempoLane();
  at = inLane(lane, 10, 100);
  studio.doubleClick(at.x, at.y);
  CHECK(studio.last() == "point add tempo 3:3 " + wordAt(lane, at.y));
  lane = tempoLane();
  from = spotOf(lane, 3);
  to = inLane(lane, 12, 90);
  studio.drag({from, inLane(lane, 11, 95), to});
  CHECK(studio.last() == "point move tempo 3 4:1 " +
                             movedWord(lane, lane.lane.points.at(2), from.y, to.y));
  lane = tempoLane();
  at = inLane(lane, 8, 110);
  toolkit.rightClick(window, at.x, at.y);
  toolkit.clickMenuItem(window, "##arrangement", "##point menu", "Curve");
  studio.finish();
  CHECK(studio.last() == "point shape tempo 2 curve");
  lane = tempoLane();
  bend = daw_gui::curveHandle(lane, 1);
  REQUIRE(bend);
  studio.drag({{bend->x, bend->y}, {bend->x, bend->y - 8}});
  CHECK(startsWith(studio.last(), "point shape tempo 2 curve "));

  // A tempo typed in the field overrides the lane until its Re-enable; typed
  // again, and the volume's lane overridden too, Re-enable all plays both.
  typeTempo(toolkit, window, "132");
  studio.finish();
  CHECK(studio.last() == "tempo 132");
  clickTempoReenable(toolkit, window);
  studio.finish();
  CHECK(studio.last() == "lane enable tempo");
  typeTempo(toolkit, window, "126");
  studio.finish();
  CHECK(studio.last() == "tempo 126");
  // The tempo lane moved the tracks down by a row.
  const auto lowered = studio.header(0).volume;
  studio.drag({across(lowered, 0.5f), across(lowered, 0.4f)});
  REQUIRE(tempoLaneOf(studio.console).overridden);
  REQUIRE(controlOf(studio.console, 0, "volume").lane->overridden);
  toolkit.clickItem(window, "##transport", "Re-enable all");
  studio.finish();
  CHECK(studio.last() == "lane enable all");
  CHECK_FALSE(tempoLaneOf(studio.console).overridden);
  CHECK_FALSE(controlOf(studio.console, 0, "volume").lane->overridden);

  // A pan lane from the mixer strip's fader, which then overrides it: the
  // override is left in the song that is saved.
  const auto stripPan = studio.strip(0).controls.pan;
  controlMenu(stripPan, "Add lane");
  CHECK(studio.last() == "lane add " + tone + " pan");
  studio.drag({across(stripPan, 0.5f), across(stripPan, 0.3f)});
  CHECK(contains(studio.last(), " track pan " + tone + ' '));
  CHECK(controlOf(studio.console, 0, "pan").lane->overridden);
  // Typed into the same fader as it reads, the line holds the command's number.
  studio.doubleClick(across(stripPan, 0.8f).x, middle(stripPan));
  toolkit.retype(window, "L12.5");
  studio.finish();
  CHECK(studio.last() == "track pan " + tone + " -0.125");

  // A seek; then Ctrl+S saves through the chooser, and the File menu bounces.
  studio.click(studio.beatX(9.5), studio.ruler());
  CHECK(studio.last() == "seek 3:2");
  toolkit.key(window, ImGuiKey_S, true);
  studio.finish();
  CHECK(studio.last() == "save " + quoted(studio.project));
  toolkit.clickItem(window, "##transport", "File");
  toolkit.clickMenuItem(window, "##transport", "##file", "Bounce...");
  studio.finish();
  CHECK(studio.last() == "bounce " + quoted(studio.wav));

  const Lines lines = linesOf(studio.console);
  for (const auto& entry : studio.console.entries())
    CHECK_MESSAGE(!entry.failed, entry.line << " -> " << entry.reply);
  // No line stopped anything, and none was typed at the prompt: every one came
  // from a gesture.
  for (const std::string& line : lines) CHECK(line != "stop");
  // The song saved holds one of each: what the replay and the fresh process
  // below have to give back.
  const std::string view = studio.session.run("view");
  for (const char* part :
       {"signature bar 11 beat 40 numerator 3 denominator 4", "tempo-lane state on",
        "lane state on", "lane state overridden", "shape curve tension ",
        "kind lfo wave triangle", "unit ms amount ", "kind follower attack ",
        "controller name cc64 number 2", "controller name pitch-bend number 1",
        "control name \"instrument.sustain\" units \"flag\" value on",
        "control name \"instrument.pitch-bend.mod1.depth\" units \"\" value 4096"})
    CHECK_MESSAGE(contains(view, part), part);
  const auto savedBytes = bytesOf(studio.project);
  const auto bouncedBytes = bytesOf(studio.wav);
  REQUIRE(savedBytes.size() > 100);
  REQUIRE(bouncedBytes.size() > 44 + 4 * 48000);

  // The console's lines, as a script, on a new project in a fresh daw_cli: it
  // saves and bounces to the same files, which hold the same bytes.
  std::filesystem::remove(studio.project);
  std::filesystem::remove(studio.wav);
  std::string script;
  for (const std::string& line : lines) script += line + '\n';
  const auto scriptFile = studio.folder.write("session.txt", bytesOfText(script));
  const auto out = studio.folder.file("out.txt");
  CHECK(runCli("--script " + quoted(scriptFile), out) == 0);
  const std::string replayed = textOf(out);
  CAPTURE(replayed);
  CHECK(replayed.find("error:") == std::string::npos);
  CHECK(bytesOf(studio.project) == savedBytes);
  CHECK(bytesOf(studio.wav) == bouncedBytes);

  // The serialized view data the window drew from is printed again, byte for
  // byte, by a fresh daw_cli that opens the saved project, but the playhead,
  // which is where the user is and is not saved (docs/daw.md, View data).
  const auto viewFile = studio.folder.write("view.txt", bytesOfText("view\n"));
  const std::string opening =
      "--script " + quoted(viewFile) + ' ' + quoted(studio.project);
  REQUIRE(runCli(opening, out) == 0);
  const std::string reopened = textOf(out);
  CHECK(withoutPlayhead(reopened, "0") ==
        "opened " + studio.project + '\n' + withoutPlayhead(view, "9"));
}
