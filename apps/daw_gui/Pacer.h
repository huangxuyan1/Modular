#pragma once

// When the window draws: on input, and for a few frames after it, since a
// frame can lay out what the next one shows (a new line scrolled into view, a
// focus moved). Otherwise the window rests and waits for the next message.
namespace daw_gui {

class Pacer {
public:
  // Frames drawn after the first one, and after each input, before resting.
  static constexpr int kSettleFrames = 2;

  // Whether a frame is due now.
  bool shouldDraw() const { return due_ > 0; }
  // A frame was drawn.
  void drew() {
    if (due_ > 0) --due_;
  }
  // Input arrived: draw it and let it settle.
  void input() { due_ = kSettleFrames + 1; }

private:
  int due_ = kSettleFrames + 1;
};

} // namespace daw_gui
