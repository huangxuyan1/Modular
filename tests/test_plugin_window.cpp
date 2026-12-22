#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <imm.h>

#include "PluginFixtures.h"
#include "modular/Graph.h"
#include "modular/nodes/PluginNode.h"
#include "modular/nodes/PluginWindow.h"

// The plugin windows (PluginWindow.h), tested on Modular's own fixture plugins
// (tests/fixtures/plugins/): Test Synth's own window, laid out in TestSynth.cpp, and
// the generic window of Test Gain, Test Synth and Test Params. Each case acts as a person
// does, by messages to the windows a person would press, type into or scroll, and
// reads what reaches the node's edit handler. Everything runs on a private desktop, so
// no window reaches the screen.

using namespace modular;
using namespace modular::nodes;
using modular::test::FixtureResolver;

namespace {

constexpr PluginParamId kLevel = 1;               // Test Synth's
constexpr PluginParamId kGain = 1, kBypass = 2;   // Test Gain's
constexpr int kParamCount = 1800;                 // Test Params', ids 1 to 1800
constexpr wchar_t kSynthWindow[] = L"ModularTestSynthWindow";

// A private Win32 desktop that is never the input desktop, as the editor's tests make:
// the windows exist and paint there, and nothing reaches the screen or takes focus.
// The test thread moves there before it makes any window.
class PrivateDesktop {
public:
  PrivateDesktop() : original_(GetThreadDesktop(GetCurrentThreadId())) {
    const auto name =
        L"ModularPluginWindowTest-" + std::to_wstring(GetCurrentProcessId());
    desktop_ = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop_) throw std::runtime_error("could not create a private test desktop");
    if (!SetThreadDesktop(desktop_)) {
      CloseDesktop(desktop_);
      throw std::runtime_error("could not move the test thread to its private desktop");
    }
  }
  PrivateDesktop(const PrivateDesktop&) = delete;
  PrivateDesktop& operator=(const PrivateDesktop&) = delete;
  ~PrivateDesktop() {
    // A plugin's hidden windows may outlive the tests; process exit releases it then.
    if (SetThreadDesktop(original_)) CloseDesktop(desktop_);
  }

private:
  HDESK original_;
  HDESK desktop_ = nullptr;
};

// A plugin node on its own graph, with every edit that reaches its handler kept.
class Rig {
public:
  explicit Rig(std::string_view name) {
    PluginSetup setup;
    setup.reference = fixtures_.reference(name);
    node_ = &static_cast<PluginNode&>(
        graph_.node(graph_.addNode<PluginNode>(fixtures_, std::move(setup))));
    node_->onEdit([this](const PluginEdit& edit) { edits.push_back(edit); });
  }
  PluginNode& node() { return *node_; }
  const FixtureResolver& fixtures() const { return fixtures_; }

  std::vector<PluginEdit> edits;

private:
  FixtureResolver fixtures_;
  Graph graph_;
  PluginNode* node_ = nullptr;
};

// One of a bundle's test hooks, called as a test calls them in plugin_node_tests.
template <class... Args>
void hook(const FixtureResolver& fixtures, const char* bundle, const char* name,
          Args... args) {
  const auto library = fixtures.bundle(bundle) / "Contents" / "x86_64-win" / bundle;
  HMODULE module = LoadLibraryW(library.c_str());
  REQUIRE(module != nullptr);
  using Hook = void (*)(Args...);
  const auto call =
      reinterpret_cast<Hook>(reinterpret_cast<void*>(GetProcAddress(module, name)));
  REQUIRE(call != nullptr);
  call(args...);
  FreeLibrary(module);
}

// Test Synth's own window refuses to open while one lives.
class WindowFails {
public:
  explicit WindowFails(const FixtureResolver& fixtures) : fixtures_(fixtures) {
    hook(fixtures_, "TestSynth.vst3", "ModularFixtureWindowFails", 1);
  }
  ~WindowFails() { hook(fixtures_, "TestSynth.vst3", "ModularFixtureWindowFails", 0); }

private:
  const FixtureResolver& fixtures_;
};

HWND frameOf(const PluginWindow& window) { return static_cast<HWND>(window.handle()); }

HWND control(const PluginWindow& window, int id) {
  return GetDlgItem(frameOf(window), id);
}

std::wstring titleOf(HWND window) {
  wchar_t text[256]{};
  GetWindowTextW(window, text, 256);
  return text;
}

