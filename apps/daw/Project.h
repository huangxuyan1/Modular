#pragma once

#include <charconv>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "Bars.h"
#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/SoundFont.h"
#include "modular/nodes/LiveEventNode.h"
#include "modular/nodes/MidiFile.h"
#include "modular/nodes/SoundFontNode.h"
#include "modular/nodes/TimelineNodes.h"

// The DAW's project policy: what a project, a track, an instrument and a clip
// are in graph terms, the templates that build them, and the queries the views
// and commands ask. A project is nothing but its authored graph and the
// annotations on it (ADR-0005); nothing here keeps a list beside the graph.
//
//   top level:   transport -+-> Bass -+-> mix --> main output
//                           +-> Keys -+
//   inside the transport: timer --> loop node --> transport out (Transport.h)
//   inside a track:      transport in -+-> clip -+-> merge --> instrument --> strip
//                                    live notes -+                 --> audio out
//                        (and the instrument's controls, InstrumentControls.h)
//   inside an instrument: MIDI in --> soundfont node --> level gain --> audio out
//                     sustain ... pressure --^               ^
//                                                      level source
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

// A new project: a transport supernode (Transport.h) whose timer runs at 120
// beats per minute, a stereo mix node with one free input, and the main
// output, wired mix to output.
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
};
using InstrumentTemplate = std::function<InstrumentPorts(Graph& track)>;

// A soundfont instrument: a supernode around one soundfont node linked to
// `file` (ADR-0007), playing the preset at `bank` and `program`, and its
// level stage after it at the preset's gain (soundFontGain, InstrumentLevel.h).
// The node has control inputs, each shown on the instrument's face and fed in
// the track by a value source at its resting value (InstrumentControls.h).
// `bytes` are the file's, and must outlive the template. A file that does not
// parse or lacks the preset throws.
InstrumentTemplate soundFontInstrument(std::filesystem::path file,
                                       std::span<const std::uint8_t> bytes,
                                       std::uint16_t bank, std::uint16_t program);

// Adds a track named `name` holding the instrument the template builds and a
// mixer strip after it (Mixer.h), after every numbered track in the order.
// Wires the transport into it, it into a free input of the mix node feeding
// the main output, adding an input when none is free, and its solo flag
// through the solo node. An instrument with control inputs has each carry its
// clips' controller (wireDefaultControllers, InstrumentControls.h). Throws,
// changing nothing, without exactly one transport (transportOf), without such
// a mix node, or when the template throws.
//
// This and importClip change the project through the workspace's edit calls,
// so inside a batch each is one step of undo, which gives back the same
// nodes; a throw part-way leaves its changes for the batch's rollback.
NodeId makeTrack(Workspace& project, const std::string& name,
                 const InstrumentTemplate& instrument);

// makeTrack in its two parts, for a caller that must keep the second short:
// while the song plays, only insertTrack falls between two blocks (ADR-0011).
// buildTrack checks the project, runs the template and builds the track's
// contents apart from the project, changing nothing. insertTrack puts the
// result in, on a project unchanged since it was built.
struct BuiltTrack {
  std::string name;
  Graph inner;                  // the track's contents
  NodeId instrument = kNoNode;  // in `inner`
  PortId transportIn = kNoPort; // the ports the track will show
  PortId audioOut = kNoPort;
  NodeId transport = kNoNode; // in the project: the transport and its output
  PortId transportOut = kNoPort;
  NodeId mix = kNoNode;
  long long order = 0;
};
BuiltTrack buildTrack(const Workspace& project, const std::string& name,
                      const InstrumentTemplate& instrument);
NodeId insertTrack(Workspace& project, BuiltTrack built);

// Adds a clip of the file's notes at `start` beats inside the track, wired
// from the track's transport input to a new input of its merge node, and
// names it. Throws, changing nothing, on a track without exactly one
// transport input and one MIDI merge node, or for a start the clip refuses.
NodeId importClip(Workspace& project, NodeId track, double start,
                  const nodes::MidiFile& file, const std::string& name);

