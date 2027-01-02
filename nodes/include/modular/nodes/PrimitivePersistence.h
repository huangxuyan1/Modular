#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "modular/GraphPersistence.h"

namespace modular::nodes {

// Authored primitive settings and owned MIDI content, including the Windows
// output codec on Windows. Other kinds require their own codec; no GUI state
// or prepared/runtime activity is serialized.
std::span<const NodeCodec> primitiveCodecs();

// The soundfont node's whole-file codec: the loaded file's bytes, whole, and
// its preset and voice limit. It has two versions, the first of the span being
// the first: modular.soundfont/1 is a node without control inputs, and
// modular.soundfont/2 one with them, their ids and names in the saved port
// list. A node saves as the version it is, so /1 still opens and a node saved
// before control inputs existed saves the same bytes again. It saves a linked
// node whole too, and refuses one whose file is missing. It stays out of
// primitiveCodecs(), so a client with no presentation for the node, such as
// the Windows editor, refuses a graph holding one at Open with the ordinary
// unsupported-kind error. A client that saves soundfont nodes passes it beside
// primitiveCodecs().
std::span<const NodeCodec> soundFontCodecs();

// How a link codec reaches the linked files a graph names (ADR-0007). A graph
// file names each by a path relative to its own folder, in UTF-8 with forward
// slashes. Nothing here knows what kind of file is linked.
struct LinkedFiles {
  using Bytes = std::vector<std::uint8_t>;
  // The folder of the graph file being saved or opened. Save writes each link
  // relative to it; Open tells each node its file is at this folder plus the
  // saved path. Paths are compared as text, after both are made absolute, and
  // the folder is never read through this field.
  std::filesystem::path folder;
  // The bytes of the file at a relative path, or nothing when it is missing or
  // cannot be read. Open calls it once per link; Save never does.
  std::function<std::optional<Bytes>(const std::string& relativePath)> load;
};

// Linked files read from disk, from the folder holding `graphFile`.
LinkedFiles linkedFilesBeside(const std::filesystem::path& graphFile);

// The soundfont node's link codec: the linked file's relative path, the preset
// and the voice limit, and no soundfont bytes. Its two versions,
// modular.soundfont-link/1 and /2, are the whole-file codec's: without control
// inputs and with them. Built per Save or Open, for that graph file's folder.
// A client passes it instead of soundFontCodecs(), not beside it: both match
// the node. Open hands the node what `files.load` returns, so a missing or
// broken file opens as a silent node with a warning
// (SoundFontNode::restoreLink). Save refuses a file with no relative path from
// the folder, such as one on another drive, and a node loaded whole with no
// link. Throws if `files.load` is empty.
std::vector<NodeCodec> soundFontLinkCodecs(LinkedFiles files);

// The event-merge node's codec, modular.event-merge/1: its subtype, and its
// inputs through the saved port list. It stays out of primitiveCodecs() for the
// soundfont codec's reason: the Windows editor has no presentation for the node.
std::span<const NodeCodec> eventMergeCodecs();

// The live event node's codec (LiveEventNode.h), modular.live-events/1: its
// subtype, and its one output through the saved port list. Nothing it was
// sent is saved. It stays out of primitiveCodecs() for the soundfont codec's
// reason: the Windows editor has no presentation for the node.
std::span<const NodeCodec> liveEventCodecs();

// The timeline nodes' codecs (TimelineNodes.h). modular.timer/1 saves the
// timer's tempo and not its position, which is where the user is;
// modular.timer/2 saves its time signatures too. A timer in 4/4 alone still
// saves version 1, and version 1 opens in 4/4. modular.clip/2 saves the clip's
// window (its start, length and offset) and its messages, each at its beat in
// the content, so a clip imported from a MIDI file needs the file no longer;
// modular.clip/1, saved before the offset, still opens, with none.
// modular.loop/1 saves the loop node's range and whether it is on, and not the
// position it heard. They stay out of primitiveCodecs() for the soundfont
// codec's reason: the Windows editor has no presentation for them.
std::span<const NodeCodec> timelineCodecs();

// The main output's codec, modular.main-output/1: no settings and no content,
// its one stereo input through the saved port list. It stays out of
// primitiveCodecs() for the soundfont codec's reason: the Windows editor has no
// presentation for the node.
std::span<const NodeCodec> mainOutputCodecs();

// The mixer nodes' codecs (MixerNodes.h): modular.pan/1,
// modular.any-set/1, modular.mute-solo-gate/1 and modular.level-meter/1. They
// stay out of primitiveCodecs() for the soundfont codec's reason: the Windows
// editor has no presentation for them. The gain and the value source a mixer
// strip also uses are primitives, saved by primitiveCodecs().
std::span<const NodeCodec> mixerCodecs();

// The line node's codec (LineNode.h), modular.line/1: its floor and its points,
// each with its beat, value, shape and tension, as drawn; never the steps it
// plays. It refuses content whose points or floor the node refuses. It stays
// out of primitiveCodecs() for the soundfont codec's reason: the Windows editor
// has no presentation for it.
std::span<const NodeCodec> lineCodecs();

// The value nodes' codecs (ValueNodes.h): modular.select/1 saves the select's
// switch, modular.sum/1 its inputs through the saved port list, and
// modular.decibels-to-gain/1 and modular.product/1 nothing but their ports.
// They stay out of primitiveCodecs() for the soundfont codec's reason: the
// Windows editor has no presentation for them.
std::span<const NodeCodec> valueCodecs();

// The modulators' codecs (ModulatorNodes.h): modular.lfo/1 saves the LFO's
// wave, and modular.envelope-follower/1 the follower's channel count, attack
// and release. Neither saves what it writes: the phase, the envelope and the
// last value are execution state. They stay out of primitiveCodecs() for the
// soundfont codec's reason: the Windows editor has no presentation for them.
std::span<const NodeCodec> modulatorCodecs();

// The controller node's codec (ControllerNode.h), modular.controller/1: the
// controllers it follows, in its outputs' order, each named as the node names
// it; never what they hold, which is execution state. It refuses a name that
// is no controller's, one named twice, and outputs that are not one per
// controller, named as it is. It stays out of primitiveCodecs() for the
// soundfont codec's reason: the Windows editor has no presentation for it.
std::span<const NodeCodec> controllerCodecs();

} // namespace modular::nodes