SIZE clientSize(HWND window) {
  RECT client{};
  GetClientRect(window, &client);
  return {client.right, client.bottom};
}

// A person's mouse, as messages to the window under it.
void press(HWND window, int x, int y) {
  SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
}
void move(HWND window, int x, int y) {
  SendMessageW(window, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, y));
}
void release(HWND window, int x, int y) {
  SendMessageW(window, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}
void click(HWND window, int x, int y) {
  press(window, x, y);
  release(window, x, y);
}

// A person's keyboard in the filter box: what was there selected and replaced.
void typeInto(HWND box, std::wstring_view text) {
  SendMessageW(box, EM_SETSEL, 0, -1);
  SendMessageW(box, WM_CHAR, VK_BACK, 0);
  for (const wchar_t c : text) SendMessageW(box, WM_CHAR, c, 0);
}

// A person dragging the frame's edge until its client area is this size.
void dragFrameTo(HWND frame, int width, int height) {
  RECT outer{0, 0, width, height};
  const auto style = static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_STYLE));
  const auto extended = static_cast<DWORD>(GetWindowLongPtrW(frame, GWL_EXSTYLE));
  AdjustWindowRectExForDpi(&outer, style, FALSE, extended, GetDpiForWindow(frame));
  SetWindowPos(frame, nullptr, 0, 0, outer.right - outer.left, outer.bottom - outer.top,
               SWP_NOMOVE | SWP_NOZORDER);
}

std::vector<PluginParamId> idsOf(const std::vector<PluginWindow::Row>& rows) {
  std::vector<PluginParamId> ids;
  for (const auto& row : rows) ids.push_back(row.id);
  return ids;
}

int childWindows(HWND frame) {
  int count = 0;
  EnumChildWindows(
      frame,
      [](HWND, LPARAM counted) {
        ++*reinterpret_cast<int*>(counted);
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&count));
  return count;
}

double valueAt(const PluginWindow::Area& area, int x) {
  const double span = area.right - 1 - area.left;
  return std::clamp((x - area.left) / span, 0.0, 1.0);
}

int middle(const PluginWindow::Area& area) { return (area.top + area.bottom) / 2; }

void checkEdit(const PluginEdit& edit, PluginEdit::Kind kind, PluginParamId param,
               double value = 0) {
  CHECK(edit.kind == kind);
  if (kind != PluginEdit::Kind::kChanged) CHECK(edit.param == param);
  if (kind == PluginEdit::Kind::kValue) CHECK(edit.value == value);
}

// Test Synth's Level value at x in its own window w pixels wide (TestSynth.cpp).
double synthLevelAt(int x, int width) {
  return std::clamp(static_cast<double>(x - 10) / (width - 21), 0.0, 1.0);
}

} // namespace

TEST_CASE("Test Synth's own window opens with its name and size, and closes leaving "
          "the plugin as it was") {
  Rig rig("Test Synth");
  const auto state = rig.node().state();
  {
    PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
    CHECK(window.kind() == PluginWindow::Kind::kOwn);
    CHECK(window.notice().empty());
    REQUIRE(window.isOpen());
    const HWND frame = frameOf(window);
    REQUIRE(IsWindow(frame));
    CHECK(IsWindowVisible(frame));
    CHECK(GetParent(frame) == nullptr); // floating: a window of its own
    CHECK(titleOf(frame) == L"Test Synth");
    CHECK(clientSize(frame).cx == 320);
    CHECK(clientSize(frame).cy == 120);
    const HWND view = FindWindowExW(frame, nullptr, kSynthWindow, nullptr);
    REQUIRE(view != nullptr);
    CHECK(clientSize(view).cx == 320);
    CHECK(window.rows().empty()); // no generic window
    CHECK_FALSE(window.sliderArea(kLevel));

    // A person closes it at its close box.
    SendMessageW(frame, WM_CLOSE, 0, 0);
    CHECK_FALSE(window.isOpen());
    CHECK(window.handle() == nullptr);
    CHECK_FALSE(IsWindow(frame));
    CHECK_FALSE(IsWindow(view));
    window.close(); // closing again does nothing
  }
  CHECK(rig.node().loaded());
  CHECK(rig.node().state() == state);
  CHECK(rig.node().warnings().empty());
  CHECK(rig.edits.empty());

  // It opens again, and goes with its object.
  HWND frame = nullptr;
  {
    PluginWindow again(rig.node(), PluginWindow::Kind::kOwn);
    frame = frameOf(again);
    CHECK(IsWindow(frame));
  }
  CHECK_FALSE(IsWindow(frame));
  CHECK(rig.node().state() == state);
}

