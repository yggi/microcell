#pragma once
#include <cmath>
#include <cstdint>

#include "calibrate.h"
#include "smooth.h"

namespace mc::sig {

// ============================================================================
// An antenna: a capacitive pin with a wire, foil or a metal part on it, read as how near a hand
// is, 0 (nothing near) .. 1 (touching it), continuously, for a theremin-like control. The same
// touch counts as TouchSignal's pads, read the other way: no gate, no strike, the approach is the
// signal.
//
// The baseline is the reading with nothing near: measured at start (the first `settleScans`
// readings, hands away), then following slow drift only while nothing is near (a hand held still
// is not taken for drift), and falling fast when the reading goes past it the other way. The
// rise over the baseline is taken as a fraction of a touch's rise, which is learned (it starts at
// `touchRatio` of the baseline and grows to the largest rise seen). Coupling grows steeply as the
// hand closes in (about one over the distance), so the fraction is square-rooted to spread the
// far part of the range; under `deadband` it reads 0. The ESP32-S3's counts rise with touch; the
// original ESP32's fall (`falling`). Pure: the device reads the counts and passes the time.
// ============================================================================

struct ProximityConfig {
  float touchRatio = 0.10f;   // first guess of a touch's rise, as a fraction of the baseline
  float deadband = 0.15f;     // closeness under this (after the root: a rise of 2% of a touch) reads 0: noise
  float smoothS = 0.02f;      // closeness smoothing time constant
  float driftS = 20.0f;       // baseline time constant while nothing is near
  float dropS = 0.3f;         // baseline time constant when the reading passes it the other way
  uint16_t settleScans = 32;  // readings averaged into the first baseline
  bool falling = false;
};

class Proximity {
public:
  ProximityConfig cfg;

  void recalibrate() { settled = 0, sum = 0, full = 0, out.reset(0), value = 0; }

  bool ready() const { return settled >= cfg.settleScans && cfg.settleScans > 0; }
  // How near, 0..1, smoothed.
  float closeness() const { return value; }
  bool near() const { return value > 0; }
  float baseline() const { return base; }
  float touchRise() const { return full; }

  float update(float raw, uint32_t nowMs) {
    const float dt = primedTime ? static_cast<float>(static_cast<uint32_t>(nowMs - lastMs)) * 0.001f : 0.0f;
    lastMs = nowMs, primedTime = true;
    if (!ready()) {
      sum += raw;
      if (++settled >= cfg.settleScans) {
        base = sum / (cfg.settleScans ? cfg.settleScans : 1);
        full = std::fabs(base) * cfg.touchRatio;
        if (full <= 0) full = 1;
      }
      return value = 0;
    }
    const float rise = cfg.falling ? base - raw : raw - base;
    if (rise > full) full = rise;  // a firmer touch than any yet: the range grows
    float c = rise > 0 ? std::sqrt(rise / full) : 0.0f;
    c = c <= cfg.deadband ? 0.0f : (c - cfg.deadband) / (1.0f - cfg.deadband);
    if (rise < 0) base += towards(raw - base, dt, cfg.dropS);           // drifted the other way
    else if (c <= 0) base += towards(raw - base, dt, cfg.driftS);       // nothing near: slow drift
    out.tau = cfg.smoothS;
    out.step(clamp01(c), dt);
    value = out.y < 0.001f ? 0.0f : out.y;
    return value;
  }

private:
  static float towards(float diff, float dt, float tau) {
    if (tau <= 0 || dt <= 0) return diff;
    return diff * (1.0f - std::exp(-dt / tau));
  }

  uint16_t settled = 0;
  float sum = 0, base = 0, full = 0, value = 0;
  bool primedTime = false;
  uint32_t lastMs = 0;
  OnePole out;
};

}  // namespace mc::sig
