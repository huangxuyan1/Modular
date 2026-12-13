#pragma once

#include <string>
#include <vector>

#include "Bars.h"
#include "ViewData.h"
#include "modular/Workspace.h"

// The commands on a clip's controllers (Controllers.h), kept apart from the
// session's other commands: `controllers` lists them, and `controller add`,
// `move` and `remove` edit them. The session finds the track and the clip, as
// for the note commands, and runs each edit inside the batch it opened for the
// command, so each is one step of undo, or none when it changes nothing.
namespace modular::daw {

inline constexpr char kControllersUsage[] = "controllers <track> <clip> [controller]";
inline constexpr char kControllerAddUsage[] =
    "controller add <track> <clip> <controller> <position> <value> "
    "[<position> <value>]...";
inline constexpr char kControllerMoveUsage[] =
    "controller move <track> <clip> <controller> <messages> <position> [value]";
inline constexpr char kControllerRemoveUsage[] =
    "controller remove <track> <clip> <controller> <messages>";
inline constexpr char kControllerUsage[] = "controller add|move|remove ...";

// What `controllers` prints of the clip's view data: each controller with
// messages, in the controllers' order, then its messages by number, or the
// one controller named:
//
//   cc64: 2 messages
//      1. bar 5:1, value 127, channel 1
//      2. bar 5:3, value 0, channel 1, not heard
//   pitch-bend: 1 message
//      1. bar 5:2, value -1000, channel 2
//
// A message's place is its bar and beat on the timeline, through `bars`. One
// outside the
// clip's window, before its start or past its end, is not heard, but for the
// last of each controller and channel before the start: that value is in
// force at the clip's start, "heard at the clip's start". "no
// controller messages" when the clip has none, and "cc7: no messages" for a
// named controller without any. Throws for a word that names no controller.
std::string controllersView(const ClipView& clip, const Bars& bars,
                            const std::string& controller = {});

// Checks a `controller` command's words, the first being "controller": its
// second word and how many words follow. Throws its usage otherwise, before the
// session looks for the track and the clip.
void checkControllerWords(const std::vector<std::string>& words);

// The clip a controller command names, as the session found it.
struct ClipTarget {
  NodeId track = kNoNode;
  NodeId clip = kNoNode;
  ClipView view;    // the clip's view data before the command
  std::string name; // "riff on Bass"
};

// Runs `controller add`, `move` or `remove` with its words, which
// checkControllerWords has passed, on the clip, and returns its reply.
// Positions are typed as `note add` types them: a bar and beat on the
// timeline, through the time signatures, from where the clip's content
// begins. Messages are named by their numbers in `controllers`: "3", "1,4",
// "2-5" or a mix.
std::string runController(Workspace& project, const ClipTarget& target,
                          const std::vector<std::string>& words);

} // namespace modular::daw
