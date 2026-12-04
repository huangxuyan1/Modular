#pragma once

// When the window draws: on input, and for a few frames after it, since a
// frame can lay out what the next one shows (a new line scrolled into view, a
// focus moved); and on every frame while it is live, as while the song plays
// or a line runs. Otherwise the window rests and waits for the next message.
namespace daw_gui {

class Pacer {
public:
  // Frames drawn after the first one, and after each input, before resting.
  static constexpr int kSettleFrames = 2;

  // Whether a frame is due now.
  bool shouldDraw() const { return due_ > 0 || live_; }
  // Whether frames are due without input.
  bool live() const { return live_; }
  // A frame was drawn.
  void drew() {
    if (due_ > 0) --due_;
  }
  // Input arrived: draw it and let it settle.
  void input() { due_ = kSettleFrames + 1; }
  // Whether something moves on its own, such as the playhead. When it stops,
  // the last frames settle as after input.
  void setLive(bool live) {
    if (live_ && !live) input();
    live_ = live;
  }

private:
  int due_ = kSettleFrames + 1;
  bool live_ = false;
};

} // namespace daw_gui
