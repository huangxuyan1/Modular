#pragma once

#include <istream>
#include <ostream>
#include <string>

#include "Session.h"

// Running the DAW from a script: what `daw_cli --script <file>` does.
namespace modular::daw {

// Runs each line of `in` as a command and writes what the prompt would print
// to `out`, with no prompt. Blank lines and lines whose first character other
// than a space or a tab is '#' are skipped. A failed command does not stop
// the script. `quit` ends it, and since a script has nobody to answer the
// unsaved-changes notice, a `quit` that gets the notice is repeated: the
// notice prints and the script ends. A UTF-8 byte order mark before the first
// line is dropped. Returns whether every command succeeded; violations,
// warnings and notices are not failures.
bool runScript(Session& session, std::istream& in, std::ostream& out);

// Drops a UTF-8 byte order mark from the start of the line, as an editor may
// write one at the start of a file: the first line of a script, or of input
// piped to the prompt.
void dropByteOrderMark(std::string& line);

} // namespace modular::daw
