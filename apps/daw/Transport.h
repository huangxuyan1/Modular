#pragma once

#include <optional>
#include <string>
#include <vector>

#include "modular/Supernode.h"
#include "modular/Workspace.h"
#include "modular/nodes/TimelineNodes.h"

// The project's transport (ADR-0006): what feeds every track's transport
// input. A new project's is a supernode declaring the transport role, holding
// the timer and the loop node:
//
//   inside the transport:   timer --> loop node --> transport out
//
// The timer counts straight on; the loop node sends the timeline round its
// range when it is on and passes everything through when it is off, so
// what is heard is its position, not the timer's. A project saved before the
// transport supernode existed has a bare timer at the top level instead, and
// plays as it did; its first loop command that sets something replaces that
// timer with a transport supernode (upgradeTransport).
namespace modular::daw {

// The value of the role key (Project.h) on the transport supernode.
inline constexpr char kTransportRole[] = "transport";

// The loop a new transport holds: bars 1 to 4, beats 0 to 16, switched off.
inline constexpr double kNewLoopStart = 0.0;
inline constexpr double kNewLoopEnd = 16.0;

// Adds a transport supernode to `graph`: a timer at `tempo` set to
// `position`, holding `signatures`, the loop node over the new loop switched
// off, and one transport output, wired timer to loop node to output. Returns
// its id. It declares no role; the caller writes it. Throws, adding nothing,
// for a tempo, a position or signatures the timer refuses.
NodeId addTransport(Graph& graph, double tempo, double position = 0.0,
                    std::vector<nodes::TimeSignature> signatures = {
                        nodes::TimeSignature{}});

// The top-level nodes that count as a transport, in the order they were
// added: every bare timer and every supernode declaring the transport role,
// whatever its shape. The DAW's third rule wants exactly one (Rules.h).
std::vector<NodeId> transports(const Workspace& project);

// What keeps a supernode declaring the transport role from being one, as the
// third rule words it, or nothing: exactly one transport output, exactly one
// timer and one loop node directly inside, the timer wired to the loop node
// and the loop node to the output.
std::vector<std::string> transportProblems(const Supernode& transport);

// Where the project's one transport is.
struct TransportPlace {
  NodeId node = kNoNode; // at the top level: the supernode, or the bare timer
  PortId out = kNoPort;  // its transport output, which feeds the tracks
  GraphPath path;        // the graph holding the timer: {node}, or {} when bare
  NodeId timer = kNoNode;
  NodeId loop = kNoNode; // in the same graph; kNoNode for a bare timer
};

// The transport, when there is exactly one and it has its shape. Asked of
// the graph on every call.
std::optional<TransportPlace> transportOf(const Workspace& project);

const nodes::TimerNode& timerAt(const Workspace& project, const TransportPlace& place);
nodes::TimerNode& timerAt(Workspace& project, const TransportPlace& place);
// The loop node, or nothing for a bare timer.
const nodes::LoopNode* loopAt(const Workspace& project, const TransportPlace& place);
nodes::LoopNode* loopAt(Workspace& project, const TransportPlace& place);

// The timer that Play and bounce run, and the loop node beside it, found by
// node type alone, so that no annotation changes what is heard (ADR-0005):
// the one timer at the top level or directly inside a top-level supernode,
// and the one loop node in that supernode, if it holds exactly one. Nothing
// without exactly one such timer. For a project that keeps the third rule
// these are the nodes transportOf finds.
struct TransportNodes {
  nodes::TimerNode* timer = nullptr;
  nodes::LoopNode* loop = nullptr;
};
std::optional<TransportNodes> transportNodes(Workspace& project);

// The beat that is heard: while playing, the loop node's position where there
// is one; otherwise the timer's.
double heardPosition(const Workspace& project, const TransportPlace& place, bool playing);

// Replaces a bare timer with a transport supernode at the same tempo,
// position and time signatures, holding the new loop, and moves every wire
// the timer fed onto the supernode's output. It goes through the workspace's
// edit calls, so inside a batch it is one step of undo, which gives back the
// same timer. The old timer's annotations leave with it. A transport that is
// already a supernode is returned as it is. Throws, changing nothing, without
// exactly one transport.
TransportPlace upgradeTransport(Workspace& project);

} // namespace modular::daw
