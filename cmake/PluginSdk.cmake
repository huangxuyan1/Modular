# VST3 instrument hosting: the plugin SDK as a build dependency (MODULAR_VST3).
# Windows only, never under Emscripten. Nothing here is committed source: CMake fetches
# Steinberg's SDK (MIT since 3.8; THIRD_PARTY_NOTICES.md) at configure time.
#
# Provisional decision D2 (.scratch/plugin-hosting/implementation-notes.md): the three
# host-side repositories at one pinned tag, shallow, laid out as the SDK's superproject
# lays them out (pluginterfaces/, base/, public.sdk/ under one root) so the SDK's own
# #include paths resolve. None of the three has a top-level CMakeLists.txt, so
# FetchContent_MakeAvailable only clones them; Modular compiles the files it needs.

include(FetchContent)

set(MODULAR_PLUGIN_SDK_TAG v3.8.1_build_84)
set(MODULAR_PLUGIN_SDK "${FETCHCONTENT_BASE_DIR}/vst3sdk")
foreach(part pluginterfaces base public.sdk)
  if(part STREQUAL "pluginterfaces")
    set(repo vst3_pluginterfaces)
  elseif(part STREQUAL "base")
    set(repo vst3_base)
  else()
    set(repo vst3_public_sdk)
  endif()
  FetchContent_Declare(${repo}
    GIT_REPOSITORY https://github.com/steinbergmedia/${repo}.git
    GIT_TAG ${MODULAR_PLUGIN_SDK_TAG}
    GIT_SHALLOW TRUE
    SOURCE_DIR "${MODULAR_PLUGIN_SDK}/${part}")
  FetchContent_MakeAvailable(${repo})
endforeach()

set(S "${MODULAR_PLUGIN_SDK}")

# Shared by the host and the test fixtures: pluginterfaces and base. The usage
# requirements are what the SDK's own CMake would otherwise set, found by the prototype:
# its Windows code calls the wide Win32 functions through the UNICODE macros, its debug
# helpers want DEVELOPMENT or RELEASE, and it detects C++20 through __cplusplus, which
# MSVC reports as 199711L without /Zc:__cplusplus (module_win32.cpp then takes its
# pre-C++20 branch and fails to compile). PUBLIC, since the node includes SDK headers.
add_library(modular_plugin_sdk STATIC
  ${S}/pluginterfaces/base/coreiids.cpp
  ${S}/pluginterfaces/base/funknown.cpp
  ${S}/pluginterfaces/base/ustring.cpp
  ${S}/pluginterfaces/base/conststringtable.cpp
  ${S}/base/source/baseiids.cpp
  ${S}/base/source/fobject.cpp
  ${S}/base/source/fstring.cpp
  ${S}/base/source/fdebug.cpp
  ${S}/base/source/fbuffer.cpp
  ${S}/base/source/updatehandler.cpp
  ${S}/base/thread/source/flock.cpp)
target_include_directories(modular_plugin_sdk SYSTEM PUBLIC "${S}")
target_compile_definitions(modular_plugin_sdk PUBLIC
  UNICODE _UNICODE $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1>)
target_compile_options(modular_plugin_sdk PUBLIC /Zc:__cplusplus)

# The host side: the host context, and the event and parameter lists a block hands over.
# Modular loads the library, creates, initializes and connects the plugin, and lays out
# its buses itself (nodes/src/Vst3InstrumentNode.cpp), so the SDK's module.cpp,
# module_win32.cpp, plugprovider.cpp, connectionproxy.cpp and processdata.cpp are not
# compiled: their errors carry absolute paths or go to a process-wide stream.
add_library(modular_plugin_host STATIC
  ${S}/public.sdk/source/vst/hosting/hostclasses.cpp
  ${S}/public.sdk/source/vst/hosting/eventlist.cpp
  ${S}/public.sdk/source/vst/hosting/parameterchanges.cpp
  ${S}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp
  ${S}/public.sdk/source/vst/utility/stringconvert.cpp
  ${S}/public.sdk/source/common/commonstringconvert.cpp
  ${S}/public.sdk/source/common/memorystream.cpp
  ${S}/public.sdk/source/vst/vstinitiids.cpp)
target_link_libraries(modular_plugin_host PUBLIC modular_plugin_sdk)

# The node. Its header names no SDK type, so a client links this alone.
add_library(modular_plugin_instrument nodes/src/Vst3InstrumentNode.cpp)
target_link_libraries(modular_plugin_instrument PUBLIC modular_nodes
  PRIVATE modular_plugin_host)

unset(S)
