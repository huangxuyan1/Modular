#include "ProjectFile.h"

#include <initializer_list>
#include <iomanip>
#include <locale>
#include <span>
#include <sstream>
#include <stdexcept>
#include <typeinfo>
#include <vector>

#include "Project.h"
#include "modular/GraphPersistence.h"
#include "modular/nodes/PrimitivePersistence.h"
#include "modular/nodes/SoundFontNode.h"

namespace modular::daw {
namespace {

// Every kind a DAW project holds, with soundfonts linked through `soundFonts`.
std::vector<NodeCodec> codecsWith(std::span<const NodeCodec> soundFonts) {
  std::vector<NodeCodec> codecs;
  for (const auto kinds : std::initializer_list<std::span<const NodeCodec>>{
           nodes::primitiveCodecs(), nodes::eventMergeCodecs(), nodes::timelineCodecs(),
           nodes::mainOutputCodecs(), nodes::mixerCodecs(), soundFonts})
    codecs.insert(codecs.end(), kinds.begin(), kinds.end());
  // The value nodes a control's chain is built from (Controls.h).
  const auto values = nodes::valueCodecs();
  codecs.insert(codecs.end(), values.begin(), values.end());
  // A control's lane (Lanes.h).
  const auto lines = nodes::lineCodecs();
  codecs.insert(codecs.end(), lines.begin(), lines.end());
  // The modulators that feed a control's chain (Modulators.h).
  const auto modulators = nodes::modulatorCodecs();
  codecs.insert(codecs.end(), modulators.begin(), modulators.end());
  // The controller node a controller modulation follows (Modulators.h).
  const auto controllers = nodes::controllerCodecs();
  codecs.insert(codecs.end(), controllers.begin(), controllers.end());
  // A track's live-notes source (Project.h).
  const auto live = nodes::liveEventCodecs();
  codecs.insert(codecs.end(), live.begin(), live.end());
  return codecs;
}

std::vector<NodeCodec> projectCodecs(const std::filesystem::path& file) {
  return codecsWith(nodes::soundFontLinkCodecs(nodes::linkedFilesBeside(file)));
}

// The snapshot's soundfont kind: the link codec's settings with the whole
// path in place of the relative one, so it needs no project file. It only has
// to tell projects apart, so it need not follow the link codec's text. A node
// loaded whole, which the DAW never makes, is described as the whole-file
// kind saves it: soundFontCodecs()'s versions differ in the node's ports
// alone and save a node's content alike. Snapshots are never opened.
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
  saveGraphFile(project, file, projectCodecs(file));
}

Workspace openProject(const std::filesystem::path& file) {
  auto project = openGraphFile(file, projectCodecs(file));
  // A project saved before tracks had live notes gains them, as a new track
  // has them, so the keys sound through every track. The journal is empty, so
  // nothing is lost by making the edits outside a batch.
  ensureLiveNotes(project);
  return project;
}

std::string projectSnapshot(const Workspace& project) {
  const NodeCodec soundFont[]{snapshotSoundFontCodec()};
  std::ostringstream out;
  saveGraph(project, out, codecsWith(soundFont));
  return out.str();
}

} // namespace modular::daw
