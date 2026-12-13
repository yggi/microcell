#pragma once
#include <cstdint>

namespace mc::sig {

// ============================================================================
// Gates and gestures: from a noisy level or a bouncing contact to clean events. Time is a
// millisecond count passed in (wrap-safe). Pure.
// ============================================================================

// A level to a gate with two thresholds, so a value hovering near one doesn't chatter.
struct Hysteresis {
  float on = 0.6f, off = 0.4f;
  bool state = false;

  // True when the gate changed.
  bool update(float x) {
    bool next = state ? x > off : x >= on;
    if (next == state) return false;
    state = next;
    return true;
  }
};

// A contact to a clean state: a change counts once it has held for `ms`.
struct Debounce {
  uint16_t ms = 5;
  bool state = false;
  bool candidate = false;
  uint32_t since = 0;

  void reset(bool s) { state = candidate = s; }
  // True when the state changed.
  bool update(bool raw, uint32_t nowMs) {
    if (raw != candidate) { candidate = raw; since = nowMs; }
    if (candidate != state && static_cast<uint32_t>(nowMs - since) >= ms) {
      state = candidate;
      return true;
    }
    return false;
  }
};

// What a press means. update() returns a mask of these.
enum Gesture : uint8_t {
  G_PRESS = 1 << 0,    // down (every press)
  G_RELEASE = 1 << 1,  // up (every release)
  G_TAP = 1 << 2,      // a short press; after `doubleMs` without a second one, when doubles are on
  G_DOUBLE = 1 << 3,   // two short presses within `doubleMs` (the second released)
  G_HOLD = 1 << 4,     // held `holdMs` (once a press; no tap follows)
  G_LONG = 1 << 5,     // held `longMs` (once a press, after G_HOLD)
};

struct GestureConfig {
  uint16_t holdMs = 400;
  uint16_t longMs = 1200;
  uint16_t doubleMs = 0;  // 0: no doubles, so a tap is reported on release without waiting
};

class Gestures {
public:
  GestureConfig cfg;

  bool pressed() const { return down; }
  uint32_t heldMs(uint32_t nowMs) const { return down ? static_cast<uint32_t>(nowMs - pressAt) : 0; }

  // Call every scan with the debounced state, not only on change: holds and pending taps are
  // timed here.
  uint8_t update(bool isDown, uint32_t nowMs) {
    uint8_t ev = 0;
    if (isDown && !down) {
      ev |= G_PRESS;
      down = true;
      pressAt = nowMs;
      holdFired = longFired = false;
      second = pendingTap && static_cast<uint32_t>(nowMs - releaseAt) <= cfg.doubleMs;
      if (pendingTap && !second) ev |= G_TAP;  // a late second press: the first was a tap
      pendingTap = false;
    } else if (!isDown && down) {
      ev |= G_RELEASE;
      down = false;
      if (!holdFired) {
        if (second) ev |= G_DOUBLE;
        else if (cfg.doubleMs == 0) ev |= G_TAP;
        else { pendingTap = true; releaseAt = nowMs; }
      }
      second = false;
    }
    if (down) {
      uint32_t held = static_cast<uint32_t>(nowMs - pressAt);
      if (!holdFired && held >= cfg.holdMs) { holdFired = true; ev |= G_HOLD; }
      if (!longFired && held >= cfg.longMs) { longFired = true; ev |= G_LONG; }
    } else if (pendingTap && static_cast<uint32_t>(nowMs - releaseAt) > cfg.doubleMs) {
      pendingTap = false;
      ev |= G_TAP;
    }
    return ev;
  }

private:
  bool down = false, holdFired = false, longFired = false, pendingTap = false, second = false;
  uint32_t pressAt = 0, releaseAt = 0;
};

}  // namespace mc::sig
