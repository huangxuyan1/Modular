#pragma once

#include "Arrangement.h"
#include "Console.h"
#include "Faders.h"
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

  // Whether a fader's drag has a line it has not sent yet, so the window draws
  // the next frame, which sends it, without waiting for input.
  bool waiting() const { return drag_.waiting(); }
  // The console has read the project after every line sent: a fader let go
  // shows the view data again (FaderDrag::settle()).
  void settle() { drag_.settle(); }
  const FaderDrag& drag() const { return drag_; }
  // Where the pane's strips started, and how tall they were, as last drawn.
  const Area& pane() const { return pane_; }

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

  Console& console_;
  FaderDrag drag_;
  Area pane_;
};

} // namespace daw_gui