TEST_CASE("a drag in Test Synth's own window gives one begin, its values and one end") {
  Rig rig("Test Synth");
  PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
  const HWND view = FindWindowExW(frameOf(window), nullptr, kSynthWindow, nullptr);
  REQUIRE(view != nullptr);

  press(view, 89, 23);
  move(view, 167, 31);
  move(view, 167, 29); // the same value: nothing sent
  move(view, 251, 19);
  move(view, 401, 23); // past the end: clamped to 1
  release(view, 401, 23);

  REQUIRE(rig.edits.size() == 6);
  checkEdit(rig.edits[0], PluginEdit::Kind::kBegin, kLevel);
  checkEdit(rig.edits[1], PluginEdit::Kind::kValue, kLevel, synthLevelAt(89, 320));
  checkEdit(rig.edits[2], PluginEdit::Kind::kValue, kLevel, synthLevelAt(167, 320));
  checkEdit(rig.edits[3], PluginEdit::Kind::kValue, kLevel, synthLevelAt(251, 320));
  checkEdit(rig.edits[4], PluginEdit::Kind::kValue, kLevel, 1.0);
  checkEdit(rig.edits[5], PluginEdit::Kind::kEnd, kLevel);
  CHECK(rig.node().paramValue(kLevel) == 1.0);
  CHECK(rig.node().lastTouched() == kLevel);
  CHECK(rig.node().setValues().empty()); // the plugin's own edit, not a value set
}

TEST_CASE("Test Synth's own window reports a change that is no param") {
  Rig rig("Test Synth");
  const auto state = rig.node().state();
  PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
  const HWND view = FindWindowExW(frameOf(window), nullptr, kSynthWindow, nullptr);
  REQUIRE(view != nullptr);

  click(view, 53, 61); // Change
  REQUIRE(rig.edits.size() == 1);
  checkEdit(rig.edits[0], PluginEdit::Kind::kChanged, 0);
  CHECK_FALSE(rig.node().lastTouched());
  click(view, 2, 2); // no area: nothing
  CHECK(rig.edits.size() == 1);
  CHECK(rig.node().state() == state); // the fixture's change keeps no bytes
}

TEST_CASE("Test Synth's own window grows as the plugin asks, and a person resizes it "
          "within the plugin's limits") {
  Rig rig("Test Synth");
  PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
  const HWND frame = frameOf(window);
  const HWND view = FindWindowExW(frame, nullptr, kSynthWindow, nullptr);
  REQUIRE(view != nullptr);
  CHECK((GetWindowLongPtrW(frame, GWL_STYLE) & WS_THICKFRAME) != 0); // it can resize

  click(view, 211, 67); // Grow: 40 more pixels of height
  CHECK(clientSize(frame).cx == 320);
  CHECK(clientSize(frame).cy == 160);
  CHECK(clientSize(view).cy == 160);
  CHECK(rig.edits.empty());

  dragFrameTo(frame, 401, 307);
  CHECK(clientSize(frame).cx == 401);
  CHECK(clientSize(frame).cy == 307);
  CHECK(clientSize(view).cx == 401);
  CHECK(clientSize(view).cy == 307);

  // Smaller than the plugin allows: it takes 200 x 100, and the frame fits that.
  dragFrameTo(frame, 151, 61);
  CHECK(clientSize(frame).cx == 200);
  CHECK(clientSize(frame).cy == 100);
  CHECK(clientSize(view).cx == 200);
  CHECK(clientSize(view).cy == 100);

  // At its new width a drag reads its new layout.
  press(view, 97, 23);
  release(view, 97, 23);
  REQUIRE(rig.edits.size() == 3);
  checkEdit(rig.edits[1], PluginEdit::Kind::kValue, kLevel, synthLevelAt(97, 200));

  // A person dragging the bottom left corner in and down, past the plugin's least
  // width: the drag is held at what the plugin took, its right edge where it was.
  RECT outer{};
  GetWindowRect(frame, &outer);
  RECT dragged = outer;
  dragged.left += 37;
  dragged.bottom += 53;
  SendMessageW(frame, WM_SIZING, WMSZ_BOTTOMLEFT, reinterpret_cast<LPARAM>(&dragged));
  CHECK(dragged.left == outer.left); // 200 wide already
  CHECK(dragged.right == outer.right);
  CHECK(dragged.top == outer.top);
  CHECK(dragged.bottom == outer.bottom + 53); // the plugin took 200 x 153
  CHECK(clientSize(view).cy == 153);
}

