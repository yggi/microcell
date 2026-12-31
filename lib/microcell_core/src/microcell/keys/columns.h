#pragma once
// A touch surface's columns: the notes of a scale side by side, low to high, from the root of an
// octave to a root one or more octaves up. As many octaves as keep a column a finger wide: at most
// COLUMNS_MAX columns, so one octave chromatic, two of a seven-note scale, three of a five-note one. Pure.
#include <cstdint>
#include "../scales.h"

namespace mc::keys {

static constexpr uint8_t COLUMNS_MAX = 16;

struct Columns {
  uint8_t count = 0;
  uint8_t notes[COLUMNS_MAX] = {};
};

// The most octaves of a scale that fit.
inline uint8_t octavesFit(mc::ScaleType scale) {
  const uint8_t i = static_cast<uint8_t>(scale);
  const uint16_t mask = mc::music::SCALE_MASKS[i < static_cast<uint8_t>(mc::ScaleType::Count) ? i : 0];
  uint8_t per = 0;
  for (uint8_t b = 0; b < 12; ++b) per += (mask >> b) & 1u;
  const uint8_t fit = static_cast<uint8_t>((COLUMNS_MAX - 1) / per);
  return fit ? fit : 1;
}

// `octave` as note names have it (3: from C3 with a root of C).
inline Columns scaleColumns(uint8_t octave, uint8_t root, mc::ScaleType scale, uint8_t octaves) {
  Columns c;
  const uint8_t i = static_cast<uint8_t>(scale);
  const uint16_t mask = mc::music::SCALE_MASKS[i < static_cast<uint8_t>(mc::ScaleType::Count) ? i : 0];
  const uint8_t fit = octavesFit(scale);
  if (octaves > fit) octaves = fit;
  if (!octaves) octaves = 1;
  const int low = (octave + 1) * 12 + root % 12;
  for (int k = 0; k <= 12 * octaves && low + k <= 127 && c.count < COLUMNS_MAX; ++k)
    if ((mask >> (k % 12)) & 1u) c.notes[c.count++] = static_cast<uint8_t>(low + k);
  return c;
}

}  // namespace mc::keys
