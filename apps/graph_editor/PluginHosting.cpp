#include "PluginHosting.h"

#include <algorithm>

#include "modular/nodes/PluginPersistence.h"
#include "modular/nodes/PrimitivePersistence.h"

namespace modular::editor {

std::vector<NodeCodec> editorCodecs(const nodes::PluginResolver& plugins) {
  const auto primitives = nodes::primitiveCodecs();
  std::vector<NodeCodec> codecs(primitives.begin(), primitives.end());
  for (auto& codec : nodes::pluginCodecs(plugins)) codecs.push_back(std::move(codec));
  return codecs;
}

std::vector<nodes::PluginParam> paramChoices(const nodes::PluginNode& node) {
  std::vector<nodes::PluginParam> choices;
  for (auto& param : node.params())
    if (node.paramInput(param.id) == kNoPort) choices.push_back(std::move(param));
  if (const auto touched = node.lastTouched()) {
    const auto at = std::find_if(choices.begin(), choices.end(),
                                 [&](const auto& param) { return param.id == *touched; });
    if (at != choices.end()) std::rotate(choices.begin(), at, at + 1);
  }
  return choices;
}

const char* kindName(nodes::PluginKind kind) {
  return kind == nodes::PluginKind::kInstrument ? "instrument" : "effect";
}

std::string describePlugin(const nodes::PluginNode& node) {
  const auto& reference = node.reference();
  const bool instrument = node.kind() == nodes::PluginKind::kInstrument;
  std::string text = reference.name;
  if (!reference.vendor.empty()) text += " by " + reference.vendor;
  if (!reference.version.empty()) text += ", version " + reference.version;
  text += " (" + reference.format + " " + kindName(node.kind()) + ")";
  if (!node.loaded())
    text += std::string(", missing: it ") +
            (instrument ? "plays silence" : "passes its input through") +
            ", and Save keeps it as it was";
  text += ".";
  for (const auto& warning : node.warnings()) text += "\r\n" + warning;
  text += "\r\nInputs: ";
  const auto inputs = node.inputs();
  for (std::size_t i = 0; i < inputs.size(); ++i)
    text += (i == 0 ? "" : ", ") + inputs[i].name;
  text += ".\r\nOutput: " + node.outputs().front().name + ".";
  return text;
}

void answerRestarts(Graph& graph, GraphExecution& execution) {
  std::vector<nodes::PluginNode*> wanting;
  for (const auto id : graph.nodeIds())
    if (auto* node = dynamic_cast<nodes::PluginNode*>(&graph.node(id));
        node && node->restartWanted())
      wanting.push_back(node);
  if (wanting.empty()) return;
  const auto setUpAgain = [&] {
    for (auto* node : wanting) node->restart();
  };
  if (!execution.active()) setUpAgain();
  else execution.recompile(setUpAgain); // false for a run that is ending
}

void UnheardValues::edited(NodeId node, nodes::PluginParamId param,
                           GraphExecution::State state) {
  if (state != GraphExecution::State::Running) edits_.emplace_back(node, param);
}

void UnheardValues::keep(Graph& graph, const GraphExecution& execution) {
  if (edits_.empty() || execution.active()) return;
  const auto ids = graph.nodeIds();
  for (const auto& [id, param] : edits_) {
    if (std::find(ids.begin(), ids.end(), id) == ids.end()) continue;
    auto* node = dynamic_cast<nodes::PluginNode*>(&graph.node(id));
    if (!node || !node->loaded()) continue;
    if (const auto value = node->paramValue(param)) node->setParam(param, *value);
  }
  edits_.clear();
}

} // namespace modular::editor