TEST_CASE("a plugin with no window of its own gets the generic window, and says so") {
  Rig rig("Test Gain");
  PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
  CHECK(window.kind() == PluginWindow::Kind::kGeneric);
  CHECK(window.notice() == "Test Gain has no window of its own");
  CHECK(titleOf(frameOf(window)) == L"Test Gain");
  // The notice is shown, above the filter box.
  CHECK(FindWindowExW(frameOf(window), nullptr, L"Static",
                      L"Test Gain has no window of its own") != nullptr);
  CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{kGain, kBypass});
}

TEST_CASE("a window that will not open is reported by name, and the generic window "
          "opens in its place") {
  Rig rig("Test Synth");
  const WindowFails fails(rig.fixtures());
  PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
  CHECK(window.kind() == PluginWindow::Kind::kGeneric);
  CHECK(window.notice() ==
        "Test Synth's own window would not open: it refused the window it was given");
  CHECK(FindWindowExW(frameOf(window), nullptr, kSynthWindow, nullptr) == nullptr);
  // Its one automatable param; the controllers' params are hidden.
  const auto rows = window.rows();
  REQUIRE(rows.size() == 1);
  CHECK(rows[0].id == kLevel);
  CHECK(rows[0].name == "Level");
}

TEST_CASE("the generic window lists every automatable param with the plugin's text") {
  Rig rig("Test Gain");
  rig.node().setParam(kGain, 0.25);
  PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric, "Bass: Test Gain");
  CHECK(window.kind() == PluginWindow::Kind::kGeneric);
  CHECK(window.notice().empty()); // asked for, so nothing refused
  CHECK(titleOf(frameOf(window)) == L"Bass: Test Gain");
  CHECK(FindWindowExW(frameOf(window), nullptr, L"Static",
                      L"Test Gain has no window of its own") == nullptr);
  const auto rows = window.rows();
  REQUIRE(rows.size() == 2);
  CHECK(rows[0].id == kGain);
  CHECK(rows[0].name == "Gain");
  CHECK(rows[0].value == 0.25);
  CHECK(rows[0].text == "-6.0 dB");
  CHECK(rows[1].id == kBypass);
  CHECK(rows[1].name == "Bypass");
  CHECK(rows[1].value == 0);
  CHECK(rows[1].text == rig.node().paramText(kBypass, 0));
  CHECK_FALSE(rows[1].text.empty());
  // Each is a slider in view, Gain's above Bypass's.
  const auto gain = window.sliderArea(kGain), bypass = window.sliderArea(kBypass);
  REQUIRE(gain);
  REQUIRE(bypass);
  CHECK(gain->right > gain->left);
  CHECK(gain->bottom <= bypass->top);
  CHECK_FALSE(window.sliderArea(99));

  // A value set elsewhere shows as it is.
  rig.node().setParam(kGain, 0);
  CHECK(window.rows()[0].text == "-inf dB");
  CHECK(rig.edits.empty());
}

