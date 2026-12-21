#include "Audition.h"

#include <stdexcept>

#include "Project.h"
#include "modular/nodes/Payloads.h"

namespace modular::daw {

void auditionKey(Workspace& project, NodeId track, std::uint8_t key,
                 std::uint8_t velocity) {
  auto* notes = liveNotesOf(project, track);
  if (!notes)
    throw std::invalid_argument("audition: " + nameOf(project, {}, track) +
                                ": the track has no live notes");
  // A key still held ends where the new one begins, and is not held twice.
  notes->flush();
  notes->send(nodes::MidiMsg{0x90, key, velocity});
  notes->send(nodes::MidiMsg{0x80, key, 0}, kAuditionFrames);
}

} // namespace modular::daw
