#pragma once

#include <functional>
#include <optional>
#include <string>

#include "Console.h"
#include "Layout.h"

// How the window's sliders and faders take the pointer and a typed number, shared by
// the mixer's faders and the modulators' sliders: a press moves one only once it is
// dragged, and a double click opens it for typing, in a field in its place, whose
// number goes to the console in one line.
namespace daw_gui {

// Whether the left button is held and has been dragged, further than the toolkit
// lets a double click's two clicks lie apart. Until then a press moves nothing, so
// neither click of a double click changes a value.
bool pointerDragged();
// The toolkit's flags for a slider or a fader, which holds its value where it is
// unless it is `dragged`. The toolkit's own typing is off, since it would round the
// number, and the value dragged to is kept as it is, since the text shown is not a
// number format.
int sliderFlags(bool dragged);

// The line a value typed into a slider or a fader goes out in: `head`, the line up to
// the value ("track pan #4 "), which also names the slider or the fader wherever it is
// drawn, then the word `word` gives for what was typed; with none, the text itself.
struct TypedLine {
  std::string head;
  std::function<std::string(const std::string&)> word;
};

// The one field open in a slider's or a fader's place. Enter or a click elsewhere
// sends what was typed; Escape, an empty field and one left as it opened send nothing,
// nor does one that leaves the view. What the session refuses is its error.
class NumberField {
public:
  explicit NumberField(Console& console) : console_(console) {}

  // Before any slider or fader of the frame is drawn, and all else that takes a press
  // as it comes. A press elsewhere ends the typing here, so its line goes out before any
  // the press could bring, whatever is drawn first; what is pressed then waits for that
  // line, as for any other.
  void begin();
  // The frame's end: a field not drawn in it, or drawn out of sight, is dropped.
  void end();
  // The console has read the project after every line sent.
  void settle() { sent_.reset(); }

  // Opens the field in place of the toolkit's item with this id, holding `text`, all
  // of it selected.
  void open(unsigned item, const std::string& text, TypedLine line);
  // Whether it is open in that item's place, where draw() then draws it.
  bool openOn(unsigned item) const { return open_ && open_->item == item; }
  void draw(const Area& at);

  // A value typed and sent, shown until settle() wherever its slider or fader is
  // drawn: the word sent and the number it is, if it is one; an LFO's length,
  // "1/2.", is none.
  struct Sent {
    std::string head;
    std::string word;
    std::optional<double> value;
  };
  const Sent* sent(const std::string& head) const {
    return sent_ && sent_->head == head ? &*sent_ : nullptr;
  }

private:
  // Ends the typing and sends what was typed, if anything was.
  void finish();

  struct Open {
    unsigned item = 0;
    std::string text;
    TypedLine line;
    // Where it was last drawn; none until it has been.
    std::optional<Area> box;
    bool edited = false;
  };

  Console& console_;
  std::optional<Open> open_;
  // Whether the frame being drawn has shown it.
  bool inView_ = false;
  std::optional<Sent> sent_;
};

} // namespace daw_gui
