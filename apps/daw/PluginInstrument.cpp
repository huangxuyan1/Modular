#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <typeinfo>
#include <utility>

#include "PluginInstrument.h"
#include "Project.h"

#if MODULAR_DAW_PLUGINS
#include "modular/Supernode.h"
#include "modular/nodes/Vst3InstrumentNode.h"
#endif

// Plugin instruments: the one part of apps/daw that names the VST3 node, so a build
// without MODULAR_VST3 compiles the same commands and answers that it hosts none.
// Provisional throughout (docs/daw.md#plugin-tracks).
namespace modular::daw {

#if MODULAR_DAW_PLUGINS

bool pluginHosting() { return true; }

InstrumentTemplate pluginInstrument(std::filesystem::path file) {
  return [file = std::move(file)](Graph& track) {
    // The wrapper's contents are built and the plugin loaded first, so a file that
    // fails leaves the track's graph as it was.
    Graph inner;
    const auto midi = inner.addNode<BoundaryNode>(
        BoundaryDirection::Input, PortType::event(nodes::subtype::Midi), "midi");
    const auto plugin = inner.addNode<nodes::Vst3InstrumentNode>();
    const auto audio = inner.addNode<BoundaryNode>(BoundaryDirection::Output,
                                                   PortType::audio(2), "audio");
    auto& node = static_cast<nodes::Vst3InstrumentNode&>(inner.node(plugin));
    node.load(file);
    const auto midiPort = static_cast<BoundaryNode&>(inner.node(midi)).port();
    const auto audioPort = static_cast<BoundaryNode&>(inner.node(audio)).port();
    inner.connect(midi, midiPort, plugin, node.midiIn());
    inner.connect(plugin, node.out(), audio, audioPort);

    const auto wrapper = track.addNode<Supernode>();
    static_cast<Supernode&>(track.node(wrapper)).inner() = std::move(inner);
    const auto path = file.generic_u8string();
    return InstrumentPorts{wrapper, midiPort, audioPort,
                           {{kPluginKey, std::string(path.begin(), path.end())}}};
  };
}

std::string pluginClassOf(const Workspace& project, NodeId track) {
  const auto instrument = instrumentOf(project, track);
  const auto* trackNode = dynamic_cast<const Supernode*>(&project.graph().node(track));
  if (!instrument || !trackNode) return {};
  const auto& inner =
      static_cast<const Supernode&>(trackNode->inner().node(*instrument)).inner();
  for (const auto id : inner.nodeIds())
    if (const auto* node =
            dynamic_cast<const nodes::Vst3InstrumentNode*>(&inner.node(id)))
      return node->className();
  return {};
}

std::vector<NodeCodec> pluginSnapshotCodecs() {
  // Only to tell projects apart (projectSnapshot): the plugin file is in the
  // supernode's kPluginKey annotation, so the node itself adds its class name.
  return {{"daw.snapshot.plugin",
           [](const Node& n) { return typeid(n) == typeid(nodes::Vst3InstrumentNode); },
           [](const Node& n) {
             std::ostringstream settings;
             settings << std::quoted(
                 static_cast<const nodes::Vst3InstrumentNode&>(n).className());
             return NodeContent{settings.str(), {}};
           },
           [](Graph&, NodeId, const NodePorts&, const NodeContent&) -> NodeId {
             throw std::logic_error("daw: a snapshot is never opened");
           }}};
}

#else

bool pluginHosting() { return false; }

InstrumentTemplate pluginInstrument(std::filesystem::path) {
  throw std::invalid_argument("track: this build has no plugin hosting");
}

std::string pluginClassOf(const Workspace&, NodeId) { return {}; }

std::vector<NodeCodec> pluginSnapshotCodecs() { return {}; }

#endif

} // namespace modular::daw
