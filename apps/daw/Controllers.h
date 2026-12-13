#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "modular/Workspace.h"
#include "modular/nodes/TimelineNodes.h"

// A clip's controllers. The clip node keeps them as the MIDI messages they are,
// beside its notes (Notes.h); a controller's messages are read from them and
// written back as them, and nothing else is stored. Every message that is no
// controller's, a note's included, stays where it is through every edit here.
//
// Every beat here is a content beat, counted from the start of the clip's
// content, as a note's start is: the message sits on the timeline at the
// clip's start - offset + its beat.
namespace modular::daw {

// A controller, named as the controller node names it: a control change by its
// number, `cc0` to `cc127`, the pitch bend, `pitch-bend`, or the channel
// pressure, `pressure`.
struct Controller {
  enum class Kind { Change, PitchBend, Pressure };
  Kind kind = Kind::Change;
  int number = 0; // a control change's, 0 to 127
  bool operator==(const Controller&) const = default;
};

// The controller a word names, as printed: "cc64", "pitch-bend", "pressure".
// Nothing for any other word, "cc064" included.
std::optional<Controller> controllerNamed(const std::string& word);

// The controller's name: "cc64", "pitch-bend", "pressure".
std::string controllerName(Controller controller);

// The values a message of the controller holds: 0 to 127, and -8192 to 8191
// for the pitch bend, 0 being its centre.
int leastValue(Controller controller);
int mostValue(Controller controller);

// A controller's message: its beat in the content, its value and its channel,
// counted from 1.
struct ControllerMessage {
  double beat = 0.0;
  int value = 0;
  std::uint8_t channel = 1;
};

// The controller's messages in the clip, numbered from 1 in the content's
// order, which is by beat. Messages of every channel count alike.
std::vector<ControllerMessage> readControllerMessages(const nodes::ClipNode& clip,
                                                      Controller controller);

// Every controller the clip has a message of, with its messages as
// readControllerMessages reads them, in the controllers' order: cc0 to cc127,
// pitch-bend, pressure.
std::vector<std::pair<Controller, std::vector<ControllerMessage>>>
readControllers(const nodes::ClipNode& clip);

// --- edits --------------------------------------------------------------------
//
// Each writes the clip's content as one setting change through the
// workspace's edit calls, as a note edit does (writeClipContent, Notes.h), so
// inside a batch it is one step of undo (ADR-0010), and the content and its
// window grow as for a note. `numbers` name the controller's messages by their
// number in readControllerMessages, counted from 1; each must name a message
// and none may repeat. A message written goes after every message on its beat.
// Each throws, changing nothing, for a beat before the content, a value outside
// the controller's or a channel outside 1 to 16.

// Adds the messages, each after those already on its beat, in the order given.
void addControllerMessages(Workspace& project, NodeId track, NodeId clip,
                           Controller controller,
                           std::span<const ControllerMessage> messages);

// Moves the messages together: the first of them, by number, to `beat` and, if
// given, `value`; each other keeps its distance in beats and value from it,
// and its channel. Messages left where they are, with the values they hold,
// change nothing.
void moveControllerMessages(Workspace& project, NodeId track, NodeId clip,
                            Controller controller, std::span<const std::size_t> numbers,
                            double beat, std::optional<int> value);

// Removes the messages.
void removeControllerMessages(Workspace& project, NodeId track, NodeId clip,
                              Controller controller,
                              std::span<const std::size_t> numbers);

} // namespace modular::daw
