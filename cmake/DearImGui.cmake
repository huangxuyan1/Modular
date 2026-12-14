# Dear ImGui as a build dependency of daw_gui (docs/daw-gui.md), for the GUI targets
# only: on Windows, and on macOS (docs/macos.md) with GLFW. Nothing here is committed
# source: CMake fetches the release v1.93.1 (MIT; THIRD_PARTY_NOTICES.md) at configure
# time, as an archive of one pinned commit whose hash it checks, and compiles the files
# the window needs.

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

if(WIN32)
  # The program's platform and renderer: a Win32 window drawn with Direct3D 11.
  add_library(modular_imgui_win32_dx11 STATIC
    ${I}/backends/imgui_impl_win32.cpp ${I}/backends/imgui_impl_dx11.cpp)
  target_link_libraries(modular_imgui_win32_dx11 PUBLIC modular_imgui d3d11 dxgi
    d3dcompiler dwmapi)
else()
  # Elsewhere a GLFW window drawn with OpenGL 3. GLFW 3.4 (zlib; THIRD_PARTY_NOTICES.md)
  # is fetched as Dear ImGui is, as the archive of one pinned commit whose hash CMake
  # checks, and built as a static library with nothing but the library itself: on
  # Linux, its X11 platform alone.
  set(MODULAR_GLFW_COMMIT 7b6aead9fb88b3623e3b3725ebb42670cbe4c579) # tag 3.4
  FetchContent_Declare(modular_glfw_source
    URL "https://github.com/glfw/glfw/archive/${MODULAR_GLFW_COMMIT}.tar.gz"
    URL_HASH SHA256=169d49096e339caabbc12e1762273c5cb9130a535a282ba46cf5c14ab6e55694)
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF)
  FetchContent_MakeAvailable(modular_glfw_source)
  find_package(OpenGL REQUIRED)
  add_library(modular_imgui_glfw_opengl3 STATIC
    ${I}/backends/imgui_impl_glfw.cpp ${I}/backends/imgui_impl_opengl3.cpp)
  target_link_libraries(modular_imgui_glfw_opengl3 PUBLIC modular_imgui glfw
    OpenGL::GL)
endif()

# The tests' platform and renderer: none. No window, no graphics device.
add_library(modular_imgui_null STATIC ${I}/backends/imgui_impl_null.cpp)
target_link_libraries(modular_imgui_null PUBLIC modular_imgui)
