#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "sense.h"

namespace mc::sig {

// ============================================================================
// A bare pin that calibrates itself: a TouchSignal over one of sense.h's three ways, whose settings follow what is wired
// to it and how it is played. Nothing is learned beforehand:
//
//   rest       what it reads at the start, then its slow drift (TouchSignal)
//   on, off    a sudden change of a tenth of the range, between 3 and 10 %, and six times its own wandering
//   side       of a thing that conducts, whichever way its first change goes: pressed it falls, a light shaded it rises
//   velocity   the strike's height against the strikes before it
//   pressure   the hold's against the holds before it
//   a new rest something clipped to it is a touch that stands still, as no hand does: after STILL_MS it is let go
//   conducts   a touch drives the chip's touch count to its end where something conducts, a wet sponge or only a finger of
//              somebody who is grounded: still a touch, but no measure of how firm
//   bare       a pin read by its resistance because something conducted there, and nothing does any more
//
// Both ranges take half the step to a harder touch and a small one to a softer, so they settle near the hardest of the
// usual ones: one stray blow doesn't dull the rest, and a lighter player has the whole range in some tens of touches.
// Readings are given as their logarithm (sense.h). Pure.
// ============================================================================

class SelfTouch {
public:
  static constexpr float FINEST = 0.03f, FRESH = 0.05f;  // the lowest threshold; the first touch's, whose size nobody knows
  static constexpr float LEAST = 0.1f;                   // the smallest range
  static constexpr uint32_t STILL_MS = 10000;
  static constexpr float FULL_COUNT = 4.1e6f;  // the touch counter's end is 2^22 - 1
  static constexpr float CONDUCTS = 0.8f * MOST_OHMS;  // under it something conducts to GND
  static constexpr uint8_t KNOWN = 200;        // touches counted no further

  // What it has found, to be kept over a restart
  struct Found {
    Way way = Way::Touch;
    bool falls = false;
    float full = 0, hit = 0;  // the ranges of a hold and of a strike; 0: the way's own to start from
    uint8_t touches = 0;      // how many they are drawn from
  };

  void begin(const Found& f) {
    found_ = f;
    const Sensing s = sensingOf(f.way);
    if (!(found_.full > 0)) found_.full = s.full, found_.falls = s.falls, found_.touches = 0;
    if (!(found_.hit > 0)) found_.hit = 0.6f * found_.full;
    signal_.recalibrate();
    top_ = 0, ends_ = 0, conducts_ = bare_ = timed_ = false;
    settle();
  }

  const Found& found() const { return found_; }
  bool ready() const { return signal_.ready(); }
  bool open() const { return signal_.open(); }
  float amount() const { return signal_.amount(); }
  float pressure() const { return signal_.pressure(); }
  float velocity() const { return signal_.velocity(); }
  // The last touch drove the chip's touch count to its end
  bool conducts() const { return conducts_; }
  // Read by its resistance, and for STILL_MS nothing has conducted: the pin is deaf that way. Not where a touch is what
  // makes it conduct (a wet sponge, two contacts): that is learned (sense.h Learner), and rests open.
  bool bare() const { return bare_; }

  // A reading's logarithm; TouchEvents back
  uint8_t update(float v, uint32_t nowMs) {
    const bool wasOn = signal_.touched();
    if (!signal_.open()) rested_ = signal_.noise();
    const uint8_t ev = signal_.update(v, nowMs);
    if (!signal_.ready()) return 0;
    if (!timed_ || found_.way != Way::Resistance || v < std::log(CONDUCTS)) openSince_ = nowMs, timed_ = true;
    bare_ = (!found_.falls || !found_.touches) && nowMs - openSince_ >= STILL_MS;
    // (of a thing that conducts, the side isn't known before the first touch)
    if (!signal_.open() && !found_.touches && found_.way == Way::Resistance && -signal_.rise() > signal_.cfg.on * found_.full)
      found_.falls = signal_.cfg.falling = !found_.falls;  // (and the next reading opens it)
    if (signal_.open()) {
      if (!open_) open_ = true, top_ = 0, ends_ = 0, conducts_ = false, stillFrom(v, nowMs);
      top_ = std::max(top_, signal_.rise());
      if (found_.way == Way::Touch && v >= std::log(FULL_COUNT)) ends_ = std::min(ends_ + 1, 100);
      if (ends_ >= 3) conducts_ = true;
    }
    if (ev & TOUCH_ON) hit_ = top_;
    if (open_ && !signal_.open()) {
      open_ = false;
      if (ev & TOUCH_OFF) learn();
    } else if (open_ && still(v, nowMs)) {
      open_ = false;
      signal_.recalibrate();
      found_.touches = 0;  // (another thing hangs on it now: its range is found anew)
      settle();
      if (wasOn || ev & TOUCH_ON) return TOUCH_OFF;
    }
    return ev;
  }

private:
  TouchSignal signal_;
  Found found_;
  bool open_ = false, conducts_ = false, bare_ = false, timed_ = false;
  float top_ = 0, hit_ = 0;
  int ends_ = 0;
  float low_ = 0, high_ = 0, rested_ = 0;  // (the pin's wandering before the touch)
  uint32_t since_ = 0, openSince_ = 0;

  void settle() {
    TouchConfig& c = signal_.cfg;
    c = sense({found_.way, found_.falls, found_.full});
    c.on = (found_.touches ? std::min(LIGHT, std::max(FINEST, 0.1f * found_.full)) : FRESH) / c.fullRise;
    c.off = 0.6f * c.on;
    c.velocityFull = found_.hit / found_.full;
  }
  // `range` moved towards the `n`th touch's height
  static float towards(float range, float height, int n) {
    const float step = n == 0 ? 1.0f : height > range ? 0.5f : std::max(0.04f, 0.5f / static_cast<float>(n));
    return std::max(LEAST, range + step * (height - range));
  }
  void learn() {
    if (!conducts_) {  // (the counter's end says nothing of the range)
      found_.full = towards(found_.full, top_, found_.touches);
      found_.hit = std::min(found_.full, towards(found_.hit, hit_, found_.touches));
    }
    if (found_.touches < KNOWN) ++found_.touches;
    settle();
  }

  void stillFrom(float v, uint32_t nowMs) { low_ = high_ = v, since_ = nowMs; }
  // A hold without a hand's unrest for STILL_MS. (Of a resistance nobody can say: two contacts shut are as still.)
  bool still(float v, uint32_t nowMs) {
    if (found_.way == Way::Resistance || conducts_) return false;
    low_ = std::min(low_, v), high_ = std::max(high_, v);
    if (high_ - low_ > std::max(0.01f, 8 * rested_)) stillFrom(v, nowMs);
    return nowMs - since_ >= STILL_MS;
  }
};

}  // namespace mc::sig
