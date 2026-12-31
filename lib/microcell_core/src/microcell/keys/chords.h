#pragma once
// Chords over a note of a scale, in the scale's own steps, so each fits the key: CHORD_ZONES of a kind,
// from the plainest to the fullest. A five-note scale takes its thirds from the major scale it lies in;
// a chromatic one has no key, so each note takes the chords of a dominant (major third, minor seventh). Pure.
#include <cstdint>
#include "../scales.h"

namespace mc::keys {

static constexpr uint8_t CHORD_NOTES = 5, CHORD_ZONES = 4;
enum class ChordKind : uint8_t { Thirds, Rich, Open, COUNT };

struct ChordShape {
  const char* name;
  uint8_t count;
  uint8_t steps[CHORD_NOTES];  // of the scale, from the note
};
inline constexpr ChordShape CHORDS[static_cast<uint8_t>(ChordKind::COUNT)][CHORD_ZONES] = {
  {{"note", 1, {0}}, {"5th", 2, {0, 4}}, {"triad", 3, {0, 2, 4}}, {"7th", 4, {0, 2, 4, 6}}},
  {{"triad", 3, {0, 2, 4}}, {"6th", 4, {0, 2, 4, 5}}, {"7th", 4, {0, 2, 4, 6}}, {"9th", 5, {0, 2, 4, 6, 8}}},
  {{"5th", 2, {0, 4}}, {"sus2", 3, {0, 1, 4}}, {"sus4", 3, {0, 3, 4}}, {"7sus4", 4, {0, 3, 4, 6}}},
};

// The notes of a chord on `note` into `out` (none past 127); how many.
inline uint8_t chordOn(uint8_t note, uint8_t root, mc::ScaleType scale, ChordKind kind, uint8_t zone, uint8_t out[CHORD_NOTES]) {
  const ChordShape& c = CHORDS[static_cast<uint8_t>(kind) % static_cast<uint8_t>(ChordKind::COUNT)][zone < CHORD_ZONES ? zone : CHORD_ZONES - 1];
  const bool keyless = scale == mc::ScaleType::Chromatic;
  const mc::ScaleType seven = keyless ? mc::ScaleType::Mixolydian : scale == mc::ScaleType::Pentatonic ? mc::ScaleType::Major : scale;
  const uint16_t mask = mc::music::SCALE_MASKS[static_cast<uint8_t>(seven)];
  const uint8_t from = static_cast<uint8_t>(keyless ? 0 : (note + 120 - root % 12) % 12);
  uint8_t n = 0, step = 0;
  for (uint8_t up = 0; up <= 24 && n < c.count; ++up) {
    if (up && !((mask >> ((from + up) % 12)) & 1u)) continue;
    if (step++ == c.steps[n]) {
      if (note + up > 127) break;
      out[n++] = static_cast<uint8_t>(note + up);
    }
  }
  return n;
}

}  // namespace mc::keys