TEST_CASE("a slider drag in the generic window gives one begin, its values and one end") {
  Rig rig("Test Gain");
  PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
  const HWND list = control(window, PluginWindow::kParamList);
  REQUIRE(list != nullptr);
  const auto area = window.sliderArea(kGain);
  REQUIRE(area);
  const int y = middle(*area);
  const int width = area->right - area->left;
  const int x1 = area->left + 3, x2 = area->left + width / 3, x3 = area->left + width / 2;

  press(list, x1, y);
  move(list, x2, y + 3);
  move(list, x2, y - 2); // the same value: nothing sent
  move(list, x3, area->bottom + 40); // off the row: the drag goes on
  move(list, area->right + 57, y); // past the end: clamped to 1
  release(list, area->right + 57, y);

  REQUIRE(rig.edits.size() == 6);
  checkEdit(rig.edits[0], PluginEdit::Kind::kBegin, kGain);
  checkEdit(rig.edits[1], PluginEdit::Kind::kValue, kGain, valueAt(*area, x1));
  checkEdit(rig.edits[2], PluginEdit::Kind::kValue, kGain, valueAt(*area, x2));
  checkEdit(rig.edits[3], PluginEdit::Kind::kValue, kGain, valueAt(*area, x3));
  checkEdit(rig.edits[4], PluginEdit::Kind::kValue, kGain, 1.0);
  checkEdit(rig.edits[5], PluginEdit::Kind::kEnd, kGain);
  // The plugin took it as its own window's: its value, its text, the last touched.
  CHECK(rig.node().paramValue(kGain) == 1.0);
  CHECK(window.rows()[0].value == 1.0);
  CHECK(window.rows()[0].text == "6.0 dB");
  CHECK(rig.node().lastTouched() == kGain);
  CHECK(rig.node().setValues().empty());

  // A press outside every slider, and a move with none pressed, edit nothing.
  press(list, area->left - 5, y);
  move(list, x2, y);
  release(list, x2, y);
  CHECK(rig.edits.size() == 6);

  // A press at the slider's right end is 1, and a release there ends it.
  const auto bypass = window.sliderArea(kBypass);
  REQUIRE(bypass);
  press(list, bypass->right - 1, middle(*bypass));
  release(list, bypass->right - 1, middle(*bypass));
  REQUIRE(rig.edits.size() == 9);
  checkEdit(rig.edits[6], PluginEdit::Kind::kBegin, kBypass);
  checkEdit(rig.edits[7], PluginEdit::Kind::kValue, kBypass, 1.0);
  checkEdit(rig.edits[8], PluginEdit::Kind::kEnd, kBypass);
  CHECK(rig.node().lastTouched() == kBypass);
}

TEST_CASE("the filter shows only the params whose names hold each word typed") {
  SUBCASE("Test Gain") {
    Rig rig("Test Gain");
    PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
    const HWND box = control(window, PluginWindow::kFilterBox);
    REQUIRE(box != nullptr);
    typeInto(box, L"gain");
    CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{kGain});
    CHECK(window.sliderArea(kGain));
    CHECK_FALSE(window.sliderArea(kBypass)); // not listed, so nowhere
    typeInto(box, L"BYP");
    CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{kBypass});
    typeInto(box, L"a s"); // Bypass holds both words, Gain only one
    CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{kBypass});
    typeInto(box, L"reverb");
    CHECK(window.rows().empty());
    typeInto(box, L"  ");
    CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{kGain, kBypass});
    CHECK(rig.edits.empty());
  }
  SUBCASE("Test Params") {
    Rig rig("Test Params");
    PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
    const HWND box = control(window, PluginWindow::kFilterBox);
    const auto holding = [](std::vector<std::string> words) {
      std::vector<PluginParamId> ids;
      for (int param = 1; param <= kParamCount; ++param) {
        const auto name = "param " + std::to_string(param);
        if (std::all_of(words.begin(), words.end(), [&](const std::string& word) {
              return name.find(word) != std::string::npos;
            }))
          ids.push_back(static_cast<PluginParamId>(param));
      }
      return ids;
    };
    typeInto(box, L"17");
    CHECK(idsOf(window.rows()) == holding({"17"}));
    CHECK(window.rows().size() == 137); // among them 17, 170 to 179 and 1700 to 1799
    typeInto(box, L"Param 1 8");
    CHECK(idsOf(window.rows()) == holding({"param", "1", "8"}));
    typeInto(box, L"1800");
    CHECK(idsOf(window.rows()) == std::vector<PluginParamId>{1800});
    CHECK(window.sliderArea(1800)); // the one row, in view
  }
}

