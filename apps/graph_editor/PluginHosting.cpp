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

std::string describePlugin(const nodes::PluginNode& node) {
  const auto& reference = node.reference();
  std::string text = reference.name;
  if (!reference.vendor.empty()) text += " by " + reference.vendor;
  if (!reference.version.empty()) text += ", version " + reference.version;
  text += " (" + reference.format +
          (node.kind() == nodes::PluginKind::kInstrument ? " instrument)" : " effect)");
  if (!node.loaded())
    text += node.kind() == nodes::PluginKind::kInstrument
                ? ", missing: it plays silence, and Save keeps it as it was"
                : ", missing: it passes its input through, and Save keeps it as it was";
  text += ".";
  for (const auto& warning : node.warnings()) text += "\r\n" + warning;
  text += "\r\nInputs: ";
  const auto inputs = node.inputs();
  for (std::size_t i = 0; i < inputs.size(); ++i)
    text += (i == 0 ? "" : ", ") + inputs[i].name;
  text += ".\r\nOutput: " + node.outputs().front().name + ".";
  return text;
}

} // namespace modular::editor
