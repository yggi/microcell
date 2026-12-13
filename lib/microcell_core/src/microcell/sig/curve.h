#pragma once
#include <cmath>
#include <cstdint>

#include "calibrate.h"

namespace mc::sig {

// ============================================================================
// Response curves over 0..1 (or -1..1, shaped by magnitude so they stay symmetric). `amount`
// 0..1 is how strong the bend is; 0 is linear for every curve. All pass through 0 and 1. Pure.
//
//   EXP  slow start, fast end: fine control at the low end (volume, cutoff, pressure)
//   LOG  fast start, slow end: the inverse
//   S    flat at both ends, steep in the middle: a joystick that rests gently at the centre
// ============================================================================

enum Curve : uint8_t { CURVE_LIN = 0, CURVE_EXP, CURVE_LOG, CURVE_S, CURVE_COUNT };

inline float expCurve(float x, float amount) {
  float k = amount * 6.0f;
  if (k < 1e-3f) return x;
  return (std::exp(k * x) - 1.0f) / (std::exp(k) - 1.0f);
}

inline float shape(float x, Curve c, float amount) {
  x = clamp01(x);
  amount = clamp01(amount);
  switch (c) {
    case CURVE_EXP: return expCurve(x, amount);
    case CURVE_LOG: return 1.0f - expCurve(1.0f - x, amount);
    case CURVE_S: {
      float p = 1.0f + amount * 3.0f;
      return x < 0.5f ? 0.5f * std::pow(2.0f * x, p) : 1.0f - 0.5f * std::pow(2.0f * (1.0f - x), p);
    }
    default: return x;
  }
}

inline float shapeBipolar(float x, Curve c, float amount) {
  return x < 0.0f ? -shape(-x, c, amount) : shape(x, c, amount);
}

}  // namespace mc::sig
