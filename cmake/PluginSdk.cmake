# VST3 plugin hosting: Steinberg's VST 3 SDK as a build dependency (MODULAR_VST3).
# Windows only, never under Emscripten. Nothing here is committed source: CMake fetches
# the SDK (MIT since 3.8; THIRD_PARTY_NOTICES.md) at configure time and compiles the
# files Modular needs from it.
#
# The three host-side repositories at the tag v3.8.1_build_84, each as an archive of the
# commit the tag names, whose hash CMake checks, as cmake/DearImGui.cmake fetches its
# toolkit. They are laid out as the SDK's superproject lays them out (pluginterfaces/,
# base/, public.sdk/ under one root), so the SDK's own #include paths resolve. None has
# a top-level CMakeLists.txt, so FetchContent_MakeAvailable only unpacks them.

include(FetchContent)

set(MODULAR_PLUGIN_SDK "${FETCHCONTENT_BASE_DIR}/vst3sdk")
# Each part: its folder, its repository, the commit the tag names and the SHA-256 of
# that commit's archive.
function(modular_fetch_plugin_sdk part repo commit hash)
  FetchContent_Declare(${repo}
    URL "https://github.com/steinbergmedia/${repo}/archive/${commit}.tar.gz"
    URL_HASH SHA256=${hash}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_DIR "${MODULAR_PLUGIN_SDK}/${part}")
  FetchContent_MakeAvailable(${repo})
endfunction()
modular_fetch_plugin_sdk(pluginterfaces vst3_pluginterfaces
  4f547e8e102b47de4a8b8aaf343c73b700786372
  ee70777eebb8450fc04fae2a6dd452f723d12bfb8222af443b8c1f8a9259089a)
modular_fetch_plugin_sdk(base vst3_base
  fcf9da0bd27a16f7f03773a3a39822f28f5c8477
  3753d45a79b5e324c2843d74a18c8f1117fe0b1118fa9312658aecf6360ec603)
modular_fetch_plugin_sdk(public.sdk vst3_public_sdk
  586dc5e6c8012c3e4b01c79389375cbe96bdb1da
  71319491b771068b8e2c5374c22830a339677e9d54c4cd33af4a0aa210e4c838)

set(S "${MODULAR_PLUGIN_SDK}")

# Shared by the host and the fixture plugins: pluginterfaces and base. The usage
# requirements are what the SDK's own CMake would otherwise set: its Windows code calls
# the wide Win32 functions through the UNICODE macros, its debug helpers want
# DEVELOPMENT or RELEASE, and it detects C++20 through __cplusplus, which MSVC reports as
# 199711L without /Zc:__cplusplus. PUBLIC, since Vst3Format.cpp includes SDK headers.
add_library(modular_plugin_sdk STATIC
  ${S}/pluginterfaces/base/coreiids.cpp
  ${S}/pluginterfaces/base/funknown.cpp
  ${S}/pluginterfaces/base/ustring.cpp
  ${S}/pluginterfaces/base/conststringtable.cpp
  ${S}/base/source/baseiids.cpp
  ${S}/base/source/fobject.cpp
  ${S}/base/source/fstring.cpp
  ${S}/base/source/fstreamer.cpp
  ${S}/base/source/fdebug.cpp
  ${S}/base/source/fbuffer.cpp
  ${S}/base/source/updatehandler.cpp
  ${S}/base/thread/source/flock.cpp)
target_include_directories(modular_plugin_sdk SYSTEM PUBLIC "${S}")
target_compile_definitions(modular_plugin_sdk PUBLIC
  UNICODE _UNICODE $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1>)
target_compile_options(modular_plugin_sdk PUBLIC /Zc:__cplusplus)

# The host side: the host context, the event list a block hands over, the memory stream
# and the preset file a state is read and written through, the ids of a plugin's own
# window, and the reader of the moduleinfo.json a bundle lists the ids its classes
# replace in (with the public-domain json.h beside it). Modular loads the library,
# creates, initializes and connects the plugin and lays out its buses itself
# (nodes/src/Vst3Format.cpp), so the SDK's module.cpp, module_win32.cpp,
# plugprovider.cpp, connectionproxy.cpp and processdata.cpp are not compiled: their
# errors carry absolute paths or go to a process-wide stream. Nor is parameterchanges.cpp:
# the format keeps its own queues, sized before a run.
add_library(modular_plugin_host STATIC
  ${S}/public.sdk/source/vst/hosting/hostclasses.cpp
  ${S}/public.sdk/source/vst/hosting/eventlist.cpp
  ${S}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp
  ${S}/public.sdk/source/vst/utility/stringconvert.cpp
  ${S}/public.sdk/source/common/commonstringconvert.cpp
  ${S}/public.sdk/source/common/memorystream.cpp
  ${S}/public.sdk/source/common/commoniids.cpp
  ${S}/public.sdk/source/vst/vstpresetfile.cpp
  ${S}/public.sdk/source/vst/vstinitiids.cpp
  ${S}/public.sdk/source/vst/moduleinfo/moduleinfoparser.cpp)
target_link_libraries(modular_plugin_host PUBLIC modular_plugin_sdk)

unset(S)
