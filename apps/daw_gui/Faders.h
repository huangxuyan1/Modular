#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "Arrangement.h"
#include "Layout.h"
#include "ViewData.h"

// The mixer's controls as plain C++, with no toolkit type: the lines a fader,
// a pan control and the mute and solo buttons send, the drag of a fader as one
// gesture, what a meter shows, and where the controls lie in a track's header
// and in the mixer pane's strips. A drag in progress is where the user is
// looking; only its lines reach the project.
namespace daw_gui {

// A volume fader runs from this many decibels, which it sends as silence
// (`-inf`), up to the most the session takes.
inline constexpr double kFaderFloorDecibels = -60.0;
inline constexpr double kFaderTopDecibels = 6.0;

// The two faders of a track.
enum class Fader { Volume, Pan };

// The line setting a fader to a value as a line writes it, naming the track by id:
// "track volume #7 -6.04".
std::string faderLine(modular::NodeId track, Fader fader, const std::string& word);
// The lines the mixer's controls send, naming the track by id. A drag sends a
// volume to a tenth of a decibel, silence at the fader's floor or below, and a pan
// to a hundredth.
std::string volumeLine(modular::NodeId track, double decibels);
std::string panLine(modular::NodeId track, double pan);
std::string muteLine(modular::NodeId track, bool on);
std::string soloLine(modular::NodeId track, bool on);
// A line run as one step of undo with the others of its key (`gesture`).
std::string gestureLine(const std::string& key, const std::string& line);

// The values as a drag sends them: a volume to a tenth of a decibel, minus
// infinity at the fader's floor or below; a pan to a hundredth within -1 to 1.
double volumeValue(double decibels);
double panValue(double pan);

// What the controls show: "-6.0 dB", "-inf dB", or without the unit where a
// fader stands narrow, "-6.0"; "C", "L50", "R25".
std::string volumeText(double decibels);
std::string decibelsText(double decibels);
std::string panText(double pan);

// What a fader standing at a value opens for typing with: the value itself, whatever
// steps the fader is dragged in, in the words the fader reads it in: "-6.04", "-inf"
// for silence; "L50.4", "C", "R25".
std::string openedText(Fader fader, double value);
// The value's word in the fader's line for what was typed into it, with no space
// around it. A pan is taken as a fader reads it, its side and a share of the way
// there, or "C", in letters of either case, and written as the number its command
// takes, "-0.5" for "L50". A volume may end with its unit, "-3 dB" or "-3db", which
// goes; silence is "-inf" in either case. Anything else is the session's to take or
// refuse, as it was typed.
std::string typedWord(Fader fader, const std::string& typed);

// A meter: a track's level while playing, from the view data's transport
// status, or nothing (at rest) for a track not metered or while stopped.
std::optional<double> trackLevel(const modular::daw::ViewData& view,
                                 modular::NodeId track);
// How full a meter of that level is drawn: 0 at rest or at the fader's floor
// and below, 1 at full scale (a level of 1) and above, in decibels between.
float meterFill(std::optional<double> level);
// The level as a meter's readout shows it, in decibels: "-6.0", "-inf" at rest.
std::string levelText(std::optional<double> level);

// Whether the track is heard: not muted, and soloed or nothing is.
bool heard(const modular::daw::ViewData& view, const modular::daw::TrackView& track);

// A drag of one fader, from press to release: one gesture. Each value it moves
// to becomes a line under one merge key of its own, so the session hears it
// while it moves and undoes the whole drag as one step. Lines are taken one at
// a time, when the caller can send one; the value released is always sent
// last, so a drag ends at the value it was let go at. Let go, it still shows
// that value until settle(), once the project has been read after its last
// line, so the fader never shows a value from before it.
class FaderDrag {
public:
  // A press on a fader showing `value`. Refused, and nothing changes, while an
  // earlier drag is busy().
  bool press(modular::NodeId track, Fader fader, double value);
  // The fader moved to `value`; it is rounded as a line sends it.
  void move(double value);
  // The button let go. A drag that sent nothing ends at once; one that did
  // ends at settle() once its last line is taken.
  void release();
  // The line to send now, if the fader moved since the last one was taken.
  std::optional<std::string> take();
  // Every line taken has run and the project has been read after it: a drag
  // let go whose last line is taken ends, and the view data shows its value.
  void settle();

  // Whether a drag is in progress, or let go and not yet ended.
  bool busy() const { return track_ != modular::kNoNode; }
  // Whether it has a value it has not sent yet.
  bool waiting() const { return busy() && value_ != sent_; }
  // Whether this is the fader pressed or dragged.
  bool holds(modular::NodeId track, Fader fader) const;
  // Whether that fader shows value(): while it has sent a value or has one to send.
  // Until then it shows what the project holds, which its steps may pass by.
  bool shows(modular::NodeId track, Fader fader) const {
    return holds(track, fader) && (sentAny_ || waiting());
  }
  // The value it was dragged to, rounded as a line sends it.
  double value() const { return value_; }

private:
  modular::NodeId track_ = modular::kNoNode;
  Fader fader_ = Fader::Volume;
  bool released_ = false;
  bool sentAny_ = false; // whether this drag has taken a line
  double value_ = 0;
  double sent_ = 0;
  std::string key_;
  // Gestures started so far; each gets a key of its own.
  std::size_t gestures_ = 0;
};

// Where a track's mixer controls lie: its mute and solo buttons and its volume
// and pan faders; and where the volume is typed once its fader is opened, as a pan is
// in its fader's place.
struct MixerControls {
  Area mute, solo, volume, pan, volumeField;
};

// In a track's header, along the foot of its row, below its name and
// instrument; `line` is the height of a control.
MixerControls headerControls(const ArrangementView& view, std::size_t row, float line);

// A channel strip in the mixer pane, left to right from `origin`, for controls
// `line` tall in a pane `height` tall: the track's name, the mute and solo
// buttons, the pan fader, the volume fader standing beside the meter, and the
// meter's readout at the foot. The volume is typed across the strip, over the heads
// of its fader and the meter, since the fader alone is too narrow. The song's strip,
// after the tracks', has the name, the meter and the readout only.
struct StripAreas {
  Area name;
  MixerControls controls;
  Area meter;
  Area readout;
};
StripAreas stripAt(float originX, float originY, float height, std::size_t index,
                   float line);
// A strip's width, the space between two included.
float stripStride(float line);

} // namespace daw_gui
