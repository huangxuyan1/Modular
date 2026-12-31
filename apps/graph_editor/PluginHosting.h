#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "modular/GraphExecution.h"
#include "modular/GraphPersistence.h"
#include "modular/nodes/PluginNode.h"

// The graph editor's side of plugin hosting that needs no window
// (docs/graph-editor.md#host-a-plugin): the codecs its Save and Open pass, the params
// Add param input offers, what the inspector says of a plugin node, its answer to a
// plugin's restart request, and the values a window set that no block heard. Portable
// C++, so the execution tests run it as the editor does.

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

// "instrument" or "effect".
const char* kindName(nodes::PluginKind kind);

// What the inspector says of a plugin node, in UTF-8, a line each: what it is, whether
// it is missing and what it does then, its warnings, and its ports.
std::string describePlugin(const nodes::PluginNode& node);

// Sets up again each plugin node of the graph that asked to be (a new latency, params
// or buses): in Edit at once, and in Run between two blocks, compiling the graph again
// with what they now say. A run that is ending is left alone: once it is released, the
// next call sets them up in Edit. Throws what the compile throws.
void answerRestarts(Graph& graph, GraphExecution& execution);

// The values a plugin's window set that no block heard. In Run the next block hears a
// value, and the plugin's state, which Save writes, then holds it; with no run, or one
// that is ending, none will. Once no run holds the graph, keep() keeps each such value
// as one set by hand (PluginNode::setParam at the plugin's own value), which Save writes
// beside the state and Open sets again.
class UnheardValues {
public:
  // A value edit of `param` on `node`, made while the run was in `state`.
  void edited(NodeId node, nodes::PluginParamId param, GraphExecution::State state);
  // Keeps them, unless a run still holds the graph. A node gone since is skipped.
  void keep(Graph& graph, const GraphExecution& execution);
  // Forgets them, for a graph that is replaced.
  void clear() { edits_.clear(); }

private:
  std::vector<std::pair<NodeId, nodes::PluginParamId>> edits_;
};

} // namespace modular::editor
