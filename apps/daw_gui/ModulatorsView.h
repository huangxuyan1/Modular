#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "Arrangement.h"
#include "Console.h"
#include "LaneEdits.h"
#include "ModulatorEdits.h"
#include "NumberField.h"
#include "ViewData.h"

struct ImDrawList;

// The modulators' drawing code: a row for each modulator shownModulators()
// gives, all but those an instrument is built with, under its control's row,
// its header naming the modulator and its kind; along the row, its depth, an
// LFO's rate, wave, unit, length and phase, and a follower's attack and release,
// each showing where it is, a depth or a rate with a lane at the lane's value at
// the playhead; over each row of a control with an LFO, the curve it makes
// (lfoCurve()); and the modulator's menu. It changes the project only by lines
// handed to the console: a slider's while it is dragged, under one merge key for
// the drag, or once when a number is typed into it, and the wave's, the unit's
// and the menu's on a click.
namespace daw_gui {

// Across the item just drawn, a fader or a slider whose values run from `low`
// to `high`, lying or standing: the band of a control's modulation range
// (modulationRange()), as the mixer's faders and a modulator's sliders show
// it.
void drawRangeBand(const ValueRange& range, double low, double high, bool standing);

// A lying slider at `at` for the target on `scale`, named `what`, with `units` after
// its value: it reads `value`, which the project holds, or, dragged or typed into,
// the value it sends. Given `word`, the value's own text, as an LFO's length has, it
// reads and opens for typing with that text, and a word typed reads as typed; else it
// reads as precisely as a drag sends (sliderReading()), a number typed too, and opens
// with the value to six figures (projectWord()). A press moves it only once the
// pointer is dragged, a drag starts only when its lines could be sent, and a double
// click opens it for typing in `numbers`, its line's word what `typedWord` makes of the
// text, or else the text without `units` after it (withoutUnit()). Its drag's lines
// are `drag`'s to send. Returns whether it was drawn as a slider, the item just drawn;
// with the field open in its place, it was not. As the modulators' rows and the
// Device tab draw theirs.
bool drawSlider(const Console& console, NumberField& numbers, SliderDrag& drag,
                const char* id, const std::string& what, const SliderTarget& target,
                const SliderScale& scale, double value, const std::string& units,
                const Area& at, const std::optional<std::string>& word = std::nullopt,
                std::function<std::string(const std::string&)> typedWord = nullptr);

class ModulatorsView {
public:
  ModulatorsView(Console& console, NumberField& numbers)
      : console_(console), numbers_(numbers) {}

  // Each modulator's controls in the rows in view, in the toolkit window the
  // arrangement is drawn in, before its own item, so the pointer finds them
  // first. `playhead` is where the playhead shows.
  void drawControls(const ArrangementView& arrangement, std::optional<double> playhead);
  // The rows' grounds and headers.
  void draw(ImDrawList* draw, const ArrangementView& arrangement);
  // Over the row of each control with an LFO, the curve its LFOs make of it
  // (lfoCurve()): a line, and where a wave moves faster than the columns of pixels
  // show, the band it sweeps in each; under it, where no lane's line plays, the
  // control's hand-set value, a flat line. It is drawn from the view data as it will be
  // once the lines sent have run: a slider dragged or typed into, a wave or a unit
  // chosen, and a point of a lane or of the tempo lane dragged (`laneDrag`).
  void drawCurves(ImDrawList* draw, const ArrangementView& arrangement,
                  const PointDrag& laneDrag);
  // The right button on a modulator's row (Hit::Kind::Modulator) away from its
  // controls, or on its wave, unit, length, phase, attack or release: the
  // modulator's menu. Called
  // after drawControls(), it gives way to a menu a control of the row asked
  // for in the same frame.
  void rightClick(const ArrangementView& arrangement, const Hit& hit);
  // The modulator's menu, in the toolkit window where it was opened: its name
  // and kind, and Remove.
  void drawMenus();
  // A control's menu asked for by the right button on a depth or a rate: the
  // control, until the window takes it and opens the menu (LanesView).
  std::optional<LaneKey> takeMenu() { return std::exchange(menu_, std::nullopt); }

  // Whether a slider's drag has a line it has not sent yet, so the window
  // draws the next frame, which sends it, without waiting for input.
  bool waiting() const { return drag_.waiting(); }
  // The console has read the project after every line sent: a slider let go, a
  // wave and a unit chosen show the view data again.
  void settle() {
    drag_.settle();
    waveSent_.reset();
    lengthSent_.reset();
  }
  const SliderDrag& drag() const { return drag_; }

private:
  // A modulator's row as shown now: its track, its control, the modulator and
  // its strip across the lanes.
  struct Shown {
    const modular::daw::TrackView* track = nullptr;
    const modular::daw::ControlView* control = nullptr;
    const modular::daw::ModulatorView* modulator = nullptr;
    Area strip;
  };
  std::optional<Shown> shown(const ArrangementView& arrangement, std::size_t row,
                             std::size_t modulator) const;
  // A slider for the target on `scale`, at `at`, drawn by drawSlider(): it shows
  // `value`, which the project holds, written as `word` writes it if given, or,
  // dragged or typed into, the value it sends; `what` and `units` name it. A double
  // click opens it for typing, its line's word what `typedWord` makes of the text, or
  // the text without its unit. A control's slider shows its modulation range and opens
  // its menu with the right button; a modulator's setting, a follower's time or an
  // LFO's length or phase, opens the modulator's.
  void slider(const char* id, const std::string& what, const SliderTarget& target,
              const SliderScale& scale, double value,
              const std::optional<std::string>& word,
              const std::string& units, const Area& at, const Shown& row,
              std::optional<double> playhead,
              std::function<std::string(const std::string&)> typedWord = nullptr);
  void wave(const Area& at, const Shown& row);
  // An LFO's unit, Beats or Time, chosen from a list: the other sends its length
  // as long at the tempo where the playhead is (otherUnit()).
  void unit(const Area& at, const Shown& row, std::optional<double> playhead);
  // An LFO's length as it shows: a unit chosen, until it is read back, or the view
  // data's; and its word.
  LfoLength lengthShown(const Shown& row) const;
  std::string lengthWordShown(const Shown& row) const;
  // The track as it will be once the lines sent have run, for its curves.
  modular::daw::TrackView previewed(const modular::daw::TrackView& track,
                                    const PointDrag& laneDrag) const;
  // Asks for the modulator's menu, opened where drawMenus() draws it.
  void askMenu(const Shown& row);
  // Sends the drag's next line when the console can take one.
  void pump();

  Console& console_;
  // The field a slider double-clicked opens, and the number sent from it, shared
  // with the mixer's faders.
  NumberField& numbers_;
  SliderDrag drag_;
  std::optional<LaneKey> menu_;
  // The modulator whose menu is open, or asked for, and its title.
  ModulatorKey menuModulator_;
  std::string menuTitle_;
  bool openMenu_ = false;
  // A wave chosen, shown until the project has been read after its line.
  struct WaveSent {
    ModulatorKey modulator;
    std::string wave;
  };
  std::optional<WaveSent> waveSent_;
  // A unit chosen, Beats or Time: the length sent, shown until the project has been
  // read after its line.
  struct LengthSent {
    ModulatorKey modulator;
    std::string word;
  };
  std::optional<LengthSent> lengthSent_;
  // The slider last opened for typing, whose word, once sent, the curves show
  // until it is read back.
  std::optional<SliderTarget> typedInto_;
};

} // namespace daw_gui
