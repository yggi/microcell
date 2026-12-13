#pragma once
#include <cstdint>

namespace mc::sig {

// ============================================================================
// Calibration: a raw reading (ADC counts, touch counts, anything) to a normalized value.
//
//   unipolar  lo..hi -> 0..1            (a pot, a fader, a pressure sensor)
//   centred   lo..center..hi -> -1..1   (a joystick axis, a pitch-bend wheel: each half scaled
//                                        on its own, so an off-centre rest point still reads 0)
//
// The deadzone is a fraction of the travel that reads as rest (0, or the centre) and the rest of
// the travel is stretched to fill the range, so there is no jump at its edge. Pure.
// ============================================================================

inline float clamp(float x, float lo, float hi) { return x < lo ? lo : (x > hi ? hi : x); }
inline float clamp01(float x) { return clamp(x, 0.0f, 1.0f); }

struct Calibration {
  float lo = 0.0f;         // raw at one end (need not be below hi: a reversed pot just reads reversed)
  float hi = 1.0f;         // raw at the other end
  float center = 0.5f;     // raw at rest, when centred
  bool centered = false;   // bipolar about `center`
  float deadzone = 0.0f;   // 0..0.5: fraction of the travel (of each half, when centred) read as rest
  bool invert = false;

  float apply(float raw) const {
    if (!centered) {
      float span = hi - lo;
      if (span == 0.0f) return 0.0f;
      float t = clamp01((raw - lo) / span);
      if (invert) t = 1.0f - t;
      return stretch(t);
    }
    float t;
    float up = hi - center, down = center - lo;
    float d = raw - center;
    // Which half a reading is in depends on the direction of the axis (hi may be below lo).
    if ((d >= 0.0f) == (up >= 0.0f)) t = up == 0.0f ? 0.0f : clamp01(d / up);
    else t = down == 0.0f ? 0.0f : -clamp01(-d / down);
    if (invert) t = -t;
    return t < 0.0f ? -stretch(-t) : stretch(t);
  }

private:
  float stretch(float t) const {
    float dz = clamp(deadzone, 0.0f, 0.5f);
    if (t <= dz) return 0.0f;
    return (t - dz) / (1.0f - dz);
  }
};

// Learns a calibration from use: move the control through its whole travel, let it rest, done.
struct RangeLearner {
  float lo = 0.0f, hi = 0.0f, rest = 0.0f;
  uint32_t seen = 0;

  void reset() { seen = 0; }
  void learn(float raw) {
    if (seen++ == 0) { lo = hi = rest = raw; return; }
    if (raw < lo) lo = raw;
    if (raw > hi) hi = raw;
  }
  void captureRest(float raw) { rest = raw; }

  // `margin` (a fraction of the span) is cut from each end so the ends are reached reliably.
  Calibration result(const Calibration& base, float margin = 0.02f) const {
    Calibration c = base;
    if (seen < 2 || hi <= lo) return c;
    float m = (hi - lo) * clamp(margin, 0.0f, 0.25f);
    bool reversed = base.hi < base.lo;
    c.lo = reversed ? hi - m : lo + m;
    c.hi = reversed ? lo + m : hi - m;
    if (base.centered) c.center = rest;
    return c;
  }
};

}  // namespace mc::sig
