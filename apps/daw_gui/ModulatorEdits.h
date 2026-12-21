#pragma once

#include <cstddef>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "Arrangement.h"
#include "LaneEdits.h"
#include "Layout.h"
#include "ViewData.h"

// A control's modulators as plain C++, with no toolkit type: the lines a
// control's menu, a modulator's row and a modulator's menu send, which
// modulators show under each track, where a control shows while its lane
// moves it and the range its modulators move it through, an LFO's lengths, how a
// row's sliders span and round their values, what a line sent will make of the
// track, and the drag of one slider as one gesture. A drag in progress is where
// the user is looking; only its lines reach the project.
namespace daw_gui {

// A modulator's name in commands: the control's with `.mod` and its number,
// "pan.mod1".
std::string modulatorName(const std::string& control, std::size_t number);

// A modulator by the track whose control it modulates, the control's name in
// commands and its number among the control's modulators.
struct ModulatorKey {
  modular::NodeId track = modular::kNoNode;
  std::string control;
  std::size_t number = 0;
  bool operator==(const ModulatorKey&) const = default;
};

// The lines. A control is named as commands name it ("pan",
// "pan.mod1.depth"), its track by id, and a modulator by its number among
// the control's modulators.
// "mod add #4 pan lfo", "mod add #4 volume follower".
std::string modAddLine(modular::NodeId track, const std::string& control,
                       const std::string& kind);
// "mod add #4 pan controller cc1".
std::string modControllerLine(modular::NodeId track, const std::string& control,
                              const std::string& controller);
// "mod remove #4 pan 2".
std::string modRemoveLine(const ModulatorKey& modulator);
// "mod wave #4 pan 1 square".
std::string modWaveLine(const ModulatorKey& modulator, const std::string& wave);
// "set #4 pan.mod1.depth 0.5": a control set by hand, as any control is.
std::string setLine(modular::NodeId track, const std::string& control,
                    const std::string& value);
// A follower's attack or release, in milliseconds: "mod attack #4 volume 2 20".
enum class FollowerTime { Attack, Release };
std::string modTimeLine(const ModulatorKey& modulator, FollowerTime time,
                        const std::string& milliseconds);
// An LFO's length, as lengthWord() writes it: "mod length #4 pan 1 1/2.",
// "mod length #4 pan 1 350ms".
std::string modLengthLine(const ModulatorKey& modulator, const std::string& length);
// An LFO's phase in degrees: "mod phase #4 pan 1 90".
std::string modPhaseLine(const ModulatorKey& modulator, const std::string& degrees);

// A value with a name of its own on a slider, such as an LFO's length of a dotted
// half beat, "1/2.", which is 0.75.
struct SliderStop {
  const char* word;
  double value;
};

// An LFO's lengths in beats as `mod length` spells them (docs/daw.md, Modulators),
// shortest first: 1/8, 1/4, 1/2, 1, 2, 4, 8 and 16 beats, each straight, dotted,
// half as long again ("1/2."), and triplet, two thirds as long ("1/2t"). The
// window's own copy of the DAW's list, which is out of its reach (the build check).
const std::vector<SliderStop>& lfoLengths();

// An LFO's length: `amount` beats, or with `milliseconds` that many milliseconds.
struct LfoLength {
  bool milliseconds = false;
  double amount = 1;
  bool operator==(const LfoLength&) const = default;
};
// The length a word of `mod length` names: a listed length in beats, "1/2.", or a
// plain decimal number of milliseconds from 10 to 60000 and "ms", "350ms". None
// for any other word, which the session refuses.
std::optional<LfoLength> lengthNamed(const std::string& word);
// The word `mod length` takes for a length: its listed word, or its number of beats
// where none is listed, or its milliseconds and "ms".
std::string lengthWord(const LfoLength& length);
// An LFO's length as the view data gives it.
LfoLength lengthOf(const modular::daw::ModulatorView& lfo);
// The length in the other unit that lasts as long at `tempo` beats per minute: in
// milliseconds as a drag of the length's slider sends them, three significant
// figures from 10 to 60000; in beats the listed length nearest it.
LfoLength otherUnit(const LfoLength& length, double tempo);

// An LFO's waves, as `mod wave` names them and its row's list labels them.
struct WaveChoice {
  const char* name;
  const char* label;
};
inline constexpr WaveChoice kWaves[] = {{"sine", "Sine"},
                                        {"triangle", "Triangle"},
                                        {"square", "Square"},
                                        {"rising-saw", "Rising saw"},
                                        {"falling-saw", "Falling saw"}};
// The label of a wave named so, or the name itself.
std::string waveLabel(const std::string& wave);

// A modulator's kind as its row names it: "LFO", "follower", or the
// controller a controller modulation follows, "cc64 sustain".
std::string modulatorKindLabel(const modular::daw::ModulatorView& modulator);

// The items a control's menu holds after its lane's (controlItems()): "Add
// LFO", "Add envelope follower", and, in the submenu "Add controller", one for
// each controller the track's clips can send it, by its label: the seven the
// soundfont hears and every other the track's clips hold, in the
// controllers' order. None can be chosen for a control the DAW cannot read. A
// modulator the session refuses, such as a follower on an instrument's
// control, which would hear itself, is the session's refusal.
std::vector<ControlItem> modulatorItems(const modular::daw::TrackView& track,
                                        const modular::daw::ControlView& control);

// The modulators shown under each track (ArrangementView::modulatorRows), in
// the order of its controls and then by number: every modulator of each of its
// controls but the ones its instrument is built with, the controller MIDI
// gives each of a soundfont's seven controls, so a track starts with no row;
// none for a track whose id is in `folded`.
std::vector<std::vector<ModulatorRow>> shownModulators(
    const modular::daw::ViewData& view, const std::set<modular::NodeId>& folded);
// Whether the track has a modulator's row to show or fold.
bool hasModulatorRows(const modular::daw::TrackView& track);
// The modulator an instrument's control was built with, by its index among the
// control's modulators: the first that follows the controller MIDI gives the
// control, cc7 on `instrument.volume`. None for any other control, nor once that
// modulation is removed and no other of that controller is left.
std::optional<std::size_t> builtInModulator(const modular::daw::ControlView& control);

// The track's control named so, or none.
const modular::daw::ControlView* controlNamed(const modular::daw::TrackView& track,
                                              const std::string& name);

// Where a control shows: while its lane plays and the playhead is known, the
// lane's value at the playhead, worked out from its points as the lane's node
// plays them (laneValueAt()); otherwise, and while a hand overrides the lane,
// its hand-set value. None for a control the DAW cannot read.
std::optional<double> shownValue(const modular::daw::ControlView& control,
                                 std::optional<double> playhead);

// A span of values, from `low` to `high`.
struct ValueRange {
  double low = 0;
  double high = 0;
};
// The product of two spans: every value of one times every value of the other.
ValueRange times(const ValueRange& a, const ValueRange& b);

// A control's modulators reach at most this deep: a depth's depth's depth... The
// names in the view data never loop, so this only guards a broken view.
inline constexpr int kDeepestModulation = 16;
// A whole turn of an LFO's phase, in degrees.
inline constexpr double kWholeTurn = 360.0;

// The values a modulator's signal runs through, which its depth multiplies:
// an LFO's from -1 to 1 and a follower's from 0 to 1; a controller's, its
// value less its resting value as a share of its span, as the controller node
// follows it: the pedal's 0 or 1, the mod wheel's and the pressure's 0 to 1,
// the expression's -1 to 0, the volume's from -100/127 to 27/127, the pitch
// bend's from -1 to 8191/8192, any other control change's 0 to 1. The window
// keeps its own copy of the resting values, General MIDI's power-on ones.
ValueRange signalRange(const modular::daw::ModulatorView& modulator);

// The values a control's modulators move it through, around where it shows:
// each modulator adds its signal (signalRange()) times its depth, a depth
// being where it shows itself, widened by its own modulators. Held to the
// control's range. None for a control without modulators, or one the DAW
// cannot read.
std::optional<ValueRange> modulationRange(const modular::daw::TrackView& track,
                                          const modular::daw::ControlView& control,
                                          std::optional<double> playhead);

// The band a modulation range is drawn as on a fader whose values run from
// `low` to `high`: across a lying fader's run, which starts and ends `inset`
// pixels in from its edges, and up a standing one's from its foot. The range
// is held to the fader's ends.
Area rangeBand(const Area& fader, float inset, double low, double high,
               const ValueRange& range, bool standing);

// How a slider in a modulator's row spans a value: from `low` to `high`, on a
// logarithmic scale or a straight one. A value it gives is rounded, to `step`
// on a straight scale and to three significant figures, but no finer than a
// thousandth, on a logarithmic one, and held to its ends, which it reaches
// exactly; on a scale of `stops` it is the stop nearest, written as the stop's
// word. A line writes a value with `unit` after it, as `mod length` takes
// milliseconds: "350ms".
struct SliderScale {
  double low = 0;
  double high = 1;
  bool logarithmic = false;
  double step = 0.01;
  std::span<const SliderStop> stops;
  const char* unit = "";
};
// A depth's: either side of 0 as far as the control it modulates spans in its
// lane (laneScale()), or as far as the depth stands when that is further, in
// the steps that lane takes values in.
SliderScale depthScale(const modular::daw::ControlView& modulated,
                       const modular::daw::ControlView& depth);
// A rate's, across its range on a logarithmic scale.
SliderScale rateScale(const modular::daw::ControlView& rate);
// A follower's attack's or release's, from 0 to 10000 milliseconds on a
// logarithmic scale.
SliderScale timeScale();
// An LFO's length's: in beats, the listed lengths (lfoLengths()) on a logarithmic
// scale, each a stop; in milliseconds, from 10 to 60000 on a logarithmic scale,
// written with "ms".
SliderScale lengthScale(bool milliseconds);
// An LFO's phase's: from 0 to 360 degrees by whole degrees.
SliderScale phaseScale();
// A value as a drag of the slider gives it, rounded and held.
double sliderValue(const SliderScale& scale, double value);
// The same as the slider reads it: "0.25", "-6.5", "0.015625", "1/2.".
std::string sliderWord(const SliderScale& scale, double value);
// The same as the line it sends writes it, with the scale's unit: "0.25", "350ms".
std::string sentWord(const SliderScale& scale, double value);
// A value as the slider reads it, whatever gave it, unlike sliderWord() not rounded
// to the drag's steps: as precisely as a drag's line writes a value, to the step's
// decimals on a straight scale and three significant figures on a logarithmic one,
// no finer than a thousandth, but a whole number whole, so a depth of 8192 on a
// slider stepping by 100 reads "8192"; the ends as they are. Not for a scale of
// stops, whose values read as their words.
std::string sliderReading(const SliderScale& scale, double value);
// What a slider reads: "depth 0.5", "depth -6 dB", "rate 0.25 per length",
// "attack 10 ms".
std::string sliderText(const std::string& what, const std::string& word,
                       const std::string& units);

// Where a modulator's row holds its controls, left to right from the start of
// its strip across the lanes, each a control `line` tall in the middle of the
// row: its depth; then an LFO's rate, wave, unit, beats or time, length and
// phase, or in the rate's and the wave's places a follower's attack and release.
// A controller modulation has its depth alone.
struct ModulatorControls {
  Area depth, rate, wave, unit, length, phase, attack, release;
};
ModulatorControls modulatorControls(const Area& row, float line);

// What a slider in a modulator's row sets: a control, by `set` (a depth or a
// rate), or a setting of the modulator, named by the control it modulates and
// its number: a follower's attack or release, an LFO's length or phase.
struct SliderTarget {
  enum class Kind { Control, Attack, Release, Length, Phase };
  Kind kind = Kind::Control;
  modular::NodeId track = modular::kNoNode;
  std::string control;
  std::size_t number = 0;
  bool operator==(const SliderTarget&) const = default;
};
// The line setting the target to a value as a line writes it.
std::string sliderLine(const SliderTarget& target, const std::string& word);
// The value a word on the target's line is: a number, or a length's beats or
// milliseconds. None for a word the session refuses, a phase or a follower's time
// out of its range included; a control's range is the control's to say.
std::optional<double> wordValue(const SliderTarget& target, const std::string& word);

// The track as it will be once the line setting the target to `word` has run, for
// what is drawn from it until then: a control set by hand, its lane overridden; an
// LFO's length or phase; a follower's time. A word the session refuses, a value out
// of the target's range included, or a target the track does not have, changes
// nothing.
void applyWord(modular::daw::TrackView& track, const SliderTarget& target,
               const std::string& word);
// The modulator a key names in the track, or none.
modular::daw::ModulatorView* modulatorOf(modular::daw::TrackView& track,
                                         const ModulatorKey& modulator);

// A drag of one slider in a modulator's row, from press to release: one
// gesture, as a fader's is (FaderDrag). Each value it moves to becomes a line
// under one merge key of its own, so the session hears it while it moves and
// undoes the whole drag as one step. Lines are taken one at a time, when the
// caller can send one; the value released is always sent last. Let go, it
// still shows that value until settle(), once the project has been read after
// its last line.
//
// The key is `<kind>-<track>-<n>`: "mod-7-3" for a modulator's row, whose drags
// count from 1. Another set of sliders, such as the Device tab's, keys its drags by
// a kind of its own, so no two of the window's drags share a key.
inline constexpr char kModulatorDragKind[] = "mod";
class SliderDrag {
public:
  explicit SliderDrag(std::string kind = kModulatorDragKind) : kind_(std::move(kind)) {}

