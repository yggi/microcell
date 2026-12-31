#pragma once
#include <cstdint>

namespace mc::chip {

// ============================================================================
// One chip voice's oscillator, at audio rate and in integers only (the ESP32-C3 has no FPU).
// A sample is 12 bits, -2048..2047. Pulse and saw are box-integrated over the sample where an
// edge falls inside it, which takes the worst aliasing off high notes at the cost of a division
// on edge samples only; triangle and wavetable stay stepped (4 bits) because that is their sound.
// ============================================================================

// The chip's rate, a build's constant: 32 kHz where it is heard alone (ChipCell's PDM), else the rate of the stage it
// plays on (fifth's 48 kHz, MC_CHIP_RATE=48000). Everything that moves is worked out from it.
#ifndef MC_CHIP_RATE
#define MC_CHIP_RATE 32000
#endif
static constexpr uint32_t SAMPLE_RATE = MC_CHIP_RATE;

enum Wave : uint8_t { PULSE = 0, TRIANGLE, SAW, WAVETABLE, NOISE, NOISE_SHORT, WAVE_COUNT };
enum ModMode : uint8_t { MOD_OFF = 0, MOD_RING, MOD_SYNC, MOD_XOR, MOD_COUNT };

static constexpr uint8_t WAVETABLE_COUNT = 8;

// 32 steps of 4 bits each, as a Game Boy wave channel or a Namco WSG holds them.
inline const uint8_t* wavetable(uint8_t i) {
  static const uint8_t T[WAVETABLE_COUNT][32] = {
    {8, 9, 10, 12, 13, 14, 14, 15, 15, 15, 14, 14, 13, 12, 10, 9, 8, 6, 5, 3, 2, 1, 1, 0, 0, 0, 1, 1, 2, 3, 5, 6},       // Sine
    {8, 10, 12, 13, 14, 15, 15, 14, 14, 12, 11, 10, 9, 8, 8, 8, 8, 7, 7, 7, 6, 5, 4, 3, 2, 1, 0, 0, 1, 2, 3, 5},        // Soft bass
    {8, 11, 14, 15, 15, 14, 12, 11, 11, 11, 11, 11, 10, 9, 8, 8, 8, 7, 7, 6, 5, 4, 4, 4, 4, 4, 3, 1, 0, 0, 1, 4},       // Organ
    {12, 13, 14, 14, 13, 11, 9, 8, 7, 7, 8, 9, 11, 11, 11, 9, 8, 6, 4, 4, 4, 6, 7, 8, 8, 7, 6, 4, 2, 1, 1, 2},          // Buzz
    {8, 12, 15, 14, 13, 11, 11, 11, 12, 11, 11, 11, 13, 14, 15, 12, 8, 3, 0, 1, 2, 4, 4, 4, 3, 4, 4, 4, 2, 1, 0, 3},    // Hollow
    {8, 12, 14, 13, 11, 10, 9, 10, 11, 10, 10, 9, 10, 11, 11, 10, 8, 5, 4, 4, 5, 6, 5, 3, 3, 3, 5, 6, 6, 5, 4, 5},      // Vox
    {15, 15, 15, 15, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 15, 15, 15, 15, 15, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0},         // Double pulse
    {10, 13, 12, 9, 8, 10, 10, 9, 8, 11, 15, 15, 12, 10, 10, 9, 5, 2, 3, 6, 7, 5, 5, 6, 7, 4, 0, 0, 3, 5, 5, 6},        // Bell
  };
  return T[i < WAVETABLE_COUNT ? i : 0];
}

// The noise registers, as the NES APU's: 15 bits, fed back from bit 0 xor bit 1 (long, 32767
// steps of hiss) or bit 0 xor bit 6 (short, a 93-step loop that sounds as a metallic note).
inline uint16_t lfsrStep(uint16_t r, bool shortMode) {
  const uint16_t fb = (r ^ (r >> (shortMode ? 6 : 1))) & 1u;
  return static_cast<uint16_t>((r >> 1) | (fb << 14));
}

// Steps of the short register per cycle of its note, and of the long one per "note": the long
// register's clock is 32 times the note so that its pitch colours the hiss.
static constexpr uint32_t NOISE_SHORT_STEPS = 93;
static constexpr uint32_t NOISE_LONG_STEPS = 32;

struct Osc {
  uint32_t phase = 0, inc = 0;       // main oscillator
  uint32_t modPhase = 0, modInc = 0; // the ring/sync/xor partner
  uint32_t duty = 0x40000000u;       // pulse width as a phase threshold
  uint32_t noiseAcc = 0;             // noise clock, 16.16 steps per sample
  uint32_t noiseInc = 0;
  uint16_t lfsr = 0x7FFF;
  int16_t noiseOut = 2047;
  uint8_t wave = PULSE;
  uint8_t mod = MOD_OFF;
  const uint8_t* table = wavetable(0);

