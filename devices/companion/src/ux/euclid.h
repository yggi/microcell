#pragma once
#include <cstdint>

// Pure Euclidean rhythm generator (no Arduino deps, natively unit-tested).
namespace ux {

// Downbeat-first Bresenham distribution of `pulses` over `steps`, rotated right by `rotation`.
// Returns a bitmask (bit i = step i). E(4,16) -> steps 0,4,8,12; E(3,8) -> 0,3,6 (tresillo).
inline uint32_t euclidMask(uint8_t steps, uint8_t pulses, uint8_t rotation) {
  if (steps == 0) return 0;
  if (steps > 32) steps = 32;
  if (pulses > steps) pulses = steps;
  if (pulses == 0) return 0;
  uint8_t rot = rotation % steps;
  uint32_t mask = 0;
  int bucket = steps - pulses;
  for (uint8_t i = 0; i < steps; ++i) {
    bucket += pulses;
    if (bucket >= steps) {
      bucket -= steps;
      mask |= (1UL << ((i + rot) % steps));
    }
  }
  return mask;
}

// Deterministic accent velocities for the hits of a pattern: the first hit is always accented,
// the others are accented ~1 in 4 depending on `seed`, the rest play `accentVel - 25` (min 35).
inline uint8_t euclidVelocity(uint8_t hitOrdinal, uint8_t accentVel, uint32_t& rng) {
  rng = rng * 1664525U + 1013904223U;
  bool accent = (hitOrdinal == 0) || ((rng >> 24) & 3U) == 0;
  if (accent) return accentVel;
  int soft = static_cast<int>(accentVel) - 25;
  return static_cast<uint8_t>(soft < 35 ? 35 : soft);
}

inline uint32_t euclidSeed(uint8_t seed) { return static_cast<uint32_t>(seed) * 2654435761U + 17U; }

} // namespace ux
