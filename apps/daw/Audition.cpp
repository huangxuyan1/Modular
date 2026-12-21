#include "Audition.h"

#include "modular/nodes/Payloads.h"

namespace modular::daw {

void auditionKey(nodes::LiveEventNode& notes, std::uint8_t key, std::uint8_t velocity) {
  // A key still held ends where the new one begins, and is not held twice.
  notes.flush();
  notes.send(nodes::MidiMsg{0x90, key, velocity});
  notes.send(nodes::MidiMsg{0x80, key, 0}, kAuditionFrames);
}

} // namespace modular::daw
