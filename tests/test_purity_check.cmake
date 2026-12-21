# The purity check against planted sources: it covers the kernel and the
# workspace, matches whole words, and ignores comments. Each case writes one
# source into a fresh copy of both layers and runs the real check on them.
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(work_dir "${WORK_ROOT}/${run_id}")

function(expect_check layer code verdict)
  file(REMOVE_RECURSE "${work_dir}")
  file(WRITE "${work_dir}/kernel/Clean.h" "int clean = 0;\n")
  file(WRITE "${work_dir}/workspace/src/Clean.cpp" "int clean = 0;\n")
  file(WRITE "${work_dir}/${layer}/Planted.cpp" "${code}\n")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DPURITY_ROOT=${work_dir} -P "${CHECK}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(verdict STREQUAL "fails")
    if(result EQUAL 0)
      message(FATAL_ERROR "purity check passed ${layer}: ${code}")
    endif()
    if(NOT error MATCHES "${layer}/Planted\\.cpp:1:")
      message(FATAL_ERROR "purity check did not name ${layer}/Planted.cpp:1:\n${error}")
    endif()
  elseif(NOT result EQUAL 0)
    message(FATAL_ERROR "purity check failed ${layer}: ${code}\n${error}")
  endif()
endfunction()

foreach(layer kernel workspace/src)
  # Every word of the list, alone and inside identifiers.
  foreach(word midi sysex velocity tempo note clip track synth chord pitch transcript
               plugin vst vst3 clap steinberg)
    expect_check(${layer} "int ${word} = 0;" fails)
  endforeach()
  expect_check(${layer} "class MidiBlock {};" fails)
  expect_check(${layer} "int noteOn = 0;" fails)
  expect_check(${layer} "int track_count = 0;" fails)
  expect_check(${layer} "int MIDIPort = 0;" fails)
  expect_check(${layer} "int tracks = 0;" fails)
  expect_check(${layer} "int pitches = 0;" fails)
  expect_check(${layer} "int channel2Clip = 0;" fails)
  expect_check(${layer} "auto s = \"Tempo\";" fails)
  expect_check(${layer} "auto s = \"\\ntrack\\tclip\";" fails)
  # The plugin words: a format's name with its digit is still that name.
  expect_check(${layer} "class Vst3Module {};" fails)
  expect_check(${layer} "int clapHost = 0;" fails)
  expect_check(${layer} "int plugins = 0;" fails)
  expect_check(${layer} "auto s = \"Steinberg\";" fails)

  # A word that only contains one of them is not that word.
  expect_check(${layer} "auto s = \"temporary file\";" passes)
  expect_check(${layer} "int notebook = 0, cliply = 0, trackless = 0;" passes)
  expect_check(${layer} "int synthesis = 0, pitchfork = 0;" passes)
  expect_check(${layer} "int clapper = 0, pluggable = 0, vstack = 0;" passes)

  # Comments are stripped before matching.
  expect_check(${layer} "int a = 0; // a track's clip" passes)
  expect_check(${layer} "int a = /* tempo */ 0;" passes)
  expect_check(${layer} "/* one\n   note */ int a = 0;" passes)
  expect_check(${layer} "/* one */ int note = 0;" fails)
endforeach()

file(REMOVE_RECURSE "${work_dir}")
