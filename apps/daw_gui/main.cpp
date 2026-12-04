#include <windows.h>

#include <d3d11.h>
#include <shellapi.h>
#include <shlobj.h>

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>

#include "Console.h"
#include "Pacer.h"
#include "Session.h"
#include "Window.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(
    HWND window, UINT message, WPARAM wParam, LPARAM lParam);

// daw_gui [project file]: the DAW's window, one DAW session on a Win32 window drawn
// with Direct3D 11. A project file given as the argument is opened first, as a line
// in the console. docs/daw-gui.md describes the window.
namespace {

constexpr wchar_t kUsage[] = L"usage: daw_gui [project file]";
constexpr float kFontSize = 16.0f;

// The Direct3D device, its swap chain and the view of its back buffer.
struct Graphics {
  ID3D11Device* device = nullptr;
  ID3D11DeviceContext* context = nullptr;
  IDXGISwapChain* swapChain = nullptr;
  ID3D11RenderTargetView* target = nullptr;

  bool create(HWND window) {
    DXGI_SWAP_CHAIN_DESC chain{};
    chain.BufferCount = 2;
    chain.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    chain.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    chain.OutputWindow = window;
    chain.SampleDesc.Count = 1;
    chain.Windowed = TRUE;
    chain.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    // The hardware first, then Windows' software rasterizer.
    for (const D3D_DRIVER_TYPE driver :
         {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
      if (D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, levels, 2,
                                        D3D11_SDK_VERSION, &chain, &swapChain, &device,
                                        nullptr, &context) == S_OK) {
        return createTarget();
      }
    }
    return false;
  }

  // Makes the view of the back buffer that a frame draws into; without one, a
  // frame is skipped.
  bool createTarget() {
    ID3D11Texture2D* backBuffer = nullptr;
    if (FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) return false;
    const HRESULT made = device->CreateRenderTargetView(backBuffer, nullptr, &target);
    backBuffer->Release();
    if (FAILED(made)) target = nullptr;
    return target != nullptr;
  }

  void releaseTarget() {
    if (target) target->Release();
    target = nullptr;
  }

  void resize(UINT width, UINT height) {
    releaseTarget();
    if (SUCCEEDED(swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0))) {
      createTarget();
    }
  }

  ~Graphics() {
    releaseTarget();
    if (swapChain) swapChain->Release();
    if (context) context->Release();
    if (device) device->Release();
  }
};

// A size the window was given, applied before the next frame.
UINT pendingWidth = 0;
UINT pendingHeight = 0;

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
  if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam)) return TRUE;
  switch (message) {
  case WM_SIZE:
    if (wParam != SIZE_MINIMIZED) {
      pendingWidth = LOWORD(lParam);
      pendingHeight = HIWORD(lParam);
    }
    return 0;
  case WM_SYSCOMMAND:
    // Alt alone does not open the system menu; the window's own keys have it.
    if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
    break;
  case WM_DESTROY:
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProcW(window, message, wParam, lParam);
}

std::string utf8(const std::filesystem::path& path) {
  const auto spelled = path.u8string();
  return std::string(spelled.begin(), spelled.end());
}

// Text is drawn in the system's own interface font, read from the Windows fonts
// folder at run time; the repository ships no font. Without it the toolkit's
// built-in font stands in.
void loadFont(float scale) {
  ImGuiIO& io = ImGui::GetIO();
  PWSTR folder = nullptr;
  if (SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &folder) == S_OK) {
    const std::filesystem::path file = std::filesystem::path(folder) / L"segoeui.ttf";
    CoTaskMemFree(folder);
    std::error_code error;
    if (std::filesystem::is_regular_file(file, error) &&
        io.Fonts->AddFontFromFileTTF(utf8(file).c_str(), kFontSize * scale)) {
      return;
    }
  } else {
    CoTaskMemFree(folder);
  }
  io.Fonts->AddFontDefault();
}

int run(HINSTANCE instance, const std::optional<std::filesystem::path>& project) {
  ImGui_ImplWin32_EnableDpiAwareness();
  const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(
      MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));

  WNDCLASSEXW windowClass{sizeof(windowClass)};
  windowClass.style = CS_CLASSDC;
  windowClass.lpfnWndProc = windowProcedure;
  windowClass.hInstance = instance;
  windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  windowClass.lpszClassName = L"ModularDawGui";
  RegisterClassExW(&windowClass);
  HWND window = CreateWindowW(
      windowClass.lpszClassName, L"daw_gui", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
      CW_USEDEFAULT, static_cast<int>(1280 * scale), static_cast<int>(800 * scale),
      nullptr, nullptr, instance, nullptr);
  Graphics graphics;
  if (!window || !graphics.create(window)) {
    MessageBoxW(window, L"daw_gui could not start Direct3D 11.", L"daw_gui",
                MB_ICONERROR);
    if (window) DestroyWindow(window);
    return 1;
  }

  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  // Where the user was looking is not kept between runs.
  io.IniFilename = nullptr;
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  // A caret that blinks would need frames while the window rests.
  io.ConfigInputTextCursorBlink = false;
  ImGui::StyleColorsDark();
  ImGui::GetStyle().ScaleAllSizes(scale);
  loadFont(scale);
  ImGui_ImplWin32_Init(window);
  ImGui_ImplDX11_Init(graphics.device, graphics.context);

  int result = 0;
  {
    modular::daw::Session session;
    daw_gui::Console console(session);
    daw_gui::Window drawing(console);
    if (project) console.open(utf8(*project));

    ShowWindow(window, SW_SHOWDEFAULT);
    UpdateWindow(window);

    daw_gui::Pacer pacer;
    bool done = false;
    while (!done) {
      // Rest until a message comes when no frame is due.
      if (!pacer.shouldDraw()) WaitMessage();
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) {
          done = true;
          result = static_cast<int>(message.wParam);
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
        pacer.input();
      }
      if (done || !pacer.shouldDraw()) continue;

      if (pendingWidth != 0 && pendingHeight != 0) {
        graphics.resize(pendingWidth, pendingHeight);
        pendingWidth = pendingHeight = 0;
      }
      ImGui_ImplDX11_NewFrame();
      ImGui_ImplWin32_NewFrame();
      ImGui::NewFrame();
      drawing.draw();
      ImGui::Render();
      if (graphics.target) {
        const float clear[4] = {0.1f, 0.1f, 0.11f, 1.0f};
        graphics.context->OMSetRenderTargets(1, &graphics.target, nullptr);
        graphics.context->ClearRenderTargetView(graphics.target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        graphics.swapChain->Present(1, 0);
      }
      pacer.drew();

      // `quit` typed in the console ends the program as closing the window does.
      if (console.quitting()) {
        DestroyWindow(window);
        done = true;
      }
    }
  }

  ImGui_ImplDX11_Shutdown();
  ImGui_ImplWin32_Shutdown();
  ImGui::DestroyContext();
  UnregisterClassW(windowClass.lpszClassName, instance);
  return result;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
  // Wide arguments, so a file name outside the ANSI code page arrives whole.
  int count = 0;
  wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
  if (!arguments) return 2;
  std::optional<std::filesystem::path> project;
  if (count == 2) project = arguments[1];
  LocalFree(arguments);
  if (count > 2) {
    MessageBoxW(nullptr, kUsage, L"daw_gui", MB_ICONERROR);
    return 2;
  }
  return run(instance, project);
}
