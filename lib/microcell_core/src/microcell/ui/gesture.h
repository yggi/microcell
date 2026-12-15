#pragma once
// A finger on a touch screen told apart: a tap (down and up, short and still), a hold (down and
// still for a while, said once), a repeat (held on: again and again, faster the longer, for a
// key that steps a value) and a drag (moved past a few pixels). One finger, the time handed in, so
// a device and a desktop tool run it alike. What each means is the caller's: fifth's face
// (devices/fifth/src/face_view.h) and cell-phone's shell (devices/cellphone/src/shell/shell.h) say.
// Pure.
#include <cstdint>

namespace mc::ui {

class Press {
public:
  enum class Event : uint8_t { None, Tap, Hold, Repeat, Drag };

  struct Timing {
    uint32_t holdMs = 450;      // still this long: a hold
    uint32_t repeatMs = 220;    // after a hold, the first repeats this far apart...
    uint32_t fastestMs = 45;    // ...down to this
    int stillPx = 12;           // moved no further than this: still
  };

  Press() = default;
  explicit Press(Timing t) : t_(t) {}

  void down(int x, int y, uint32_t ms) {
    down_ = true;
    x0_ = x, y0_ = y, x_ = x, y_ = y;
    since_ = ms;
    held_ = dragged_ = false;
    repeats_ = 0;
    nextRepeat_ = 0;
  }

  // The finger where it is now (call it every frame it stays down, moved or not): a hold once
  // still long enough, a drag once moved, a repeat now and then after a hold if `repeat`.
  Event at(int x, int y, uint32_t ms, bool repeat = false) {
    if (!down_) return Event::None;
    x_ = x, y_ = y;
    if (!dragged_ && !still()) {
      dragged_ = true;
      return held_ ? Event::None : Event::Drag;
    }
    if (dragged_) return Event::None;
    if (!held_ && ms - since_ >= t_.holdMs) {
      held_ = true;
      nextRepeat_ = ms + t_.repeatMs;
      return repeat ? Event::Repeat : Event::Hold;
    }
    if (held_ && repeat && static_cast<int32_t>(ms - nextRepeat_) >= 0) {
      ++repeats_;
      uint32_t gap = t_.repeatMs;
      for (uint8_t i = 0; i < repeats_ && gap > t_.fastestMs; ++i) gap = gap * 4 / 5;
      nextRepeat_ = ms + (gap < t_.fastestMs ? t_.fastestMs : gap);
      return Event::Repeat;
    }
    return Event::None;
  }

  // The finger lifted: a tap when it was neither held nor dragged.
  Event up() {
    if (!down_) return Event::None;
    down_ = false;
    return held_ || dragged_ ? Event::None : Event::Tap;
  }

  bool isDown() const { return down_; }
  bool held() const { return held_; }
  bool dragged() const { return dragged_; }
  int startX() const { return x0_; }
  int startY() const { return y0_; }
  uint16_t repeats() const { return repeats_; }
  // How far towards a hold, 0 to 1 (for a ring or a bar that fills while the finger waits); 0 once
  // dragged.
  float holdProgress(uint32_t ms) const {
    if (!down_ || dragged_) return 0;
    if (held_) return 1;
    const float p = static_cast<float>(ms - since_) / static_cast<float>(t_.holdMs ? t_.holdMs : 1);
    return p > 1 ? 1 : p;
  }
  const Timing& timing() const { return t_; }

private:
  bool still() const {
    const int dx = x_ - x0_, dy = y_ - y0_;
    return dx * dx + dy * dy <= t_.stillPx * t_.stillPx;
  }

  Timing t_;
  bool down_ = false, held_ = false, dragged_ = false;
  int x0_ = 0, y0_ = 0, x_ = 0, y_ = 0;
  uint32_t since_ = 0, nextRepeat_ = 0;
  uint16_t repeats_ = 0;
};

}  // namespace mc::ui