  int32_t next() {
    const uint32_t p = phase;
    uint32_t q = p + inc;
    bool synced = false;
    if (mod != MOD_OFF) {
      const uint32_t mp = modPhase;
      modPhase += modInc;
      if (mod == MOD_SYNC && modPhase < mp) { q = 0; synced = true; }
    }
    phase = q;

    int32_t v;
    switch (wave) {
      case PULSE:     v = synced ? (q < duty ? 2047 : -2048) : pulse(p, inc, duty); break;
      case TRIANGLE: {
        const uint32_t i = p >> 27;
        v = static_cast<int32_t>((i < 16 ? 15 - i : i - 16) * 273) - 2048;
        break;
      }
      case SAW:       v = synced ? static_cast<int32_t>(q >> 20) - 2048 : saw(p, q); break;
      case WAVETABLE: v = static_cast<int32_t>(table[p >> 27]) * 273 - 2048; break;
      case NOISE:
      case NOISE_SHORT: v = noise(wave == NOISE_SHORT); break;
      default:        v = 0; break;
    }

    if (mod == MOD_RING) {
      if (modPhase & 0x80000000u) v = -v - 1;
    } else if (mod == MOD_XOR) {
      v = static_cast<int32_t>((static_cast<uint32_t>(v + 2048) ^ ((modPhase >> 20) & 0xF00u)) & 0xFFFu) - 2048;
    }
    return v;
  }

  // The pulse's mean over [p, p + inc): high from 0 up to the duty threshold, low after it.
  static int32_t pulse(uint32_t p, uint32_t inc, uint32_t duty) {
    const uint64_t a = p, b = static_cast<uint64_t>(p) + inc, d = duty;
    if (b <= d) return 2047;                                   // all high, no wrap
    if (a >= d && b <= 0x100000000ull) return -2048;           // all low, no wrap
    if (inc == 0) return a < d ? 2047 : -2048;
    uint64_t high = 0;
    if (a < d) high += (b < d ? b : d) - a;                   // the high part before the duty edge
    if (b > 0x100000000ull) {                                  // the next cycle's high part
      const uint64_t e = b - 0x100000000ull;
      high += e < d ? e : d;
    }
    return static_cast<int32_t>((high * 4095u) / inc) - 2048;
  }

  // The ramp's mean over the sample, exact across a wrap (in 20-bit phase to stay in 64 bits).
  static int32_t saw(uint32_t p, uint32_t q) {
    if (q >= p) return static_cast<int32_t>(((p >> 1) + (q >> 1)) >> 20) - 2048;
    const uint64_t p20 = p >> 12, q20 = q >> 12, top = 1u << 20;
    const uint64_t l1 = top - p20, l2 = q20;
    if (l1 + l2 == 0) return -2048;
    const uint64_t mean = (l1 * (p20 + top) / 2 + l2 * q20 / 2) / (l1 + l2);
    return static_cast<int32_t>(mean >> 8) - 2048;
  }

  int32_t noise(bool shortMode) {
    noiseAcc += noiseInc;
    uint32_t clocks = noiseAcc >> 16;
    noiseAcc &= 0xFFFFu;
    if (clocks == 0) return noiseOut;
    if (clocks > 64) clocks = 64;
    uint32_t ones = 0;
    for (uint32_t k = 0; k < clocks; ++k) {
      lfsr = lfsrStep(lfsr, shortMode);
      ones += lfsr & 1u;
    }
    noiseOut = static_cast<int16_t>(clocks == 1 ? (ones ? 2047 : -2048) : static_cast<int32_t>(ones * 4095u / clocks) - 2048);
    return noiseOut;
  }
};

} // namespace mc::chip