TEST_CASE("the generic window scrolls through 1,800 params with a handful of windows") {
  Rig rig("Test Params");
  PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
  const HWND list = control(window, PluginWindow::kParamList);
  REQUIRE(list != nullptr);
  const auto rows = window.rows();
  REQUIRE(rows.size() == kParamCount);
  CHECK(rows.front().name == "Param 1");
  CHECK(rows.back().name == "Param 1800");
  // The label, the filter box and the list: no window per param.
  CHECK(childWindows(frameOf(window)) == 3);

  CHECK(window.sliderArea(1));
  CHECK_FALSE(window.sliderArea(kParamCount)); // far below the view

  SendMessageW(list, WM_VSCROLL, SB_BOTTOM, 0); // the scroll bar, dragged to the end
  CHECK_FALSE(window.sliderArea(1));
  const auto last = window.sliderArea(kParamCount);
  REQUIRE(last);
  press(list, last->left + 11, middle(*last));
  release(list, last->left + 11, middle(*last));
  REQUIRE(rig.edits.size() == 3);
  checkEdit(rig.edits[0], PluginEdit::Kind::kBegin, kParamCount);
  checkEdit(rig.edits[1], PluginEdit::Kind::kValue, kParamCount,
            valueAt(*last, last->left + 11));
  checkEdit(rig.edits[2], PluginEdit::Kind::kEnd, kParamCount);
  CHECK(rig.node().paramValue(kParamCount) == valueAt(*last, last->left + 11));

  // The wheel: up from the end, then down past the top's first rows.
  SendMessageW(list, WM_VSCROLL, SB_TOP, 0);
  CHECK(window.sliderArea(1));
  SendMessageW(list, WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
  CHECK_FALSE(window.sliderArea(1)); // three rows down
  CHECK_FALSE(window.sliderArea(3));
  CHECK(window.sliderArea(4));
  SendMessageW(list, WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), 0);
  CHECK(window.sliderArea(1));
  // The keyboard's End, in the list.
  SendMessageW(list, WM_KEYDOWN, VK_END, 0);
  CHECK(window.sliderArea(kParamCount));
}

TEST_CASE("the generic window draws again within a tick when a value it shows "
          "changes elsewhere") {
  Rig rig("Test Gain");
  PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
  const HWND list = control(window, PluginWindow::kParamList);
  REQUIRE(list != nullptr);
  // Its timer's ticks alone, with paints left waiting, for a fifth of a second.
  const auto ticks = [] {
    const auto until = GetTickCount64() + 200;
    MSG message;
    while (GetTickCount64() < until) {
      while (PeekMessageW(&message, nullptr, WM_TIMER, WM_TIMER, PM_REMOVE))
        DispatchMessageW(&message);
      Sleep(10);
    }
  };
  UpdateWindow(list); // drawn as it is
  ticks();
  CHECK_FALSE(GetUpdateRect(list, nullptr, FALSE)); // nothing changed, nothing to draw
  rig.node().setParam(kGain, 0.125); // as a command would
  ticks();
  CHECK(GetUpdateRect(list, nullptr, FALSE));
  UpdateWindow(list);
  ticks();
  CHECK_FALSE(GetUpdateRect(list, nullptr, FALSE));
  CHECK(rig.edits.empty());
}

TEST_CASE("closing a window mid-drag ends the edit") {
  SUBCASE("the generic window") {
    Rig rig("Test Gain");
    PluginWindow window(rig.node(), PluginWindow::Kind::kGeneric);
    const auto area = window.sliderArea(kGain);
    REQUIRE(area);
    press(control(window, PluginWindow::kParamList), area->left + 7, middle(*area));
    REQUIRE(rig.edits.size() == 2);
    window.close();
    REQUIRE(rig.edits.size() == 3);
    checkEdit(rig.edits[2], PluginEdit::Kind::kEnd, kGain);
  }
  SUBCASE("Test Synth's own window, which leaves its edit open") {
    Rig rig("Test Synth");
    PluginWindow window(rig.node(), PluginWindow::Kind::kOwn);
    const HWND view = FindWindowExW(frameOf(window), nullptr, kSynthWindow, nullptr);
    REQUIRE(view != nullptr);
    press(view, 41, 17);
    REQUIRE(rig.edits.size() == 2);
    CHECK(rig.node().editsUnderWay() == std::vector<PluginParamId>{kLevel});
    SendMessageW(frameOf(window), WM_CLOSE, 0, 0);
    REQUIRE(rig.edits.size() == 3); // the window ended it
    checkEdit(rig.edits[2], PluginEdit::Kind::kEnd, kLevel);
    CHECK(rig.node().editsUnderWay().empty());
  }
}

