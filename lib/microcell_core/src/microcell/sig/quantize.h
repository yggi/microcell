#pragma once
#include <cstdint>

#include "calibrate.h"

namespace mc::sig {

// ============================================================================
// Quantizing: a continuous value to steps, and steps to notes. Pure.
// ============================================================================

// 0..1 to one of `count` steps, with hysteresis: the step changes only once the value is
// `hysteresis` (a fraction of a step's width) past the edge, so a pot resting on a boundary
// doesn't flicker between two patches.
struct Steps {
  uint8_t count = 8;
  float hysteresis = 0.25f;
  int current = -1;

  void reset() { current = -1; }
  int step(float x) {
    if (count < 2) return current = 0;
    x = clamp01(x);
    float w = 1.0f / count;
    int raw = static_cast<int>(x / w);
    if (raw >= count) raw = count - 1;
    if (current < 0 || raw == current) return current = raw;
    float lo = static_cast<float>(current) * w - hysteresis * w;
    float hi = static_cast<float>(current + 1) * w + hysteresis * w;
    if (x < lo || x > hi) current = raw;
    return current;
  }
};

// The note at scale degree `degree` above `root` (negative degrees go below it), for a scale
// given as a 12-bit mask of pitch classes above the root (bit 0 the root itself; the masks of
// scales.h). Five pads on a pentatonic mask play five notes that can't clash.
inline int degreeNote(int degree, int root, uint16_t mask) {
  mask &= 0x0FFF;
  if (mask == 0) mask = 0x0FFF;
  int perOctave = 0;
  for (int i = 0; i < 12; ++i) perOctave += (mask >> i) & 1;
  int oct = degree >= 0 ? degree / perOctave : -((-degree + perOctave - 1) / perOctave);
  int idx = degree - oct * perOctave;  // 0..perOctave-1
  int pc = 0;
  for (int i = 0; i < 12; ++i) {
    if (!((mask >> i) & 1)) continue;
    if (idx-- == 0) { pc = i; break; }
  }
  return root + oct * 12 + pc;
}

inline uint8_t clampNote(int n) { return static_cast<uint8_t>(n < 0 ? 0 : (n > 127 ? 127 : n)); }

}  // namespace mc::sig
