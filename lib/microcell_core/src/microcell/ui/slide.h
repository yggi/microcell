#pragma once
// A value slid by a finger from where it is, along one axis of a screen that ends. Right or up is
// more. Two things keep every value in reach wherever the finger came down:
//   the way to each end is shortened to the room there is on that side (to a third at most, so a
//   value can still be picked; not at all for one that steps), and
//   a finger held at the screen's edge, having moved there, keeps the value running.
// ends() says where on the screen the value's ends are, so a control drawn large (magnified) draws
// the very track the finger moves along. Values are a control's own, or detents with no end
// (an encoder's). The time is handed in. Pure.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace mc::ui {

class Slide {
public:
  static constexpr float ENDLESS = std::numeric_limits<float>::infinity();
  static constexpr int EDGE = 24;   // this near the screen's edge the finger has nowhere to go
  static constexpr int MOVED = 6;   // moved this far towards the edge: it means to go on

  struct Way {
    float lo = -ENDLESS, hi = ENDLESS;  // the value's ends
    float pxPer = 14;                   // pixels for one of the value, where there is room
    float shortest = 1.0f / 3;          // shortened no further than this share of it
    float perS = 12;                    // how fast it runs at the edge, a second
    int from = 0, to = 0;               // the screen along the axis, in pixels (`to` past its last)
    bool across = false;                // left to right, else bottom to top
  };

  void begin(const Way& w, int at, float v, uint32_t ms) {
    w_ = w;
    at_ = at;
    q0_ = min_ = max_ = w.across ? at : -at;
    near_ = w.across ? w.from + EDGE : -(w.to - 1) + EDGE;
    far_ = w.across ? w.to - 1 - EDGE : -w.from - EDGE;
    v0_ = v_ = std::min(w.hi, std::max(w.lo, v));
    up_ = gain(w.hi - v0_, far_ - q0_);
    down_ = gain(v0_ - w.lo, q0_ - near_);
    ms_ = ms;
  }

  // The value with the finger at `at` along the axis; call it every frame the finger is down.
  float move(int at, uint32_t ms) {
    at_ = at;
    const int q = w_.across ? at : -at, d = q - q0_;
    const float dt = static_cast<float>(ms - ms_) / 1000.0f;
    ms_ = ms;
    min_ = std::min(min_, q), max_ = std::max(max_, q);
    const float moved = d / (d >= 0 ? up_ : down_);
    // at the edge: on it runs, up to the end and no further, so turning back answers at once
    if (q >= far_ && q - min_ >= MOVED) v0_ = std::max(v0_, std::min(v0_ + w_.perS * dt, w_.hi - moved));
    if (q <= near_ && max_ - q >= MOVED) v0_ = std::min(v0_, std::max(v0_ - w_.perS * dt, w_.lo - moved));
    v_ = std::min(w_.hi, std::max(w_.lo, v0_ + moved));
    return v_;
  }

  float value() const { return v_; }
  bool across() const { return w_.across; }
  int at() const { return at_; }
  // Where on the screen a value is, in pixels along the axis: where the finger would be to set it.
  int where(float v) const {
    const float q = q0_ + (v - v0_) * (v >= v0_ ? up_ : down_);
    return static_cast<int>(std::lround(w_.across ? q : -q));
  }

private:
  // Pixels for one of the value on a side with `room` pixels for `span` of it.
  float gain(float span, int room) const {
    if (!(span > 0) || std::isinf(span) || span * w_.pxPer <= room) return w_.pxPer;
    return std::max(w_.pxPer * w_.shortest, room / span);
  }

  Way w_;
  int at_ = 0, q0_ = 0, near_ = 0, far_ = 0;
  int min_ = 0, max_ = 0;  // where the finger has been
  float v0_ = 0, v_ = 0, up_ = 1, down_ = 1;
  uint32_t ms_ = 0;
};

}  // namespace mc::ui