TEST_CASE("one window of each kind per plugin, on the thread that made it, and none "
          "while missing") {
  Rig rig("Test Gain");
  {
    PluginWindow first(rig.node(), PluginWindow::Kind::kGeneric);
    CHECK_THROWS_WITH_AS(PluginWindow(rig.node(), PluginWindow::Kind::kGeneric),
                         "plugin window: Test Gain has its generic window open already",
                         std::invalid_argument);
    // Its own would be the generic one too, which is open.
    CHECK_THROWS_WITH_AS(PluginWindow(rig.node(), PluginWindow::Kind::kOwn),
                         "plugin window: Test Gain has no window of its own, and its "
                         "generic window is open already",
                         std::invalid_argument);
    CHECK(first.isOpen()); // the refused ones touched it not
    SendMessageW(frameOf(first), WM_CLOSE, 0, 0);
    PluginWindow second(rig.node(), PluginWindow::Kind::kOwn); // closed, so free
    CHECK(second.isOpen());
    CHECK(second.kind() == PluginWindow::Kind::kGeneric);
  }
  PluginWindow third(rig.node(), PluginWindow::Kind::kGeneric);
  CHECK(third.isOpen());
  third.close();

  // A plugin's own window and its generic one, side by side, and a second plugin's.
  Rig other("Test Synth");
  PluginWindow synth(other.node(), PluginWindow::Kind::kOwn);
  PluginWindow synthParams(other.node(), PluginWindow::Kind::kGeneric);
  PluginWindow gain(rig.node(), PluginWindow::Kind::kGeneric);
  CHECK(synth.kind() == PluginWindow::Kind::kOwn);
  CHECK(synthParams.kind() == PluginWindow::Kind::kGeneric);
  CHECK(frameOf(synth) != frameOf(synthParams));
  CHECK(frameOf(gain) != frameOf(synthParams));
  CHECK_THROWS_WITH_AS(PluginWindow(other.node(), PluginWindow::Kind::kOwn),
                       "plugin window: Test Synth has its own window open already",
                       std::invalid_argument);
  // An edit in one shows in the other.
  const HWND view = FindWindowExW(frameOf(synth), nullptr, kSynthWindow, nullptr);
  REQUIRE(view != nullptr);
  click(view, 167, 23);
  CHECK(synthParams.rows()[0].value == synthLevelAt(167, 320));
  gain.close();

  std::string refused;
  std::thread([&] {
    try {
      PluginWindow elsewhere(rig.node(), PluginWindow::Kind::kGeneric);
    } catch (const std::invalid_argument& why) {
      refused = why.what();
    }
  }).join();
  CHECK(refused == "plugin window: Test Gain belongs to another thread, the one that "
                   "made it");

  FixtureResolver fixtures;
  PluginSetup setup;
  setup.reference = fixtures.reference("Test Synth");
  setup.kind = PluginKind::kInstrument;
  fixtures.remove(setup.reference.classId);
  Graph graph;
  auto& missing =
      static_cast<PluginNode&>(graph.node(graph.addNode<PluginNode>(fixtures, setup)));
  REQUIRE_FALSE(missing.loaded());
  CHECK_THROWS_WITH_AS(PluginWindow(missing, PluginWindow::Kind::kGeneric),
                       "plugin window: Test Synth (Modular Tests 1.0.0) is missing",
                       std::invalid_argument);
}

TEST_CASE("whether a window is open is nothing the plugin or its node keeps") {
  Rig rig("Test Synth");
  rig.node().setParam(kLevel, 0.625);
  const auto state = rig.node().state();
  const auto values = rig.node().setValues();
  const auto inputs = rig.node().paramInputs();
  for (const auto kind : {PluginWindow::Kind::kOwn, PluginWindow::Kind::kGeneric}) {
    PluginWindow window(rig.node(), kind);
    pumpPluginMessages(); // its timers and paints, as an app's loop runs them
    CHECK(rig.node().state() == state);
    window.close();
    CHECK(rig.node().state() == state);
    CHECK(rig.node().setValues() == values);
    CHECK(rig.node().paramInputs() == inputs);
    CHECK(rig.node().paramValue(kLevel) == 0.625);
    CHECK(rig.node().warnings().empty());
  }
  CHECK(rig.edits.empty());
}

int main(int argc, char** argv) {
  // No input method: on a desktop of its own, with no text service running, focusing
  // a text box waits 2 s from the fifth window on. No test types in another script.
  ImmDisableIME(static_cast<DWORD>(-1));
  const PrivateDesktop desktop; // before this thread makes any window
  doctest::Context context(argc, argv);
  return context.run();
}
