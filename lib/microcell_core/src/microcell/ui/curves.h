#pragma once
// The shapes a sound's controls make, to draw them as curves rather than numbers: a low-pass's
// response over frequency, an envelope's level over time, a vibrato's pitch over time. Each one a
// function of plain numbers; where it is drawn (pixels, dots, tiles) and which control is which
// number is the caller's. fifth's face (curve nodes) and cell-phone's DIALTONE pads draw these.
// Pure.
#include <cmath>

namespace mc::ui::curve {

// A two-pole low-pass's gain in dB at a frequency `octaves` above (+) or below (-) its cutoff,
// with resonance as its Q (0.7 flat, higher a peak at the cutoff).
inline float lowpassDb(float octaves, float q) {
  const float r = std::pow(2.0f, octaves);
  const float mag = 1.0f / std::sqrt((1 - r * r) * (1 - r * r) + (r / q) * (r / q));
  return 20.0f * std::log10(mag);
}

// An envelope's level (0 to 1) at time `t`: up in `attack`, down to `sustain` in `decay`, held
// until `gate` (0: no release, held for ever), then down to nothing in `release`; each fall an
// exponential that lands where its stage ends. Times in any one unit; a time of 0 is a step.
struct Envelope {
  float attack = 0, decay = 0, sustain = 1, release = 0, gate = 0;

  float at(float t) const {
    if (t < 0) return 0;
    if (t < gate || gate <= 0) return held(t);
    const float from = held(gate), u = t - gate;
    if (release <= 0) return 0;
    return u >= release ? 0 : from * fall(u / release);
  }
  // Where each stage ends: the peak, the end of the decay, the gate, the end of the release.
  float peakAt() const { return attack; }
  float decayEnd() const { return attack + decay; }
  float releaseEnd() const { return gate + release; }

private:
  // exp(-4x) scaled to reach exactly 0 at x = 1, so a stage ends where it says
  static float fall(float x) {
    if (x <= 0) return 1;
    if (x >= 1) return 0;
    static const float floor = std::exp(-4.0f);
    return (std::exp(-4.0f * x) - floor) / (1 - floor);
  }
  float held(float t) const {
    if (t < attack) return attack > 0 ? t / attack : 1;
    if (decay <= 0) return sustain;
    return sustain + (1 - sustain) * fall((t - attack) / decay);
  }
};

// A delayed vibrato's pitch (-1 to 1 of its depth) at time `t`: nothing until `delay`, then a sine
// of `rate` cycles per unit of time, faded in over `fade`.
inline float vibrato(float t, float delay, float rate, float fade = 0) {
  if (t < delay) return 0;
  const float u = t - delay;
  const float amount = fade > 0 && u < fade ? u / fade : 1;
  return amount * std::sin(6.2831853f * rate * u);
}

}  // namespace mc::ui::curve
