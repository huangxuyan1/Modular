#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <iosfwd>
#include <span>
#include <string>
#include <vector>

#include "Workspace.h"

namespace modular {

// Both fields belong to the node codec. The shared container preserves them
// without interpreting settings or stored payloads. Execution state is excluded
// by the codec, which must read only authored state when a graph is running.
struct NodeContent {
  std::string settings;
  std::vector<std::byte> stored;
};

// The three functions may hold what their client built the codec with, such as
// the way to reach files a graph names; most hold nothing.
struct NodeCodec {
  std::string kind; // stable, versioned name, e.g. "modular.gain/1"
  std::function<bool(const Node&)> matches;
  std::function<NodeContent(const Node&)> save;
  std::function<NodeId(Graph&, NodeId, const NodePorts&, const NodeContent&)> restore;
};

// Save writes MODULAR_GRAPH version 2; Open reads versions 1 and 2. A version 1
// audio port's one number is its channel count, with subtype 0. Unsupported
// versions, kinds and structure, and malformed content, throw invalid_argument.
// Open builds a separate idle workspace; a caller only replaces its current
// workspace after success. No Engine is created here.
void saveGraph(const Workspace&, std::ostream&, std::span<const NodeCodec>);
Workspace openGraph(std::istream&, std::span<const NodeCodec>);

// Unicode-native filesystem paths. Save replaces the destination only after
// complete encoding and a successful temporary-file write/close.
void saveGraphFile(const Workspace&, const std::filesystem::path&,
                   std::span<const NodeCodec>);
Workspace openGraphFile(const std::filesystem::path&, std::span<const NodeCodec>);

} // namespace modular
