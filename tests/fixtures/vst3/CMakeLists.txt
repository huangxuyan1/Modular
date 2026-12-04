# Modular's own test plugins for VST3 instrument hosting (provisional decision D6): built
# from the pinned SDK into bundle folders in the build tree, with no install, no symlink
# and no admin rights. The tests find them under MODULAR_PLUGIN_FIXTURES.
#
#   ModularTestSine.vst3     the instrument: a sine per held note, a volume param on CC 7,
#                            refuses 11025 Hz, latency 0
#   ModularTestLatent.vst3   the same instrument reporting, and adding, 37 frames of
#                            latency and a 480-frame tail
#   ModularTestEffect.vst3   a module whose only class is an effect
#   NotAPlugin.vst3          a DLL that exports nothing, named like a plugin (one file)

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
foreach(fixture ModularTestSine ModularTestLatent ModularTestEffect)
  add_library(${fixture} MODULE TestInstrument.cpp)
  target_link_libraries(${fixture} PRIVATE modular_plugin_fixture_sdk)
  set_target_properties(${fixture} PROPERTIES
    SUFFIX ".vst3"
    LIBRARY_OUTPUT_DIRECTORY
      "${MODULAR_PLUGIN_FIXTURES}/${fixture}.vst3/Contents/x86_64-win")
  add_dependencies(modular_plugin_fixtures ${fixture})
endforeach()
target_compile_definitions(ModularTestSine PRIVATE MODULAR_FIXTURE_VARIANT=1)
target_compile_definitions(ModularTestLatent PRIVATE MODULAR_FIXTURE_VARIANT=2
  MODULAR_FIXTURE_LATENCY=37 MODULAR_FIXTURE_TAIL=480)
target_compile_definitions(ModularTestEffect PRIVATE MODULAR_FIXTURE_VARIANT=3
  MODULAR_FIXTURE_EFFECT_ONLY)

add_library(NotAPlugin MODULE NotAPlugin.cpp)
set_target_properties(NotAPlugin PROPERTIES SUFFIX ".vst3"
  LIBRARY_OUTPUT_DIRECTORY "${MODULAR_PLUGIN_FIXTURES}")
add_dependencies(modular_plugin_fixtures NotAPlugin)

unset(S)
