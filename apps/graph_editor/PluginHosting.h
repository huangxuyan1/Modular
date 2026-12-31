#pragma once

#include <optional>
#include <string>
#include <vector>

#include "modular/GraphPersistence.h"
#include "modular/nodes/PluginNode.h"

// The graph editor's side of plugin hosting that needs no window
// (docs/graph-editor.md#host-a-plugin): the codecs its Save and Open pass, the params
// Add param input offers, and what the inspector says of a plugin node. Portable C++,
// so the execution tests run it as the editor does.

namespace modular::editor {

// The editor's codec list: the primitives' and the plugin node's, which asks `plugins`
// where each class is installed at Open. `plugins` must outlive the Save or Open.
std::vector<NodeCodec> editorCodecs(const nodes::PluginResolver& plugins);

// A machine with no plugin installed: the resolver of a build with no format, where
// every plugin opens missing and saves back as it was.
class NoPlugins final : public nodes::PluginResolver {
public:
  std::optional<nodes::InstalledPlugin> find(
      const nodes::PluginReference&) const override {
    return std::nullopt;
  }
};

// The params Add param input offers: each automatable one with no value input, in the
// plugin's order but for the one its window touched last, which comes first.
std::vector<nodes::PluginParam> paramChoices(const nodes::PluginNode& node);

// What the inspector says of a plugin node, in UTF-8, a line each: what it is, whether
// it is missing and what it does then, its warnings, and its ports.
std::string describePlugin(const nodes::PluginNode& node);

} // namespace modular::editor
