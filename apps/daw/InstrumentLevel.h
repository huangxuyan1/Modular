#pragma once

#include "modular/nodes/SoundFont.h"

// The level a soundfont instrument plays its preset at: the DAW's policy, not
// the soundfont node's, whose spec leaves level to a gain node. A General MIDI
// bank keeps headroom for 16 channels in one synth, so its presets play far
// below a DAW's level; a DAW track is one instrument with its own fader. The
// instrument's level stage (Project.h) makes up the difference, set from the
// preset whenever the sound is chosen. The level is read from the preset's
// zones, as the soundfont node's note-on takes them, so a change to how the
// node sums a voice's gain is a change here too.
namespace modular::daw {

// Where a preset's loudest note at velocity 127 should peak, in dBFS.
inline constexpr double kInstrumentPeak = -6.0;
// The most a level raises a preset, in decibels, so a preset of near-silent
// samples is not raised into noise.
inline constexpr double kMostLevel = 40.0;

// The level, in decibels to a tenth, that brings the preset's loudest note at
// velocity 127 to peak near kInstrumentPeak, at most kMostLevel; 0 for a
// preset that sounds nothing. Throws for a preset the file lacks.
//
// It reads the preset's zones and renders nothing. A key's peak on each side
// is the sum over the zones it plays at velocity 127 of the zone's sample peak,
// over the points the zone plays, times the zone's gain at a note-on as the
// soundfont node takes it: its initialAttenuation plus the default
// modulators' (CC7 held at 100, CC11 at 127, the velocity 127 or the zone's
// own), clamped as the node clamps them, the gain at DC its resonance costs,
// and its pan's equal-power share of that side. The loudest side of the
// loudest key decides. A sum of peaks overstates zones that do not peak
// together, so such a preset plays a little lower; the file's own modulators,
// the envelopes, the filter's cutoff and the LFOs are not read.
//
// It uses the maths library, whose last place differs between builds (see
// nodes/src/SoundFontMaths.h). Rounded to a tenth, the level differs between
// builds only if it falls within that last place of a twentieth of a decibel.
double soundFontLevel(const nodes::SoundFont& font,
                      nodes::SoundFont::PresetNumber preset);

// The gain a level stage holds for the preset: soundFontLevel's, as gainOf
// (Mixer.h) turns decibels into the gain a value source holds.
float soundFontGain(const nodes::SoundFont& font, nodes::SoundFont::PresetNumber preset);

} // namespace modular::daw
