#include "InstrumentLevel.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <numbers>
#include <utility>

namespace modular::daw {
namespace {

using nodes::SoundFont;

// The velocity a level is found at, and the top of a MIDI data byte.
constexpr int kLoudest = 127;
constexpr int kKeys = 128;
// CC7, channel volume, where General MIDI powers it on and the soundfont node
// holds it.
constexpr int kChannelVolume = 100;

// The centibels the specification's concave curve takes off a source at
// `value` of 127, as a default modulator of 960 cB gives them: what CC7 and the
// velocity cost a note in the soundfont node.
double concave(int value) {
  if (value <= 0) return 960;
  return std::min(960.0, -400 * std::log10(value / static_cast<double>(kLoudest)));
}

// The largest sample point from `start` up to `end`, as a fraction of full
// scale.
double peakOf(const SoundFont& font, std::uint32_t start, std::uint32_t end) {
  int most = 0;
  for (auto i = start; i < end; ++i) most = std::max(most, std::abs(int{font.point(i)}));
  return most / 32768.0;
}

} // namespace

double soundFontLevel(const SoundFont& font, SoundFont::PresetNumber preset) {
  // Each side's peak on every key, a zone adding to the keys it plays.
  std::array<std::array<double, 2>, kKeys> keys{};
  // Zones often share their points; each is read once.
  std::map<std::pair<std::uint32_t, std::uint32_t>, double> peaks;
  for (const auto& zone : font.zones(preset)) {
    if (zone.velocityLow > kLoudest || zone.velocityHigh < kLoudest) continue;
    // The generators as a note-on of the soundfont node sums and clamps them.
    // Within the zone, its own velocity, when set, is the one its modulators read.
    const int velocity = zone.generators[SoundFont::kVelocity] >= 0
                             ? zone.generators[SoundFont::kVelocity] : kLoudest;
    SoundFont::Values g{};
    std::copy(zone.generators.begin(), zone.generators.end(), g.begin());
    g[SoundFont::kInitialAttenuation] += concave(kChannelVolume) + concave(velocity);
    for (std::size_t i = 0; i < g.size(); ++i) g[i] = SoundFont::bounded(i, g[i]);

    const auto points = SoundFont::place(zone.header, g);
    const auto [found, fresh] = peaks.try_emplace({points.start, points.end}, 0.0);
    if (fresh) found->second = peakOf(font, points.start, points.end);
    const double resonanceDb = g[SoundFont::kInitialFilterQ] / 10;
    const double peak = found->second *
                        std::pow(10.0, -g[SoundFont::kInitialAttenuation] / 200) *
                        std::pow(10.0, -resonanceDb / 40);
    const double pan = g[SoundFont::kPan];
    const std::array<double, 2> sides{
        std::sin((500 - pan) / 1000 * std::numbers::pi / 2),
        std::sin((500 + pan) / 1000 * std::numbers::pi / 2)};
    for (int key = zone.keyLow; key <= std::min<int>(zone.keyHigh, kKeys - 1); ++key)
      for (std::size_t side = 0; side < sides.size(); ++side)
        keys[key][side] += peak * sides[side];
  }

  double loudest = 0;
  for (const auto& sides : keys) loudest = std::max({loudest, sides[0], sides[1]});
  if (!(loudest > 0)) return 0.0;
  const double level = std::min(kMostLevel, kInstrumentPeak - 20 * std::log10(loudest));
  // To a tenth, so a maths library's last place never shows; never -0.
  const double rounded = std::round(level * 10) / 10;
  return rounded == 0 ? 0.0 : rounded;
}

} // namespace modular::daw
