# daw_cli with a project file as its argument opens it at start, and quit ends
# the program before its input does. A unique directory keeps repeated runs apart.
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(work_dir "${WORK_ROOT}/${run_id}")
file(MAKE_DIRECTORY "${work_dir}")
set(project "${work_dir}/song.modular")

file(WRITE "${work_dir}/make.txt" "tempo 93\nsave \"${project}\"\nquit\n")
execute_process(COMMAND "${CLI}" INPUT_FILE "${work_dir}/make.txt"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0 OR NOT EXISTS "${project}")
  message(FATAL_ERROR "daw_cli did not save the project (${result}): ${output}${error}")
endif()

# The lines after quit never run: the tempo stays 93.
file(WRITE "${work_dir}/read.txt" "tempo\nquit\ntempo 50\ntempo\n")
execute_process(COMMAND "${CLI}" "${project}" INPUT_FILE "${work_dir}/read.txt"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "daw_cli failed to open its argument (${result}): ${output}${error}")
endif()
if(NOT output MATCHES "opened [^\n]*song.modular\n" OR NOT output MATCHES "tempo 93\n")
  message(FATAL_ERROR "daw_cli did not open its argument: ${output}")
endif()
if(output MATCHES "tempo 50")
  message(FATAL_ERROR "daw_cli ran commands after quit: ${output}")
endif()

file(REMOVE_RECURSE "${work_dir}")
