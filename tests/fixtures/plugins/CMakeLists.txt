# Modular's own fixture plugins for plugin hosting (docs/node-io.md#pluginnode): built
# from the fetched SDK into bundle folders in the build tree, with no install, no
# symlink and no admin rights. The tests find them under MODULAR_PLUGIN_FIXTURES, each
# a bundle as VST3 lays one out, Name.vst3/Contents/x86_64-win/Name.vst3. Each source
# documents its fixture; Fixture.h holds what they share and the tests' hooks.
#
#   TestSynth.vst3   Test Synth: an instrument, a sine per note, a Level param and the
#                    seven instrument controls through its MIDI mapping
#   TestDelay.vst3   Test Delay: an effect delaying its input by the 37 frames it
#                    reports, with a 480-frame tail and a param that changes both
#   TestGain.vst3    Test Gain: an effect with a gain, a bypass and a side-chain input,
#                    whose moduleinfo.json names an older id it replaces
#   TestMono.vst3    Test Mono: an effect with mono buses only
#   TestBigState.vst3  Test Big State: an effect whose state is as big as a test
#                    chooses, and which names its preset
#   TestParams.vst3  Test Params: an effect passing its input through, with 1,800 params
#   NotAPlugin.vst3  a DLL that exports nothing
#
# The scan's own fixtures, Crashes on scan and Hangs on scan, are built apart: below.

set(S "${MODULAR_PLUGIN_SDK}")
set(MODULAR_PLUGIN_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>")
set(MODULAR_PLUGIN_FIXTURES "${MODULAR_PLUGIN_FIXTURES}" PARENT_SCOPE)

# The plugin side of the SDK, compiled once and linked into each bundle. An object
# library rather than a static one, so the DLL entry points (InitDll, ExitDll) that
# nothing in a bundle references still reach every bundle's exports.
add_library(modular_plugin_fixture_sdk OBJECT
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
target_link_libraries(modular_plugin_fixture_sdk PUBLIC modular_plugin_sdk)

add_custom_target(modular_plugin_fixtures)
foreach(fixture TestSynth TestDelay TestGain TestMono TestBigState)
  add_library(${fixture} MODULE ${fixture}.cpp)
  target_link_libraries(${fixture} PRIVATE modular_plugin_fixture_sdk)
  set_target_properties(${fixture} PROPERTIES
    SUFFIX ".vst3"
    LIBRARY_OUTPUT_DIRECTORY
      "${MODULAR_PLUGIN_FIXTURES}/${fixture}.vst3/Contents/x86_64-win")
  add_dependencies(modular_plugin_fixtures ${fixture})
endforeach()

add_library(NotAPlugin MODULE NotAPlugin.cpp)
set_target_properties(NotAPlugin PROPERTIES SUFFIX ".vst3"
  LIBRARY_OUTPUT_DIRECTORY
    "${MODULAR_PLUGIN_FIXTURES}/NotAPlugin.vst3/Contents/x86_64-win")
add_dependencies(modular_plugin_fixtures NotAPlugin)

# Plugin windows (ticket 05): many params for the generic window's filter and scroll.
add_library(TestParams MODULE TestParams.cpp)
target_link_libraries(TestParams PRIVATE modular_plugin_fixture_sdk)
set_target_properties(TestParams PROPERTIES SUFFIX ".vst3"
  LIBRARY_OUTPUT_DIRECTORY
    "${MODULAR_PLUGIN_FIXTURES}/TestParams.vst3/Contents/x86_64-win")
add_dependencies(modular_plugin_fixtures TestParams)

# Test Gain's moduleinfo.json, where a VST3 bundle lists its classes, says Test Gain
# replaces the class id an older Test Gain had, as the plugin list reads it.
set(moduleinfo
  "${MODULAR_PLUGIN_FIXTURES}/TestGain.vst3/Contents/Resources/moduleinfo.json")
add_custom_command(OUTPUT "${moduleinfo}"
  COMMAND "${CMAKE_COMMAND}" -E copy
    "${CMAKE_CURRENT_SOURCE_DIR}/TestGain.moduleinfo.json" "${moduleinfo}"
  DEPENDS TestGain.moduleinfo.json)
add_custom_target(modular_plugin_fixture_moduleinfo DEPENDS "${moduleinfo}")
add_dependencies(modular_plugin_fixtures modular_plugin_fixture_moduleinfo)
unset(moduleinfo)

# Bundles only the plugin list's scan opens, in its helper's process, built apart under
# MODULAR_PLUGIN_SCAN_FIXTURES, where nothing that loads each bundle of
# MODULAR_PLUGIN_FIXTURES in its own process (tests/PluginFixtures.h) meets them:
#
#   CrashesOnScan.vst3  Crashes on scan: its plugin factory crashes whoever asks
#   HangsOnScan.vst3    Hangs on scan: its plugin factory never returns
set(MODULAR_PLUGIN_SCAN_FIXTURES "${CMAKE_CURRENT_BINARY_DIR}/scan/$<CONFIG>")
set(MODULAR_PLUGIN_SCAN_FIXTURES "${MODULAR_PLUGIN_SCAN_FIXTURES}" PARENT_SCOPE)
add_custom_target(modular_plugin_scan_fixtures)
foreach(fixture CrashesOnScan HangsOnScan)
  add_library(${fixture} MODULE ${fixture}.cpp)
  set_target_properties(${fixture} PROPERTIES SUFFIX ".vst3"
    LIBRARY_OUTPUT_DIRECTORY
      "${MODULAR_PLUGIN_SCAN_FIXTURES}/${fixture}.vst3/Contents/x86_64-win")
  add_dependencies(modular_plugin_scan_fixtures ${fixture})
endforeach()

unset(S)
