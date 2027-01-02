cmake_minimum_required(VERSION 3.20)
project(Modular CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Sources contain UTF-8 comments; use the same encoding on every Windows locale.
if(MSVC)
  add_compile_options(/utf-8)
endif()

# No compiler fuses floating-point operations, so arithmetic gives the same bits in
# every build (docs/project-foundations.md). MSVC's default /fp:precise never contracts;
# GCC and every Clang, Emscripten's included, are told not to. clang-cl, which defaults
# to contracting, takes the option through /clang:.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  if(MSVC)
    add_compile_options(/clang:-ffp-contract=off)
  else()
    add_compile_options(-ffp-contract=off)
  endif()
endif()

# The web build (docs/web.md). Every target compiles and links with native WebAssembly
# exceptions, in the legacy encoding Emscripten 6.0.13 uses by default: MIDI parsing and the
# nodes throw inside the module, and its exports catch. Release optimizes at -O2, the level
# the WebAssembly probe measured, rather than CMake's -O3. No threads, fast maths or relaxed
# SIMD, all of which are off unless asked for.
if(EMSCRIPTEN)
  add_compile_options(-fwasm-exceptions)
  add_link_options(-fwasm-exceptions)
  string(REPLACE "-O3" "-O2" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
  # Node runs every test. The web preset names emsdk's own, from EMSDK_NODE.
  if(NOT CMAKE_CROSSCOMPILING_EMULATOR)
    message(FATAL_ERROR "No Node to run the tests: set up emsdk's environment, which sets "
      "EMSDK_NODE, then configure again")
  endif()
endif()

# --- kernel: pure graph runtime, no framework dependencies ---
add_library(modular_kernel
  kernel/src/Buffers.cpp
  kernel/src/Node.cpp
  kernel/src/Graph.cpp
  kernel/src/Engine.cpp
  kernel/src/Supernode.cpp
  kernel/src/Flatten.cpp
  kernel/src/Delays.cpp
)
target_include_directories(modular_kernel PUBLIC kernel/include)

# --- nodes: the beginning of a standard library; user-space, header-only ---
add_library(modular_nodes INTERFACE)
target_include_directories(modular_nodes INTERFACE nodes/include)
target_link_libraries(modular_nodes INTERFACE modular_kernel)

add_library(modular_recorder nodes/src/WavRecorderNode.cpp)
target_link_libraries(modular_recorder PUBLIC modular_nodes)

# Shared authoring and presentation, with no GUI dependency.
add_library(modular_workspace workspace/src/GraphPersistence.cpp
  workspace/src/GraphFiles.cpp workspace/src/Workspace.cpp)
# A client's run on a worker, its nodes prepared and released on the client's thread.
target_sources(modular_workspace PRIVATE workspace/src/GraphExecution.cpp)
target_include_directories(modular_workspace PUBLIC workspace/include)
target_link_libraries(modular_workspace PUBLIC modular_kernel)

add_library(modular_primitive_persistence nodes/src/PrimitivePersistence.cpp)
target_link_libraries(modular_primitive_persistence PUBLIC modular_nodes modular_workspace
  modular_recorder)

# File parsing and hardware adapters stay in the node library, outside the kernel.
add_library(modular_midi nodes/src/MidiFile.cpp)
target_link_libraries(modular_midi PUBLIC modular_nodes)
target_link_libraries(modular_primitive_persistence PUBLIC modular_midi)

# SoundFont 2 instruments: the reader and the soundfont node. Only the header-only
# node library is linked, so a pipeline with no music in it links none of this.
add_library(modular_soundfont nodes/src/SoundFont.cpp nodes/src/SoundFontNode.cpp)
target_link_libraries(modular_soundfont PUBLIC modular_nodes)
# Graph persistence, which already carries the MIDI codecs, carries the soundfont
# codec too, behind soundFontCodecs() rather than primitiveCodecs().
target_link_libraries(modular_primitive_persistence PUBLIC modular_soundfont)

# --- web: the render surface's C++ core ---
# A client hands it a soundfont's bytes once and MIDI bytes per render. It builds
# on every platform, so the native suite tests the code the web module exports;
# the module itself, which needs Emscripten, is not built here.
add_library(modular_web_core apps/web/Instrument.cpp)
target_include_directories(modular_web_core PUBLIC apps/web)
target_link_libraries(modular_web_core PUBLIC modular_kernel modular_midi modular_soundfont)

# The web module and its loader, built only under Emscripten. A client takes the files in
# dist/: the hand-written loader and its declarations, the module's glue and .wasm, and the
# manifest the build writes beside them.
if(EMSCRIPTEN)
  set(MODULAR_WEB_DIST "${CMAKE_CURRENT_BINARY_DIR}/dist")
  # How the module links: an ES6 factory for pages and Node, whose memory grows as a render
  # needs. The test module below links the same way.
  set(MODULAR_WEB_LINK_OPTIONS
    -sMODULARIZE=1 -sEXPORT_ES6=1 -sENVIRONMENT=web,node -sALLOW_MEMORY_GROWTH=1
    -sEXPORTED_FUNCTIONS=_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=HEAPU8,HEAPF32,UTF8ToString)
  # The module's version: the commit, read each time the module is built, not only when
  # CMake configures, and the Emscripten version. The stamp rewrites its files only when
  # they change, so an unchanged tree relinks nothing.
  find_package(Git REQUIRED)
  set(MODULAR_WEB_VERSION_DIR "${CMAKE_CURRENT_BINARY_DIR}/web-version")
  set(MODULAR_WEB_VERSION_FILE "${MODULAR_WEB_VERSION_DIR}/WebVersion.cmake")
  add_custom_target(modular_web_version
    COMMAND "${CMAKE_COMMAND}"
      "-DGIT=${GIT_EXECUTABLE}"
      "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}"
      "-DEMSCRIPTEN_VERSION=${EMSCRIPTEN_VERSION}"
      "-DOUTPUT_DIR=${MODULAR_WEB_VERSION_DIR}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/apps/web/stamp_version.cmake"
    BYPRODUCTS "${MODULAR_WEB_VERSION_DIR}/WebVersion.h" "${MODULAR_WEB_VERSION_FILE}"
    COMMENT "Reading the commit the web module is built from"
    VERBATIM)
  set(MODULAR_WEB_SOURCES apps/web/Exports.cpp apps/web/Version.cpp)
  add_executable(modular_web ${MODULAR_WEB_SOURCES})
  add_dependencies(modular_web modular_web_version)
  target_include_directories(modular_web PRIVATE "${MODULAR_WEB_VERSION_DIR}")
  target_link_libraries(modular_web PRIVATE modular_web_core)
  set_target_properties(modular_web PROPERTIES
    SUFFIX ".mjs"
    RUNTIME_OUTPUT_DIRECTORY "${MODULAR_WEB_DIST}")
  target_link_options(modular_web PRIVATE ${MODULAR_WEB_LINK_OPTIONS})
  configure_file(apps/web/modular.mjs "${MODULAR_WEB_DIST}/modular.mjs" COPYONLY)
  configure_file(apps/web/modular.d.mts "${MODULAR_WEB_DIST}/modular.d.mts" COPYONLY)

  # The manifest beside them, written by the build so a local build and CI's artifact carry
  # the same one. Its flags are those CMake passes, composed in the order CMake puts them on
  # the command line: every source in the module compiles with the first, and the module
  # links with the second. The project leaves C++ extensions on, CMake's default, so the
  # standard is the extension form, -std=gnu++20.
  string(TOUPPER "${CMAKE_BUILD_TYPE}" web_config)
  set(web_flags "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_${web_config}}")
  set(web_standard "${CMAKE_CXX${CMAKE_CXX_STANDARD}_EXTENSION_COMPILE_OPTION}")
  set(web_compile_options "$<JOIN:$<TARGET_PROPERTY:modular_web,COMPILE_OPTIONS>, >")
  set(web_linker_flags
    "${CMAKE_EXE_LINKER_FLAGS} ${CMAKE_EXE_LINKER_FLAGS_${web_config}}")
  set(web_link_options "$<JOIN:$<TARGET_PROPERTY:modular_web,LINK_OPTIONS>, >")
  set(MODULAR_WEB_MANIFEST "${MODULAR_WEB_DIST}/modular.manifest.json")
  add_custom_command(OUTPUT "${MODULAR_WEB_MANIFEST}"
    COMMAND "${CMAKE_COMMAND}"
      "-DDIST=${MODULAR_WEB_DIST}"
      "-DVERSION_FILE=${MODULAR_WEB_VERSION_FILE}"
      "-DCOMPILE_FLAGS=${web_flags} ${web_standard} ${web_compile_options}"
      "-DLINK_FLAGS=${web_flags} ${web_linker_flags} ${web_link_options}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/apps/web/write_manifest.cmake"
    DEPENDS modular_web "${MODULAR_WEB_DIST}/modular.mjs" "${MODULAR_WEB_DIST}/modular.d.mts"
      "${MODULAR_WEB_VERSION_FILE}" "${CMAKE_CURRENT_SOURCE_DIR}/apps/web/write_manifest.cmake"
    COMMENT "Writing the web module's manifest"
    VERBATIM)
  add_custom_target(modular_web_manifest ALL DEPENDS "${MODULAR_WEB_MANIFEST}")

  # The test module: the module's sources, version and link options, and its loader, built
  # for the smoke test only into its own folder, never into dist/, whose files the manifest
  # lists. tests/web_test_module.cpp traps on a huge allocation and reports the heap in use,
  # and tests/web_test_module.js hands each instance to the test.
  set(MODULAR_WEB_TEST_MODULE "${CMAKE_CURRENT_BINARY_DIR}/web-test-module")
  add_executable(modular_web_test ${MODULAR_WEB_SOURCES} tests/web_test_module.cpp)
  add_dependencies(modular_web_test modular_web_version)
  target_include_directories(modular_web_test PRIVATE "${MODULAR_WEB_VERSION_DIR}")
  target_link_libraries(modular_web_test PRIVATE modular_web_core)
  set_target_properties(modular_web_test PROPERTIES
    OUTPUT_NAME modular_web
    SUFFIX ".mjs"
    RUNTIME_OUTPUT_DIRECTORY "${MODULAR_WEB_TEST_MODULE}"
    LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/web_test_module.js")
  target_link_options(modular_web_test PRIVATE ${MODULAR_WEB_LINK_OPTIONS}
    "SHELL:--post-js \"${CMAKE_CURRENT_SOURCE_DIR}/tests/web_test_module.js\"")
  configure_file(apps/web/modular.mjs "${MODULAR_WEB_TEST_MODULE}/modular.mjs" COPYONLY)
endif()

if(WIN32)
  add_library(modular_windows_audio nodes/src/AudioOutputNode.cpp)
  target_link_libraries(modular_windows_audio PUBLIC modular_nodes PRIVATE winmm)
  target_link_libraries(modular_primitive_persistence PUBLIC modular_windows_audio)
endif()

# --- milestone 1: offline render CLI ---
add_executable(render_cli apps/render_cli/main.cpp)
target_link_libraries(render_cli PRIVATE modular_nodes)

# --- the DAW: a project that is nothing but an authored graph (docs/daw.md) ---
# Its policy, the templates, views, bounce and the session, is a library, so
# daw_cli and the session tests share it.
add_library(modular_daw apps/daw/Project.cpp apps/daw/Views.cpp apps/daw/Bounce.cpp
  apps/daw/Session.cpp apps/daw/Script.cpp apps/daw/Edits.cpp apps/daw/ProjectFile.cpp
  apps/daw/ProjectCommands.cpp apps/daw/Playback.cpp apps/daw/DefaultDevice.cpp
  apps/daw/Rules.cpp apps/daw/ViewData.cpp apps/daw/GraphShape.cpp apps/daw/Mixer.cpp
  apps/daw/Notes.cpp apps/daw/Audition.cpp)
# The transport supernode and the loop commands.
target_sources(modular_daw PRIVATE apps/daw/Transport.cpp apps/daw/LoopCommand.cpp)
# The level a soundfont instrument plays its preset at.
target_sources(modular_daw PRIVATE apps/daw/InstrumentLevel.cpp)
# A track's controls: the table, their chains and the commands on them.
target_sources(modular_daw PRIVATE apps/daw/Controls.cpp apps/daw/ControlCommands.cpp)
# A clip's controllers and their commands.
target_sources(modular_daw PRIVATE apps/daw/Controllers.cpp
  apps/daw/ControllerCommands.cpp)
# Bars through the time signatures, and the signature commands.
target_sources(modular_daw PRIVATE apps/daw/Bars.cpp apps/daw/SignatureCommand.cpp)
# A control's lanes and the commands on them.
target_sources(modular_daw PRIVATE apps/daw/Lanes.cpp apps/daw/LaneCommands.cpp)
# A control's modulators, an LFO and an envelope follower, and the mod commands.
target_sources(modular_daw PRIVATE apps/daw/Modulators.cpp apps/daw/ModulatorCommands.cpp)
# A soundfont instrument's controls, and the clips' controllers they carry.
target_sources(modular_daw PRIVATE apps/daw/InstrumentControls.cpp)
# The tempo lane on the transport's loop node.
target_sources(modular_daw PRIVATE apps/daw/TempoLane.cpp)
target_include_directories(modular_daw PUBLIC apps/daw)
target_link_libraries(modular_daw PUBLIC modular_workspace modular_nodes modular_midi
  modular_soundfont modular_primitive_persistence)
if(WIN32)
  # Play's default device: the Windows audio output node in a private graph.
  target_link_libraries(modular_daw PRIVATE modular_windows_audio)
endif()

add_executable(daw_cli apps/daw/main.cpp)
target_link_libraries(daw_cli PRIVATE modular_daw)

# --- daw_gui: the DAW's window (docs/daw-gui.md) ---
# Its plain C++ layer, with no toolkit type: the console onto the session, the frame's
# layout and when the window draws. It builds on every platform, as its tests run.
add_library(modular_daw_gui_core apps/daw_gui/Arrangement.cpp apps/daw_gui/Console.cpp
  apps/daw_gui/Faders.cpp apps/daw_gui/FileMenu.cpp apps/daw_gui/Gestures.cpp
  apps/daw_gui/Layout.cpp apps/daw_gui/LoopRegion.cpp apps/daw_gui/PianoRoll.cpp)
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/ClipEdits.cpp
  apps/daw_gui/Selection.cpp)
# The song's bars through its time signatures, and the signature lane under the ruler.
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/Signatures.cpp
  apps/daw_gui/SignatureLane.cpp)
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/LaneEdits.cpp)
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/ControllerLane.cpp)
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/ModulatorEdits.cpp)
# A control's curve with its LFOs, worked out from the view data.
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/LfoCurve.cpp)
# The numbers the sliders and the faders show and are typed.
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/Numbers.cpp)
# The tempo lane under the signature lane.
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/TempoEdits.cpp)
# The Device tab's chain.
target_sources(modular_daw_gui_core PRIVATE apps/daw_gui/Chain.cpp)
target_include_directories(modular_daw_gui_core PUBLIC apps/daw_gui)
target_link_libraries(modular_daw_gui_core PUBLIC modular_daw)
# The window itself, drawn with Dear ImGui on Win32 and Direct3D 11: Windows only.
if(WIN32 AND NOT EMSCRIPTEN)
  include(cmake/DearImGui.cmake)
  # The drawing code, apart from the program, so a test runs it with no window.
  add_library(modular_daw_gui_window apps/daw_gui/MixerView.cpp
    apps/daw_gui/PianoRollView.cpp apps/daw_gui/Window.cpp)
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/WindowEdits.cpp)
  # The signature lane under the ruler.
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/WindowSignatures.cpp)
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/LanesView.cpp)
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/ControllerLaneView.cpp)
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/ModulatorsView.cpp)
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/ChainView.cpp)
  # The field a fader or a slider is typed into.
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/NumberField.cpp)
  # The window's font, made from the system's font files.
  target_sources(modular_daw_gui_window PRIVATE apps/daw_gui/Fonts.cpp)
  target_link_libraries(modular_daw_gui_window PUBLIC modular_daw_gui_core modular_imgui
    PRIVATE shell32 ole32)
  add_executable(daw_gui WIN32 apps/daw_gui/main.cpp)
  target_link_libraries(daw_gui PRIVATE modular_daw_gui_window modular_imgui_win32_dx11
    shell32 ole32 uuid)
  target_compile_definitions(daw_gui PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

add_executable(midi_cli apps/midi_cli/main.cpp)
target_link_libraries(midi_cli PRIVATE modular_midi)
if(WIN32)
  target_link_libraries(midi_cli PRIVATE modular_windows_audio)

  add_executable(graph_editor WIN32
    apps/graph_editor/main.cpp
    apps/graph_editor/EditorWindow.cpp
    apps/graph_editor/PrimitivePalette.cpp)
  target_link_libraries(graph_editor PRIVATE modular_workspace modular_midi
    modular_windows_audio modular_primitive_persistence user32 gdi32 comdlg32 comctl32)
  target_compile_definitions(graph_editor PRIVATE UNICODE _UNICODE)
  # Plugin nodes, saved and opened in every build; with MODULAR_VST3 the editor also
  # keeps the plugin list and opens plugin windows (below).
  target_sources(graph_editor PRIVATE apps/graph_editor/PluginHosting.cpp)
  target_link_libraries(graph_editor PRIVATE modular_plugin_persistence)
endif()

# --- tests ---
enable_testing()

# Sets `out` to the arguments that leave the named doctest cases out under Node, where the
# web build cannot run them; natively it is empty. docs/web.md gives each case's reason.
function(modular_web_exclusion_arguments out)
  set(arguments "")
  if(EMSCRIPTEN AND ARGN)
    list(JOIN ARGN "," names)
    set(arguments "--test-case-exclude=${names}")
  endif()
  set(${out} "${arguments}" PARENT_SCOPE)
endfunction()

add_executable(kernel_tests tests/test_kernel.cpp)
target_include_directories(kernel_tests PRIVATE third_party/doctest)
target_link_libraries(kernel_tests PRIVATE modular_nodes)
add_test(NAME kernel_tests COMMAND kernel_tests)

# Delay compensation, tails and the offline field, on the kernel alone with test nodes.
add_executable(delay_compensation_tests tests/test_delay_compensation.cpp)
target_include_directories(delay_compensation_tests PRIVATE third_party/doctest)
target_link_libraries(delay_compensation_tests PRIVATE modular_kernel)
add_test(NAME delay_compensation_tests COMMAND delay_compensation_tests)
if(EMSCRIPTEN)
  # Under Node its longest delays outgrow the default memory; it links Node's raw
  # file system as the other newer test targets do.
  target_link_options(delay_compensation_tests PRIVATE -sALLOW_MEMORY_GROWTH=1
                      -sNODERAWFS=1)
endif()

add_executable(node_tests tests/test_nodes.cpp)
# A clip chasing its controllers (automation ticket 04).
target_sources(node_tests PRIVATE tests/test_clip_controllers.cpp)
target_include_directories(node_tests PRIVATE third_party/doctest)
target_link_libraries(node_tests PRIVATE modular_nodes modular_recorder)
set(node_excluded_cases "")
if(CMAKE_HOST_WIN32)
  # Node on a Windows host cannot remove a directory through the C library's remove().
  # CI runs these on Linux, where they pass.
  set(node_excluded_cases
    "duplicate triggers and Stop ties preserve distinct numbered takes across blocks"
    "a partial external write is cleaned and Retry preserves existing output")
endif()
modular_web_exclusion_arguments(node_arguments ${node_excluded_cases})
add_test(NAME node_tests COMMAND node_tests ${node_arguments})

add_executable(authoring_tests tests/test_authoring.cpp)
target_include_directories(authoring_tests PRIVATE third_party/doctest)
target_link_libraries(authoring_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence modular_midi)
target_compile_definitions(authoring_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
if(WIN32)
  target_link_libraries(authoring_tests PRIVATE modular_windows_audio)
endif()
set(authoring_excluded_cases "")
if(CMAKE_HOST_WIN32)
  # As for node_tests: no directory removal under Node on a Windows host.
  list(APPEND authoring_excluded_cases
    "shared file save replaces complete graphs at Unicode paths and retains files on failure"
    "recording graphs reopen with owned MIDI and settings but no transient take")
endif()
modular_web_exclusion_arguments(authoring_arguments ${authoring_excluded_cases})
add_test(NAME authoring_tests COMMAND authoring_tests ${authoring_arguments})

# The timeline nodes' codecs, behind timelineCodecs().
add_executable(timeline_persistence_tests tests/test_timeline_persistence.cpp)
target_include_directories(timeline_persistence_tests PRIVATE third_party/doctest)
target_link_libraries(timeline_persistence_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME timeline_persistence_tests COMMAND timeline_persistence_tests)

# The mixer's nodes and their codecs, behind mixerCodecs(), and the gain's smoothing.
add_executable(mixer_node_tests tests/test_mixer_nodes.cpp)
target_include_directories(mixer_node_tests PRIVATE third_party/doctest)
target_link_libraries(mixer_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME mixer_node_tests COMMAND mixer_node_tests)

# The value nodes and their codecs, behind valueCodecs(), and the transport
# follower that value nodes on a timeline share.
add_executable(value_node_tests tests/test_value_nodes.cpp)
target_include_directories(value_node_tests PRIVATE third_party/doctest)
target_link_libraries(value_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME value_node_tests COMMAND value_node_tests)

# A line drawn through points, the line node that plays it as steps, and its codec,
# behind lineCodecs().
add_executable(line_node_tests tests/test_line_node.cpp)
target_include_directories(line_node_tests PRIVATE third_party/doctest)
target_link_libraries(line_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME line_node_tests COMMAND line_node_tests)
# The modulators, an LFO and an envelope follower, and their codecs, behind
# modulatorCodecs().
add_executable(modulator_node_tests tests/test_modulator_nodes.cpp)
target_include_directories(modulator_node_tests PRIVATE third_party/doctest)
target_link_libraries(modulator_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME modulator_node_tests COMMAND modulator_node_tests)
# The controller node, which follows a clip's controllers, and its codec, behind
# controllerCodecs().
add_executable(controller_node_tests tests/test_controller_node.cpp)
target_include_directories(controller_node_tests PRIVATE third_party/doctest)
target_link_libraries(controller_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME controller_node_tests COMMAND controller_node_tests)
# The live event node, which a client writes between blocks, and its codec, behind
# liveEventCodecs().
add_executable(live_event_node_tests tests/test_live_event_node.cpp)
target_include_directories(live_event_node_tests PRIVATE third_party/doctest)
target_link_libraries(live_event_node_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME live_event_node_tests COMMAND live_event_node_tests)

# The main output node and its codec, behind mainOutputCodecs().
add_executable(main_output_tests tests/test_main_output.cpp)
target_include_directories(main_output_tests PRIVATE third_party/doctest)
target_link_libraries(main_output_tests PRIVATE modular_nodes modular_workspace
  modular_primitive_persistence)
add_test(NAME main_output_tests COMMAND main_output_tests)

if(WIN32)
  add_executable(graph_editor_ui_tests tests/test_graph_editor_app.cpp)
  target_link_libraries(graph_editor_ui_tests PRIVATE user32 gdi32 ole32)
  target_compile_definitions(graph_editor_ui_tests PRIVATE
    MODULAR_TEST_MIDI=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/one-note.mid"
    MODULAR_TEST_FIXTURES=L"${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  add_dependencies(graph_editor_ui_tests graph_editor)
  add_test(NAME graph_editor_app COMMAND graph_editor_ui_tests
    "$<TARGET_FILE:graph_editor>"
    "${CMAKE_CURRENT_BINARY_DIR}/graph-editor-$<CONFIG>.bmp")
  set_tests_properties(graph_editor_app PROPERTIES TIMEOUT 30)
  add_test(NAME graph_editor_gesture COMMAND graph_editor_ui_tests
    "$<TARGET_FILE:graph_editor>" --gesture)
  set_tests_properties(graph_editor_gesture PROPERTIES TIMEOUT 10)
  # Both open a real window: hosted CI excludes them with --label-exclude desktop.
  set_tests_properties(graph_editor_app graph_editor_gesture PROPERTIES LABELS desktop)
endif()

add_executable(midi_file_tests tests/test_midi_file.cpp)
target_include_directories(midi_file_tests PRIVATE third_party/doctest)
target_link_libraries(midi_file_tests PRIVATE modular_midi)
target_compile_definitions(midi_file_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME midi_file_tests COMMAND midi_file_tests)

add_executable(soundfont_tests tests/test_soundfont.cpp)
target_include_directories(soundfont_tests PRIVATE third_party/doctest)
target_link_libraries(soundfont_tests PRIVATE modular_soundfont)
add_test(NAME soundfont_tests COMMAND soundfont_tests)

# The soundfont extract tool, scripts/soundfont_extract.py, checked through its command
# line against renders by the node. Native only: the test's CMake script runs the
# helper executable directly, with no cross-compiling emulator.
if(NOT CMAKE_CROSSCOMPILING)
  find_package(Python3 3.8 COMPONENTS Interpreter)
  add_executable(soundfont_extract_helper tests/soundfont_extract_helper.cpp)
  target_link_libraries(soundfont_extract_helper PRIVATE modular_soundfont)
  add_test(NAME soundfont_extract COMMAND "${CMAKE_COMMAND}"
    "-DPYTHON=${Python3_EXECUTABLE}"
    "-DTOOL=${CMAKE_CURRENT_SOURCE_DIR}/scripts/soundfont_extract.py"
    "-DHELPER=$<TARGET_FILE:soundfont_extract_helper>"
    "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/soundfont-extract-tests"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_soundfont_extract.cmake")
endif()

# The DAW session, driven by command text with no sound card.
add_executable(daw_tests tests/test_daw_session.cpp)
target_include_directories(daw_tests PRIVATE third_party/doctest)
target_link_libraries(daw_tests PRIVATE modular_daw)
add_test(NAME daw_tests COMMAND daw_tests)

# The project's Engine while the song is stopped: what rings after Stop, the keys
# through a track's own instrument, and the playhead heard.
add_executable(daw_playback_tests tests/test_daw_playback.cpp)
target_include_directories(daw_playback_tests PRIVATE third_party/doctest)
target_link_libraries(daw_playback_tests PRIVATE modular_daw)
target_compile_definitions(daw_playback_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_playback_tests COMMAND daw_playback_tests)
if(EMSCRIPTEN)
  # Under Node, as daw_tests: it bounces songs, reads the older project and writes
  # files.
  target_link_options(daw_playback_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
endif()

# A clip's controllers by command.
add_executable(daw_controller_tests tests/test_daw_controllers.cpp)
target_include_directories(daw_controller_tests PRIVATE third_party/doctest)
target_link_libraries(daw_controller_tests PRIVATE modular_daw)
add_test(NAME daw_controller_tests COMMAND daw_controller_tests)
if(EMSCRIPTEN)
  # Under Node, as daw_tests: it bounces songs and writes files.
  target_link_options(daw_controller_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
endif()

add_executable(daw_mixer_tests tests/test_daw_mixer.cpp)
target_include_directories(daw_mixer_tests PRIVATE third_party/doctest)
target_link_libraries(daw_mixer_tests PRIVATE modular_daw)
add_test(NAME daw_mixer_tests COMMAND daw_mixer_tests)
# A track's controls, their chains and the commands on them, and the project saved
# before automation.
add_executable(daw_controls_tests tests/test_daw_controls.cpp)
target_include_directories(daw_controls_tests PRIVATE third_party/doctest)
target_link_libraries(daw_controls_tests PRIVATE modular_daw)
target_compile_definitions(daw_controls_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_controls_tests COMMAND daw_controls_tests)
# The time signatures: the signature commands, bars through them, and nothing moved.
add_executable(daw_signatures_tests tests/test_daw_signatures.cpp)
target_include_directories(daw_signatures_tests PRIVATE third_party/doctest)
target_link_libraries(daw_signatures_tests PRIVATE modular_daw)
target_compile_definitions(daw_signatures_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_signatures_tests COMMAND daw_signatures_tests)
# A control's lanes, overrides and the commands on them.
add_executable(daw_lanes_tests tests/test_daw_lanes.cpp)
target_include_directories(daw_lanes_tests PRIVATE third_party/doctest)
target_link_libraries(daw_lanes_tests PRIVATE modular_daw)
target_compile_definitions(daw_lanes_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_lanes_tests COMMAND daw_lanes_tests)
# A control's modulators and the mod commands, by command text.
add_executable(daw_modulators_tests tests/test_daw_modulators.cpp)
target_include_directories(daw_modulators_tests PRIVATE third_party/doctest)
target_link_libraries(daw_modulators_tests PRIVATE modular_daw)
target_compile_definitions(daw_modulators_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_modulators_tests COMMAND daw_modulators_tests)
# A soundfont instrument's controls and the clips' controllers they carry.
add_executable(daw_instrument_controls_tests tests/test_daw_instrument_controls.cpp)
target_include_directories(daw_instrument_controls_tests PRIVATE third_party/doctest)
target_link_libraries(daw_instrument_controls_tests PRIVATE modular_daw)
target_compile_definitions(daw_instrument_controls_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_instrument_controls_tests COMMAND daw_instrument_controls_tests)
# The tempo lane, its commands and `tempo` overriding it, by command text.
add_executable(daw_tempo_lane_tests tests/test_daw_tempo_lane.cpp)
target_include_directories(daw_tempo_lane_tests PRIVATE third_party/doctest)
target_link_libraries(daw_tempo_lane_tests PRIVATE modular_daw)
target_compile_definitions(daw_tempo_lane_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_tempo_lane_tests COMMAND daw_tempo_lane_tests)
# The automation claim's demo: the falsifier's song at several block sizes, and every
# control taking a lane and a modulator. Natively it also runs the real daw_cli.
add_executable(daw_automation_demo_tests tests/test_daw_automation_demo.cpp)
target_include_directories(daw_automation_demo_tests PRIVATE third_party/doctest)
target_link_libraries(daw_automation_demo_tests PRIVATE modular_daw)
if(NOT CMAKE_CROSSCOMPILING)
  target_compile_definitions(daw_automation_demo_tests PRIVATE
    "DAW_CLI=\"$<TARGET_FILE:daw_cli>\"")
  add_dependencies(daw_automation_demo_tests daw_cli)
endif()
add_test(NAME daw_automation_demo_tests COMMAND daw_automation_demo_tests)
# The DAW's project file: save, open, linked soundfonts and unsaved changes.
add_executable(daw_project_tests tests/test_daw_project_file.cpp)
target_include_directories(daw_project_tests PRIVATE third_party/doctest)
target_link_libraries(daw_project_tests PRIVATE modular_daw)
add_test(NAME daw_project_tests COMMAND daw_project_tests)
# The DAW's rules and problems: each rule broken through the plain graph calls.
add_executable(daw_rules_tests tests/test_daw_rules.cpp)
target_include_directories(daw_rules_tests PRIVATE third_party/doctest)
target_link_libraries(daw_rules_tests PRIVATE modular_daw)
add_test(NAME daw_rules_tests COMMAND daw_rules_tests)
# The DAW's transport: its supernode, the loop commands and projects saved before them.
add_executable(daw_transport_tests tests/test_daw_transport.cpp)
target_include_directories(daw_transport_tests PRIVATE third_party/doctest)
target_link_libraries(daw_transport_tests PRIVATE modular_daw)
target_compile_definitions(daw_transport_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME daw_transport_tests COMMAND daw_transport_tests)
# The real daw_cli run with a script. Native only, as the CLI smoke test is: it runs
# the program itself.
if(NOT CMAKE_CROSSCOMPILING)
  add_executable(daw_cli_tests tests/test_daw_cli.cpp)
  target_include_directories(daw_cli_tests PRIVATE third_party/doctest)
  target_link_libraries(daw_cli_tests PRIVATE modular_daw)
  target_compile_definitions(daw_cli_tests PRIVATE "DAW_CLI=\"$<TARGET_FILE:daw_cli>\"")
  add_dependencies(daw_cli_tests daw_cli)
  add_test(NAME daw_cli_tests COMMAND daw_cli_tests)
endif()

# The DAW window's plain C++ layer, on every platform.
add_executable(daw_gui_core_tests tests/test_daw_gui_core.cpp
  tests/test_daw_gui_faders.cpp tests/test_daw_gui_loop.cpp
  tests/test_daw_gui_piano_roll.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_clip_edits.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_signatures.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_lanes.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_controller_lane.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_modulators.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_lfo_curve.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_tempo.cpp)
target_sources(daw_gui_core_tests PRIVATE tests/test_daw_gui_chain.cpp)
target_include_directories(daw_gui_core_tests PRIVATE third_party/doctest)
target_link_libraries(daw_gui_core_tests PRIVATE modular_daw_gui_core)
add_test(NAME daw_gui_core_tests COMMAND daw_gui_core_tests)
# The real window's drawing code in process, with Dear ImGui's null backend performing
# no output: keys typed into the console and the text it then draws. No window and no
# graphics device, so hosted CI runs it.
if(WIN32 AND NOT EMSCRIPTEN)
  add_executable(daw_gui_window_tests tests/test_daw_gui_window.cpp
    tests/test_daw_gui_fonts.cpp)
  target_include_directories(daw_gui_window_tests PRIVATE third_party/doctest)
  target_link_libraries(daw_gui_window_tests PRIVATE modular_daw_gui_window
    modular_imgui_null)
  # The claim's replay test runs the real daw_cli on the window's console log.
  target_compile_definitions(daw_gui_window_tests PRIVATE
    "DAW_CLI=\"$<TARGET_FILE:daw_cli>\""
    MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  add_dependencies(daw_gui_window_tests daw_cli)
  add_test(NAME daw_gui_window_tests COMMAND daw_gui_window_tests)
endif()

add_executable(web_core_tests tests/test_web_core.cpp tests/test_web_golden.cpp)
target_include_directories(web_core_tests PRIVATE third_party/doctest)
target_link_libraries(web_core_tests PRIVATE modular_web_core)
add_test(NAME web_core_tests COMMAND web_core_tests)

# The web module's smoke test, the loader and module driven from Node, and the web check
# page, which a browser opens by hand (docs/web.md). The build writes their fixtures with
# the test-side builders: the smoke test's soundfont, and the golden preview's soundfont,
# MIDI bytes and golden values (WebGoldenClips.h) into the page's folder. The writer links
# Node's raw file system and runs under Node, the toolchain's emulator. The page's folder,
# web-check/, also takes a copy of the module's files from dist/, so it can be served alone.
if(EMSCRIPTEN)
  add_executable(web_smoke_fixture tests/web_smoke_fixture.cpp)
  target_link_options(web_smoke_fixture PRIVATE -sNODERAWFS=1)
  set(MODULAR_WEB_SMOKE_SOUNDFONT "${CMAKE_CURRENT_BINARY_DIR}/web-smoke.sf2")
  set(MODULAR_WEB_CHECK "${CMAKE_CURRENT_BINARY_DIR}/web-check")
  set(web_check_fixtures preview.sf2 preview.mid preview.json)
  list(TRANSFORM web_check_fixtures PREPEND "${MODULAR_WEB_CHECK}/")
  add_custom_command(OUTPUT "${MODULAR_WEB_SMOKE_SOUNDFONT}" ${web_check_fixtures}
    COMMAND web_smoke_fixture "${MODULAR_WEB_SMOKE_SOUNDFONT}" "${MODULAR_WEB_CHECK}"
    DEPENDS web_smoke_fixture
    COMMENT "Writing the web smoke test's and check page's fixtures"
    VERBATIM)
  foreach(page index.html check.mjs golden_hash.mjs)
    configure_file("tests/web/${page}" "${MODULAR_WEB_CHECK}/${page}" COPYONLY)
  endforeach()
  # The copy depends on the manifest alone: no rule names the .wasm, which the module's link
  # writes, and the manifest is written again after any of the files changes, since it holds
  # each one's SHA-256.
  set(web_module_files
    modular.mjs modular.d.mts modular_web.mjs modular_web.wasm modular.manifest.json)
  set(web_module_shipped ${web_module_files})
  list(TRANSFORM web_module_shipped PREPEND "${MODULAR_WEB_DIST}/")
  set(web_module_copies ${web_module_files})
  list(TRANSFORM web_module_copies PREPEND "${MODULAR_WEB_CHECK}/modular/")
  add_custom_command(OUTPUT ${web_module_copies}
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${MODULAR_WEB_CHECK}/modular"
    COMMAND "${CMAKE_COMMAND}" -E copy ${web_module_shipped} "${MODULAR_WEB_CHECK}/modular"
    DEPENDS "${MODULAR_WEB_MANIFEST}"
    COMMENT "Copying the web module beside the check page"
    VERBATIM)
  add_custom_target(modular_web_check ALL
    DEPENDS "${MODULAR_WEB_SMOKE_SOUNDFONT}" ${web_check_fixtures} ${web_module_copies})
  add_dependencies(modular_web_check modular_web_manifest)

  add_test(NAME web_smoke COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR}
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_web_smoke.mjs"
    "${MODULAR_WEB_DIST}/modular.mjs" "${MODULAR_WEB_SMOKE_SOUNDFONT}"
    "${MODULAR_WEB_TEST_MODULE}/modular.mjs"
    "${MODULAR_WEB_CHECK}")
endif()

# Native only: the test's CMake script runs the CLI directly, with no cross-compiling
# emulator.
if(NOT CMAKE_CROSSCOMPILING)
  add_test(NAME midi_cli_smoke COMMAND "${CMAKE_COMMAND}"
    "-DCLI=$<TARGET_FILE:midi_cli>"
    "-DFIXTURE=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/one-note.mid"
    "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/midi-cli-tests"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_midi_cli.cmake")
  add_test(NAME daw_cli_open COMMAND "${CMAKE_COMMAND}"
    "-DCLI=$<TARGET_FILE:daw_cli>"
    "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/daw-cli-tests"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_daw_cli_open.cmake")
endif()

# Under Node, every doctest executable grows its memory as the module does, since the
# soundfont tests need more than the default 16 MiB. Those that read or write files also
# link Node's raw file system, so they see the host's files as the native tests do.
if(EMSCRIPTEN)
  foreach(target kernel_tests node_tests authoring_tests midi_file_tests soundfont_tests
                 web_core_tests daw_tests daw_project_tests daw_rules_tests
                 daw_transport_tests daw_gui_core_tests)
    target_link_options(${target} PRIVATE -sALLOW_MEMORY_GROWTH=1)
  endforeach()
  foreach(target node_tests authoring_tests midi_file_tests soundfont_tests daw_tests
                 daw_project_tests daw_rules_tests daw_transport_tests)
    target_link_options(${target} PRIVATE -sNODERAWFS=1)
  endforeach()
  # The controls' tests read the project saved before automation from the fixtures.
  target_link_options(daw_controls_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
  # So do the signatures' tests, which also save and reopen projects.
  target_link_options(daw_signatures_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
  # So do the lanes' tests.
  target_link_options(daw_lanes_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
  # The modulators' tests save and open projects in a folder of their own.
  target_link_options(daw_modulators_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
  # So do the instrument controls' tests, which also read the older project.
  target_link_options(daw_instrument_controls_tests PRIVATE -sALLOW_MEMORY_GROWTH=1
                      -sNODERAWFS=1)
  # So do the tempo lane's tests, which also read the projects saved before it.
  target_link_options(daw_tempo_lane_tests PRIVATE -sALLOW_MEMORY_GROWTH=1 -sNODERAWFS=1)
  # So does the claim's demo, which writes its songs' files and bounces.
  target_link_options(daw_automation_demo_tests PRIVATE -sALLOW_MEMORY_GROWTH=1
                      -sNODERAWFS=1)
endif()

# The layering rule the kernel and the workspace exist to keep: they name no
# media concept. Checked on the source, so it is a script rather than a doctest
# case; purity_check runs the same script on planted sources.
add_test(NAME kernel_purity
         COMMAND "${CMAKE_COMMAND}" -P
                 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_kernel_purity.cmake")
add_test(NAME purity_check COMMAND "${CMAKE_COMMAND}"
  "-DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_kernel_purity.cmake"
  "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/purity-check-tests"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_purity_check.cmake")

# The rule of ADR-0009 on daw_gui's sources: they use the DAW session and the view data
# only. Checked on the source like kernel purity; daw_gui_check runs the same script on
# planted sources.
add_test(NAME daw_gui_sources
         COMMAND "${CMAKE_COMMAND}" -P
                 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_daw_gui_sources.cmake")
add_test(NAME daw_gui_check COMMAND "${CMAKE_COMMAND}"
  "-DCHECK=${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_daw_gui_sources.cmake"
  "-DWORK_ROOT=${CMAKE_CURRENT_BINARY_DIR}/daw-gui-check-tests"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_daw_gui_check.cmake")

# The soundfont node's portable maths: its sources call no maths-library
# transcendental, only the portable ones in nodes/src/SoundFontMaths.h, so native
# and WebAssembly builds render the same bits. Checked on the source, like kernel
# purity.
add_test(NAME soundfont_portable_maths
         COMMAND "${CMAKE_COMMAND}" -P
                 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check_soundfont_maths.cmake")

# Plugin hosting (docs/node-io.md#pluginnode). The plugin node, its format seam and its
# saved form are portable and build everywhere, the web build included, where a build
# with no format opens every plugin as missing (docs/graph-persistence.md). Steinberg's
# VST 3 SDK, fetched at configure time, the VST3 format and the fixture plugins its tests
# load join them with MODULAR_VST3: Windows only and never under Emscripten; the windows
# preset turns it on, and with it off nothing is fetched or built.
if(WIN32 AND NOT EMSCRIPTEN)
  option(MODULAR_VST3 "Build VST3 plugin hosting (fetches the plugin SDK)" OFF)
endif()
add_library(modular_plugin nodes/src/PluginNode.cpp nodes/src/PluginFormat.cpp)
target_link_libraries(modular_plugin PUBLIC modular_nodes)
add_library(modular_plugin_persistence nodes/src/PluginPersistence.cpp)
target_link_libraries(modular_plugin_persistence PUBLIC modular_plugin modular_workspace)

add_executable(plugin_persistence_tests tests/test_plugin_persistence.cpp)
target_include_directories(plugin_persistence_tests PRIVATE third_party/doctest)
target_link_libraries(plugin_persistence_tests PRIVATE modular_plugin_persistence)
target_compile_definitions(plugin_persistence_tests PRIVATE
  MODULAR_TEST_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_test(NAME plugin_persistence_tests COMMAND plugin_persistence_tests)
if(EMSCRIPTEN)
  # It reads a project saved with a fixture plugin from the fixtures.
  target_link_options(plugin_persistence_tests PRIVATE -sALLOW_MEMORY_GROWTH=1
                      -sNODERAWFS=1)
endif()

# GraphExecution, a client's run on a worker that prepares and releases every node on
# the client's thread, and the graph editor's plugin hosting that needs no window: its
# codecs, the params it offers and what its inspector says. Native only: the web build
# has no threads.
if(NOT EMSCRIPTEN)
  add_executable(graph_execution_tests tests/test_graph_execution.cpp
    apps/graph_editor/PluginHosting.cpp)
  target_include_directories(graph_execution_tests PRIVATE third_party/doctest
    apps/graph_editor)
  target_link_libraries(graph_execution_tests PRIVATE modular_nodes modular_workspace
    modular_primitive_persistence modular_plugin_persistence)
  add_test(NAME graph_execution_tests COMMAND graph_execution_tests)
endif()

if(MODULAR_VST3)
  include(cmake/PluginSdk.cmake)
  add_subdirectory(tests/fixtures/plugins)

  # Only the VST3 format reads the SDK.
  target_sources(modular_plugin PRIVATE nodes/src/Vst3Format.cpp)
  target_link_libraries(modular_plugin PRIVATE modular_plugin_host)
  target_compile_definitions(modular_plugin PRIVATE MODULAR_VST3)

  # The saved form's cases on the fixture plugins, beside those with no format.
  target_compile_definitions(plugin_persistence_tests PRIVATE MODULAR_VST3
    MODULAR_PLUGIN_FIXTURES="${MODULAR_PLUGIN_FIXTURES}")
  add_dependencies(plugin_persistence_tests modular_plugin_fixtures)

  # Test Synth run, saved and opened as the graph editor does.
  target_compile_definitions(graph_execution_tests PRIVATE MODULAR_VST3
    MODULAR_PLUGIN_FIXTURES="${MODULAR_PLUGIN_FIXTURES}")
  add_dependencies(graph_execution_tests modular_plugin_fixtures)

  add_executable(plugin_node_tests tests/test_plugin_node.cpp)
  target_include_directories(plugin_node_tests PRIVATE third_party/doctest)
  target_link_libraries(plugin_node_tests PRIVATE modular_plugin)
  target_compile_definitions(plugin_node_tests PRIVATE
    MODULAR_PLUGIN_FIXTURES="${MODULAR_PLUGIN_FIXTURES}")
  add_dependencies(plugin_node_tests modular_plugin_fixtures)
  add_test(NAME plugin_node_tests COMMAND plugin_node_tests)

  # The plugin list (docs/node-io.md#the-plugin-list) and plugin_scan, the helper it
  # runs once per bundle; the apps that keep a list ship the helper beside them. Its
  # test runs the real helper over copies of the fixtures.
  add_library(modular_plugin_list nodes/src/PluginList.cpp nodes/src/TimedRun.cpp)
  target_link_libraries(modular_plugin_list PUBLIC modular_plugin)
  add_executable(plugin_scan apps/plugin_scan/main.cpp)
  target_link_libraries(plugin_scan PRIVATE modular_plugin_list)

  add_executable(plugin_list_tests tests/test_plugin_list.cpp)
  target_include_directories(plugin_list_tests PRIVATE third_party/doctest)
  target_link_libraries(plugin_list_tests PRIVATE modular_plugin_list)
  target_compile_definitions(plugin_list_tests PRIVATE
    MODULAR_PLUGIN_FIXTURES="${MODULAR_PLUGIN_FIXTURES}"
    MODULAR_PLUGIN_SCAN_FIXTURES="${MODULAR_PLUGIN_SCAN_FIXTURES}"
    MODULAR_PLUGIN_SCAN="$<TARGET_FILE:plugin_scan>")
  add_dependencies(plugin_list_tests modular_plugin_fixtures
    modular_plugin_scan_fixtures plugin_scan)
  add_test(NAME plugin_list_tests COMMAND plugin_list_tests)

  # Plugin windows (docs/node-io.md#plugin-windows): a plugin's own and the generic one,
  # plain Win32 for both apps, so Windows alone, as this whole block is.
  add_library(modular_plugin_window nodes/src/PluginWindowWin32.cpp)
  target_link_libraries(modular_plugin_window PUBLIC modular_plugin PRIVATE user32 gdi32)

  add_executable(plugin_window_tests tests/test_plugin_window.cpp)
  target_include_directories(plugin_window_tests PRIVATE third_party/doctest)
  target_link_libraries(plugin_window_tests PRIVATE modular_plugin_window user32 imm32)
  target_compile_definitions(plugin_window_tests PRIVATE
    MODULAR_PLUGIN_FIXTURES="${MODULAR_PLUGIN_FIXTURES}")
  add_dependencies(plugin_window_tests modular_plugin_fixtures)
  add_test(NAME plugin_window_tests COMMAND plugin_window_tests)
  # It opens real windows, on a private desktop of its own so nothing reaches the
  # screen: hosted CI excludes it with --label-exclude desktop, as the editor's.
  set_tests_properties(plugin_window_tests PROPERTIES LABELS desktop TIMEOUT 60)

  # The graph editor keeps the plugin list, scanned by the helper the build puts beside
  # it, and opens plugin windows (docs/graph-editor.md#host-a-plugin). Its app test
  # places, plays, saves and reopens Test Synth over the fixtures.
  target_sources(graph_editor PRIVATE apps/graph_editor/PluginPicker.cpp)
  target_link_libraries(graph_editor PRIVATE modular_plugin_list modular_plugin_window)
  target_compile_definitions(graph_editor PRIVATE MODULAR_VST3)
  add_dependencies(graph_editor plugin_scan)
  target_compile_definitions(graph_editor_ui_tests PRIVATE MODULAR_VST3
    MODULAR_PLUGIN_FIXTURES=L"${MODULAR_PLUGIN_FIXTURES}")
  add_dependencies(graph_editor_ui_tests modular_plugin_fixtures)
  add_test(NAME graph_editor_plugins COMMAND graph_editor_ui_tests
    "$<TARGET_FILE:graph_editor>" --plugins)
  set_tests_properties(graph_editor_plugins PROPERTIES LABELS desktop TIMEOUT 60)
endif()
