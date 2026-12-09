#include "Audition.h"

#include <filesystem>
#include <stdexcept>

#include "Notes.h"
#include "Project.h"

namespace modular::daw {

Rendering renderKey(const nodes::SoundFontNode& font, float level, std::uint8_t key,
                    std::uint8_t velocity) {
  if (!font.ready()) throw std::invalid_argument("audition: its soundfont is not loaded");
  // A private project at a new project's tempo, never seen by the session.
  auto song = newProject();
  const auto file = font.linked() ? font.linkedFile() : std::filesystem::path("key.sf2");
  const auto track =
      makeTrack(song, "key",
                soundFontInstrument(file, font.soundFont(), font.bank(), font.program(),
                                    level));
  const auto clip = addClip(song, track, 0.0, kAuditionBeats, {}, 0.0, "key");
  addNote(song, track, clip, Note{0.0, kAuditionBeats, key, velocity, 1});
  return renderSong(song);
}

} // namespace modular::daw
