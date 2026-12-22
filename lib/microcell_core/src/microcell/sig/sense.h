#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "touch.h"

namespace mc::sig {

// ============================================================================
// A bare pin with anything wired to it, read one of three ways that need no added part:
//
//   Touch       the chip's touch channel: foil, fruit, a wire, a hand coming near
//   Charge      the time the pin's own pull-up takes to fill it: large metal things, long cables
//   Resistance  the pull-up as half of a voltage divider: pressure and light sensors, two bare contacts
//
// All three readings are used by their logarithm. A touch multiplies them (on one bare pin by 1.1 to 11 times, protocell's
// runs of 2026-12-22), so the light touch and the firm one are both well apart from rest, and a threshold is a ratio
// whatever the unit. sense() then sets a TouchSignal up for one: a gate, a strike, a pressure, an amount.
//
// The Learner finds the way that fits: each reads the pin at rest, then while it is touched, and the clearest is kept.
// in/sense_pin.h does the reading. Pure.
// ============================================================================

enum class Way : uint8_t { Touch = 0, Charge, Resistance };
static constexpr int WAYS = 3;

// How a pin is read: its way, whether a touch lowers the reading, and how far a full one moves its logarithm
struct Sensing {
  Way way = Way::Touch;
  bool falls = false;
  float full = 1.8f;
};

// What to start from, unlearned
inline Sensing sensingOf(Way way) {
  switch (way) {
    case Way::Charge: return {way, false, 1.0f};
    case Way::Resistance: return {way, true, 1.6f};
    default: return {Way::Touch, false, 1.8f};  // (six times the count at rest: a finger flat on a pin)
  }
}

// A light touch, whatever a full one is: a tenth more than at rest
static constexpr float LIGHT = 0.095f;

inline TouchConfig sense(const Sensing& s) {
  TouchConfig c;
  c.falling = s.falls;
  c.fullRise = s.full > 0.01f ? s.full : 0.01f;
  c.learnFull = false;  // (the range would grow past the light touches)
  c.on = std::min(0.3f, LIGHT / c.fullRise);
  c.off = 0.6f * c.on;
  c.strikeMs = 8;
  return c;
}

// ---- readings

static constexpr float PULL_UP = 45000;  // ohms, the chip's own by its datasheet; no two are alike, so a pin's reading only means something beside its reading at rest
static constexpr float SUPPLY_MV = 3300;
static constexpr float MOST_OHMS = 300000;  // above it the pull-up says nothing: an open pin, whatever hums on it, reads as this

inline float ohms(float millivolts) {
  if (millivolts <= 0) return 10;
  if (millivolts >= SUPPLY_MV) return MOST_OHMS;
  return std::min(MOST_OHMS, std::max(10.0f, PULL_UP * millivolts / (SUPPLY_MV - millivolts)));
}

// `n` fills timed: an interrupt only ever makes one longer, so the shorter half's mean. Sorts `times`.
inline float fillTime(uint32_t* times, int n) {
  if (n < 1) return 0;
  std::sort(times, times + n);
  const int half = (n + 1) / 2;
  float sum = 0;
  for (int i = 0; i < half; ++i) sum += static_cast<float>(times[i]);
  return sum / static_cast<float>(half);
}

inline float logOf(float reading) { return std::log(reading > 1e-3f ? reading : 1e-3f); }

// ---- learning

class Learner {
public:
  static constexpr float CLEAR = 8;          // a touch stands this many times above the wandering at rest, or isn't one
  static constexpr float PLAIN = 40;         // from here clearer is no better: the first way in ORDER has it
  static constexpr float LEAST_NOISE = 0.002f, LEAST_SHIFT = 0.03f;

  void begin() { *this = Learner(); }
  // A reading's logarithm, nothing touching
  void rest(Way way, float v) {
    Seen& s = seen[index(way)];
    // (Welford's: a sum of squares loses a small spread on a large mean)
    const float d = v - s.mean;
    s.mean += d / static_cast<float>(++s.n);
    s.square += d * (v - s.mean);
  }
  // The mean of a few readings' logarithms while it may be touched; the one furthest from rest counts
  void touched(Way way, float v) {
    Seen& s = seen[index(way)];
    if (s.n && std::fabs(v - s.mean) > std::fabs(s.shift)) s.shift = v - s.mean;
  }
  // How clearly this way has felt a touch, in its own wandering; 0 where it hasn't
  float score(Way way) const {
    const Seen& s = seen[index(way)];
    if (s.n < 2 || std::fabs(s.shift) < LEAST_SHIFT) return 0;
    const float noise = std::max(LEAST_NOISE, std::sqrt(s.square / static_cast<float>(s.n)));
    const float r = std::fabs(s.shift) / noise;
    return r < CLEAR ? 0 : std::min(PLAIN, r);
  }
  float shift(Way way) const { return seen[index(way)].shift; }
  float restOf(Way way) const { return seen[index(way)].mean; }
  // The way that fits; false where none felt a thing
  bool result(Sensing* out) const {
    // What conducts is read as a resistance: it upsets the other two. The chip's touch before the timed fill: it costs
    // nothing to read.
    static constexpr Way ORDER[WAYS] = {Way::Resistance, Way::Touch, Way::Charge};
    float best = 0;
    for (const Way w : ORDER) {
      const float s = score(w);
      if (s <= best * 1.25f) continue;
      best = s;
      *out = {w, shift(w) < 0, std::fabs(shift(w))};
    }
    return best > 0;
  }

private:
  struct Seen {
    int n = 0;
    float mean = 0, square = 0, shift = 0;
  };
  Seen seen[WAYS];
  static int index(Way w) { return static_cast<int>(w); }
};

}  // namespace mc::sig
