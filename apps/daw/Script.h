#pragma once

#include <istream>
#include <ostream>

#include "Session.h"

// Running the DAW from a script: what `daw_cli --script <file>` does.
namespace modular::daw {

// Runs each line of `in` as a command and writes what the prompt would print
// to `out`, with no prompt. Blank lines and lines whose first character other
// than a space or a tab is '#' are skipped. A failed command does not stop
// the script. Returns whether every command succeeded; violations and
// warnings are not failures.
bool runScript(Session& session, std::istream& in, std::ostream& out);

} // namespace modular::daw
