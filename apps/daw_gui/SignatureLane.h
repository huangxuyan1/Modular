#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "Arrangement.h"
#include "Layout.h"
#include "Signatures.h"
#include "ViewData.h"

// The signature lane under the ruler, as plain C++ with no toolkit type: where
// each time signature change is drawn, what a press, a drag and the lane's menu
// take, and the lines they send. The changes are the project's, read from the
// view data; a drag in progress is where the user is looking and never reaches
// the project until its one line on release. Each line names bars as the
// `signature` command reads them (docs/daw.md, "Time signatures").
namespace daw_gui {

// "signature 9 3/4": sets the signature from bar 9, or changes the one there.
// The signature is "<numerator>/<denominator>", as typed.
std::string signatureSetLine(long long bar, const std::string& signature);
// "signature move 9 13": moves the change at bar 9 to start bar 13, counted in
// the bars without it.
std::string signatureMoveLine(long long from, long long to);
// "signature remove 9".
std::string signatureRemoveLine(long long bar);
// "3/4".
std::string signatureText(const modular::daw::SignatureView& change);

// The signatures the lane's menu offers, as typed.
const std::vector<std::string>& signatureChoices();

// How far a change's marker reaches before its line, in pixels, and past it,
// in the lane's heights, so its signature's text is on it.
inline constexpr float kMarkerGrip = 6.0f;
inline constexpr float kMarkerReach = 2.5f;
// The marker of the change at `index` in the bars' changes: from kMarkerGrip
// before its line to kMarkerReach lane heights after it, but never into the
// next change's, the lane's height.
Area markerArea(const ArrangementView& view, const Bars& bars, std::size_t index);
// The change whose marker is under (x, y), by its index; the later of two.
std::optional<std::size_t> markerAt(const ArrangementView& view, const Bars& bars,
                                    float x, float y);

// What a right-click or a double click on the lane names: the bar a change
// starts on its marker, or else the bar under the pointer; the change starting
// there, if any; and the signature that holds there, which the lane's field
// starts from.
struct LaneTarget {
  long long bar = 1;
  std::optional<std::size_t> change;
  std::string signature;
};
std::optional<LaneTarget> laneTarget(const ArrangementView& view,
                                     const modular::daw::ViewData& data, float x,
                                     float y);

// Where the change at `index` lands dragged to `beat`: the bar line nearest the
// beat of the bars without it, which `signature move` takes, where no other
// change starts. Never bar 1, which the first change keeps.
double landing(const Bars& bars, std::size_t index, double beat);

// A change dragged along the lane with the left button. A press on a change's
// marker, any but the first, takes it; it becomes a drag once the pointer has
// moved kDragPixels, and it lands on a bar line (landing()) as the pointer
// moves. Let go, it sends one `signature move`, or nothing when it would land
// where it started. It is given the arrangement as it stands at each event,
// counts the bars of the view data read at the press and keeps its preview
// until the release, and after it while its line is pending.
class SignatureDrag {
public:
  // The button pressed at (x, y). Returns whether it took a change.
  bool press(const ArrangementView& view, const modular::daw::ViewData& data, float x,
             float y);
  void move(const ArrangementView& view, float x, float y);
  // The button let go: the drag's one line, or nothing. With a line, the drag
  // is pending: it keeps its preview, and nothing moves it, until settle().
  // With none, it ends.
  std::optional<std::string> release();
  // Escape: a drag held ends and sends nothing. One pending stays.
  void cancel();
  // Its line has run and the project has been read after it, or the line was
  // not sent: a pending drag ends, so the view data shows.
  void settle();

  // Whether the button holds it.
  bool pressed() const { return taken_ && !pending_; }
  // Whether it was let go with a line not yet read back.
  bool pending() const { return pending_; }
  // Whether the pointer has moved far enough to be dragging, held or pending.
  bool dragging() const { return dragging_; }
  // The change, by its index in the bars' changes, and the preview: the beat
  // it starts at and the beat it would start at.
  std::size_t change() const { return change_; }
  double from() const { return from_; }
  double to() const { return to_; }

private:
  bool taken_ = false;
  bool dragging_ = false;
  bool pending_ = false;
  std::size_t change_ = 0;
  float pressX_ = 0, pressY_ = 0;
  // How far the change's line lay from the pointer when pressed, in beats.
  double grab_ = 0;
  double from_ = 0, to_ = 0;
  Bars bars_;
};

} // namespace daw_gui
