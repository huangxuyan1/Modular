#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include "ViewData.h"
#include "modular/Constraints.h"
#include "modular/Workspace.h"

// The DAW's four rules, as constraints the workspace runs over the whole
// project (ADR-0005). They only report: nothing is refused and nothing is
// repaired. A project that breaks them opens, shows and plays what its graph
// plays; only bounce and play need exactly one transport and one main output.
//
// 1. Track shape: a supernode declaring the Track role has exactly one
//    transport event input and exactly one audio output.
// 2. Instrument shape: a supernode declaring the Instrument role has exactly
//    one MIDI event input and exactly one audio output.
// 3. The top level holds exactly one transport and exactly one main output.
//    A transport is a bare timer, as projects saved before the transport
//    supernode have, or a supernode declaring the transport role that holds
//    exactly one timer and one loop node, the timer feeding the loop node and
//    the loop node its one transport output (Transport.h).
// 4. Every clip sits directly inside a track, is driven by the timer and
//    leads to the main output.
//
// Rules 1 and 2 check no other port, so a later input such as automation
// breaks no role. A role on a primitive node, or an unknown role value, is no
// violation: the views show such a node as a generic line.
namespace modular::daw {

// The four rules, in the order above.
std::span<const Constraint> rules();

// Every violation of the four rules in the project.
std::vector<Violation> violations(const Workspace& project);

// Every violation of the four rules, then every node warning, each naming
// the track concerned by its name where there is one (ViewData.h). The views
// print them as lines:
//
//   violation: Bass: track: not driven by the timer
//   warning: Lead: soundfont: cannot find sounds/lead.sf2
//
// A linked file in a warning is named relative to `projectFile`'s folder
// where the project has a file.
std::vector<ProblemView> problemsOf(const Workspace& project,
                                    const std::filesystem::path& projectFile = {});

} // namespace modular::daw
