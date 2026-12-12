#pragma once
#include <cstdint>

#include "osc.h"

namespace mc::chip {

// ============================================================================
// chip_rhythm's hits: one-shot scripts over one voice, stepped by the frame clock as a game's
// sound driver steps its effects. A kit is eight drums on the General MIDI notes; the row of
// sound effects on 60..71 is the same in every kit, coloured by the engine's controls.
// ============================================================================

struct Hit {
  uint8_t wave;      // the first segment's wave
  int8_t note;       // its pitch (MIDI note)
  uint8_t wave2;     // the wave after `switchAt` frames (as `wave` for none)
  int8_t note2;      // the second segment's pitch
  uint8_t switchAt;  // frames of the first segment (0: no second)
  int8_t sweep;      // semitones the pitch starts away from the note, decaying (+ falls, - rises)
  uint8_t sweepTime; // frames to fall by e (exponential)
  int8_t slide;      // quarter semitones per frame, linear, for as long as the hit sounds
  uint8_t duty;      // pulse width in 1/256 (32 = 12.5 %, 64 = 25 %, 128 = 50 %)
  uint8_t hold;      // frames at full level
  uint8_t decay;     // frames from full to silence
  uint8_t arp;       // a HIT_ARPS pattern, 0 none
  uint8_t arpSpeed;  // frames a step
  uint8_t repeat;    // retrigger every n frames (0 none)
  uint8_t repeats;   // retriggers
  uint8_t vib;       // vibrato depth in eighths of a semitone
  uint8_t vibFrames; // frames a vibrato cycle
  uint8_t mod;       // ModMode
  int8_t modPitch;   // semitones of the partner oscillator
};

struct HitArp {
  uint8_t len;
  bool loop;
  int8_t step[8];
};

static const HitArp HIT_ARPS[] = {
  {1, false, {0}},
  {2, false, {0, 5}},                      // coin: up a fourth
  {7, false, {0, 4, 7, 12, 16, 19, 24}},   // power-up: a major arpeggio over two octaves
  {5, false, {0, 7, 12, 19, 24}},          // extra life: fifths and octaves
  {2, true, {0, 12}},                      // alarm: octave toggle
  {4, false, {0, -2, -5, -9}},             // fall: a falling line
};

enum KitNote : uint8_t { K_KICK = 0, K_SNARE, K_CLAP, K_HAT, K_OPEN_HAT, K_LOW_TOM, K_HIGH_TOM, K_CRASH, KIT_HITS };

static constexpr uint8_t KIT_COUNT = 6;
static constexpr uint8_t SFX_FIRST_NOTE = 60;
static constexpr uint8_t SFX_COUNT = 12;

// The General MIDI drum notes, folded onto the kit's eight (-1: no drum).
inline int kitSlotFor(uint8_t note) {
  switch (note) {
    case 35: case 36:                     return K_KICK;
    case 37: case 38: case 40:            return K_SNARE;
    case 39:                              return K_CLAP;
    case 42: case 44:                     return K_HAT;
    case 46:                              return K_OPEN_HAT;
    case 41: case 43: case 45:            return K_LOW_TOM;
    case 47: case 48: case 50:            return K_HIGH_TOM;
    case 49: case 51: case 52: case 55: case 57: return K_CRASH;
    default:                              return -1;
  }
}

//  wave         note wave2        note2 sw  swp st sld duty hold dec arp sp rep n  vib vf mod       mp
static const Hit KITS[KIT_COUNT][KIT_HITS] = {
  { // NES: triangle kicks and toms, pulse-into-noise snare, long-noise hats
    {TRIANGLE,    33, TRIANGLE,    33, 0,  30, 2,  0, 128, 0, 10, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       55, NOISE,       84, 2,  12, 2,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       86, NOISE,       86, 0,   0, 1,  0, 128, 0,  6, 0, 1, 2, 3, 0, 0, MOD_OFF, 0},
    {NOISE,      110, NOISE,      110, 0,   0, 1,  0, 128, 0,  3, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,      108, NOISE,      108, 0,   0, 1,  0, 128, 2, 16, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {TRIANGLE,    43, TRIANGLE,    43, 0,   9, 5,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {TRIANGLE,    50, TRIANGLE,    50, 0,   9, 5,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       96, NOISE,       96, 0,   0, 1,  0, 128, 2, 45, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
  { // C64: a noise click into a triangle body, snare with a tone thump, filtered-sounding hats
    {NOISE,      100, TRIANGLE,    31, 1,  36, 3,  0, 128, 1, 11, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {TRIANGLE,    50, NOISE,       90, 1,  12, 1,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       88, NOISE,       88, 0,   0, 1,  0, 128, 0,  7, 0, 1, 2, 3, 0, 0, MOD_OFF, 0},
    {NOISE,      112, NOISE,      112, 0,   0, 1,  0, 128, 0,  2, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,      110, NOISE,      110, 0,   0, 1,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       41, PULSE,       41, 0,  12, 4,  0, 100, 1, 16, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       48, PULSE,       48, 0,  12, 4,  0, 100, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       94, NOISE,       94, 0,   0, 1, -1, 128, 3, 50, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
  { // Arcade: pulse kicks, metallic short-noise snare and hats, saw toms
    {PULSE,       31, PULSE,       31, 0,  24, 2,  0,  64, 0,  8, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT, 62, NOISE,       88, 1,   7, 2,  0, 128, 1, 10, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       84, NOISE,       84, 0,   0, 1,  0, 128, 0,  5, 0, 1, 2, 3, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT, 98, NOISE_SHORT, 98, 0,   0, 1,  0, 128, 0,  3, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT, 96, NOISE_SHORT, 96, 0,   0, 1,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {SAW,         40, SAW,         40, 0,  12, 4,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {SAW,         47, SAW,         47, 0,  12, 4,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       90, NOISE,       90, 0,   6, 6,  0, 128, 2, 40, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
  { // Sci-Fi: laser kick, ring-mod clang snare, xor hats, an explosion for a crash
    {PULSE,       36, PULSE,       36, 0,  36, 6,  0,  32, 0, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       64, PULSE,       64, 0,   5, 3,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_RING, 6},
    {SAW,         84, SAW,         84, 0,  24, 2,  0, 128, 0,  6, 0, 1, 2, 3, 0, 0, MOD_RING, 5},
    {PULSE,      100, PULSE,      100, 0,   0, 1,  0, 128, 0,  3, 0, 1, 0, 0, 0, 0, MOD_XOR, 7},
    {PULSE,       98, PULSE,       98, 0,   0, 1,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_XOR, 7},
    {TRIANGLE,    45, TRIANGLE,    45, 0, -12, 4,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {TRIANGLE,    52, TRIANGLE,    52, 0, -12, 4,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       74, NOISE,       74, 0,  12, 20, -2, 128, 2, 50, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
  { // Beeper: one bit, square kicks and toms, short-noise everything else
    {PULSE,       36, PULSE,       36, 0,  30, 3,  0, 128, 0,  7, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT, 74, NOISE_SHORT, 74, 0,   0, 1,  0, 128, 1,  8, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT, 80, NOISE_SHORT, 80, 0,   0, 1,  0, 128, 0,  4, 0, 1, 2, 3, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT,104, NOISE_SHORT,104, 0,   0, 1,  0, 128, 0,  2, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE_SHORT,100, NOISE_SHORT,100, 0,   0, 1,  0, 128, 1,  9, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       45, PULSE,       45, 0,  12, 4,  0, 128, 0, 10, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {PULSE,       52, PULSE,       52, 0,  12, 4,  0, 128, 0,  9, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       92, NOISE,       92, 0,   0, 1,  0, 128, 1, 24, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
  { // Amiga crunch: saw and wavetable bodies, long noise, heard through the rhythm crush
    {SAW,         31, SAW,         31, 0,  24, 3,  0, 128, 1, 12, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {SAW,         57, NOISE,       86, 2,   7, 2,  0, 128, 1, 15, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       84, NOISE,       84, 0,   0, 1,  0, 128, 0,  6, 0, 1, 2, 3, 0, 0, MOD_OFF, 0},
    {NOISE,      106, NOISE,      106, 0,   0, 1,  0, 128, 0,  3, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,      104, NOISE,      104, 0,   0, 1,  0, 128, 2, 18, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {WAVETABLE,   43, WAVETABLE,   43, 0,  10, 5,  0, 128, 1, 16, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {WAVETABLE,   50, WAVETABLE,   50, 0,  10, 5,  0, 128, 1, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
    {NOISE,       92, NOISE,       92, 0,   0, 1, -1, 128, 3, 55, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  },
};

// Notes 60..71: laser, explosion, coin, jump, power-up, extra life, machine gun, alarm, hit, zap,
// teleport, game over.
static const Hit SFX[SFX_COUNT] = {
  {PULSE,       84, PULSE,       84, 0,  24, 8, -4,  64, 0, 14, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  {NOISE,       72, NOISE,       72, 0,  12, 20, -2, 128, 4, 50, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  {PULSE,       83, PULSE,       83, 0,   0, 1,  0, 128, 8, 24, 1, 4, 0, 0, 0, 0, MOD_OFF, 0},
  {PULSE,       60, PULSE,       60, 0, -12, 10, 4,  64, 4, 16, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  {PULSE,       60, PULSE,       60, 0,   0, 1,  0,  64, 14, 30, 2, 2, 0, 0, 0, 0, MOD_OFF, 0},
  {PULSE,       72, PULSE,       72, 0,   0, 1,  0, 128, 20, 12, 3, 4, 0, 0, 0, 0, MOD_OFF, 0},
  {NOISE,       80, NOISE,       80, 0,  12, 2,  0, 128, 0,  4, 0, 1, 5, 6, 0, 0, MOD_OFF, 0},
  {PULSE,       76, PULSE,       76, 0,   0, 1,  0, 128, 40, 6, 4, 8, 0, 0, 0, 0, MOD_OFF, 0},
  {NOISE_SHORT, 70, NOISE_SHORT, 70, 0,  12, 2,  0, 128, 0,  8, 0, 1, 0, 0, 0, 0, MOD_OFF, 0},
  {SAW,         96, SAW,         96, 0,  36, 3,  0, 128, 0, 10, 0, 1, 0, 0, 0, 0, MOD_RING, 5},
  {TRIANGLE,    60, TRIANGLE,    60, 0,   0, 1,  3, 128, 30, 20, 0, 1, 0, 0, 24, 4, MOD_OFF, 0},
  {PULSE,       67, PULSE,       67, 0,   0, 1, -1,  32, 60, 30, 5, 12, 0, 0, 4, 6, MOD_OFF, 0},
};

inline const Hit* hitFor(uint8_t kit, uint8_t note) {
  if (note >= SFX_FIRST_NOTE && note < SFX_FIRST_NOTE + SFX_COUNT) return &SFX[note - SFX_FIRST_NOTE];
  const int k = kitSlotFor(note);
  if (k < 0) return nullptr;
  return &KITS[kit < KIT_COUNT ? kit : 0][k];
}

} // namespace mc::chip
