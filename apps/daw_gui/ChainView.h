#pragma once

#include <optional>
#include <string>
#include <utility>

#include "Chain.h"
#include "Console.h"
#include "LaneEdits.h"
#include "MixerView.h"
#include "ModulatorEdits.h"
#include "NumberField.h"
#include "ViewData.h"

// The Device tab's drawing code: a track's chain (Chain.h), its links side by
// side from the left with an arrow between, each with its title and its
// controls. An instrument's control is a slider, or a flag's button, that shows
// its lane's value at the playhead while the lane plays and, as a band, the range
// the modulators a hand added move it through; beside it, the depth of the
// controller modulation it was built with. A mixer strip's controls are the
// mixer's own (MixerView::drawControls()). It changes the project only by lines
// handed to the console: a slider's while it is dragged, under one merge key for
// the drag, or once when a number is typed into it, and a button's on its click.
namespace daw_gui {

class ChainView {
public:
  ChainView(Console& console, NumberField& numbers, MixerView& mixer)
      : console_(console), numbers_(numbers), mixer_(mixer) {}

  // Every frame, whether the tab shows or not: the track `selected` names becomes
  // the one the tab shows; while none is, the tab keeps the one it had, until that is
  // removed.
  void follow(modular::NodeId selected);
  // The tab, from the toolkit's cursor to the end of the space left: the chain of the
  // track follow() keeps, or, with none, a line asking for one. `playhead` is where
  // the playhead shows.
  void draw(std::optional<double> playhead);

  // The track whose chain the tab shows, or none.
  modular::NodeId track() const { return track_; }
  // Where the chain lay as last drawn; nothing when no track was shown.
  const ChainAreas& areas() const { return areas_; }

  // Whether a slider's drag has a line it has not sent yet, so the window draws
  // the next frame, which sends it, without waiting for input.
  bool waiting() const { return drag_.waiting(); }
  // The console has read the project after every line sent: a slider let go shows
  // the view data again.
  void settle() { drag_.settle(); }
  const SliderDrag& drag() const { return drag_; }
  // A control's menu asked for by the right button on a control of an instrument:
  // the control, until the window takes it and opens the menu (LanesView). A
  // strip's controls ask the mixer's (MixerView::takeMenu()).
  std::optional<LaneKey> takeMenu() { return std::exchange(menu_, std::nullopt); }
  // Sound... clicked on a soundfont: its track, until the window takes it and
  // asks for the sound, as the track's own Sound... does.
  std::optional<modular::NodeId> takeSound() {
    return std::exchange(sound_, std::nullopt);
  }

private:
  // A control's row on an instrument's link: its value, then its built-in
  // modulation's depth.
  void row(const modular::daw::TrackView& track, const ChainControl& control,
           const ChainRow& at);
  // A slider for the control on `scale`, at `at`, named `what`: it shows where the
  // control shows, or, dragged or typed into, the value it sends.
  void slider(const char* id, const std::string& what,
              const modular::daw::TrackView& track,
              const modular::daw::ControlView& control, const SliderScale& scale,
              const Area& at);
  // A flag's button: lit while on, and a click sends the opposite of what it shows.
  void flag(const std::string& what, const modular::daw::TrackView& track,
            const modular::daw::ControlView& control, const Area& at);
  // The right button on the item just drawn asks for the control's menu.
  void askMenu(modular::NodeId track, const std::string& control);
  // Sends the drag's next line when the console can take one.
  void pump();

  Console& console_;
  // The field a slider double-clicked opens, shared with the mixer and the
  // modulators.
  NumberField& numbers_;
  // The mixer, which draws a strip's controls.
  MixerView& mixer_;
  SliderDrag drag_{kChainDragKind};
  modular::NodeId track_ = modular::kNoNode;
  ChainAreas areas_;
  std::optional<LaneKey> menu_;
  std::optional<modular::NodeId> sound_;
  // Where the playhead shows in the frame being drawn.
  std::optional<double> playhead_;
};

} // namespace daw_gui
