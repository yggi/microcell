#pragma once
#include <cmath>
#include <cstdint>

namespace mc::sig {

// ============================================================================
// Smoothing. Time is passed in (seconds since the last sample), so a filter behaves the same at
// any scan rate and in tests. Pure.
//
//   OnePole  an exponential moving average with a time constant: steady, adds lag.
//   OneEuro  the "1€ filter" (Casiez, Roussel, Vogel, CHI 2012): a one-pole whose cutoff rises
//            with the signal's speed, so a held control is still and a moved one follows without
//            lag. For a normalized signal (0..1), speed is in ranges per second.
// ============================================================================

static constexpr float TWO_PI_F = 6.28318530718f;

struct OnePole {
  float tau = 0.010f;  // seconds; 0 passes the input through
  float y = 0.0f;
  bool primed = false;

  void reset(float v) { y = v; primed = true; }
  float step(float x, float dt) {
    if (!primed || tau <= 0.0f) { reset(x); return y; }
    if (dt <= 0.0f) return y;
    float a = 1.0f - std::exp(-dt / tau);
    y += a * (x - y);
    return y;
  }
};

struct OneEuroParams {
  float minCutoff = 1.0f;  // Hz: the cutoff when still (lower: steadier, more lag at rest)
  float beta = 4.0f;       // how fast the cutoff rises with speed (higher: less lag when moved)
  float dCutoff = 1.0f;    // Hz: the cutoff of the speed estimate
};

struct OneEuro {
  OneEuroParams p;
  float x = 0.0f, dx = 0.0f;
  bool primed = false;

  static float alpha(float cutoff, float dt) {
    float tau = 1.0f / (TWO_PI_F * cutoff);
    return 1.0f / (1.0f + tau / dt);
  }
  void reset(float v) { x = v; dx = 0.0f; primed = true; }
  float step(float v, float dt) {
    if (!primed) { reset(v); return x; }
    if (dt <= 0.0f) return x;
    float rawDx = (v - x) / dt;
    dx += alpha(p.dCutoff, dt) * (rawDx - dx);
    float cutoff = p.minCutoff + p.beta * std::fabs(dx);
    x += alpha(cutoff, dt) * (v - x);
    return x;
  }
};

}  // namespace mc::sig