  // A press on a slider showing `value`. Refused, and nothing changes, while
  // an earlier drag is busy().
  bool press(const SliderTarget& target, const SliderScale& scale, double value);
  // The slider moved to `value`; it is rounded as the scale says.
  void move(double value);
  // The button let go. A drag that sent nothing ends at once; one that did
  // ends at settle() once its last line is taken.
  void release();
  // The line to send now, if the slider moved since the last one was taken.
  std::optional<std::string> take();
  // Every line taken has run and the project has been read after it.
  void settle();

  // Whether a drag is in progress, or let go and not yet ended.
  bool busy() const { return busy_; }
  // Whether it has a value it has not sent yet.
  bool waiting() const { return busy_ && value_ != sent_; }
  // Whether this is the slider pressed or dragged.
  bool holds(const SliderTarget& target) const { return busy_ && target == target_; }
  // Whether that slider shows value(): while it has sent a value or has one to
  // send. Until then, as when pressed where it stands, it shows what the project
  // holds, which its steps may pass by.
  bool shows(const SliderTarget& target) const {
    return holds(target) && (sentAny_ || waiting());
  }
  // The value it was dragged to, rounded as a line sends it.
  double value() const { return value_; }
  // The scale it was pressed with, kept while it lasts, so the slider keeps
  // its span under the pointer.
  const SliderScale& scale() const { return scale_; }
  // The slider pressed or dragged, while busy().
  const SliderTarget& target() const { return target_; }

private:
  bool busy_ = false;
  bool released_ = false;
  bool sentAny_ = false;
  SliderTarget target_;
  SliderScale scale_;
  double value_ = 0;
  double sent_ = 0;
  std::string kind_;
  std::string key_;
  // Gestures started so far; each gets a key of its own.
  std::size_t gestures_ = 0;
};

} // namespace daw_gui
