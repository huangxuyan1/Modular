#pragma once

#include <string>
#include <vector>

#include "modular/GraphPersistence.h"
#include "modular/Workspace.h"

// The parts of plugin instruments that only apps/daw's own files ask for. The
// template itself, pluginInstrument(), is declared in Project.h beside the
// soundfont one. Each is defined in PluginInstrument.cpp, which alone names the
// VST3 node.
namespace modular::daw {

// The class name of the plugin node in the track's instrument, as the plugin's
// factory gives it; empty when it holds none or the build hosts none.
std::string pluginClassOf(const Workspace& project, NodeId track);

// What projectSnapshot() describes a plugin node by. Never saved or opened: a
// project holding a plugin cannot be saved yet. Empty without plugin hosting.
std::vector<NodeCodec> pluginSnapshotCodecs();

} // namespace modular::daw
