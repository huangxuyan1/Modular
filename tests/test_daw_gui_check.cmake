# The daw_gui build check against planted sources (ADR-0009): the window's sources may
# use the DAW session and the view data, and a source that reaches for the graph, the
# workspace or the rest of the DAW library fails. Each case writes one source into a
# fresh copy of the window's folder, beside stand-ins for the DAW's headers, and runs
# the real check on them.
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef run_id)
set(work_dir "${WORK_ROOT}/${run_id}")

function(expect_check code verdict)
  file(REMOVE_RECURSE "${work_dir}")
  file(WRITE "${work_dir}/apps/daw/Session.h" "#pragma once\n")
  file(WRITE "${work_dir}/apps/daw/Project.h" "#pragma once\n")
  file(WRITE "${work_dir}/apps/daw/ViewData.h" "#pragma once\n")
  file(WRITE "${work_dir}/apps/daw_gui/Console.h" "#pragma once\n")
  file(WRITE "${work_dir}/apps/daw_gui/Planted.cpp" "${code}\n")
  execute_process(COMMAND "${CMAKE_COMMAND}" -DGUI_ROOT=${work_dir} -P "${CHECK}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(verdict STREQUAL "fails")
    if(result EQUAL 0)
      message(FATAL_ERROR "daw_gui check passed: ${code}")
    endif()
    if(NOT error MATCHES "apps/daw_gui/Planted\\.cpp:[0-9]+:")
      message(FATAL_ERROR
        "daw_gui check did not name apps/daw_gui/Planted.cpp:\n${error}")
    endif()
  elseif(NOT result EQUAL 0)
    message(FATAL_ERROR "daw_gui check failed: ${code}\n${error}")
  endif()
endfunction()

# The session's one call, the window's own headers, the toolkit and the standard
# library.
expect_check(
  "#include \"Session.h\"\nvoid f(modular::daw::Session& s) { s.run(\"tracks\"); }"
  passes)
expect_check(
  "#include \"Console.h\"\n#include \"imgui.h\"\n#include \"imgui_impl_dx11.h\""
  passes)
expect_check("#include <string>\n#include <windows.h>\n#include <d3d11.h>" passes)
expect_check("namespace daw_gui { int a = 0; }" passes)
expect_check("::modular::daw::Session* session = nullptr;" passes)

# Reaching for the graph, the workspace or the rest of the DAW library.
expect_check("#include \"modular/Graph.h\"" fails)
expect_check("#include <modular/Workspace.h>" fails)
expect_check("#include \"Project.h\"" fails)
expect_check("#include <Project.h>" fails)
expect_check("#include \"../daw/Session.h\"" fails)
expect_check("#include \"Bounce.h\"" fails)
expect_check("modular::Graph graph;" fails)
expect_check("auto port = ::modular::PortId{};" fails)
expect_check("modular :: daw :: makeTrack();" fails)
expect_check("using modular::daw::Session; using modular::Workspace;" fails)
expect_check("using namespace modular;" fails)
expect_check("using namespace modular::daw;" fails)
expect_check("namespace modular::daw_gui { int a = 0; }" fails)
expect_check("void f(Session& s) { s.workspace().graph(); }" fails)
expect_check("int a = 0;\nauto& project = session.workspace();" fails)

expect_check("namespace m = modular; m::Graph graph;" fails)
expect_check("namespace m = ::modular::daw;" fails)
expect_check("#include \"imguiXh\"" fails)
expect_check("modular::daw::SessionLike other;" fails)

# Names inside the session's class are the session's.
expect_check("modular::daw::Session::Options options;" passes)

# The structured view data, which the window draws from.
expect_check("#include \"ViewData.h\"\nconst modular::daw::ViewData* view = nullptr;"
  passes)
expect_check("void f(const modular::daw::TrackView& t) { modular::daw::idText(t.id); }"
  passes)
expect_check("auto k = modular::daw::ProblemView::Kind::Warning;" passes)
expect_check("void f(const modular::daw::NoteView& n) { int key = n.key; }" passes)
expect_check("modular::NodeId id = modular::kNoNode;" passes)
# An LFO's signal and the second a beat is heard at, which the window draws an LFO's
# curve with: worked out from the view data alone.
expect_check("auto f(const modular::daw::ModulatorView& m) {\n\
return modular::daw::lfoSignalAt(m, 0); }" passes)
expect_check("double s = modular::daw::secondsAt(view, 4.0);" passes)
# Not reading the project, nor the printed form.
expect_check("auto v = modular::daw::readView(project, false);" fails)
expect_check("auto text = modular::daw::serializeView(view);" fails)

# Comments and the contents of literals are stripped before matching.
expect_check("auto label = \"the workspace\";" passes)
expect_check("auto path = \"modular::Graph\";" passes)
expect_check("s.run(\"a/*b\");\nmodular::Graph graph;" fails)
expect_check("char quote = '\"'; modular::Graph graph; auto s = \"x\";" fails)
expect_check("int a = 0; // session.workspace() and modular::Graph" passes)
expect_check("/* #include \"Project.h\" */ int a = 0;" passes)
expect_check("/* one\n   modular::Graph */ int a = 0;" passes)
expect_check("/* one */ modular::Graph graph;" fails)

file(REMOVE_RECURSE "${work_dir}")
