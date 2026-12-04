#pragma once

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/MidiFile.h"
#include "modular/nodes/SoundFontNode.h"

// The DAW's project policy: what a project, a track, an instrument and a clip
// are in graph terms, the templates that build them, and the queries the views
// and commands ask. A project is nothing but its authored graph and the
// annotations on it (ADR-0005); nothing here keeps a list beside the graph.
//
//   top level:   timer -+-> Bass -+-> mix --> main output
//                       +-> Keys -+
//   inside a track:      transport in -+-> clip -+-> merge --> instrument --> audio out
//   inside an instrument: MIDI in --> soundfont or plugin node --> audio out
//
// The words "track" and "clip" are spelled in apps/daw and nowhere below it.
namespace modular::daw {

// Annotation keys the DAW writes, and the values of its role key. A role is
// declared on a supernode only.
inline constexpr char kRoleKey[] = "daw.role";
inline constexpr char kNameKey[] = "daw.name";
inline constexpr char kOrderKey[] = "daw.order";
inline constexpr char kTrackRole[] = "track";
inline constexpr char kInstrumentRole[] = "instrument";
// On a plugin instrument's supernode: the plugin file it was loaded from, as a
// whole path (provisional: docs/daw.md#plugin-tracks; nothing saves it yet).
inline constexpr char kPluginKey[] = "daw.plugin";

// A new project: a timer at 120 beats per minute, a stereo mix node with one
// free input, and the main output, wired mix to output.
Workspace newProject();

// An instrument template builds an instrument inside a track's graph and
// returns the supernode and its MIDI input and audio output. It may throw;
// it is called on a graph that is not yet in the project, so a failure leaves
// the project as it was. makeTrack declares the returned supernode the
// Instrument.
struct InstrumentPorts {
  NodeId node = kNoNode;
  PortId midiIn = kNoPort;
  PortId audioOut = kNoPort;
  // Annotations, key and value, for the caller to write on the supernode.
  std::vector<std::pair<std::string, std::string>> annotations;
};
using InstrumentTemplate = std::function<InstrumentPorts(Graph& track)>;

// A soundfont instrument: a supernode around one soundfont node linked to
// `file` (ADR-0007), playing the preset at `bank` and `program`. `bytes` are
// the file's, and must outlive the template. A file that does not parse or
// lacks the preset throws.
InstrumentTemplate soundFontInstrument(std::filesystem::path file,
                                       std::span<const std::uint8_t> bytes,
                                       std::uint16_t bank, std::uint16_t program);

// A plugin instrument: a supernode around one VST3 instrument node loaded
// from `file`, a bundle folder or a single .vst3 file, annotated with the
// file's whole path under kPluginKey. A file that does not load throws with
// the node's "vst3: ..." message. In a build without plugin hosting
// (MODULAR_VST3 off) it throws "track: this build has no plugin hosting".
// Defined in PluginInstrument.cpp.
InstrumentTemplate pluginInstrument(std::filesystem::path file);

// Whether this build hosts plugins: MODULAR_VST3 was on.
bool pluginHosting();

// Adds a track named `name` holding the instrument the template builds, after
// every numbered track in the order. Wires the timer into it and it into a
// free input of the mix node feeding the main output, adding an input when
// none is free. Throws, changing nothing, without exactly one timer, without
// such a mix node, or when the template throws.
NodeId makeTrack(Workspace& project, const std::string& name,
                 const InstrumentTemplate& instrument);

// Writes the Instrument role, and the template's own annotations, on the
// instrument the template built inside the track. Throws on an annotation key
// the workspace refuses.
void declareInstrument(Workspace& project, NodeId track, const InstrumentPorts& ports);

// Adds a clip of the file's notes at `start` beats inside the track, wired
// from the track's transport input to a new input of its merge node, and
// names it. Throws, changing nothing, on a track without exactly one
// transport input and one MIDI merge node.
NodeId importClip(Workspace& project, NodeId track, double start,
                  const nodes::MidiFile& file, const std::string& name);

// --- queries -----------------------------------------------------------------

// Whether the supernode has the Track role's shape, the DAW's first rule
// (Rules.h): exactly one transport event input and exactly one audio output.
// Other ports are not checked. A supernode declaring Track fulfils the role
// only while it has this shape.
bool hasTrackShape(const Supernode& supernode);

// Every top-level supernode that declares the Track role and has its shape,
// sorted by its own order annotation: numbered tracks by number, unnumbered
// ones after them, and equal numbers in the order the nodes were added. Asked
// of the graph on every call.
std::vector<NodeId> tracks(const Workspace& project);

// The name annotation of the node at `path` and `node`, or empty.
std::string nameOf(const Workspace& project, const GraphPath& path, NodeId node);

// The clip nodes directly inside the track, by start and then by the order
// they were added.
std::vector<NodeId> clipsOf(const Workspace& project, NodeId track);

// The supernode inside the track that declares the Instrument role, if any.
std::optional<NodeId> instrumentOf(const Workspace& project, NodeId track);

// The soundfont node inside the track's instrument, if it has one.
const nodes::SoundFontNode* soundFontOf(const Workspace& project, NodeId track);
nodes::SoundFontNode* soundFontOf(Workspace& project, NodeId track);

// The plugin file the track's instrument was loaded from, if it is a plugin
// instrument: its kPluginKey annotation.
std::optional<std::filesystem::path> pluginFileOf(const Workspace& project,
                                                  NodeId track);

// The top level's one node of each kind, or nothing when there is none or
// more than one.
std::optional<NodeId> timerOf(const Workspace& project);
std::optional<NodeId> mainOutputOf(const Workspace& project);

// --- musical time --------------------------------------------------------------

// Four beats to a bar, in views and in what the user types only. Nothing
// saved holds a bar.
inline constexpr double kBeatsPerBar = 4.0;

// "9" or "9:3", counted from 1; the beat may have a fraction and lies in
// [1, 5). Throws on anything else.
double parsePosition(const std::string& text);
// "9:1", or "9:2.5"; the beat to a thousandth.
std::string formatPosition(double beat);
// A number to a thousandth with trailing zeros dropped: "128", "1.5".
std::string formatNumber(double value);
// A number with exactly three decimals: "15.000".
std::string formatThousandths(double value);

// A number made only of digits, with nothing else in the text, that fits T.
template <class T>
std::optional<T> wholeNumber(const std::string& text) {
  if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
    return std::nullopt;
  T value{};
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

} // namespace modular::daw
