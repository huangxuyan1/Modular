#pragma once

#include "modular/GraphPersistence.h"

namespace modular::nodes {

// Authored primitive settings and owned MIDI content, including the Windows
// output codec on Windows. Other kinds require their own codec; no GUI state
// or prepared/runtime activity is serialized.
std::span<const NodeCodec> primitiveCodecs();

// The soundfont node's codec, modular.soundfont/1: the loaded file's bytes,
// whole, and its preset and voice limit. It stays out of primitiveCodecs(), so
// a client with no presentation for the node, such as the Windows editor,
// refuses a graph holding one at Open with the ordinary unsupported-kind error.
// A client that saves soundfont nodes passes it beside primitiveCodecs().
std::span<const NodeCodec> soundFontCodecs();

// The event-merge node's codec, modular.event-merge/1: its subtype, and its
// inputs through the saved port list. It stays out of primitiveCodecs() for the
// soundfont codec's reason: the Windows editor has no presentation for the node.
std::span<const NodeCodec> eventMergeCodecs();

// The timeline nodes' codecs (TimelineNodes.h). modular.timer/1 saves the
// timer's tempo and not its position, which is where the user is.
// modular.clip/1 saves the clip's start, its length and its messages, each at
// its beat from the clip's start, so a clip imported from a MIDI file needs the
// file no longer. They stay out of primitiveCodecs() for the soundfont codec's
// reason: the Windows editor has no presentation for either node.
std::span<const NodeCodec> timelineCodecs();

} // namespace modular::nodes
