#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include "Arrangement.h"
#include "Console.h"
#include "LaneEdits.h"
#include "ModulatorEdits.h"
#include "ViewData.h"

struct ImDrawList;

// The modulators' drawing code: a row for each modulator shownModulators()
// gives, all but those an instrument is built with, under its control's
// lane, or where the lane would be, its header naming the modulator and its
// kind; along the row, its depth, an LFO's rate and wave, and a follower's
// attack and release, each showing where it is, a depth or a rate with a lane
// at the lane's value at the playhead; and the modulator's menu. It changes the
// project only by lines handed to the console: a slider's while it is
// dragged, under one merge key for the drag, or once when a number is typed into
// it, and the wave's and the menu's on a click.
namespace daw_gui {

// Across the item just drawn, a fader or a slider whose values run from `low`
// to `high`, lying or standing: the band of a control's modulation range
// (modulationRange()), as the mixer's faders and a modulator's sliders show
// it.
void drawRangeBand(const ValueRange& range, double low, double high, bool standing);

class ModulatorsView {
public:
  explicit ModulatorsView(Console& console) : console_(console) {}

  // Each modulator's controls in the rows in view, in the toolkit window the
  // arrangement is drawn in, before its own item, so the pointer finds them
  // first. `playhead` is where the playhead shows.
  void drawControls(const ArrangementView& arrangement, std::optional<double> playhead);
  // The rows' grounds and headers.
  void draw(ImDrawList* draw, const ArrangementView& arrangement);
  // The right button on a modulator's row (Hit::Kind::Modulator) away from its
  // controls, or on its wave, attack or release: the modulator's menu. Called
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
  // The console has read the project after every line sent: a slider let go or
  // typed into and a wave chosen show the view data again.
  void settle() {
    drag_.settle();
    typedSent_.reset();
    waveSent_.reset();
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
  // A slider for the target on `scale`, at `at`: it shows `value`, which the
  // project holds, or, dragged or typed into, the value it sends; `what` and
  // `units` name it. A double click opens it for typing. A control's slider shows
  // its modulation range and opens its menu with the right button; a follower's
  // time opens the modulator's.
  void slider(const char* id, const std::string& what, const SliderTarget& target,
              const SliderScale& scale, double value, const std::string& units,
              const Area& at, const Shown& row, std::optional<double> playhead);
  // The field open in a slider's place, at `at`: the number typed goes out in one
  // line as it was typed, on Enter or a click elsewhere, unless a line runs.
  void typing(const Area& at);
  void wave(const Area& at, const Shown& row);
  // Asks for the modulator's menu, opened where drawMenus() draws it.
  void askMenu(const Shown& row);
  // Sends the drag's next line when the console can take one.
  void pump();

  Console& console_;
  SliderDrag drag_;
  // A number being typed into a slider, until Enter or a click elsewhere sends
  // it and Escape drops it, and whether that slider is in view this frame.
  struct Typing {
    SliderTarget target;
    std::string text;
    bool focus = true;
    bool edited = false;
  };
  std::optional<Typing> typing_;
  bool typingInView_ = false;
  // A number typed and sent, shown until the project has been read after its
  // line.
  struct TypedSent {
    SliderTarget target;
    std::string word;
    double value = 0;
  };
  std::optional<TypedSent> typedSent_;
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
};

} // namespace daw_gui
