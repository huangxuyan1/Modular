#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "Faders.h"
#include "Layout.h"
#include "ModulatorEdits.h"
#include "ViewData.h"

// A track's chain as plain C++, with no toolkit type: what its sound passes
// through, in order, as the Device tab draws it left to right, read from the
// track's view data alone; where each link and each control on it lies; how a
// control's slider there spans its value; and the range its modulators move it
// through. The tab's sliders drag and take a typed number as a modulator's do
// (SliderDrag, NumberField), and each sends a `set` line; a strip's controls are
// the mixer's own. The chain is where the user is looking: the graph already
// holds its nodes in that order, and nothing of the chain is saved.
namespace daw_gui {

// A control on an instrument's link: its index among the track's controls, the
// label it is shown with, and the index among its modulators of the controller
// modulation it was built with (builtInModulator()), whose depth is shown beside
// it, if it has one.
struct ChainControl {
  std::size_t control = 0;
  std::string label;
  std::optional<std::size_t> builtIn;
};

// A link of the chain.
struct ChainLink {
  enum class Kind { Instrument, Strip };
  Kind kind = Kind::Instrument;
  // What it is, "Soundfont", "Instrument", "No instrument" or "Mixer strip", and,
  // fainter after it, which: "tone.sf2, preset 0:0".
  std::string title;
  std::string detail;
  // An instrument's controls, in the order of the track's. A strip has none here:
  // its volume, pan, mute and solo are drawn as the mixer draws them.
  std::vector<ChainControl> controls;
  // Whether it is a soundfont, whose sound its Sound... button chooses.
  bool soundfont = false;
  // Why a soundfont shows no control: it was set before instruments had them.
  std::string note;
};

// The track's chain, in the order its sound goes: its instrument, then its mixer
// strip. The instrument's link is named from the view data's description of it:
// a soundfont, "soundfont tone.sf2, preset 0:0", is "Soundfont" with the rest as
// its detail; "instrument", one the DAW does not recognize, is "Instrument"; "no
// instrument" is "No instrument". It holds every control named `instrument.<x>`
// that is no modulator's own, in the track's order. A soundfont with none was set
// before instruments had controls, and its note says so. Plugin instruments and
// effects will join between the two when plugin hosting comes.
std::vector<ChainLink> chainOf(const modular::daw::TrackView& track);

// A control's label on its link: its name after the first dot, its hyphens as
// spaces: "mod wheel" for `instrument.mod-wheel`.
std::string chainLabel(const std::string& control);

// What a built-in modulation's depth is labelled: the controller it follows, as
// commands name it, and "depth": "cc7 depth", "pitch-bend depth".
std::string builtInLabel(const modular::daw::ModulatorView& modulator);

// How a control's slider on a link spans its value: straight across the span its
// lane takes (laneScale()), in that lane's steps but in whole numbers at the
// finest for a span a hundred or more wide, as a soundfont's 0 to 127 is.
SliderScale chainScale(const modular::daw::ControlView& control);

// The range a control on a link is moved through by the modulators a hand added
// (modulationRange()), leaving out the one it was built with: that follows the
// clips' MIDI over the control's whole range, so a band for it would cover every
// control of every soundfont. None when no other modulator is left.
std::optional<ValueRange> addedRange(const modular::daw::TrackView& track,
                                     const modular::daw::ControlView& control,
                                     std::optional<double> playhead);

// The gesture key's kind of the tab's slider drags: "chain-7-3".
inline constexpr char kChainDragKind[] = "chain";

// Where a control's row on an instrument's link lies: its value's slider, or a
// flag's button, and the slider of its built-in modulation's depth beside it.
struct ChainRow {
  Area value;
  Area depth;
};

// Where a link lies: its box, its title row (left of its button), a soundfont's
// Sound... button at the title row's right end, its note under the title, an
// instrument's rows, and a strip's controls (the mixer's: mute and solo, then
// volume, then pan, each a row).
struct LinkAreas {
  Area box;
  Area title;
  Area button;
  Area note;
  std::vector<ChainRow> rows;
  MixerControls strip;
};

// Where the tab draws a chain: the track's name across the top, as wide as the
// links, then the links
// side by side from the left, each as tall as the space left, with an arrow
// between each two the way the sound goes. Each link's rows run down a column as
// far as they fit, and on into the next column, so a short pane makes a link
// wider rather than taller. `width` and `height` are how far it all reaches.
struct ChainAreas {
  Area name;
  std::vector<LinkAreas> links;
  std::vector<Area> arrows;
  float width = 0;
  float height = 0;
};
ChainAreas placeChain(const std::vector<ChainLink>& chain, float x, float y,
                      float height, float line);

} // namespace daw_gui
