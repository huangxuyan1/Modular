# Dear ImGui as a build dependency of daw_gui (docs/daw-gui.md), for the Windows GUI
# targets only. Nothing here is committed source: CMake fetches the release v1.93.1
# (MIT; THIRD_PARTY_NOTICES.md) at configure time, as an archive of one pinned commit
# whose hash it checks, and compiles the files the window needs.

include(FetchContent)

set(MODULAR_IMGUI_COMMIT 1ddd7ee13d12cf2663ca175141e38398fab39711) # tag v1.93.1
FetchContent_Declare(modular_imgui_source
  URL "https://github.com/ocornut/imgui/archive/${MODULAR_IMGUI_COMMIT}.tar.gz"
  URL_HASH SHA256=746b8d9c2e5c636cb539b5495db4085b58bf724ec6d3f91d4a2dd2e02780196f)
# The archive has no top-level CMakeLists.txt, so this only downloads and unpacks it.
FetchContent_MakeAvailable(modular_imgui_source)
set(I "${modular_imgui_source_SOURCE_DIR}")

# The toolkit itself, with no platform or renderer, and its std::string text input.
add_library(modular_imgui STATIC
  ${I}/imgui.cpp ${I}/imgui_draw.cpp ${I}/imgui_tables.cpp ${I}/imgui_widgets.cpp
  ${I}/misc/cpp/imgui_stdlib.cpp)
target_include_directories(modular_imgui SYSTEM PUBLIC
  "${I}" "${I}/backends" "${I}/misc/cpp")
target_compile_definitions(modular_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS)

# The program's platform and renderer: a Win32 window drawn with Direct3D 11.
add_library(modular_imgui_win32_dx11 STATIC
  ${I}/backends/imgui_impl_win32.cpp ${I}/backends/imgui_impl_dx11.cpp)
target_link_libraries(modular_imgui_win32_dx11 PUBLIC modular_imgui d3d11 dxgi
  d3dcompiler dwmapi)

# The tests' platform and renderer: none. No window, no graphics device.
add_library(modular_imgui_null STATIC ${I}/backends/imgui_impl_null.cpp)
target_link_libraries(modular_imgui_null PUBLIC modular_imgui)