// Adds a clip of the entries, in content beats, playing the window from
// `offset` into them, `length` long, at `start`: wired, named and refused as
// importClip's clip is, and refused for a window the clip refuses.
NodeId addClip(Workspace& project, NodeId track, double start, double length,
               std::vector<nodes::ClipNode::Entry> entries, double offset,
               const std::string& name);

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

// The track's live-notes source: a live event node of the MIDI subtype that
// feeds the track's one MIDI merge directly, beside its clips, so what the
// session sends it between blocks reaches the track's own instrument
// (Audition.h). Every track makeTrack builds has one. It saves nothing it was
// sent. Null for a track without one.
nodes::LiveEventNode* liveNotesOf(Workspace& project, NodeId track);

// Gives every track without a live-notes source one, on a new input of its
// MIDI merge, through the workspace's edit calls, so inside a batch it is one
// step of undo: what the first audition in a project saved before tracks had
// them does. A track without exactly one MIDI merge is left without. Returns
// whether it changed anything.
bool ensureLiveNotes(Workspace& project);

// Where the soundfont node inside the track's instrument is: the path of the
// instrument's graph and the node's id there. The first such node, if any.
struct SoundFontPlace {
  GraphPath path;
  NodeId node = kNoNode;
};
std::optional<SoundFontPlace> soundFontPlaceOf(const Workspace& project, NodeId track);

// The soundfont node inside the track's instrument, if it has one: the node
// soundFontPlaceOf finds.
const nodes::SoundFontNode* soundFontOf(const Workspace& project, NodeId track);
nodes::SoundFontNode* soundFontOf(Workspace& project, NodeId track);

// Where the level stage inside the track's instrument is: the value source
// holding its gain, on the gain input of the gain node that the instrument's
// soundfont node feeds and that feeds its audio output. Known by that chain of
// wires alone, read upstream from the audio output, as a mixer strip is. An
// instrument made before level stages has none: its soundfont node feeds its
// audio output directly.
struct LevelPlace {
  GraphPath path; // the instrument's graph
  NodeId source = kNoNode;
};
std::optional<LevelPlace> levelPlaceOf(const Workspace& project, NodeId track);

// The gain the track's instrument plays its soundfont node at: its level
// stage's, or 1 without one.
float instrumentGainOf(const Workspace& project, NodeId track);

// Gives the track's instrument a level stage at `gain`, through the
// workspace's edit calls, where its soundfont node feeds its audio output
// directly, as in an instrument made before level stages. Returns false,
// changing nothing, for an instrument of any other shape.
bool addLevelStage(Workspace& project, NodeId track, float gain);

// The top level's one main output, or nothing when there is none or more than
// one. The transport is found by transportOf (Transport.h).
std::optional<NodeId> mainOutputOf(const Workspace& project);

// --- musical time --------------------------------------------------------------

// Bars and positions, typed and printed through the time signatures, are in
// Bars.h, which this header includes.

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

// A decimal number with nothing else in the text, within a double's range:
// digits first, or a minus and digits, so no "nan", "inf" or "+1". An exponent
// is read, "-1e1". A control's value, a pan and a curve's tension are typed so.
inline std::optional<double> decimalNumber(const std::string& text) {
  const auto first = text.size() > 1 && text[0] == '-' ? 1u : 0u;
  if (text.size() <= first || text[first] < '0' || text[first] > '9')
    return std::nullopt;
  double value = 0;
  const auto end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

// A plain decimal number with nothing else in the text: digits first, then
// perhaps a point and more digits, so no minus, no exponent, no "nan" or
// "inf", and none too large for a double. A time in milliseconds, a phase in
// degrees.
inline std::optional<double> plainDecimal(std::string_view text) {
  if (text.empty() || text[0] < '0' || text[0] > '9') return std::nullopt;
  double value = 0;
  const auto end = text.data() + text.size();
  const auto read = std::from_chars(text.data(), end, value, std::chars_format::fixed);
  if (read.ec != std::errc{} || read.ptr != end) return std::nullopt;
  return value;
}

} // namespace modular::daw
