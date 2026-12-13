#pragma once
#include <cmath>
#include <cstdint>

#include "calibrate.h"
#include "curve.h"
#include "gesture.h"
#include "quantize.h"
#include "smooth.h"

namespace mc::sig {

// ============================================================================
// One continuous input's chain: calibrate -> smooth -> curve -> (steps). A pot, a fader, a
// joystick axis, an FSR. Smoothing works on the calibrated value, so its settings mean the same
// for every input. update() says whether the value moved enough to be worth sending, so a
// resting pot sends nothing. Pure.
// ============================================================================

enum Smoothing : uint8_t { SMOOTH_NONE = 0, SMOOTH_ONE_POLE, SMOOTH_ONE_EURO, SMOOTH_COUNT };

struct AxisConfig {
  Calibration cal;
  Smoothing smoothing = SMOOTH_ONE_EURO;
  float tauS = 0.010f;          // one-pole time constant
  OneEuroParams euro;           // 1€ settings
  Curve curve = CURVE_LIN;
  float curveAmount = 0.0f;
  uint8_t steps = 0;            // 0: continuous; 2+: a stepped value (patch, octave, mode)
  float stepHysteresis = 0.25f;
  float changeEps = 1.0f / 512; // the least change reported (a 14-bit NRPN is 1/16384)
};

class Axis {
public:
  AxisConfig cfg;

  bool bipolar() const { return cfg.cal.centered; }
  float value() const { return out; }          // 0..1, or -1..1 when centred
  int step() const { return stepper.current; }  // with cfg.steps, else -1

  void reset() { primedTime = false; pole.primed = false; euro.primed = false; stepper.reset(); sent = NAN; }

  // True when the value (or the step) changed by more than changeEps since the last true.
  bool update(float raw, uint32_t nowMs) {
    float dt = primedTime ? static_cast<float>(static_cast<uint32_t>(nowMs - lastMs)) * 0.001f : 0.0f;
    lastMs = nowMs;
    primedTime = true;

    float x = cfg.cal.apply(raw);
    switch (cfg.smoothing) {
      case SMOOTH_ONE_POLE: pole.tau = cfg.tauS; x = pole.step(x, dt); break;
      case SMOOTH_ONE_EURO: euro.p = cfg.euro; x = euro.step(x, dt); break;
      default: break;
    }
    // Smoothing approaches the ends without reaching them; snap the last trace of the way.
    float snap = cfg.changeEps * 0.5f;
    if (std::fabs(x) < snap) x = 0.0f;
    if (x > 1.0f - snap) x = 1.0f;
    if (x < -1.0f + snap) x = -1.0f;
    out = bipolar() ? shapeBipolar(x, cfg.curve, cfg.curveAmount) : shape(x, cfg.curve, cfg.curveAmount);

    if (cfg.steps >= 2) {
      stepper.count = cfg.steps;
      stepper.hysteresis = cfg.stepHysteresis;
      int before = stepper.current;
      int s = stepper.step(bipolar() ? (out + 1.0f) * 0.5f : out);
      return s != before;
    }
    if (std::isnan(sent) || std::fabs(out - sent) >= cfg.changeEps || ((out == 0.0f || std::fabs(out) == 1.0f) && out != sent)) {
      sent = out;
      return true;
    }
    return false;
  }

private:
  OnePole pole;
  OneEuro euro;
  Steps stepper;
  float out = 0.0f, sent = NAN;
  uint32_t lastMs = 0;
  bool primedTime = false;
};

// A ribbon (a membrane potentiometer) or any position sensor with a separate pressure read:
// position counts only while pressed, jumps (no glide from the last touch) when a press starts,
// and holds where it was let go.
class Ribbon {
public:
  Axis position;
  Hysteresis gate{0.10f, 0.05f, false};

  bool pressed() const { return gate.state; }
  float value() const { return held; }

  // `pressure` is already normalized (0..1). Returns a mask of 1 (moved), 2 (pressed),
  // 4 (released).
  uint8_t update(float rawPosition, float pressure, uint32_t nowMs) {
    uint8_t ev = 0;
    if (gate.update(pressure)) {
      ev |= gate.state ? 2 : 4;
      if (gate.state) position.reset();
    }
    if (gate.state && position.update(rawPosition, nowMs)) {
      held = position.value();
      ev |= 1;
    }
    return ev;
  }

private:
  float held = 0.0f;
};

}  // namespace mc::sig
