#include "ProjectFile.h"

#include <initializer_list>
#include <iomanip>
#include <locale>
#include <span>
#include <sstream>
#include <stdexcept>
#include <typeinfo>
#include <utility>
#include <vector>

#include "PluginInstrument.h"
#include "Project.h"
#include "modular/GraphPersistence.h"
#include "modular/NodeWarnings.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/SoundFontNode.h"

namespace modular::daw {
namespace {

// Every kind a DAW project holds, with soundfonts linked through `soundFonts`.
std::vector<NodeCodec> codecsWith(std::span<const NodeCodec> soundFonts) {
  std::vector<NodeCodec> codecs;
  for (const auto kinds : std::initializer_list<std::span<const NodeCodec>>{
           nodes::primitiveCodecs(), nodes::eventMergeCodecs(), nodes::timelineCodecs(),
           nodes::mainOutputCodecs(), soundFonts})
    codecs.insert(codecs.end(), kinds.begin(), kinds.end());
  return codecs;
}

std::vector<NodeCodec> projectCodecs(const std::filesystem::path& file) {
  return codecsWith(nodes::soundFontLinkCodecs(nodes::linkedFilesBeside(file)));
}

// The snapshot's soundfont kind: the link codec's settings with the whole
// path in place of the relative one, so it needs no project file. It only has
// to tell projects apart, so it need not follow the link codec's text. A node
// loaded whole, which the DAW never makes, is described as the whole-file
// kind, the one codec soundFontCodecs() holds, saves it. Snapshots are never
// opened.
NodeCodec snapshotSoundFontCodec() {
  return {"daw.snapshot.soundfont",
          [](const Node& n) { return typeid(n) == typeid(nodes::SoundFontNode); },
          [](const Node& n) {
            const auto& node = static_cast<const nodes::SoundFontNode&>(n);
            if (!node.linked()) return nodes::soundFontCodecs()[0].save(n);
            std::ostringstream settings;
            settings.imbue(std::locale::classic());
            const auto path = node.linkedFile().generic_u8string();
            settings << "linked " << std::quoted(std::string(path.begin(), path.end()))
                     << ' ' << node.bank() << ' ' << node.program() << ' '
                     << node.voiceLimit();
            return NodeContent{settings.str(), {}};
          },
          [](Graph&, NodeId, const NodePorts&, const NodeContent&) -> NodeId {
            throw std::logic_error("daw: a snapshot is never opened");
          }};
}

} // namespace

void saveProject(const Workspace& project, const std::filesystem::path& file) {
  // Provisional: how a saved project names a plugin is the user's decision D1
  // (docs/daw.md#plugin-tracks), so a project holding one is not saved at all.
  std::string plugins;
  for (const auto track : tracks(project))
    if (pluginFileOf(project, track))
      plugins += (plugins.empty() ? "" : ", ") + nameOf(project, {}, track);
  if (!plugins.empty())
    throw std::invalid_argument("save: plugin tracks cannot be saved yet: " + plugins);
  saveGraphFile(project, file, projectCodecs(file));
}

Workspace openProject(const std::filesystem::path& file) {
  return openGraphFile(file, projectCodecs(file));
}

std::string projectSnapshot(const Workspace& project) {
  std::vector<NodeCodec> snapshotKinds{snapshotSoundFontCodec()};
  for (auto& plugin : pluginSnapshotCodecs()) snapshotKinds.push_back(std::move(plugin));
  std::ostringstream out;
  saveGraph(project, out, codecsWith(snapshotKinds));
  return out.str();
}

std::string warningLines(const Workspace& project) {
  std::string text;
  for (const auto& warning : nodeWarnings(project.graph())) {
    // The top-level node holding the one that warns: its track, if it is one.
    const auto top = warning.path.empty() ? warning.node : warning.path.front();
    const auto name = project.annotation(top, kRoleKey) == kTrackRole
                          ? nameOf(project, {}, top)
                          : std::string();
    text += "warning: " + (name.empty() ? "" : name + ": ") + warning.text + '\n';
  }
  return text;
}

} // namespace modular::daw
