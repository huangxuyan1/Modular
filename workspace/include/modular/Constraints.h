#pragma once

#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

#include "modular/Workspace.h"

namespace modular {

// A node anywhere in a workspace: the supernodes leading to the graph holding
// it, outermost first, and its id in that graph (see GraphPath).
struct NodeRef {
  GraphPath path;
  NodeId node = kNoNode;
  friend bool operator==(const NodeRef&, const NodeRef&) = default;
};

// What a constraint's check reports: which rule is broken, as text in the
// project's message style ("context: what went wrong"), and the nodes it
// concerns, in the order the check gives them.
struct Violation {
  std::string text;
  std::vector<NodeRef> nodes;
};

// A constraint (ADR-0005): a rule an app checks over the whole project. It is
// the app's code, never project data, and it only reports; whether an edit
// that adds a violation is refused is the app's choice. A check reads the
// project and must not change it.
using Constraint = std::function<std::vector<Violation>(const Workspace&)>;

// Runs every check over the project and returns their violations, check by
// check in the order given and each check's in the order it gave them.
// Derived on every call and never saved. A violation naming a node the
// project does not hold is a fault in its check and throws std::logic_error.
inline std::vector<Violation> checkConstraints(const Workspace& project,
                                               std::span<const Constraint> checks) {
  std::vector<Violation> found;
  for (const auto& check : checks) {
    for (auto& violation : check(project)) {
      for (const auto& ref : violation.nodes) {
        try {
          // Names a node, through supernodes only, or throws.
          project.annotations(ref.path, ref.node);
        } catch (const std::invalid_argument&) {
          throw std::logic_error("constraint: a violation names a node the project "
                                 "does not hold: " + violation.text);
        }
      }
      found.push_back(std::move(violation));
    }
  }
  return found;
}

} // namespace modular
