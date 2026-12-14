#pragma once

#include <optional>
#include <utility>

#include "Arrangement.h"
#include "Console.h"
#include "Faders.h"
#include "LaneEdits.h"
#include "Layout.h"
#include "ViewData.h"

// The mixer's drawing code: each track's mute and solo buttons and its volume
// and pan faders, in its header and as a channel strip in the mixer pane, with
// the meters. It draws from the console's view data and changes the project
// only by lines handed to the console: a button's line on its click, a fader's
// lines while it is dragged, under one merge key for the drag.
namespace daw_gui {

class MixerView {
public:
  explicit MixerView(Console& console) : console_(console) {}

  // The controls in the headers of the rows in view, in the toolkit window and
  // at the arrangement the caller draws.
  void drawHeaders(const ArrangementView& arrangement);
  // The mixer pane, from the toolkit's cursor to the end of the space left: a
  // strip for each track, then the song's meter.
  void drawPane();
  // Where the playhead shows, for the frame about to be drawn: a control whose
  // lane plays shows the lane's value there (shownValue()), with its
  // modulation range drawn around it.
  void showAt(std::optional<double> playhead) { playhead_ = playhead; }

  // Whether a fader's drag has a line it has not sent yet, so the window draws
  // the next frame, which sends it, without waiting for input.
  bool waiting() const { return drag_.waiting(); }
  // The console has read the project after every line sent: a fader let go
  // shows the view data again (FaderDrag::settle()).
  void settle() { drag_.settle(); }
  const FaderDrag& drag() const { return drag_; }
  // Where the pane's strips started, and how tall they were, as last drawn.
  const Area& pane() const { return pane_; }
  // A control's menu asked for by the right button on a fader or the mute
  // button, in a header or a strip: the control, until the window takes it
  // and opens the menu (LanesView). Solo is no control and has none.
  std::optional<LaneKey> takeMenu() { return std::exchange(menu_, std::nullopt); }

private:
  void controls(const modular::daw::ViewData& view,
                const modular::daw::TrackView& track, const MixerControls& at,
                bool standing);
  void fader(const modular::daw::TrackView& track, Fader which, const Area& at,
             bool standing);
  void button(const char* label, bool on, unsigned colour, const Area& at,
              const std::string& line);
  // Sends the drag's next line when the console can take one.
  void pump();
  // The right button on the item just drawn asks for the control's menu.
  void askMenu(modular::NodeId track, const char* control);

  Console& console_;
  FaderDrag drag_;
  Area pane_;
  std::optional<LaneKey> menu_;
  std::optional<double> playhead_;
};

} // namespace daw_gui
