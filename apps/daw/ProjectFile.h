#pragma once

#include <filesystem>
#include <string>

#include "modular/Workspace.h"

// The DAW's project file: the authored graph and its annotations in one
// MODULAR_GRAPH file (docs/graph-persistence.md). A soundfont is linked, never
// held: the file names it by a path relative to its own folder (ADR-0007).
namespace modular::daw {

// Writes the project to `file`, replacing it only once the whole project is
// encoded. Throws, writing nothing, where a soundfont has no relative path
// from the file's folder, naming the soundfont, and, for now, where any track
// plays a plugin, naming those tracks ("save: plugin tracks cannot be saved
// yet: Synth").
void saveProject(const Workspace& project, const std::filesystem::path& file);

// Reads the project at `file` into a new workspace; the caller's project is
// untouched. A soundfont that is missing or unreadable opens as a silent node
// with a warning. Throws on a file that cannot be read or is not a project.
Workspace openProject(const std::filesystem::path& file);

// What a save would hold, wherever it went: equal text means equal projects,
// so a change since the last Save or Open shows as a different snapshot. It
// names each soundfont by its whole path, so it needs no project file.
std::string projectSnapshot(const Workspace& project);

// One "warning: " line per node warning in the project, at any depth, naming
// the track concerned by its name where there is one:
// "warning: Bass: soundfont: cannot find sounds/bass.sf2".
std::string warningLines(const Workspace& project);

} // namespace modular::daw
