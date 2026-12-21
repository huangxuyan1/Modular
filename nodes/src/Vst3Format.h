#pragma once

#include "modular/nodes/PluginFormat.h"

namespace modular::nodes {

// The VST3 format (Vst3Format.cpp), built with MODULAR_VST3 on Windows. Its bundles are
// the folders VST3 lays out, Name.vst3/Contents/x86_64-win/Name.vst3, or a single
// Name.vst3 library; its states are .vstpreset files' bytes.
const PluginFormat& vst3Format();

} // namespace modular::nodes
