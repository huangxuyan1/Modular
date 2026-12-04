# PROTOTYPE, throwaway. Answers "can Modular host a VST3 instrument as a node today?"
# Findings: .scratch/plugin-hosting/prototype-notes.md. Built only with
# -DMODULAR_PROTOTYPE_VST3=ON on Windows; nothing here is part of the normal build.

include(FetchContent)

# Research D2 option (b): the three host-side repositories at one pinned tag, laid out
# as the superproject lays them out (pluginterfaces/, base/, public.sdk/ under one
# root) so the SDK's own #include paths resolve. SOURCE_SUBDIR names a folder that does
# not exist, so their own CMake never runs (CMake 3.18+).
set(MODULAR_VST3_TAG v3.8.1_build_84)
set(MODULAR_VST3_SDK "${FETCHCONTENT_BASE_DIR}/vst3sdk")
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
    GIT_TAG ${MODULAR_VST3_TAG}
    GIT_SHALLOW TRUE
    SOURCE_DIR "${MODULAR_VST3_SDK}/${part}"
    SOURCE_SUBDIR do-not-build)
  FetchContent_MakeAvailable(${repo})
endforeach()

# What the superproject's CMake would otherwise set, found by building: the SDK's
# Windows code calls the wide Win32 functions through the UNICODE macros, its debug
# helpers want DEVELOPMENT or RELEASE, and it detects C++20 through __cplusplus, which
# MSVC reports as 199711L unless told /Zc:__cplusplus (without it module_win32.cpp
# takes its pre-C++20 branch and fails to compile under Modular's C++20).
set(vst3_definitions UNICODE _UNICODE $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1>)
set(S "${MODULAR_VST3_SDK}")

# Shared by host and fixture: pluginterfaces and base.
add_library(vst3_proto_base STATIC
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
target_include_directories(vst3_proto_base SYSTEM PUBLIC "${S}")
target_compile_definitions(vst3_proto_base PUBLIC ${vst3_definitions})
target_compile_options(vst3_proto_base PUBLIC /Zc:__cplusplus)

# The host side: research 1.2's sdk_hosting list plus plugprovider.cpp.
add_library(vst3_proto_hosting STATIC
  ${S}/public.sdk/source/vst/hosting/module.cpp
  ${S}/public.sdk/source/vst/hosting/module_win32.cpp
  ${S}/public.sdk/source/vst/hosting/hostclasses.cpp
  ${S}/public.sdk/source/vst/hosting/plugprovider.cpp
  ${S}/public.sdk/source/vst/hosting/connectionproxy.cpp
  ${S}/public.sdk/source/vst/hosting/eventlist.cpp
  ${S}/public.sdk/source/vst/hosting/parameterchanges.cpp
  ${S}/public.sdk/source/vst/hosting/processdata.cpp
  ${S}/public.sdk/source/vst/hosting/pluginterfacesupport.cpp
  ${S}/public.sdk/source/vst/utility/stringconvert.cpp
  ${S}/public.sdk/source/common/commonstringconvert.cpp
  ${S}/public.sdk/source/common/threadchecker_win32.cpp
  ${S}/public.sdk/source/vst/vstinitiids.cpp)
target_link_libraries(vst3_proto_hosting PUBLIC vst3_proto_base)

# The fixture instrument, as a bundle folder in the build tree: no install, no
# symlink, no admin rights.
set(fixture_sources
  fixture/SinePlugin.cpp
  ${S}/public.sdk/source/main/pluginfactory.cpp
  ${S}/public.sdk/source/main/dllmain.cpp
  ${S}/public.sdk/source/vst/vstaudioeffect.cpp
  ${S}/public.sdk/source/vst/vstcomponent.cpp
  ${S}/public.sdk/source/vst/vstcomponentbase.cpp
  ${S}/public.sdk/source/vst/vstbus.cpp
  ${S}/public.sdk/source/vst/vsteditcontroller.cpp
  ${S}/public.sdk/source/vst/vstparameters.cpp
  ${S}/public.sdk/source/vst/vstinitiids.cpp
  ${S}/public.sdk/source/common/pluginview.cpp
  ${S}/public.sdk/source/common/commoniids.cpp
  ${S}/base/source/timer.cpp)
set(MODULAR_VST3_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/fixtures/$<CONFIG>")
foreach(fixture ModularTestSine ModularTestEffect)
  add_library(${fixture} MODULE ${fixture_sources})
  target_link_libraries(${fixture} PRIVATE vst3_proto_base)
  set_target_properties(${fixture} PROPERTIES
    SUFFIX ".vst3"
    LIBRARY_OUTPUT_DIRECTORY "${MODULAR_VST3_FIXTURES}/${fixture}.vst3/Contents/x86_64-win")
endforeach()
target_compile_definitions(ModularTestEffect PRIVATE MODULAR_FIXTURE_EFFECT_ONLY)

# Not a plugin: a DLL with no GetPluginFactory, named like one.
add_library(NotAPlugin MODULE not_a_plugin.cpp)
set_target_properties(NotAPlugin PROPERTIES SUFFIX ".vst3"
  LIBRARY_OUTPUT_DIRECTORY "${MODULAR_VST3_FIXTURES}")

# The node and the driver that answers the prototype's questions.
add_executable(vst3_prototype main.cpp Vst3InstrumentNode.cpp)
target_include_directories(vst3_prototype PRIVATE "${PROJECT_SOURCE_DIR}/workspace/include")
target_link_libraries(vst3_prototype PRIVATE modular_nodes vst3_proto_hosting)
target_compile_definitions(vst3_prototype PRIVATE
  MODULAR_VST3_FIXTURES="${MODULAR_VST3_FIXTURES}")
add_dependencies(vst3_prototype ModularTestSine ModularTestEffect NotAPlugin)
