#pragma once

#include <vector>

#include "modular/GraphPersistence.h"
#include "PluginFormat.h"

namespace modular::nodes {

// The plugin node's codec, modular.plugin/1 (docs/graph-persistence.md#plugin-
// representation): the reference that names the plugin, never a path (ADR-0013), the
// state as stored bytes, the params that have a value input, the values set by hand
// and the sound sheet. Kind and width are read from the saved ports.
//
// Built for one Save or Open, as a link codec is: Open asks `resolver` where each class
// is installed, as a link codec asks its loader for each file, and `resolver` must
// outlive that call. Save never asks it. A class the resolver cannot find, or one that
// will not load, opens as a missing node (PluginNode), whose next Save writes back
// what it was opened with, byte for byte; a build with no format opens every plugin so.
//
// Open refuses malformed settings, a class id that is not its format's, a format the
// saved form does not know, a state that is not the size its record gives, a param
// given two inputs, a value outside 0 to 1, and ports that are not an instrument's or
// an effect's, and the caller's graph stays as it was. Save refuses a node whose ports
// are not its own. The codec matches the exact concrete type. It stays out of
// primitiveCodecs(): a client that saves plugin nodes passes it beside the others.
std::vector<NodeCodec> pluginCodecs(const PluginResolver& resolver);

} // namespace modular::nodes
