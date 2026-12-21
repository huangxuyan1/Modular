cmake_minimum_required(VERSION 3.20)

# The rule of ADR-0009: daw_gui changes the project through command text only, so its
# sources may use the DAW session and the view data and nothing else of the DAW
# library, the workspace or the kernel. Comments are removed first, as in the purity
# check; then a source fails on
# - a quoted #include of anything but a daw_gui source, an allowed DAW header or a
#   Dear ImGui header, or an angle #include of a Modular header (modular/...) or of
#   a DAW header that is not allowed;
# - any name qualified by modular:: other than an allowed one, and any opening or
#   using of namespace modular, which would make the rest reachable unqualified;
# - the word `workspace`, the session's accessor for the project itself.
if(NOT DEFINED GUI_ROOT)
  set(GUI_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
endif()
# What the window may use: the session and the structured view data (ViewData.h):
# its records, the id text a command takes and the problem kind's word, and the id
# type and the no-node value its fields hold. Not readView(), which takes the project,
# nor serializeView(), since the window never reads printed text.
set(allowed_headers "Session.h" "ViewData.h")
set(allowed_names
  modular::daw::Session modular::daw::ViewData modular::daw::TrackView
  modular::daw::ClipView modular::daw::NoteView modular::daw::OtherView
  modular::daw::ControllerView
  modular::daw::ProblemView modular::daw::ControlView modular::daw::SignatureView
  modular::daw::TransportView modular::daw::idText modular::daw::kindWord
  # A lane's records and its value at a beat, which the window draws it with.
  modular::daw::LaneView modular::daw::LanePointView modular::daw::laneValueAt
  # A control's modulators, which the window shows in rows under their tracks, and
  # an LFO's signal and the second a beat is heard at, which it draws an LFO's curve
  # with.
  modular::daw::ModulatorView modular::daw::lfoSignalAt modular::daw::secondsAt
  modular::NodeId modular::kNoNode)

file(GLOB_RECURSE sources "${GUI_ROOT}/apps/daw_gui/*.h" "${GUI_ROOT}/apps/daw_gui/*.cpp")
if(NOT sources)
  message(FATAL_ERROR "daw_gui check: no sources found in ${GUI_ROOT}/apps/daw_gui")
endif()
set(own_headers "")
foreach(source IN LISTS sources)
  get_filename_component(name "${source}" NAME)
  list(APPEND own_headers "${name}")
endforeach()
file(GLOB daw_header_paths "${GUI_ROOT}/apps/daw/*.h")
set(daw_headers "")
foreach(header IN LISTS daw_header_paths)
  get_filename_component(name "${header}" NAME)
  if(NOT name IN_LIST allowed_headers)
    list(APPEND daw_headers "${name}")
  endif()
endforeach()

# Why a line of code breaks the rule, or nothing.
function(violation code out)
  set(reason "")
  if(code MATCHES "^[ \t]*#[ \t]*include[ \t]*\"([^\"]*)\"")
    set(path "${CMAKE_MATCH_1}")
    get_filename_component(name "${path}" NAME)
    if(NOT (path STREQUAL name AND (name IN_LIST own_headers OR
            name IN_LIST allowed_headers OR name MATCHES "^imgui[a-z0-9_]*\\.h$")))
      set(reason "includes \"${path}\"")
    endif()
  elseif(code MATCHES "^[ \t]*#[ \t]*include[ \t]*<([^>]*)>")
    set(path "${CMAKE_MATCH_1}")
    get_filename_component(name "${path}" NAME)
    if(path MATCHES "^modular/" OR name IN_LIST daw_headers)
      set(reason "includes <${path}>")
    endif()
  endif()
  set(word_start "(^|[^A-Za-z0-9_])")
  set(word_end "([^A-Za-z0-9_]|$)")
  set(identifier "[A-Za-z_][A-Za-z0-9_]*")
  if(reason STREQUAL "" AND code MATCHES "${word_start}namespace[ \t]+modular${word_end}")
    set(reason "opens or uses namespace modular")
  endif()
  # An alias of the namespace, `namespace m = modular;`, would reach the rest as m::.
  set(alias "namespace[ \t]+${identifier}[ \t]*=[ \t]*(::[ \t]*)?modular")
  if(reason STREQUAL "" AND code MATCHES "${word_start}${alias}${word_end}")
    set(reason "aliases namespace modular")
  endif()
  if(reason STREQUAL "")
    string(REGEX MATCHALL
           "(::[ \t]*)?modular[ \t]*::[ \t]*${identifier}([ \t]*::[ \t]*${identifier})*"
           qualified "${code}")
    foreach(name IN LISTS qualified)
      string(REGEX REPLACE "[ \t]" "" name "${name}")
      string(REGEX REPLACE "^::" "" name "${name}")
      # A name inside an allowed one, such as modular::daw::Session::Options, is
      # allowed with it.
      set(allowed FALSE)
      foreach(allowed_name IN LISTS allowed_names)
        string(FIND "${name}::" "${allowed_name}::" at)
        if(at EQUAL 0)
          set(allowed TRUE)
        endif()
      endforeach()
      if(NOT allowed)
        set(reason "names ${name}")
        break()
      endif()
    endforeach()
  endif()
  if(reason STREQUAL "" AND code MATCHES "${word_start}workspace${word_end}")
    set(reason "reaches for the session's workspace")
  endif()
  set(${out} "${reason}" PARENT_SCOPE)
endfunction()

set(hits "")
foreach(source IN LISTS sources)
  file(READ "${source}" remaining)
  set(in_block FALSE)
  set(line_number 0)
  while(NOT remaining STREQUAL "")
    math(EXPR line_number "${line_number} + 1")
    string(FIND "${remaining}" "\n" newline)
    if(newline EQUAL -1)
      set(line "${remaining}")
      set(remaining "")
    else()
      string(SUBSTRING "${remaining}" 0 ${newline} line)
      math(EXPR next "${newline} + 1")
      string(SUBSTRING "${remaining}" ${next} -1 remaining)
    endif()
    # Character and string literals are emptied first, so a "/*" or a word inside one
    # is not taken for code; an #include keeps its quoted path.
    if(NOT line MATCHES "^[ \t]*#[ \t]*include")
      string(REGEX REPLACE "'([^'\\\\]|\\\\.)*'" "''" line "${line}")
      string(REGEX REPLACE "\"([^\"\\\\]|\\\\.)*\"" "\"\"" line "${line}")
    endif()
    # Then the comments go, as in the purity check.
    set(code "")
    while(NOT line STREQUAL "")
      if(in_block)
        string(FIND "${line}" "*/" end)
        if(end EQUAL -1)
          break()
        endif()
        math(EXPR next "${end} + 2")
        string(SUBSTRING "${line}" ${next} -1 line)
        set(in_block FALSE)
      else()
        string(FIND "${line}" "//" single)
        string(FIND "${line}" "/*" block)
        if(NOT single EQUAL -1 AND (block EQUAL -1 OR single LESS block))
          string(SUBSTRING "${line}" 0 ${single} prefix)
          string(APPEND code "${prefix}")
          break()
        elseif(NOT block EQUAL -1)
          string(SUBSTRING "${line}" 0 ${block} prefix)
          string(APPEND code "${prefix}")
          math(EXPR next "${block} + 2")
          string(SUBSTRING "${line}" ${next} -1 line)
          set(in_block TRUE)
        else()
          string(APPEND code "${line}")
          break()
        endif()
      endif()
    endwhile()
    violation("${code}" reason)
    if(NOT reason STREQUAL "")
      file(RELATIVE_PATH relative "${GUI_ROOT}" "${source}")
      string(APPEND hits "${relative}:${line_number}: ${reason}: ${code}\n")
    endif()
  endwhile()
endforeach()
if(NOT hits STREQUAL "")
  message(FATAL_ERROR
    "daw_gui check: the window may use only the DAW session and the view data "
    "(ADR-0009; comments are exempt):\n${hits}")
endif()
message(STATUS "daw_gui check: the window uses only the session and the view data")
